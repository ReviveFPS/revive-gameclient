#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// R2Revive: makes images from R2Revive's own UI image atlases (R2Revive.Gameplay's paks/r2revive_gameplay.rpak: the
// Pilot Hunter kit icon) show in RUI elements that draw two images together.
//
// engine.dll 0xf72f0 draws a RUI element made of image A plus an optional image B. The loadout buttons
// (ui/loadout_button_medium.rpak) draw A = rui/borders/menu_border_button, a white tile mask on the stock menu atlas
// (a constant of the RUI asset), with B = their script-set buttonImage. The shader samples both from A's atlas
// texture, so the engine skips the whole element when they sit on different atlases; Respawn copies the images it
// pairs into each atlas that needs them (the camo, callsign and comms atlases carry their own button borders). An icon
// on our atlas therefore never drew (found 2026-11-30: stock images from atlases 7 and 9 were blank in the kit button
// too, and only the menu atlas's images showed).
//
// A border image (A) is drawn as a 9-slice frame from a per-image record the atlas keeps for its first images; a
// copy gets the original's record at runtime (GiveRecord), since RePak cannot write those records.
//
// Fix: when one of A and B is on an R2Revive atlas (one holding images under "rui/r2revive/") and the other is not,
// the other one is swapped for that one draw: for the copy the R2Revive atlas carries under
// "rui/r2revive/pair/<its path>", or, without a copy, our image is drawn alone (as A, with no B). Each such pair is
// logged once. Stock elements are untouched: their A and B always share an atlas, and the engine's check runs
// unchanged for them.

namespace
{
	constexpr uintptr_t RVA_DRAW_IMAGE_PAIR = 0xF72F0; // called through the RUI element table, so a plain detour is safe
	constexpr uintptr_t RVA_IMAGE_MAP = 0x12A4E508;
	constexpr uintptr_t RVA_ATLAS_POOL = 0x12A26140;
	constexpr uintptr_t RVA_IMAGE_LOOKUP = 0xF8000;
	constexpr uintptr_t RVA_STRING_HASH = 0x430020;
	constexpr char OUR_PREFIX[] = "rui/r2revive/";
	constexpr char PAIR_PREFIX[] = "rui/r2revive/pair/";

	// The image map is a hash table over its whole capacity (count is only how many slots are used), so images are
	// found with the engine's own lookup, never by scanning the first count entries.
	struct ImageEntry
	{
		uint32_t key;
		uint16_t image;
		uint8_t atlas;
		uint8_t flags;
	};

	struct ImageMap
	{
		int32_t count;
		int32_t capacity;
		ImageEntry* entries;
	};

	struct AtlasNative
	{
		float widthRatio;
		float heightRatio;
		uint16_t width;
		uint16_t height;
		uint16_t imageCount;
		uint16_t unkCount;
		void* offsets;
		void* dimensions;
		void* unk;
		uint8_t* hashes; // 8 bytes per image: uint32 key, uint16, uint16 name offset
		const char* names; // only when the pak carries dev data (RePak's keepDevOnly; stock paks do)
		uint64_t texture;
		int32_t rendererHandle;
		int32_t pad;
	};
	static_assert(sizeof(AtlasNative) == 0x48, "uimg native struct is 0x48 bytes");

	uintptr_t g_engine = 0;
	uint64_t(__fastcall* o_StringHash)(const char* alignedString) = nullptr;
	int64_t(__fastcall* o_ImageLookup)(void* unused, const char* alignedName) = nullptr;
	uint64_t(__fastcall* o_DrawImagePair)(void* renderer, uint8_t* rui, const uint8_t* element, void* batches) = nullptr;

	ImageMap* Map()
	{
		return reinterpret_cast<ImageMap*>(g_engine + RVA_IMAGE_MAP);
	}

	const ImageEntry& Entry(int index)
	{
		return Map()->entries[index];
	}

	// Only for atlases that an image being drawn points at: those are loaded. (Unused pool slots hold other data, and
	// following their "pointers" crashed the game in rv_uimg_check, 2026-11-29.)
	const AtlasNative* Atlas(int slot)
	{
		return reinterpret_cast<const AtlasNative*>(g_engine + RVA_ATLAS_POOL) + slot;
	}

	// The engine hashes 4 bytes at a time: names go in aligned and zero padded.
	struct AlignedName
	{
		alignas(16) char text[512] = {};
		explicit AlignedName(const std::string& s) { strncpy_s(text, s.c_str(), sizeof(text) - 1); }
	};

	uint32_t ImageKey(const std::string& path)
	{
		AlignedName name(path);
		const uint64_t hash = o_StringHash(name.text);
		return static_cast<uint32_t>(hash >> 32) ^ static_cast<uint32_t>(hash);
	}

	// The map entry of an image path, or -1 (the lookup returns the "missing" image for unknown names).
	int FindImage(const std::string& path)
	{
		AlignedName name(path);
		const int64_t index = o_ImageLookup(nullptr, name.text);
		if (index < 0 || index >= Map()->capacity || Entry(static_cast<int>(index)).key != ImageKey(path))
			return -1;
		return static_cast<int>(index);
	}

	std::string ImageName(int entry)
	{
		const ImageEntry& e = Entry(entry);
		const AtlasNative* a = Atlas(e.atlas);
		if (!a->names || !a->hashes || e.image >= a->imageCount)
			return {};
		const uint16_t offset = *reinterpret_cast<const uint16_t*>(a->hashes + e.image * 8 + 6);
		return std::string(a->names + offset, strnlen(a->names + offset, 256));
	}

	std::string DescribeEntry(int entry)
	{
		const ImageEntry& e = Entry(entry);
		const std::string name = ImageName(entry);
		return fmt::format("'{}' (atlas slot {}, image {})", name.empty() ? fmt::format("key 0x{:08X}", e.key) : name, e.atlas, e.image);
	}

	// Caches, cleared when the image map changes size (paks loading or unloading): whether an atlas slot is R2Revive's,
	// and the copy on an R2Revive atlas of another image ((slot, that image's key) -> map entry, -1 = none).
	std::mutex g_mutex;
	int g_cachedForCount = -1;
	std::map<int, bool> g_ourSlot;
	std::map<std::pair<int, uint32_t>, int> g_copy;
	std::set<std::pair<int, uint32_t>> g_logged;
	std::set<std::pair<int, int>> g_loggedSkips;

	bool IsOurAtlas(int entry)
	{
		const int slot = Entry(entry).atlas;
		const auto cached = g_ourSlot.find(slot);
		if (cached != g_ourSlot.end())
			return cached->second;

		bool ours = false;
		const AtlasNative* a = Atlas(slot);
		if (a->names && a->hashes)
		{
			for (uint16_t i = 0; i < a->imageCount && !ours; i++)
			{
				const char* name = a->names + *reinterpret_cast<const uint16_t*>(a->hashes + i * 8 + 6);
				ours = strncmp(name, OUR_PREFIX, sizeof(OUR_PREFIX) - 1) == 0;
			}
		}
		g_ourSlot[slot] = ours;
		return ours;
	}

	// Border images carry a 32-byte record (8 floats: 9-slice insets, scales and minimum sizes, in the image's own 0..1
	// space) that the engine keeps for an atlas's first unkCount images (atlas native +0x20; engine 0xf9b80 draws image
	// A as a 9-slice frame from it, and as a plain stretched quad without one). RePak cannot write these records, so a
	// copy of a stock border gets the original's record here: our atlas's table grows to cover the copy, which must
	// therefore come right after the atlas's other recorded images (build-rpak.ps1 puts pair copies first). Old tables
	// are kept alive, since a render thread may still be reading one.
	std::vector<std::unique_ptr<uint8_t[]>> g_recordTables;
	constexpr size_t RECORD_SIZE = 0x20;

	// "" when the copy needs no record or has it now; otherwise why it has none.
	std::string GiveRecord(int copy, int original)
	{
		const AtlasNative* from = Atlas(Entry(original).atlas);
		if (Entry(original).image >= from->unkCount || !from->unk)
			return {};
		auto* to = const_cast<AtlasNative*>(Atlas(Entry(copy).atlas));
		const uint16_t index = Entry(copy).image;
		if (index < to->unkCount)
			return {};
		if (index != to->unkCount)
			return fmt::format(
				"its border record is missing: put the copy first in the atlas (it is image {}, records cover {})", index, to->unkCount);

		auto table = std::make_unique<uint8_t[]>((index + 1) * RECORD_SIZE);
		if (to->unkCount && to->unk)
			memcpy(table.get(), to->unk, to->unkCount * RECORD_SIZE);
		memcpy(
			table.get() + index * RECORD_SIZE, static_cast<const uint8_t*>(from->unk) + Entry(original).image * RECORD_SIZE, RECORD_SIZE);
		to->unk = table.get(); // the pointer first, then the count that makes readers use it
		std::atomic_thread_fence(std::memory_order_release);
		to->unkCount = index + 1;
		g_recordTables.push_back(std::move(table));
		return {};
	}

	int CopyOn(int slot, int other)
	{
		const std::pair<int, uint32_t> id {slot, Entry(other).key};
		const auto cached = g_copy.find(id);
		if (cached != g_copy.end())
			return cached->second;

		int copy = -1;
		const std::string name = ImageName(other);
		if (!name.empty())
		{
			copy = FindImage(PAIR_PREFIX + name);
			if (copy >= 0 && Entry(copy).atlas != slot)
				copy = -1;
		}
		g_copy[id] = copy;
		return copy;
	}

	// What to draw instead of images A and B (map entries a and b, on different atlases) when one of them is on an
	// R2Revive atlas: the other one's copy on that atlas, or without a copy our image alone (as A, with no B). Either
	// image can be ours (in the loadout buttons ours is B). False when neither or both are ours (the engine then skips
	// the element as usual).
	bool Replacement(int a, int b, int& newA, int& newB)
	{
		std::lock_guard<std::mutex> lock(g_mutex);
		if (g_cachedForCount != Map()->count)
		{
			g_ourSlot.clear();
			g_copy.clear();
			g_cachedForCount = Map()->count;
		}

		const bool oursA = IsOurAtlas(a);
		const bool oursB = IsOurAtlas(b);
		if (oursA == oursB)
		{
			if (g_loggedSkips.insert({Entry(a).atlas, Entry(b).atlas}).second)
				spdlog::info(
					"[R2Revive] image pairs: {} (A) and {} (B) are on different atlases, neither or both R2Revive's: the engine skips it",
					DescribeEntry(a),
					DescribeEntry(b));
			return false;
		}

		const int ours = oursA ? a : b;
		const int other = oursA ? b : a;
		const int slot = Entry(ours).atlas;
		const int copy = CopyOn(slot, other);
		std::string recordProblem;
		if (copy >= 0)
		{
			// every time: cheap when the record is there, and it comes back if the engine reloads the atlas
			recordProblem = GiveRecord(copy, other);
			newA = oursA ? a : copy;
			newB = oursA ? copy : b;
		}
		else
		{
			newA = ours;
			newB = -1;
		}

		if (g_logged.insert({slot, Entry(other).key}).second)
		{
			spdlog::info(
				"[R2Revive] image pairs: {} (image {}) is drawn with {} (image {}) from another atlas; {}",
				DescribeEntry(ours),
				oursA ? "A" : "B",
				DescribeEntry(other),
				oursA ? "B" : "A",
				copy >= 0 ? "using the copy " + DescribeEntry(copy)
						  : fmt::format("drawing ours alone (a copy named '{}<its path>' on our atlas would draw both)", PAIR_PREFIX));
			if (!recordProblem.empty())
				spdlog::warn("[R2Revive] image pairs: the copy {}: {}", DescribeEntry(copy), recordProblem);
		}
		return true;
	}

	uint64_t __fastcall h_DrawImagePair(void* renderer, uint8_t* rui, const uint8_t* element, void* batches)
	{
		static std::atomic_flag announced = ATOMIC_FLAG_INIT;
		if (!announced.test_and_set())
			spdlog::info("[R2Revive] image pairs: watching two-image RUI elements");

		// The element holds the offsets of its two image arguments in the RUI instance's data (map entry indices, -1 = none).
		auto* argA = reinterpret_cast<int32_t*>(rui + 0x40 + *reinterpret_cast<const uint16_t*>(element + 4));
		auto* argB = reinterpret_cast<int32_t*>(rui + 0x40 + *reinterpret_cast<const uint16_t*>(element + 6));
		const int a = *argA;
		const int b = *argB;
		const int capacity = Map()->capacity;
		if (a < 0 || b < 0 || a >= capacity || b >= capacity || Entry(a).atlas == Entry(b).atlas)
			return o_DrawImagePair(renderer, rui, element, batches);

		int newA = a;
		int newB = b;
		if (!Replacement(a, b, newA, newB))
			return o_DrawImagePair(renderer, rui, element, batches);

		// One of the two is a constant of the RUI asset (script cannot set it), so this instance's values change for
		// this draw only.
		*argA = newA;
		*argB = newB;
		const uint64_t result = o_DrawImagePair(renderer, rui, element, batches);
		*argA = a;
		*argB = b;
		return result;
	}
} // namespace

ON_DLL_LOAD_CLIENT("engine.dll", R2ReviveUimgPairs, (CModule module))
{
	g_engine = module.Offset(0).GetPtr();
	o_StringHash = module.Offset(RVA_STRING_HASH).RCast<decltype(o_StringHash)>();
	o_ImageLookup = module.Offset(RVA_IMAGE_LOOKUP).RCast<decltype(o_ImageLookup)>();
	o_DrawImagePair = module.Offset(RVA_DRAW_IMAGE_PAIR).RCast<decltype(o_DrawImagePair)>();
	HookAttach(&(PVOID&)o_DrawImagePair, (PVOID)h_DrawImagePair);
}
