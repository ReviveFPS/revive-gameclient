#include "tier1/convar.h"
#include "tier1/cmd.h"

#include <d3d11.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

// R2Revive: diagnostics for UI image atlases (uimg assets), for custom menu icons such as R2Revive.Gameplay's
// paks/r2revive_gameplay.rpak (the Pilot Hunter kit icon). Console commands, plus one log line per GPU buffer the
// material system creates for an atlas or font (a few dozen per session).
//   rv_uimg_check [image path ...]   for each path (default: the Pilot Hunter and Titan Hunter kit icons) prints its
//                                    lookup key, whether the engine's image map holds it, what the engine's own
//                                    lookup returns, and the GPU objects its atlas draws with; then lists the atlases.
//   rv_uimg_poke <path> <slot> <image>  points an image name at another atlas slot and image index (until restart):
//                                    swaps a custom icon with a stock one to tell a broken atlas from a broken menu.
//   rv_uimg_retexture <slot> <from>  draws an atlas with another atlas's texture (until restart).
// Also logs, once per session, each 128x128 single-mip texture D3D creates (the pixel data it got).
//
// How the engine finds a UI image by name (engine.dll, current Titanfall 2 build; read in Ghidra, 2026-11-29):
// - 0xfb500 registers the asset type "uimg" (version 10, header 0x40, native struct 0x48). Each atlas's native struct
//   sits in a pool at 0x12a26140, 0x48 bytes apart; its slot number is its atlas index.
// - 0xfb960, as an atlas loads, puts each of its images into a map at 0x12a4e508 (int count, int capacity 0x2000,
//   8-byte entries: key, image index, atlas slot, flags) under the key the atlas lists for the image.
// - 0xf8000 looks a name up: key = high ^ low 32 bits of the 64-bit string hash at 0x430020 (the hash RePak's
//   StringToGuid copies). An unknown name falls back to the image called "missing".
// - The atlas load callback 0xfbf60 hands the atlas's per-image UV block (the asset's CPU data, 16 bytes per image)
//   to the material system (materialsystem_dx11.dll 0x4fa0), which makes an immutable structured buffer and a shader
//   resource view from it and returns a handle; the atlas keeps the handle at native + 0x40.
// - Drawing (engine 0xfac20): per batch the RUI material gets texture slot 1 = the atlas's texture (native + 0x38) and
//   buffer slot 3 = that handle. The material system binds a texture slot through the texture's view at +0x120
//   (materialsystem 0x511d0).

namespace
{
	constexpr uintptr_t RVA_IMAGE_MAP = 0x12A4E508;
	constexpr uintptr_t RVA_ATLAS_POOL = 0x12A26140;
	constexpr uintptr_t RVA_IMAGE_LOOKUP = 0xF8000;
	constexpr uintptr_t RVA_STRING_HASH = 0x430020; // the 4-byte-aligned variant
	constexpr int ATLAS_SLOTS_TO_SCAN = 20; // the pool ends where the RUI layer data starts, at 0x12a266e0

	// materialsystem_dx11.dll
	constexpr uintptr_t RVA_MS_CREATE_STRUCTURED_BUFFER = 0x4FA0;
	constexpr uintptr_t RVA_MS_BUFFER_SLOTS = 0x13E00B0; // 128 slots of 0x20, indexed by handle & 0x7f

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
		const char* names;
		uint64_t textureGuid; // a pointer to the texture's native struct once the atlas is loaded
		int32_t rendererHandle;
		int32_t pad;
	};
	static_assert(sizeof(AtlasNative) == 0x48, "uimg native struct is 0x48 bytes");

	struct BufferSlot
	{
		ID3D11Buffer* buffer;
		ID3D11ShaderResourceView* view;
		void* unorderedAccessView;
		uint32_t flags;
		uint32_t pad;
	};
	static_assert(sizeof(BufferSlot) == 0x20, "material system buffer slot is 0x20 bytes");

	uintptr_t g_engine = 0;
	uintptr_t g_materialSystem = 0;
	int64_t(__fastcall* o_ImageLookup)(void* unused, const char* name) = nullptr;
	uint64_t(__fastcall* o_StringHash)(const char* alignedString) = nullptr;
	uint32_t(__fastcall* o_CreateStructuredBuffer)(int stride, int count, const void* data, void* unused, uint32_t flags) = nullptr;

	ImageMap* Map()
	{
		return reinterpret_cast<ImageMap*>(g_engine + RVA_IMAGE_MAP);
	}

	const BufferSlot* Slot(uint32_t handle)
	{
		if (!g_materialSystem)
			return nullptr;
		return reinterpret_cast<const BufferSlot*>(g_materialSystem + RVA_MS_BUFFER_SLOTS) + (handle & 0x7F);
	}

	bool PlausiblePointer(const void* p)
	{
		return reinterpret_cast<uintptr_t>(p) >= 0x10000;
	}

	// The engine hashes 4 bytes at a time, so the string must be aligned and padded with zeros.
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

	int FindEntry(uint32_t key)
	{
		ImageMap* map = Map();
		for (int i = 0; i < map->capacity; i++)
		{
			if (map->entries[i].key == key)
				return i;
		}
		return -1;
	}

	std::string DescribeEntry(int index)
	{
		const ImageEntry& e = Map()->entries[index];
		return fmt::format("entry {} (key 0x{:08X}, atlas slot {}, image {}, flags 0x{:02X})", index, e.key, e.atlas, e.image, e.flags);
	}

	const AtlasNative* Atlas(int slot)
	{
		return reinterpret_cast<const AtlasNative*>(g_engine + RVA_ATLAS_POOL + slot * sizeof(AtlasNative));
	}

	std::string HexBytes(const uint8_t* p, size_t count)
	{
		std::string out;
		for (size_t i = 0; i < count; i++)
			out += fmt::format("{:02X}{}", p[i], (i % 8 == 7) ? " " : "");
		return out;
	}

	// The GPU objects an atlas draws with: the UV buffer behind its renderer handle and the texture's resource and view.
	void DumpGpuObjects(const AtlasNative* a, const uint8_t* texture)
	{
		if (const BufferSlot* s = Slot(a->rendererHandle))
		{
			D3D11_BUFFER_DESC bd {};
			if (PlausiblePointer(s->buffer))
				s->buffer->GetDesc(&bd);
			spdlog::info(
				"[R2Revive] uimgdiag:     UV buffer (handle {}): buffer 0x{:X}, view 0x{:X}, flags 0x{:X}; {} bytes, stride {}, usage {}, "
				"bind 0x{:X}, misc 0x{:X}",
				a->rendererHandle & 0x7F,
				reinterpret_cast<uintptr_t>(s->buffer),
				reinterpret_cast<uintptr_t>(s->view),
				s->flags,
				bd.ByteWidth,
				bd.StructureByteStride,
				static_cast<int>(bd.Usage),
				bd.BindFlags,
				bd.MiscFlags);
		}

		auto* resource = *reinterpret_cast<ID3D11Resource* const*>(texture + 0x118);
		auto* view = *reinterpret_cast<ID3D11ShaderResourceView* const*>(texture + 0x120);
		if (PlausiblePointer(resource))
		{
			ID3D11Texture2D* tex = nullptr;
			if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex)
			{
				D3D11_TEXTURE2D_DESC td {};
				tex->GetDesc(&td);
				tex->Release();
				spdlog::info(
					"[R2Revive] uimgdiag:     texture resource: {}x{}, {} mips, array {}, format {}, samples {}, usage {}, bind 0x{:X}, "
					"cpu 0x{:X}, "
					"misc 0x{:X}",
					td.Width,
					td.Height,
					td.MipLevels,
					td.ArraySize,
					static_cast<int>(td.Format),
					td.SampleDesc.Count,
					static_cast<int>(td.Usage),
					td.BindFlags,
					td.CPUAccessFlags,
					td.MiscFlags);
			}
			else
				spdlog::info("[R2Revive] uimgdiag:     texture resource is not a 2D texture");
		}
		if (PlausiblePointer(view))
		{
			D3D11_SHADER_RESOURCE_VIEW_DESC sd {};
			view->GetDesc(&sd);
			ID3D11Resource* viewed = nullptr;
			view->GetResource(&viewed);
			if (viewed)
				viewed->Release();
			spdlog::info(
				"[R2Revive] uimgdiag:     texture view: format {}, dimension {}, most detailed mip {}, mips {}, views {}",
				static_cast<int>(sd.Format),
				static_cast<int>(sd.ViewDimension),
				sd.Texture2D.MostDetailedMip,
				sd.Texture2D.MipLevels,
				viewed == resource ? "the texture resource" : "ANOTHER resource");
		}
	}

	// What the renderer gets for one image: the atlas's per-image placement data (8 floats: crop inset left/top, end
	// anchor x/y, start anchor x/y, scale ratio x/y, as RePak names them), its size, the start of the texture's native
	// struct (Northstar's RpakTextureHeader, materialsystem/cmaterialglue.h: guid, name, size, format, mips; past +0x38
	// the stock textures hold leftover bytes, so only the file part is printed) and the GPU objects.
	void DumpImageDetails(const ImageEntry& e)
	{
		const AtlasNative* a = Atlas(e.atlas);
		if (e.image >= a->imageCount)
		{
			spdlog::info("[R2Revive] uimgdiag:     image {} is past the atlas's {} images", e.image, a->imageCount);
			return;
		}

		std::string offsets = "(none)";
		if (PlausiblePointer(a->offsets))
		{
			const float* f = reinterpret_cast<const float*>(a->offsets) + e.image * 8;
			offsets = fmt::format("{} {} {} {} {} {} {} {}", f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]);
		}
		std::string size = "(none)";
		if (PlausiblePointer(a->dimensions))
		{
			const uint16_t* d = reinterpret_cast<const uint16_t*>(a->dimensions) + e.image * 2;
			size = fmt::format("{}x{}", d[0], d[1]);
		}
		spdlog::info(
			"[R2Revive] uimgdiag:     atlas ratios {} {}, unkCount {}, unk 0x{:X}; image offsets [{}], size {}",
			a->widthRatio,
			a->heightRatio,
			a->unkCount,
			reinterpret_cast<uintptr_t>(a->unk),
			offsets,
			size);

		const uint8_t* texture = reinterpret_cast<const uint8_t*>(a->textureGuid);
		if (!PlausiblePointer(texture))
			return;
		spdlog::info("[R2Revive] uimgdiag:     texture +0x00: {}", HexBytes(texture, 0x30));
		DumpGpuObjects(a, texture);
	}

	void CheckImage(const std::string& path)
	{
		ImageMap* map = Map();
		const uint32_t key = ImageKey(path);
		const int found = FindEntry(key);
		spdlog::info(
			"[R2Revive] uimgdiag: '{}': key 0x{:08X}, {}",
			path,
			key,
			found >= 0 ? "in the map as " + DescribeEntry(found) : "NOT in the image map");

		AlignedName name(path);
		const int64_t index = o_ImageLookup(nullptr, name.text);
		if (index < 0 || index >= map->capacity)
		{
			spdlog::info("[R2Revive] uimgdiag:   engine lookup returned {}", index);
			return;
		}
		const bool isMissing = map->entries[index].key != key;
		spdlog::info(
			"[R2Revive] uimgdiag:   engine lookup -> {}{}",
			DescribeEntry(static_cast<int>(index)),
			isMissing ? ": the 'missing' fallback" : "");
		if (!isMissing)
			DumpImageDetails(map->entries[index]);
	}

	void DumpAtlases()
	{
		ImageMap* map = Map();
		spdlog::info("[R2Revive] uimgdiag: image map holds {} entries (capacity {})", map->count, map->capacity);

		// Only the slots the map's images point at: past the last loaded atlas the pool holds other data, and
		// following its "pointers" crashed the game (2026-11-29).
		int lastSlot = -1;
		for (int i = 0; i < map->count && i < map->capacity; i++)
			lastSlot = std::max(lastSlot, static_cast<int>(map->entries[i].atlas));
		lastSlot = std::min(lastSlot, ATLAS_SLOTS_TO_SCAN - 1);

		for (int slot = 0; slot <= lastSlot; slot++)
		{
			const AtlasNative* a = Atlas(slot);
			const bool plausible = a->width > 0 && a->width <= 16384 && a->height > 0 && a->height <= 16384 && a->imageCount > 0 &&
								   a->imageCount < 20000 && a->textureGuid != 0;
			if (!plausible)
				continue;

			std::string first;
			if (PlausiblePointer(a->hashes))
			{
				const uint32_t firstKey = *reinterpret_cast<const uint32_t*>(a->hashes);
				const uint16_t nameOffset = *reinterpret_cast<const uint16_t*>(a->hashes + 6);
				first = fmt::format(", first image key 0x{:08X}", firstKey);
				if (PlausiblePointer(a->names))
					first += fmt::format(" '{}'", std::string(a->names + nameOffset, strnlen(a->names + nameOffset, 128)));
			}
			spdlog::info(
				"[R2Revive] uimgdiag:   atlas slot {}: {}x{}, {} images, texture 0x{:016X}, renderer handle {}{}",
				slot,
				a->width,
				a->height,
				a->imageCount,
				a->textureGuid,
				a->rendererHandle,
				first);
		}
	}

	void ConCommand_rv_uimg_check(const CCommand& args)
	{
		if (args.ArgC() > 1)
		{
			for (int i = 1; i < args.ArgC(); i++)
				CheckImage(args.Arg(i));
		}
		else
		{
			CheckImage("rui/r2revive/kits/pilot_hunter");
			CheckImage("rui/pilot_loadout/kit/titan_hunter_menu");
		}
		DumpAtlases();
	}

	void ConCommand_rv_uimg_poke(const CCommand& args)
	{
		if (args.ArgC() != 4)
		{
			spdlog::info("[R2Revive] uimgdiag: usage: rv_uimg_poke <image path> <atlas slot> <image index>");
			return;
		}
		const int found = FindEntry(ImageKey(args.Arg(1)));
		if (found < 0)
		{
			spdlog::info("[R2Revive] uimgdiag: '{}' is not in the image map", args.Arg(1));
			return;
		}
		const int slot = atoi(args.Arg(2));
		const int image = atoi(args.Arg(3));
		const AtlasNative* a = (slot >= 0 && slot < ATLAS_SLOTS_TO_SCAN) ? Atlas(slot) : nullptr;
		if (!a || a->textureGuid == 0 || image < 0 || image >= a->imageCount)
		{
			spdlog::info("[R2Revive] uimgdiag: atlas slot {} has no image {}", slot, image);
			return;
		}
		ImageEntry& e = Map()->entries[found];
		spdlog::info(
			"[R2Revive] uimgdiag: '{}' was {}; now atlas slot {}, image {} (rv_uimg_poke {} {} {} puts it back)",
			args.Arg(1),
			DescribeEntry(found),
			slot,
			image,
			args.Arg(1),
			e.atlas,
			e.image);
		e.atlas = static_cast<uint8_t>(slot);
		e.image = static_cast<uint16_t>(image);
	}

	// Each atlas slot's own texture, saved the first time rv_uimg_retexture changes the slot.
	uint64_t g_originalTexture[ATLAS_SLOTS_TO_SCAN] = {};

	bool LoadedAtlas(int slot)
	{
		return slot >= 0 && slot < ATLAS_SLOTS_TO_SCAN && Atlas(slot)->imageCount > 0 && Atlas(slot)->textureGuid != 0;
	}

	// rv_uimg_retexture <slot> <from slot>: draws atlas <slot> with <from slot>'s texture (its own UVs and placement), to
	// tell a texture whose pixels never reached the GPU from an atlas that is broken elsewhere. The same slot twice
	// gives the slot its own texture back.
	void ConCommand_rv_uimg_retexture(const CCommand& args)
	{
		if (args.ArgC() != 3)
		{
			spdlog::info("[R2Revive] uimgdiag: usage: rv_uimg_retexture <atlas slot> <slot whose texture it should draw with>");
			return;
		}
		const int slot = atoi(args.Arg(1));
		const int from = atoi(args.Arg(2));
		if (!LoadedAtlas(slot) || !LoadedAtlas(from))
		{
			spdlog::info("[R2Revive] uimgdiag: atlas slots {} and {} must both be loaded", slot, from);
			return;
		}
		auto* a = const_cast<AtlasNative*>(Atlas(slot));
		if (!g_originalTexture[slot])
			g_originalTexture[slot] = a->textureGuid;
		const uint64_t texture = g_originalTexture[from] ? g_originalTexture[from] : Atlas(from)->textureGuid;
		spdlog::info(
			"[R2Revive] uimgdiag: atlas slot {} now draws with slot {}'s texture 0x{:016X} (rv_uimg_retexture {} {} puts it back)",
			slot,
			from,
			texture,
			slot,
			slot);
		a->textureGuid = texture;
	}

	// One line per 128x128 single-mip BC7 texture D3D creates (a kit icon atlas): the pixel data it was given,
	// and how many of the first mip's bytes are not zero (all-zero BC7 blocks draw as nothing).
	HRESULT(STDMETHODCALLTYPE* o_CreateTexture2D)
	(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture2D** out) = nullptr;
	std::atomic<int> g_textureLines {0};

	HRESULT STDMETHODCALLTYPE
	h_CreateTexture2D(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture2D** out)
	{
		const HRESULT hr = o_CreateTexture2D(self, desc, init, out);
		if (!desc || desc->Width != 128 || desc->Height != 128 || desc->MipLevels != 1 ||
			(desc->Format != DXGI_FORMAT_BC7_UNORM && desc->Format != DXGI_FORMAT_BC7_UNORM_SRGB) || g_textureLines.fetch_add(1) >= 40)
			return hr;

		std::string data = "no initial data";
		if (init && PlausiblePointer(init->pSysMem))
		{
			const bool blockCompressed = (desc->Format >= DXGI_FORMAT_BC1_TYPELESS && desc->Format <= DXGI_FORMAT_BC5_SNORM) ||
										 (desc->Format >= DXGI_FORMAT_BC6H_TYPELESS && desc->Format <= DXGI_FORMAT_BC7_UNORM_SRGB);
			const size_t bytes = static_cast<size_t>(init->SysMemPitch) * (blockCompressed ? 32 : 128);
			const auto* p = static_cast<const uint8_t*>(init->pSysMem);
			size_t nonZero = 0;
			for (size_t i = 0; i < bytes; i++)
				nonZero += p[i] != 0;
			data = fmt::format(
				"data 0x{:X}, pitch {}, first bytes {}, {} of {} bytes not zero",
				reinterpret_cast<uintptr_t>(p),
				init->SysMemPitch,
				HexBytes(p, 16),
				nonZero,
				bytes);
		}
		spdlog::info(
			"[R2Revive] uimgdiag: texture 128x128 created: format {}, array {}, usage {}, {}; hr 0x{:X}, texture 0x{:X}",
			static_cast<int>(desc->Format),
			desc->ArraySize,
			static_cast<int>(desc->Usage),
			data,
			static_cast<uint32_t>(hr),
			out ? reinterpret_cast<uintptr_t>(*out) : 0);
		return hr;
	}

	// rv_uimg_watch <slot>: logs (up to WATCH_LINES lines) the draw batches of one atlas slot that reach the GPU.
	// engine 0xfac20 draws a layer's batches: per batch, texture slot 1 = atlas texture, buffer slot 3 = UV buffer.
	// Its one caller (0xfaad0) uses only preserved registers after the call, so a plain detour is safe here. NOT safe:
	// 0xfc0c0, which puts an atlas on the current batch: its caller, the quad builder 0xf7a80, keeps values in scratch
	// registers across that call, and a detour there crashed the game (2026-11-30).
	constexpr uintptr_t RVA_DRAW_BATCHES = 0xFAC20;
	constexpr int WATCH_LINES = 40;
	std::atomic<int> g_watchSlot {-1};
	std::atomic<int> g_watchLines {WATCH_LINES};

	int SlotOf(const void* atlas)
	{
		const uintptr_t p = reinterpret_cast<uintptr_t>(atlas);
		const uintptr_t pool = g_engine + RVA_ATLAS_POOL;
		if (!atlas || p < pool || (p - pool) % sizeof(AtlasNative) != 0)
			return -1;
		return static_cast<int>((p - pool) / sizeof(AtlasNative));
	}

	bool TakeWatchLine()
	{
		return g_watchLines.fetch_add(1) < WATCH_LINES;
	}

	void(__fastcall* o_DrawBatches)(uint16_t layer, uint8_t* batches, uint32_t from, uint32_t to) = nullptr;
	void __fastcall h_DrawBatches(uint16_t layer, uint8_t* batches, uint32_t from, uint32_t to)
	{
		const int watch = g_watchSlot.load();
		if (watch >= 0 && batches)
		{
			for (uint32_t i = from; i < to; i++)
			{
				const uint8_t* b = batches + i * 0x18;
				const auto* atlas = *reinterpret_cast<const AtlasNative* const*>(b + 0x10);
				if (SlotOf(atlas) != watch || !TakeWatchLine())
					continue;
				const uint32_t start = *reinterpret_cast<const uint32_t*>(b + 4);
				const uint32_t end = i + 1 < to ? *reinterpret_cast<const uint32_t*>(b + 0x18 + 4) : 0;
				spdlog::info(
					"[R2Revive] uimgdiag: watch: layer {} draws batch {} with atlas slot {}: quads {}..{}, font 0x{:X}, texture 0x{:X}, UV "
					"handle {}",
					layer,
					i,
					watch,
					start,
					end,
					*reinterpret_cast<const uintptr_t*>(b + 8),
					atlas->textureGuid,
					atlas->rendererHandle);
			}
		}
		o_DrawBatches(layer, batches, from, to);
	}

	void ConCommand_rv_uimg_watch(const CCommand& args)
	{
		const int slot = args.ArgC() > 1 ? atoi(args.Arg(1)) : -1;
		g_watchLines = 0;
		g_watchSlot = slot;
		spdlog::info("[R2Revive] uimgdiag: watching atlas slot {} for the next {} log lines", slot, WATCH_LINES);
	}

	// The device only exists once the material system is up; take it from the first buffer it makes.
	void HookTextureCreation(ID3D11Buffer* buffer)
	{
		static std::atomic_flag tried = ATOMIC_FLAG_INIT;
		if (!PlausiblePointer(buffer) || tried.test_and_set())
			return;
		ID3D11Device* device = nullptr;
		buffer->GetDevice(&device);
		if (!device)
			return;
		void** vtable = *reinterpret_cast<void***>(device);
		o_CreateTexture2D = reinterpret_cast<decltype(o_CreateTexture2D)>(vtable[5]); // IUnknown 0-2, CreateBuffer 3, 1D 4, 2D 5
		device->Release();
		HookAttach(&(PVOID&)o_CreateTexture2D, (PVOID)h_CreateTexture2D);
	}

	// One line per buffer the material system makes (atlas UV blocks have stride 16): what data the engine passed and
	// whether the buffer and its view exist. Handle numbers match the atlases' renderer handles.
	uint32_t __fastcall h_CreateStructuredBuffer(int stride, int count, const void* data, void* unused, uint32_t flags)
	{
		const uint32_t handle = o_CreateStructuredBuffer(stride, count, data, unused, flags);
		std::string sample;
		if (PlausiblePointer(data) && stride == 16 && count > 0)
		{
			const float* f = static_cast<const float*>(data);
			sample = fmt::format(", first UV {} {} {} {}", f[0], f[1], f[2], f[3]);
			if (count == 578) // the stock menu atlas: its Titan Hunter kit icon is image 433
				sample += fmt::format(", image 433 UV {} {} {} {}", f[433 * 4], f[433 * 4 + 1], f[433 * 4 + 2], f[433 * 4 + 3]);
		}
		const BufferSlot* s = Slot(handle);
		if (s)
			HookTextureCreation(s->buffer);
		spdlog::info(
			"[R2Revive] uimgdiag: buffer {} created: stride {}, count {}, flags 0x{:X}, data 0x{:X}{}; buffer 0x{:X}, view 0x{:X}",
			handle & 0x7F,
			stride,
			count,
			flags,
			reinterpret_cast<uintptr_t>(data),
			sample,
			s ? reinterpret_cast<uintptr_t>(s->buffer) : 0,
			s ? reinterpret_cast<uintptr_t>(s->view) : 0);
		return handle;
	}
} // namespace

ON_DLL_LOAD_CLIENT_RELIESON("engine.dll", R2ReviveUimgDiag, ConCommand, (CModule module))
{
	g_engine = module.Offset(0).GetPtr();
	o_ImageLookup = module.Offset(RVA_IMAGE_LOOKUP).RCast<decltype(o_ImageLookup)>();
	o_StringHash = module.Offset(RVA_STRING_HASH).RCast<decltype(o_StringHash)>();

	RegisterConCommand(
		"rv_uimg_check",
		ConCommand_rv_uimg_check,
		"R2Revive: check UI images by path (default: the Pilot Hunter and Titan Hunter kit icons) and list the loaded atlases",
		FCVAR_CLIENTDLL);
	RegisterConCommand(
		"rv_uimg_poke",
		ConCommand_rv_uimg_poke,
		"R2Revive: rv_uimg_poke <image path> <atlas slot> <image index> points an image name at another atlas image until restart",
		FCVAR_CLIENTDLL);
	o_DrawBatches = module.Offset(RVA_DRAW_BATCHES).RCast<decltype(o_DrawBatches)>();
	HookAttach(&(PVOID&)o_DrawBatches, (PVOID)h_DrawBatches);

	RegisterConCommand(
		"rv_uimg_watch",
		ConCommand_rv_uimg_watch,
		"R2Revive: rv_uimg_watch <atlas slot> logs the next draw batches of that atlas (-1 stops)",
		FCVAR_CLIENTDLL);
	RegisterConCommand(
		"rv_uimg_retexture",
		ConCommand_rv_uimg_retexture,
		"R2Revive: rv_uimg_retexture <atlas slot> <from slot> draws an atlas with another atlas's texture until restart",
		FCVAR_CLIENTDLL);
}

ON_DLL_LOAD_CLIENT("materialsystem_dx11.dll", R2ReviveUimgDiagMaterialSystem, (CModule module))
{
	g_materialSystem = module.Offset(0).GetPtr();
	o_CreateStructuredBuffer = module.Offset(RVA_MS_CREATE_STRUCTURED_BUFFER).RCast<decltype(o_CreateStructuredBuffer)>();
	HookAttach(&(PVOID&)o_CreateStructuredBuffer, (PVOID)h_CreateStructuredBuffer);
}
