#include "squirrel/squirrel.h"
#include "config/profile.h"
#include "dedicated/dedicated.h"
#include "server/r2server.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <vector>

// R2Revive replay research (docs/research/replay-engine-findings.md in the workspace). Two experiments, for local test
// servers only:
//
// 1. R2R_SetReplayDelayUncapped( player, seconds ): the kill cam's replay delay without server.dll's 10-second cap.
//    server.dll's SetKillReplayDelay clamps the delay to 10 s before handing it to the engine (server.dll 0x5b34b0);
//    this calls the engine's setter (engine.dll 0x11cc50, VEngineServer slot 48) directly. Call it right after
//    SetKillReplayDelay, which sets the replay type that this keeps.
//
// 2. rv_replaydiag: measures the engine's replay history (one slot per snapshot) while a match runs.
//      1  once a second, one JSON line to <profile>/netdiag/replaydiag-<start>.jsonl: what the slots really hold
//         (entities, properties, data words), how much of that changed this tick, and estimated bytes for a replay file
//      2  as 1, plus <profile>/netdiag/replaydiag-<start>.bin: every snapshot's changed properties, and a full snapshot
//         every KEYFRAME_TICKS, in a simple record format, to measure how well a replay file compresses
//    Hooks the engine's per-tick snapshot send (engine.dll 0x118680) and reads the slot after it returns.
//    On the local server the files land in revive-gameserver telemetry/netdiag/ when the server stops.
//
// Layouts are from static analysis of the 2023-09-26 build. Every read is bounds-checked against the slot's own limits.

namespace
{
	using Clock = std::chrono::steady_clock;

	// --- engine.dll addresses -----------------------------------------------------------------------------------------

	constexpr uintptr_t RVA_SET_REPLAY_DELAY = 0x11cc50;   // void (this, int edictIndex, float seconds, bool spectator, bool flag)
	constexpr uintptr_t RVA_ENGINE_SERVER = 0x7c7270;      // VEngineServer022 object (unused by the setter)
	constexpr uintptr_t RVA_CLIENT_ARRAY = 0x12a53f90;     // CClient[], CLIENT_STRIDE bytes each
	constexpr uintptr_t RVA_SEND_SNAPSHOTS = 0x118680;     // void (int clientCount, CClient** clients, SlotEntry* slot)
	constexpr uintptr_t CLIENT_STRIDE = 0x2d728;
	constexpr uintptr_t CLIENT_REPLAY_DELAY = 0x270;       // float
	constexpr uintptr_t CLIENT_REPLAY_SPECTATOR = 0x274;   // bool
	constexpr uintptr_t CLIENT_REPLAY_FLAG = 0x280;        // bool, set from SetKillReplayDelay's replay type

	// --- history slot layout ------------------------------------------------------------------------------------------

	struct SlotEntry
	{
		int32_t propLimit;  // sv_max_props_multiplayer
		int32_t dwordLimit; // sv_max_prop_data_dwords_multiplayer
		uint8_t* header;    // 0xd180 bytes
		uint8_t* entIndex;  // per entity uint32: property count (11 bits) | first property << 11; property buffer pointer at +0x8000
		uint8_t* dataIndex; // per entity uint32: first data word; data buffer pointer at +0x4000
	};

	constexpr size_t HDR_TICK = 0x4;
	constexpr size_t HDR_COUNT_A = 0x10; // three used counts; +0x14 is the property count, the others are checked below
	constexpr size_t HDR_COUNT_B = 0x14;
	constexpr size_t HDR_COUNT_C = 0x18;
	constexpr size_t HDR_MAX_ENT = 0x1c;
	constexpr size_t HDR_ENT_RECORDS = 0x1180; // per entity, 12 bytes: +0 visibility mask (bit per client), +8 class id (10 bits)
	constexpr size_t ENT_RECORD_SIZE = 12;
	constexpr int MAX_ENTITIES = 4096; // (0xd180 - 0x1180) / 12
	constexpr size_t SLOT_FIXED_BYTES = 0xd180 + 0x8040 + 0x4040;

	struct Prop
	{
		uint16_t id;  // low 15 bits
		uint8_t len;  // data words
		uint8_t pad;
		uint32_t tick; // tick it last changed
	};
	static_assert(sizeof(Prop) == 8);

	constexpr int KEYFRAME_TICKS = 300; // 10 s at 30 snapshots a second

	// --- state --------------------------------------------------------------------------------------------------------

	void(__fastcall* o_SetReplayDelay)(void* self, int edictIndex, float seconds, bool spectator, bool flag) = nullptr;
	void* g_engineServer = nullptr;
	uint8_t* g_clients = nullptr;

	void(__fastcall* o_SendSnapshots)(int clientCount, void** clients, SlotEntry* slot) = nullptr;

	ConVar* Cvar_rv_replaydiag = nullptr;
	std::atomic<bool> g_active = false; // files open or a window running: the hook must take the lock to close them

	struct Window
	{
		int ticks = 0;
		int64_t entsWithProps = 0, entsVisible = 0, props = 0, dwords = 0;
		int64_t hdrA = 0, hdrB = 0, hdrC = 0;
		int maxEnt = 0;
		int64_t peakProps = 0, peakDwords = 0;
		int64_t changedEnts = 0, changedProps = 0, changedDwords = 0;
		int64_t deltaBytes = 0, keyframeBytes = 0, touchedBytes = 0;
		int64_t binBytes = 0;
		double workSum = 0.0, workMax = 0.0;
		int skipped = 0; // slots that failed a bounds check
	};

	struct State
	{
		std::mutex mutex;
		std::ofstream json, bin;
		bool failed = false;
		std::string stamp;
		uint32_t lastTick = 0xffffffff;
		int ticksSinceKeyframe = KEYFRAME_TICKS;
		Clock::time_point windowStart;
		bool haveWindow = false;
		Window w;
		std::vector<uint8_t> buf;
	};

	State& S()
	{
		static State* state = new State; // never freed: ticks may run during process exit
		return *state;
	}

	int Mode()
	{
		return Cvar_rv_replaydiag ? Cvar_rv_replaydiag->GetInt() : 0;
	}

	int64_t NowUnixMillis()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	}

	std::string StartStamp()
	{
		const std::time_t seconds = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::tm utc;
		gmtime_s(&utc, &seconds);
		char out[32];
		std::strftime(out, sizeof(out), "%Y%m%dT%H%M%SZ", &utc);
		return out;
	}

	bool OpenFiles(State& s, bool wantBin)
	{
		if (s.failed)
			return false;
		const fs::path dir = fs::path(GetNorthstarPrefix()) / "netdiag";
		if (!s.json.is_open())
		{
			s.stamp = StartStamp();
			std::error_code error;
			fs::create_directories(dir, error);
			const fs::path path = dir / fmt::format("replaydiag-{}.jsonl", s.stamp);
			s.json.open(path, std::ios::app | std::ios::binary);
			if (!s.json)
			{
				spdlog::error("[R2Revive] replaydiag: could not open {}", path.string());
				s.json.clear();
				s.failed = true;
				return false;
			}
			spdlog::info("[R2Revive] replaydiag on: writing {}", path.string());
		}
		if (wantBin && !s.bin.is_open())
		{
			const fs::path path = dir / fmt::format("replaydiag-{}.bin", s.stamp);
			s.bin.open(path, std::ios::app | std::ios::binary);
			if (!s.bin)
			{
				spdlog::error("[R2Revive] replaydiag: could not open {}", path.string());
				s.bin.clear();
			}
			else
			{
				s.bin.write("RVSLOT01", 8);
				spdlog::info("[R2Revive] replaydiag: writing {}", path.string());
			}
		}
		return true;
	}

	void Close(State& s)
	{
		if (s.json.is_open())
		{
			s.json.close();
			spdlog::info("[R2Revive] replaydiag off");
		}
		if (s.bin.is_open())
			s.bin.close();
		s.json.clear();
		s.bin.clear();
		s.failed = false;
		s.haveWindow = false;
		s.lastTick = 0xffffffff;
		s.ticksSinceKeyframe = KEYFRAME_TICKS;
	}

	template <typename T> void Put(std::vector<uint8_t>& b, T v)
	{
		const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
		b.insert(b.end(), p, p + sizeof(T));
	}

	// Reads one slot. Returns false if anything is out of bounds (nothing is counted then).
	// Record format of the .bin file, little-endian, per snapshot:
	//   u8 kind (1 delta, 2 keyframe), u32 tick, u16 entity count, then per entity:
	//   u16 entity index, u16 class id, u16 property count, then per property: u16 id, u8 words, words x u32
	bool ReadSlot(State& s, const SlotEntry* slot, bool writeBin, bool keyframe)
	{
		if (!slot || !slot->header || !slot->entIndex || !slot->dataIndex || slot->propLimit <= 0 || slot->dwordLimit <= 0)
			return false;
		const uint8_t* hdr = slot->header;
		const uint32_t tick = *reinterpret_cast<const uint32_t*>(hdr + HDR_TICK);
		const int maxEnt = *reinterpret_cast<const int32_t*>(hdr + HDR_MAX_ENT);
		if (maxEnt < 0 || maxEnt >= MAX_ENTITIES)
			return false;
		const Prop* props = *reinterpret_cast<Prop* const*>(slot->entIndex + 0x8000);
		const uint32_t* data = *reinterpret_cast<uint32_t* const*>(slot->dataIndex + 0x4000);
		if (!props || !data)
			return false;

		Window t; // this tick's counts
		t.hdrA = *reinterpret_cast<const int32_t*>(hdr + HDR_COUNT_A);
		t.hdrB = *reinterpret_cast<const int32_t*>(hdr + HDR_COUNT_B);
		t.hdrC = *reinterpret_cast<const int32_t*>(hdr + HDR_COUNT_C);
		t.maxEnt = maxEnt;

		std::vector<uint8_t>& b = s.buf;
		b.clear();
		size_t entCountPos = 0;
		uint16_t binEnts = 0;
		if (writeBin)
		{
			Put<uint8_t>(b, keyframe ? 2 : 1);
			Put<uint32_t>(b, tick);
			entCountPos = b.size();
			Put<uint16_t>(b, 0);
		}

		for (int e = 0; e <= maxEnt; e++)
		{
			const uint8_t* rec = hdr + HDR_ENT_RECORDS + size_t(e) * ENT_RECORD_SIZE;
			const uint32_t mask = *reinterpret_cast<const uint32_t*>(rec);
			const uint16_t classId = uint16_t(*reinterpret_cast<const uint32_t*>(rec + 8) & 0x3ff);
			const uint32_t ei = reinterpret_cast<const uint32_t*>(slot->entIndex)[e];
			const uint32_t count = ei & 0x7ff;
			const uint32_t first = ei >> 11;
			if (count == 0)
				continue;
			if (first + count > uint32_t(slot->propLimit))
				return false;
			uint32_t word = reinterpret_cast<const uint32_t*>(slot->dataIndex)[e];

			t.entsWithProps++;
			if (mask != 0)
				t.entsVisible++;

			size_t entPos = 0;
			uint16_t binProps = 0;
			bool entChanged = false;
			for (uint32_t i = 0; i < count; i++)
			{
				const Prop& p = props[first + i];
				if (word + p.len > uint32_t(slot->dwordLimit))
					return false;
				t.props++;
				t.dwords += p.len;
				const bool changed = p.tick == tick;
				if (changed)
				{
					t.changedProps++;
					t.changedDwords += p.len;
					entChanged = true;
				}
				if (writeBin && (changed || keyframe))
				{
					if (binProps == 0)
					{
						entPos = b.size();
						Put<uint16_t>(b, uint16_t(e));
						Put<uint16_t>(b, classId);
						Put<uint16_t>(b, 0);
					}
					binProps++;
					Put<uint16_t>(b, uint16_t(p.id & 0x7fff));
					Put<uint8_t>(b, p.len);
					const uint8_t* src = reinterpret_cast<const uint8_t*>(data + word);
					b.insert(b.end(), src, src + size_t(p.len) * 4);
				}
				word += p.len;
			}
			if (entChanged)
				t.changedEnts++;
			if (binProps)
			{
				memcpy(&b[entPos + 4], &binProps, 2);
				binEnts++;
			}
		}

		// Estimated file sizes: entity 4 bytes (index + count), property 3 bytes (id + words), data 4 bytes per word.
		t.deltaBytes = t.changedEnts * 4 + t.changedProps * 3 + t.changedDwords * 4;
		t.keyframeBytes = t.entsWithProps * 6 + t.props * 3 + t.dwords * 4;
		t.touchedBytes = int64_t(SLOT_FIXED_BYTES) + t.props * int64_t(sizeof(Prop)) + t.dwords * 4;

		if (writeBin && s.bin.is_open())
		{
			memcpy(&b[entCountPos], &binEnts, 2);
			s.bin.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
			t.binBytes = int64_t(b.size());
		}

		Window& w = s.w;
		w.ticks++;
		w.entsWithProps += t.entsWithProps;
		w.entsVisible += t.entsVisible;
		w.props += t.props;
		w.dwords += t.dwords;
		w.hdrA += t.hdrA;
		w.hdrB += t.hdrB;
		w.hdrC += t.hdrC;
		w.maxEnt = std::max(w.maxEnt, t.maxEnt);
		w.peakProps = std::max(w.peakProps, t.props);
		w.peakDwords = std::max(w.peakDwords, t.dwords);
		w.changedEnts += t.changedEnts;
		w.changedProps += t.changedProps;
		w.changedDwords += t.changedDwords;
		w.deltaBytes += t.deltaBytes;
		w.keyframeBytes += t.keyframeBytes;
		w.touchedBytes += t.touchedBytes;
		w.binBytes += t.binBytes;
		return true;
	}

	void FlushWindow(State& s, Clock::time_point now, int propLimit, int dwordLimit)
	{
		const Window& w = s.w;
		const double n = w.ticks ? double(w.ticks) : 1.0;
		s.json << fmt::format(
			"{{\"ts\":{},\"type\":\"slots\",\"ticks\":{},\"skipped\":{},\"prop_limit\":{},\"dword_limit\":{},"
			"\"ents_with_props_avg\":{:.0f},\"ents_visible_avg\":{:.0f},\"max_ent\":{},"
			"\"props_avg\":{:.0f},\"props_peak\":{},\"dwords_avg\":{:.0f},\"dwords_peak\":{},"
			"\"hdr10_avg\":{:.0f},\"hdr14_avg\":{:.0f},\"hdr18_avg\":{:.0f},"
			"\"changed_ents\":{},\"changed_props\":{},\"changed_dwords\":{},"
			"\"slot_touched_kb_avg\":{:.1f},\"delta_bytes\":{},\"keyframe_bytes_avg\":{:.0f},\"bin_bytes\":{},"
			"\"work_avg_us\":{:.1f},\"work_max_us\":{:.1f}}}\n",
			NowUnixMillis(),
			w.ticks,
			w.skipped,
			propLimit,
			dwordLimit,
			w.entsWithProps / n,
			w.entsVisible / n,
			w.maxEnt,
			w.props / n,
			w.peakProps,
			w.dwords / n,
			w.peakDwords,
			w.hdrA / n,
			w.hdrB / n,
			w.hdrC / n,
			w.changedEnts,
			w.changedProps,
			w.changedDwords,
			w.touchedBytes / n / 1024.0,
			w.deltaBytes,
			w.keyframeBytes / n,
			w.binBytes,
			w.workSum / n * 1e6,
			w.workMax * 1e6);
		s.json.flush();
		if (s.bin.is_open())
			s.bin.flush();
		s.w = Window();
		s.windowStart = now;
	}

	void __fastcall h_SendSnapshots(int clientCount, void** clients, SlotEntry* slot)
	{
		o_SendSnapshots(clientCount, clients, slot);

		// Off (the default everywhere but the local replay test): return without touching the lock.
		const int mode = Mode();
		if (mode <= 0 && !g_active.load(std::memory_order_relaxed))
			return;

		State& s = S();
		std::lock_guard<std::mutex> lock(s.mutex);
		if (mode <= 0)
		{
			Close(s);
			g_active = false;
			return;
		}
		g_active = true;
		if (!slot || !slot->header)
			return;

		// The engine can send the same slot again in a later frame of the same tick: count each tick once.
		const uint32_t tick = *reinterpret_cast<const uint32_t*>(slot->header + HDR_TICK);
		if (tick == s.lastTick)
			return;
		s.lastTick = tick;

		if (!OpenFiles(s, mode >= 2))
			return;

		const Clock::time_point start = Clock::now();
		if (!s.haveWindow)
		{
			s.haveWindow = true;
			s.windowStart = start;
			s.w = Window();
		}

		const bool writeBin = mode >= 2 && s.bin.is_open();
		const bool keyframe = writeBin && s.ticksSinceKeyframe >= KEYFRAME_TICKS;
		if (ReadSlot(s, slot, writeBin, keyframe))
		{
			if (writeBin)
				s.ticksSinceKeyframe = keyframe ? 1 : s.ticksSinceKeyframe + 1;
		}
		else
			s.w.skipped++;

		const Clock::time_point end = Clock::now();
		const double work = std::chrono::duration<double>(end - start).count();
		s.w.workSum += work;
		s.w.workMax = std::max(s.w.workMax, work);

		if (end - s.windowStart >= std::chrono::seconds(1))
			FlushWindow(s, end, slot->propLimit, slot->dwordLimit);
	}
} // namespace

// void function R2R_SetReplayDelayUncapped( entity player, float seconds )
ADD_SQFUNC(
	"void",
	R2R_SetReplayDelayUncapped,
	"entity player, float seconds",
	"R2Revive replay test: sets the player's replay delay in the engine without server.dll's 10-second cap. Call right after "
	"SetKillReplayDelay (which sets the replay type that this keeps). Needs sv_cheats.",
	ScriptContext::SERVER)
{
	const CBasePlayer* pPlayer = g_pSquirrel[context]->template getentity<CBasePlayer>(sqvm, 1);
	const float seconds = g_pSquirrel[context]->getfloat(sqvm, 2);

	static ConVar* sv_cheats = nullptr;
	if (!sv_cheats)
		sv_cheats = g_pCVar->FindVar("sv_cheats");
	if (!sv_cheats || !sv_cheats->GetBool())
	{
		spdlog::warn("R2R_SetReplayDelayUncapped: needs sv_cheats 1");
		return SQRESULT_NULL;
	}
	if (!pPlayer || !o_SetReplayDelay || !g_clients)
	{
		spdlog::warn("R2R_SetReplayDelayUncapped: no player or engine function");
		return SQRESULT_NULL;
	}
	const int edict = int(pPlayer->m_nPlayerIndex);
	if (edict < 1 || edict > 32 || !std::isfinite(seconds) || seconds < 0.0f || seconds > 3600.0f)
	{
		spdlog::warn("R2R_SetReplayDelayUncapped: bad player index {} or seconds {}", edict, seconds);
		return SQRESULT_NULL;
	}

	// Keep the replay type SetKillReplayDelay just stored for this client.
	uint8_t* client = g_clients + size_t(edict - 1) * CLIENT_STRIDE;
	const bool spectator = client[CLIENT_REPLAY_SPECTATOR] != 0;
	const bool flag = client[CLIENT_REPLAY_FLAG] != 0;
	o_SetReplayDelay(g_engineServer, edict, seconds, spectator, flag);
	spdlog::info(
		"[R2Revive] replay delay for client {} set to {:.1f} s (engine now {:.1f} s, spectator {}, flag {})",
		edict,
		seconds,
		*reinterpret_cast<float*>(client + CLIENT_REPLAY_DELAY),
		spectator,
		flag);
	return SQRESULT_NULL;
}

ON_DLL_LOAD_RELIESON("engine.dll", R2ReviveReplayDiag, ConVar, (CModule module))
{
	o_SetReplayDelay = module.Offset(RVA_SET_REPLAY_DELAY).RCast<decltype(o_SetReplayDelay)>();
	g_engineServer = module.Offset(RVA_ENGINE_SERVER).RCast<void*>();
	g_clients = module.Offset(RVA_CLIENT_ARRAY).RCast<uint8_t*>();

	o_SendSnapshots = module.Offset(RVA_SEND_SNAPSHOTS).RCast<decltype(o_SendSnapshots)>();
	HookAttach(&(PVOID&)o_SendSnapshots, (PVOID)h_SendSnapshots);

	Cvar_rv_replaydiag = new ConVar(
		"rv_replaydiag",
		"0",
		FCVAR_NONE,
		"R2Revive replay research: 1 logs what the replay history slots hold to netdiag/replaydiag-*.jsonl once a second; 2 "
		"also writes every snapshot's changes to replaydiag-*.bin to measure compression");
}
