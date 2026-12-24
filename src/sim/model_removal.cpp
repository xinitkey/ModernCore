// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "model_removal.h"
#include "model_removal_policy.h"
#include "../core/caller_scan.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <intrin.h>
#include <windows.h>

namespace mc::sim {

namespace {

constexpr uint32_t kSoonMs    = 10000u;
constexpr uint32_t kNamesKept = 12u;
constexpr uint32_t kTriesMax  = 60u;

// [SimThread] only: the game removes models on its main thread.
uint32_t           g_stateTable = 0u;
uint32_t           g_firstTxd   = 0u;
uint32_t           g_thread     = 0u;
ModelRemovalCounts g_counts;
uint32_t           g_lastRemoval[0x8000];
char               g_names[kNamesKept][256];
uint32_t           g_nameCount = 0u;
uint32_t           g_tries     = 0u;
uint32_t           g_nextTryMs = 0u;

// Naming a caller is slow, so it is tried twice a second at most and stops after a minute's worth of tries.
void NameRemover(uint32_t id, uint32_t now, const void *stack)
{
	if (g_nameCount == kNamesKept || g_tries == kTriesMax || static_cast<int32_t>(now - g_nextTryMs) < 0) return;
	g_nextTryMs = now + 500u;
	++g_tries;
	char who[256];
	FormatExternalCaller(who, sizeof(who), stack);
	for (uint32_t i = 0u; i < g_nameCount; ++i)
		if (strcmp(g_names[i], who) == 0) return;
	memcpy(g_names[g_nameCount++], who, sizeof(who));
	LogInfo("MODEL_REMOVAL: model %u removed twice in 10 s, asked by %s", id, who);
}

// `stack` starts at the return address of RemoveModel's caller.
void __cdecl OnRemoveModel(uint32_t id, const void *stack)
{
	if (__readfsdword(0x24u) != g_thread || id >= sizeof(g_lastRemoval) / sizeof(g_lastRemoval[0])) return;
	if (*reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(g_stateTable) + id * kStreamEntrySize) != 1u) return; // not loaded
	++g_counts.removed;
	const uint32_t now  = GetTickCount();
	const uint32_t last = g_lastRemoval[id];
	g_lastRemoval[id]   = now | 1u;
	if (last == 0u || now - last >= kSoonMs) return;
	++(id < g_firstTxd ? g_counts.models : g_counts.txds);
	if (id < g_firstTxd) NameRemover(id, now, stack);
}

// Replaces `mov al, [edi + state table]` in RemoveModel. Stack: our return, edi, esi, the caller's return, id.
// esi = id, edi = id * 20; eax, ecx and edx are free here.
__declspec(naked) void HkRemoveModelState()
{
	__asm {
		lea  eax, [esp + 12]
		push eax
		push esi
		call OnRemoveModel
		add  esp, 8
		mov  eax, g_stateTable
		mov  al, byte ptr [eax + edi]
		ret
	}
}

} // namespace

void InstallModelRemovalWatch()
{
	if (g_thread != 0u) return;
	g_thread = __readfsdword(0x24u);
	uint8_t code[0x190];
	if (!SafeReadBytes(reinterpret_cast<const void *>(gta::kRemoveModel), code, sizeof(code))) return;
	const RemoveModelSite site = ReadRemoveModelSite(code);
	if (site.stateTable == 0u) {
		LogInfo("MODEL_REMOVAL: the game's code is not the known one, not watched");
		return;
	}
	g_stateTable = site.stateTable;
	g_firstTxd   = site.firstTxd;
	constexpr uintptr_t kAt = gta::kRemoveModel + kRemoveModelStateRead;
	uint8_t call[6] = { 0xE8u, 0u, 0u, 0u, 0u, 0x90u };
	const uint32_t rel = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&HkRemoveModelState) - (kAt + 5u));
	memcpy(call + 1, &rel, 4);
	if (!PatchBytes(kAt, code + kRemoveModelStateRead, call, sizeof(call))) LogInfo("MODEL_REMOVAL: could not patch the game, not watched");
}

ModelRemovalCounts TakeModelRemovalCounts()
{
	const ModelRemovalCounts counts = g_counts;
	g_counts = {};
	return counts;
}

} // namespace mc::sim
