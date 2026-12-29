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

uint32_t           g_cleaning  = 0u; // where the game's function goes on
uint32_t           g_coreBegin = 0u;
uint32_t           g_coreSize  = 0u;
LoadedLayout       g_loaded;
UnusedModels       g_unused;
uint32_t           g_keptAt        = 0u;    // how far the kept ones are looked through
bool               g_cleaningParts = false; // a cleaning in parts is going on
bool               g_oldestDone    = false; // and is past the list
bool               g_ticking       = false; // TickModelCleaning is called at all

uint32_t ReadVar(uintptr_t address) { return *reinterpret_cast<const uint32_t *>(address); }

uint8_t              *StreamTable() { return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(g_loaded.table)); }
const uint8_t *const *ModelInfos() { return reinterpret_cast<const uint8_t *const *>(static_cast<uintptr_t>(g_loaded.infos)); }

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
	g_unused.Forget(id);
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

bool __cdecl IsCleaningSkipped(uint32_t returnsTo)
{
	if (__readfsdword(0x24u) != g_thread) return false;
	if (g_coreSize == 0u) {
		const uintptr_t core = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"core.asi"));
		if (core == 0u) return false;
		g_coreBegin = static_cast<uint32_t>(core);
		g_coreSize  = ReadVar(core + ReadVar(core + 0x3Cu) + 0x50u); // SizeOfImage
	}
	if (returnsTo - g_coreBegin >= g_coreSize) return false;
	switch (ChooseCleaning(ReadVar(gta::kStreamingMemoryUsed), ReadVar(gta::kStreamingMemoryLimit), g_loaded.table != 0u && g_ticking)) {
	case Cleaning::whole:
		g_cleaningParts = false;
		++g_counts.cleaned;
		return false;
	case Cleaning::inParts:
		if (!g_cleaningParts) {
			g_cleaningParts = true;
			g_oldestDone    = false;
			g_keptAt        = kFirstCleanedModel;
			g_unused.Take(StreamTable(), ModelInfos(), g_firstTxd);
		}
		break;
	case Cleaning::skipped:
		break;
	}
	++g_counts.skipped;
	return true;
}

// Stands in front of CStreaming::RemoveAllUnusedModels, which takes nothing and returns nothing.
__declspec(naked) void HkRemoveAllUnusedModels()
{
	__asm {
		push dword ptr [esp]
		call IsCleaningSkipped
		add  esp, 4
		test al, al
		jnz  skip
		jmp  g_cleaning
	skip:
		ret
	}
}

void InstallCleaningSkip()
{
	uint8_t now[5], jump[5] = { 0xE9u };
	if (!SafeReadBytes(reinterpret_cast<const void *>(gta::kRemoveAllUnusedModels), now, sizeof(now))) return;
	g_cleaning = ReadJump(now, static_cast<uint32_t>(gta::kRemoveAllUnusedModels));
	const uint32_t rel = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&HkRemoveAllUnusedModels) - (gta::kRemoveAllUnusedModels + 5u));
	memcpy(jump + 1, &rel, 4);
	if (g_cleaning == 0u || !PatchBytes(gta::kRemoveAllUnusedModels, now, jump, sizeof(jump)))
		LogInfo("MODEL_REMOVAL: the client's cleaning is left as it is");
}

} // namespace

void InstallModelRemovalWatch()
{
	if (g_thread != 0u) return;
	g_thread = __readfsdword(0x24u);
	InstallCleaningSkip();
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
	uint8_t least[kLeastUsedSize];
	if (SafeReadBytes(reinterpret_cast<const void *>(gta::kRemoveLeastUsedModel), least, sizeof(least))) g_loaded = ReadLoadedLayout(least);
	if (g_loaded.table + 0x10u != g_stateTable || g_loaded.firstTxd != g_firstTxd || g_firstTxd > kMaxLoadedEntries) g_loaded = {};
	LogInfo("MODEL_REMOVAL: the client's cleaning is done %s", g_loaded.table ? "in parts" : "at once, the game's list is not the known one");
}

void TickModelCleaning()
{
	if (__readfsdword(0x24u) != g_thread) return;
	g_ticking = true;
	if (!g_cleaningParts) return;
	if (IsCleaningEnough(ReadVar(gta::kStreamingMemoryUsed), ReadVar(gta::kStreamingMemoryLimit))) {
		g_cleaningParts = false;
		return;
	}
	uint8_t *const table = StreamTable();
	const auto     infos = ModelInfos();
	uint16_t       ids[kCleanedPerTick];
	uint32_t       count = 0u;
	if (!g_oldestDone) {
		const uint32_t   start = (ReadVar(g_loaded.startVar) - g_loaded.table) / kStreamEntrySize;
		const uint32_t   end   = (ReadVar(g_loaded.endVar) - g_loaded.table) / kStreamEntrySize;
		const UnusedPick pick  = PickOldestUnused(table, infos, g_unused, start, end, ids);
		if (!pick.valid || ReadVar(g_loaded.poolVar) != g_loaded.table) {
			LogWarn("MODEL_REMOVAL: the list of loaded models looks wrong, the client's cleaning is done at once from now on");
			g_loaded        = {};
			g_cleaningParts = false;
			return;
		}
		count        = pick.count;
		g_oldestDone = count < kCleanedPerTick;
	} else {
		count           = PickKeptUnused(table, infos, g_unused, g_firstTxd, g_keptAt, ids);
		g_cleaningParts = g_keptAt < g_firstTxd;
	}
	for (uint32_t i = 0u; i < count; ++i) {
		if (!IsModelUnused(table, infos, ids[i])) continue; // went along with the one before
		reinterpret_cast<void(__cdecl *)(int32_t)>(gta::kRemoveModel)(ids[i]);
		table[ids[i] * kStreamEntrySize + 6u] = 0u; // the game's cleaning forgets who asked for it, too
		++g_counts.inParts;
	}
}

ModelRemovalCounts TakeModelRemovalCounts()
{
	ModelRemovalCounts counts = g_counts;
	counts.usedMb = ReadVar(gta::kStreamingMemoryUsed) >> 20u;
	g_counts = {};
	return counts;
}

} // namespace mc::sim
