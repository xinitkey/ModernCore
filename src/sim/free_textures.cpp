// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "free_textures.h"
#include "free_textures_policy.h"

#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <d3d9.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

// CD3DTextureBuffer of the game.
struct FreeList {
	uint32_t format, width, levels;
	int32_t  capacity, total, count;
	void   **items;
};
static_assert(sizeof(FreeList) == 28);

struct Totals {
	uint32_t asked = 0u, found = 0u, large = 0u, longest = 0u;
};
Totals        g_totals;     // [SimThread]
KnownTextures g_known;      // [SimThread]
DWORD         g_thread = 0; // [startup] the one the game runs on

uint64_t Describe(void *item)
{
	auto           *texture = static_cast<IDirect3DTexture9 *>(item);
	D3DSURFACE_DESC desc{};
	const DWORD     levels = texture->GetLevelCount();
	if (FAILED(texture->GetLevelDesc(0u, &desc))) return ~0ull;
	return FreeTextureKey(desc.Format, desc.Width, desc.Height, levels == 1u);
}

bool Remember(int32_t count)
{
	if (count <= g_known.capacity) return true;
	const int32_t capacity = count + count / 2 + 256;
	auto        **items    = new (std::nothrow) const void *[static_cast<size_t>(capacity)]();
	auto         *keys     = new (std::nothrow) uint64_t[static_cast<size_t>(capacity)]();
	if (!items || !keys) {
		delete[] items;
		delete[] keys;
		return false;
	}
	if (g_known.capacity > 0) {
		memcpy(items, g_known.items, static_cast<size_t>(g_known.capacity) * sizeof(*items));
		memcpy(keys, g_known.keys, static_cast<size_t>(g_known.capacity) * sizeof(*keys));
	}
	delete[] g_known.items;
	delete[] g_known.keys;
	g_known = { items, keys, capacity };
	return true;
}

// The game's own way: everything is asked. For another thread, or without memory for what is known.
void *TakeAsking(FreeList &list, uint64_t want)
{
	for (int32_t i = list.count; i-- > 0;) {
		if (Describe(list.items[i]) != want) continue;
		void *found = list.items[i];
		--list.count;
		if (i != list.count) list.items[i] = list.items[list.count];
		return found;
	}
	return nullptr;
}

void *__fastcall HkTakeFreeTexture(FreeList *list, void *, uint32_t format, uint32_t width, uint32_t height, uint32_t oneLevel)
{
	const bool ours = GetCurrentThreadId() == g_thread;
	if (ours) ++g_totals.asked;
	if (width > kLargestFreeTexture || height > kLargestFreeTexture) {
		if (ours) ++g_totals.large;
		return nullptr;
	}
	if (list->count <= 0 || oneLevel > 1u) return nullptr;
	const uint64_t want = FreeTextureKey(format, width, height, oneLevel != 0u);
	if (!ours || !Remember(list->count)) return TakeAsking(*list, want);
	if (static_cast<uint32_t>(list->count) > g_totals.longest) g_totals.longest = static_cast<uint32_t>(list->count);
	void *found = TakeFreeTexture(list->items, list->count, want, g_known, Describe);
	if (found) ++g_totals.found;
	return found;
}

} // namespace

bool InstallFreeTextures()
{
	if (!IsGta10US()) return false;
	// sub esp, 20h; push ebx; push ebp; push esi; mov ebx, ecx; push edi; mov edi, [ebx+14h]; test edi, edi
	static constexpr uint8_t kExpect[14] = { 0x83, 0xEC, 0x20, 0x53, 0x55, 0x56, 0x8B, 0xD9, 0x57, 0x8B, 0x7B, 0x14, 0x85, 0xFF };
	uint8_t       code[14];
	const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HkTakeFreeTexture) - (gta::kTakeFreeTexture + 5u));
	memcpy(code, kExpect, sizeof(code));
	code[0] = 0xE9u;
	memcpy(code + 1, &rel, 4);
	g_thread = GetCurrentThreadId();
	if (!PatchBytes(gta::kTakeFreeTexture, kExpect, code, sizeof(code))) {
		LogInfo("FreeTextures: other code at 0x%08X, left alone", static_cast<unsigned>(gta::kTakeFreeTexture));
		return false;
	}
	LogInfo("FreeTextures: active");
	return true;
}

bool DescribeFreeTextures(char *out, uint32_t size)
{
	const Totals t = g_totals;
	if (!out || !size || t.asked < 400u) return false;
	g_totals = {};
	return snprintf(out, size, "asked=%u found=%u too large=%u, up to %u in the list", t.asked, t.found, t.large, t.longest) > 0;
}

} // namespace mc::sim
