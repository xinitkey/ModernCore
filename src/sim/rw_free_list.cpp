// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "rw_free_list.h"
#include "rw_free_list_policy.h"

#include "../core/code_check.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <intrin.h>
#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

static_assert(sizeof(FreeList) == 0x24 && sizeof(FreeListBlock) == 8);

using DestroyFn = int32_t(__cdecl *)(FreeList *);
FreeListStarts g_starts;
uint32_t       g_thread  = 0u; // [startup] the one the game runs on, others do not use the starts
DestroyFn      g_destroy = nullptr, g_purge = nullptr;

// RwEngineInstance->memoryFuncs
uint32_t EngineFn(uint32_t offset) { return *reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(*reinterpret_cast<const uint32_t *>(gta::kRwEngineInstance) + offset)); }

void *__cdecl HkTake(FreeList *list, uint32_t hint)
{
	const auto get = reinterpret_cast<void *(__cdecl *)(uint32_t, uint32_t)>(static_cast<uintptr_t>(EngineFn(0x134u)));
	return TakeFromFreeList(*list, __readfsdword(0x24u) == g_thread ? &g_starts : nullptr, [&](uint32_t bytes) { return get(bytes, hint); });
}

FreeList *__cdecl HkReturn(FreeList *list, void *item)
{
	const auto release = reinterpret_cast<void(__cdecl *)(void *)>(static_cast<uintptr_t>(EngineFn(0x138u)));
	return ReturnToFreeList(*list, item, g_starts, __readfsdword(0x24u) == g_thread, [&](void *block) { release(block); }) ? list : nullptr;
}

// Both give blocks back or put them in another order.
int32_t __cdecl HkDestroy(FreeList *list)
{
	g_starts.Forget(list);
	return g_destroy(list);
}

int32_t __cdecl HkPurge(FreeList *list)
{
	g_starts.Forget(list);
	return g_purge(list);
}

bool IsKnown(uintptr_t at, size_t size, uint32_t sum)
{
	uint8_t code[512];
	return size <= sizeof(code) && SafeReadBytes(reinterpret_cast<const void *>(at), code, size) && CodeSum(code, size) == sum;
}

template <class Fn>
bool Replace(uintptr_t at, const uint8_t (&now)[5], Fn *with)
{
	uint8_t       jump[5] = { 0xE9u };
	const int32_t rel     = static_cast<int32_t>(reinterpret_cast<uintptr_t>(with) - (at + 5u));
	memcpy(jump + 1, &rel, 4);
	return PatchBytes(at, now, jump, sizeof(jump));
}

} // namespace

void InstallRwFreeList()
{
	static bool s_done = false;
	if (s_done || !IsGta10US()) return;
	s_done   = true;
	g_thread = __readfsdword(0x24u);
	static constexpr uint8_t kTake[5] = { 0x51, 0x53, 0x55, 0x8B, 0x6C }, kReturn[5] = { 0x53, 0x55, 0x56, 0x57, 0x8B };
	static constexpr uint8_t kDestroy[5] = { 0x56, 0x8B, 0x74, 0x24, 0x08 }, kPurge[5] = { 0x51, 0x8B, 0x4C, 0x24, 0x08 };
	const bool known = IsKnown(gta::kRwFreeListTake, 0x11Eu, 0xDAAD8D49u) && IsKnown(gta::kRwFreeListReturn, 0xA9u, 0xC30E3ACCu) &&
	                   IsKnown(gta::kRwFreeListDestroy, 0x88u, 0x0F4C6702u) && IsKnown(gta::kRwFreeListPurge, 0x8Au, 0xDA0169F5u);
	// The search comes last: it may only remember where it was when all who move or free blocks tell it.
	const bool ok = known &&
	                PatchTrampoline(gta::kRwFreeListDestroy, sizeof(kDestroy), kDestroy, reinterpret_cast<void *>(&HkDestroy), reinterpret_cast<void **>(&g_destroy)) &&
	                PatchTrampoline(gta::kRwFreeListPurge, sizeof(kPurge), kPurge, reinterpret_cast<void *>(&HkPurge), reinterpret_cast<void **>(&g_purge)) &&
	                Replace(gta::kRwFreeListReturn, kReturn, &HkReturn) && Replace(gta::kRwFreeListTake, kTake, &HkTake);
	LogInfo("RwFreeList: %s", ok ? "a free piece is found without looking through all blocks" : "other code there, left alone");
}

} // namespace mc::sim
