#include "r2revive/accuracyupload.h"

#include "core/vanilla.h"
#include "engine/r2engine.h"
#include "masterserver/masterserver.h"
#include "r2revive/gatewaypost.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

// Accuracy in Revive matches. The servers record a match and leave out how well each player shoots: the player's own game
// counts it, with the script EA mode uses (r2revive_accuracy.nut). Here nothing is written to disk. The counts are kept in
// memory and sent to Revive's gateway (/revive/accuracy) when the match is decided or left, and every two minutes until
// then, so a game that crashes or is closed in a match loses two minutes at most. Each upload holds the counts since the
// player came onto the server; Revive keeps the last one of each stay.
//
// Sent on a background thread and tried again for a while when Revive cannot be reached. A match hosted on this PC is
// nobody's but the player's: nothing is kept or sent.

namespace
{
	using Clock = std::chrono::steady_clock;

	constexpr auto SEND_EVERY = std::chrono::minutes(2);
	constexpr size_t MAX_COUNTS_BYTES = 48 * 1024; // the gateway takes no more; about 450 bytes for each weapon used
	constexpr size_t MAX_WAITING = 16; // matches whose counts could not be sent yet
	// Seconds until the next try. Revive takes a match's counts until an hour after it.
	constexpr int RETRY_SECONDS[] = {10, 30, 60, 120, 300, 600};

	struct Stay
	{
		std::string server; // the gateway's id of the server; empty: nothing is counted for Revive
		std::string id; // random: Revive tells a player's stays on one server apart by it
		std::string counts;
	};

	struct Waiting
	{
		Stay stay;
		int tries = 0;
		Clock::time_point due;
	};

	struct State
	{
		std::mutex mutex;
		Stay current;
		bool unsent = false; // `current` has counts that no upload took yet
		Clock::time_point lastSent;
		std::vector<Waiting> waiting; // at most one per stay
		bool sending = false; // the thread runs
	};

	State& S()
	{
		static State* state = new State; // never freed: the thread may run during process exit
		return *state;
	}

	std::string RandomId()
	{
		std::random_device random;
		return fmt::format("{:08x}{:08x}{:08x}{:08x}", random(), random(), random(), random());
	}

	// The gateway's id of the server the game is on, or "" when that is this PC's own.
	std::string RemoteServerId()
	{
		if (*g_pServerState >= server_state_t::ss_active || !g_pMasterServerManager || !g_pMasterServerManager->m_currentServer)
			return {};
		const char* id = g_pMasterServerManager->m_currentServer->id;
		std::string server(id, strnlen(id, sizeof(RemoteServerInfo::id)));
		// It goes into JSON as it is.
		for (char ch : server)
			if (!isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '_')
				return {};
		return server;
	}

	// Caller holds the mutex.
	std::vector<Waiting>::iterator FindWaiting(State& s, const std::string& stay)
	{
		return std::find_if(s.waiting.begin(), s.waiting.end(), [&stay](const Waiting& w) { return w.stay.id == stay; });
	}

	// Whether this stay is done with: taken, or refused for good.
	bool Send(const Stay& stay)
	{
		const std::string body =
			R2R_GatewayBody(fmt::format("\"serverId\":\"{}\",\"stay\":\"{}\",\"accuracy\":{}", stay.server, stay.id, stay.counts));
		if (body.empty())
		{
			spdlog::warn("[R2Revive] accuracy not sent: not signed in to Revive");
			return true;
		}

		const R2RGatewayAnswer answer = R2R_GatewayPost("/revive/accuracy", body);
		if (answer.status == 200)
		{
			spdlog::info("[R2Revive] accuracy sent");
			return true;
		}
		// 404 is a server that ran no match of Revive's queue; the rest would be refused again as well.
		const bool later = answer.status == 0 || answer.status == 429 || answer.status >= 500;
		spdlog::info("[R2Revive] accuracy {}: {} {}", later ? "not sent yet" : "not taken", answer.status, answer.reason);
		return !later;
	}

	void SendWaiting()
	{
		State& s = S();
		const auto sooner = [](const Waiting& a, const Waiting& b) { return a.due < b.due; };
		while (true)
		{
			Waiting next;
			{
				std::lock_guard<std::mutex> lock(s.mutex);
				const auto first = std::min_element(s.waiting.begin(), s.waiting.end(), sooner);
				if (first == s.waiting.end())
				{
					s.sending = false;
					return;
				}
				if (first->due <= Clock::now())
				{
					next = std::move(*first);
					s.waiting.erase(first);
				}
			}

			if (next.stay.id.empty())
			{
				std::this_thread::sleep_for(std::chrono::seconds(1));
				continue;
			}
			if (Send(next.stay) || next.tries >= static_cast<int>(std::size(RETRY_SECONDS)))
				continue;

			next.due = Clock::now() + std::chrono::seconds(RETRY_SECONDS[next.tries]);
			next.tries++;
			std::lock_guard<std::mutex> lock(s.mutex);
			// Newer counts of the same stay may have come in while these were on their way.
			if (FindWaiting(s, next.stay.id) == s.waiting.end())
				s.waiting.push_back(std::move(next));
		}
	}

	// Caller holds the mutex.
	void QueueCurrent(State& s)
	{
		s.unsent = false;
		s.lastSent = Clock::now();

		const auto same = FindWaiting(s, s.current.id);
		if (same != s.waiting.end())
			s.waiting.erase(same);
		if (s.waiting.size() >= MAX_WAITING)
			s.waiting.erase(s.waiting.begin());

		Waiting upload;
		upload.stay = s.current;
		upload.due = s.lastSent;
		s.waiting.push_back(std::move(upload));
		if (!s.sending)
		{
			s.sending = true;
			std::thread(SendWaiting).detach();
		}
	}
} // namespace

bool R2R_AccuracyUploads()
{
	return !g_pVanillaCompatibility->GetVanillaCompatibility();
}

void R2R_AccuracyUploadBegin()
{
	Stay stay;
	stay.server = RemoteServerId();
	if (!stay.server.empty())
	{
		stay.id = RandomId();
		spdlog::info("[R2Revive] accuracy: counting for Revive on server {}", stay.server);
	}

	State& s = S();
	std::lock_guard<std::mutex> lock(s.mutex);
	s.current = std::move(stay);
	s.unsent = false;
	s.lastSent = Clock::now();
}

void R2R_AccuracyUploadKeep(const std::string& counts)
{
	State& s = S();
	std::lock_guard<std::mutex> lock(s.mutex);
	if (s.current.server.empty())
		return;
	if (counts.size() > MAX_COUNTS_BYTES)
	{
		spdlog::warn("[R2Revive] accuracy: counts of {} bytes are more than Revive takes", counts.size());
		return;
	}

	s.current.counts = counts;
	s.unsent = true;
	if (Clock::now() - s.lastSent >= SEND_EVERY)
		QueueCurrent(s);
}

void R2R_AccuracyUploadEnd()
{
	State& s = S();
	std::lock_guard<std::mutex> lock(s.mutex);
	if (s.unsent)
		QueueCurrent(s);
	s.current = Stay {};
}
