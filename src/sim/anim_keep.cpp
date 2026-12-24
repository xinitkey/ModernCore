// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "anim_keep.h"
#include "anim_keep_policy.h"
#include "../core/caller_scan.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <intrin.h>
#include <windows.h>

namespace mc::sim {

namespace {

// [SimThread] only: the game loads and removes models on its main thread.
RemoveModelSite g_site;
uint32_t        g_stateTable = 0u; // a copy the naked hook can name
uint32_t        g_thread     = 0u;
AnimKeeper      g_keeper;
AnimKeepCounts  g_counts;
uint32_t        g_named      = 0u;
uint32_t        g_lastRemoval[0x8000];
void           *g_loadAnimFile = nullptr;

constexpr uint32_t kNamedMax = 12u;

void CopyBlockName(uint32_t block, char (&name)[17])
{
	name[0] = '\0';
	const auto *code = reinterpret_cast<const uint8_t *>(gta::kAnimBlockAddRef);
	uint32_t table = 0u;
	if (code[7] != 0x05u) return; // add eax, animation block table
	memcpy(&table, code + 8, 4);
	if (SafeReadBytes(reinterpret_cast<const void *>(static_cast<uintptr_t>(table) + block * 0x20u), name, 16)) name[16] = '\0';
	else name[0] = '\0';
}

void NameRemover(uint32_t block, bool keep, const void *stack)
{
	if (g_named >= kNamedMax) return;
	++g_named;
	char name[17], who[256];
	CopyBlockName(block, name);
	FormatExternalCaller(who, sizeof(who), stack);
	LogInfo("AnimKeep: %s %u '%s', asked by %s", keep ? "kept" : "removed again", block, name, who);
}

// True = leave the model as it is. `stack` starts at the return address of RemoveModel's caller.
bool __cdecl OnRemoveModel(uint32_t id, const void *stack)
{
	if (__readfsdword(0x24u) != g_thread || id >= 0x7FFFu) return false;
	uint8_t *const state = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(g_site.stateTable) + id * kStreamEntrySize);
	if (*state != 1u) return false; // only loaded ones
	const uint32_t now  = GetTickCount();
	const uint32_t last = g_lastRemoval[id];
	const bool     soon = last != 0u && now - last < AnimKeeper::kReturnMs;
	g_lastRemoval[id] = now | 1u;
	const uint32_t block = id - g_site.firstAnim;
	if (block >= g_site.animCount) {
		if (soon) ++(id < gta::kFirstTxdModel ? g_counts.models : g_counts.txds);
		return false;
	}
	uintptr_t caller = 0u;
	memcpy(&caller, stack, sizeof(caller));
	if (caller == gta::kAnimShutdownRemoveReturn) return false;
	const uint32_t used  = *reinterpret_cast<const uint32_t *>(gta::kStreamingMemoryUsed);
	const uint32_t limit = *reinterpret_cast<const uint32_t *>(gta::kStreamingMemoryLimit);
	const bool keep = g_keeper.OnRemove(block, now, used, limit) &&
	                  UnlinkStreamEntry(reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(g_site.stateTable) - 0x10u), id);
	++(keep ? g_counts.kept : g_counts.removed);
	if (soon) NameRemover(block, keep, stack);
	return keep;
}

// Replaces `mov al, [edi + state table]` in RemoveModel. State 0 (not loaded) makes the game leave at once.
// Stack: our return, edi, esi, the caller's return, id. esi = id, edi = id * 20; eax, ecx and edx are free here.
__declspec(naked) void HkRemoveModelState()
{
	__asm {
		lea  eax, [esp + 12]
		push eax
		push esi
		call OnRemoveModel
		add  esp, 8
		test al, al
		jnz  keep
		mov  eax, g_stateTable
		mov  al, byte ptr [eax + edi]
		ret
	keep:
		xor  al, al
		ret
	}
}

using LoadAnimFileFn = void (__cdecl *)(void *stream, bool compress, const void *names);

void __cdecl LoadAnimTimed(uint32_t id, void *stream, bool compress, const void *names)
{
	LARGE_INTEGER freq, from, to;
	QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&from);
	reinterpret_cast<LoadAnimFileFn>(g_loadAnimFile)(stream, compress, names);
	QueryPerformanceCounter(&to);
	if (__readfsdword(0x24u) != g_thread) return;
	const float ms = static_cast<float>(static_cast<double>(to.QuadPart - from.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart));
	++g_counts.loads;
	g_counts.loadMs += ms;
	if (ms > g_counts.loadMax) g_counts.loadMax = ms;
	if (id - g_site.firstAnim < g_site.animCount) g_keeper.OnLoaded(id - g_site.firstAnim, GetTickCount());
}

// Replaces the call of LoadAnimFile in the streaming code, where esi is the model id.
__declspec(naked) void HkLoadAnimFile()
{
	__asm {
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		push dword ptr [esp + 12]
		push esi
		call LoadAnimTimed
		add  esp, 16
		ret
	}
}

bool WriteCall(uintptr_t at, const uint8_t *expect, const void *to, size_t size)
{
	uint8_t code[6] = { 0xE8u, 0u, 0u, 0u, 0u, 0x90u };
	const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (at + 5u));
	memcpy(code + 1, &rel, 4);
	return PatchBytes(at, expect, code, size);
}

} // namespace

void InstallAnimKeep()
{
	if (g_thread != 0u) return;
	uint8_t code[0x190], call[10];
	if (!SafeReadBytes(reinterpret_cast<const void *>(gta::kRemoveModel), code, sizeof(code)) ||
	    !SafeReadBytes(reinterpret_cast<const void *>(gta::kStreamingLoadAnimCall - 5u), call, sizeof(call))) return;
	g_site = ReadRemoveModelSite(code);
	// push 0; push 1; push edi; call LoadAnimFile
	constexpr uint8_t kPushes[] = { 0x6A, 0x00, 0x6A, 0x01, 0x57, 0xE8 };
	if (g_site.stateTable == 0u || memcmp(call, kPushes, sizeof(kPushes)) != 0) {
		LogInfo("AnimKeep: the game's streaming code is not the known one, left alone");
		return;
	}
	int32_t rel = 0;
	memcpy(&rel, call + 6, 4);
	g_loadAnimFile = reinterpret_cast<void *>(gta::kStreamingLoadAnimCall + 5u + static_cast<uintptr_t>(rel));
	g_stateTable   = g_site.stateTable;
	g_thread       = __readfsdword(0x24u);
	const bool loads   = WriteCall(gta::kStreamingLoadAnimCall, call + 5, reinterpret_cast<const void *>(&HkLoadAnimFile), 5u);
	const bool removes = loads && WriteCall(gta::kRemoveModel + kRemoveModelStateRead, code + kRemoveModelStateRead,
	                                        reinterpret_cast<const void *>(&HkRemoveModelState), 6u);
	LogInfo("AnimKeep: %s, %u blocks from model %u", removes ? "watching" : "could not patch the game", g_site.animCount, g_site.firstAnim);
}

AnimKeepCounts TakeAnimKeepCounts()
{
	const AnimKeepCounts counts = g_counts;
	g_counts = {};
	return counts;
}

} // namespace mc::sim
