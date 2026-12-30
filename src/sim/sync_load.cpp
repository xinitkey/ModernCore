// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sync_load.h"
#include "sync_load_policy.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <intrin.h>
#include <windows.h>

namespace mc::sim {

namespace {

struct ModuleRange { uint32_t begin = 0u, size = 0u; };

// [SimThread] only: the game loads models on its main thread.
QueueLayout    g_layout;
uint32_t       g_thread = 0u;
SyncLoadCounts g_counts;
ModuleRange    g_callers[3];
uint16_t       g_ids[kMaxAskedFor];
uint32_t       g_idCount = 0u;
bool           g_trimmed = false;
LONGLONG       g_startedAt = 0;
double         g_msPerTick = 0.0;
uint32_t       g_tick = 0u, g_tickCalls = 0u; // the tick the last call was in
double         g_tickMs = 0.0;

constexpr const wchar_t *kCallers[] = { L"samp.dll", L"vorbisFile.dll", L"core.asi" }; // all ask for their models with flags

LONGLONG Now()
{
	LARGE_INTEGER t{};
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

uint8_t *At(uint32_t address) { return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(address)); }
uint32_t ReadVar(uint32_t address) { return *reinterpret_cast<const uint32_t *>(At(address)); }

bool AsksWithFlags(uint32_t returnsTo)
{
	if (returnsTo == gta::kScriptLoadAllReturn) return true;
	for (uint32_t i = 0u; i < sizeof(kCallers) / sizeof(kCallers[0]); ++i) {
		ModuleRange &m = g_callers[i];
		if (m.size == 0u) {
			const HMODULE module = GetModuleHandleW(kCallers[i]);
			if (!module) continue;
			const uint32_t base = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(module));
			m = { base, ReadVar(base + ReadVar(base + 0x3Cu) + 0x50u) }; // SizeOfImage
		}
		if (returnsTo - m.begin < m.size) return true;
	}
	return false;
}

// Numbers of the entries around the queue, false when they are not in the table.
bool QueueEnds(uint32_t &start, uint32_t &end)
{
	if (ReadVar(g_layout.poolVar) != g_layout.table) return false;
	start = ReadVar(g_layout.startVar) - g_layout.table;
	end   = ReadVar(g_layout.endVar) - g_layout.table;
	if (start % kQueueEntrySize != 0u || end % kQueueEntrySize != 0u) return false;
	start /= kQueueEntrySize;
	end   /= kQueueEntrySize;
	return true;
}

// Replaces the call that waits until a channel has been read.
int32_t __cdecl WaitForRead(int32_t channel)
{
	const LONGLONG start  = Now();
	const int32_t  result = reinterpret_cast<int32_t(__cdecl *)(int32_t)>(gta::kCdStreamSync)(channel);
	if (__readfsdword(0x24u) == g_thread) g_counts.readMs += static_cast<double>(Now() - start) * g_msPerTick;
	return result;
}

void CountInTick(double ms)
{
	if (const uint32_t tick = ReadVar(gta::kTimerFrameCounter); tick != g_tick) {
		g_tick      = tick;
		g_tickCalls = 0u;
		g_tickMs    = 0.0;
	}
	++g_tickCalls;
	g_tickMs += ms;
	if (g_tickMs <= g_counts.tickMs) return;
	g_counts.tickMs    = g_tickMs;
	g_counts.tickCalls = g_tickCalls;
}

void Flush() { reinterpret_cast<void(__cdecl *)()>(gta::kFlushChannels)(); }

// `call` is the caller's return address and the argument "only the urgent ones".
void __cdecl OnLoadAllBegin(uint32_t *call)
{
	const LONGLONG start = Now();
	Flush();
	g_trimmed = false;
	if (__readfsdword(0x24u) != g_thread) return;
	g_startedAt = start;
	++g_counts.calls;
	g_counts.flushMs += static_cast<double>(Now() - start) * g_msPerTick;
	if ((call[1] & 0xFFu) != 0u) return;
	if (!AsksWithFlags(call[0])) {
		++g_counts.others;
		return;
	}
	uint32_t first = 0u, last = 0u;
	if (!QueueEnds(first, last)) return;
	const UrgentPick pick = MarkAskedFor(At(g_layout.table), first, last, *reinterpret_cast<int32_t *>(At(g_layout.urgentVar)), g_ids);
	if (!pick.valid || pick.others == 0u) return;
	// A model the renderer had already asked for got only its own mark. Its textures have to come along.
	const auto requestTxd = reinterpret_cast<void(__cdecl *)(int32_t, uint32_t)>(gta::kRequestModel + g_layout.requestTxd);
	for (uint32_t i = 0u; i < pick.asked && g_layout.infos != 0u; ++i) {
		if (g_ids[i] >= g_layout.firstTxd) continue;
		const uint32_t info = ReadVar(g_layout.infos + g_ids[i] * 4u);
		if (info != 0u) requestTxd(*reinterpret_cast<const int16_t *>(At(info + 0x0Au)), kUrgent);
	}
	call[1]  |= 1u;
	g_trimmed = true;
	g_idCount = pick.asked;
	++g_counts.trimmed;
	g_counts.asked += pick.asked;
	g_counts.left  += pick.others;
}

// Returns true when everything has to be loaded after all.
bool __cdecl OnLoadAllEnd(uint32_t *call)
{
	Flush();
	if (__readfsdword(0x24u) != g_thread) return false;
	if (g_trimmed) {
		g_trimmed = false;
		call[1] &= ~0xFFu;
		if (CountNotLoaded(At(g_layout.table), g_ids, g_idCount) != 0u) {
			++g_counts.again;
			return true;
		}
	}
	const double ms = static_cast<double>(Now() - g_startedAt) * g_msPerTick;
	g_counts.ms += ms;
	if (ms > g_counts.maxMs) g_counts.maxMs = ms;
	CountInTick(ms);
	return false;
}

// While one of the two readers fetches what is urgent, the game keeps the other one busy with up to 16 models from the
// background and then waits for those too.
bool __cdecl MayReadMore()
{
	return !g_trimmed || __readfsdword(0x24u) != g_thread || static_cast<int32_t>(ReadVar(g_layout.urgentVar)) > 0;
}

// Replaces the second call of RequestModelStream in the loop. eax, ecx and edx are free.
__declspec(naked) void HkReadMore()
{
	__asm {
		call MayReadMore
		test al, al
		jz   done
		mov  eax, 0x40CBA0
		jmp  eax
	done:
		ret
	}
}

// Both replace a call of FlushChannels in LoadAllRequestedModels. Stack: our return, edi, ebx, esi, the caller's return,
// the argument. eax, ecx and edx are free.
__declspec(naked) void HkFlushFirst()
{
	__asm {
		lea  eax, [esp + 16]
		push eax
		call OnLoadAllBegin
		add  esp, 4
		ret
	}
}

__declspec(naked) void HkFlushLast()
{
	__asm {
		lea  eax, [esp + 16]
		push eax
		call OnLoadAllEnd
		add  esp, 4
		test al, al
		jz   done
		xor  esi, esi                  // the loop starts with the first channel
		mov  dword ptr [esp], 0x40EA2E // right behind the first flush
	done:
		ret
	}
}

template <class Fn>
bool PatchCall(uintptr_t at, const uint8_t *now, Fn *to)
{
	uint8_t call[5] = { 0xE8u, 0u, 0u, 0u, 0u };
	const uint32_t rel = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(to) - (at + 5u));
	memcpy(call + 1, &rel, 4);
	return PatchBytes(at, now, call, sizeof(call));
}

bool IsCall(const uint8_t *code, uintptr_t at, uintptr_t to)
{
	uint32_t rel = 0u;
	memcpy(&rel, code + 1, 4);
	return code[0] == 0xE8u && at + 5u + rel == to;
}

} // namespace

void InstallSyncLoad()
{
	if (g_thread != 0u) return;
	g_thread = __readfsdword(0x24u);
	LARGE_INTEGER hz{};
	QueryPerformanceFrequency(&hz);
	g_msPerTick = 1000.0 / static_cast<double>(hz.QuadPart);
	uint8_t all[kLoadAllSize], request[kRequestSize];
	if (!SafeReadBytes(reinterpret_cast<const void *>(gta::kLoadAllRequestedModels), all, sizeof(all)) ||
	    !SafeReadBytes(reinterpret_cast<const void *>(gta::kRequestModel), request, sizeof(request))) return;
	const uint8_t *const first = all + (gta::kLoadAllFlushFirst - gta::kLoadAllRequestedModels);
	const uint8_t *const wait  = all + (gta::kLoadAllWaitRead - gta::kLoadAllRequestedModels);
	const uint8_t *const more  = all + (gta::kLoadAllReadMore - gta::kLoadAllRequestedModels);
	const uint8_t *const last  = all + (gta::kLoadAllFlushLast - gta::kLoadAllRequestedModels);
	g_layout = ReadQueueLayout(all, request);
	if (g_layout.table == 0u || !IsCall(first, gta::kLoadAllFlushFirst, gta::kFlushChannels) ||
	    !IsCall(more, gta::kLoadAllReadMore, gta::kRequestModelStream) || !IsCall(last, gta::kLoadAllFlushLast, gta::kFlushChannels)) {
		LogInfo("SYNC_LOAD: the game's code is not the known one, left alone");
		return;
	}
	// The beginning last: without it the other two change nothing.
	const bool ok = PatchCall(gta::kLoadAllFlushLast, last, &HkFlushLast) && PatchCall(gta::kLoadAllReadMore, more, &HkReadMore) &&
	                PatchCall(gta::kLoadAllFlushFirst, first, &HkFlushFirst);
	// Only for the log. Somebody else's reader stays where it is, the time is 0 then.
	if (ok && IsCall(wait, gta::kLoadAllWaitRead, gta::kCdStreamSync)) PatchCall(gta::kLoadAllWaitRead, wait, &WaitForRead);
	LogInfo("SYNC_LOAD: %s, table=%08X textures=%d", ok ? "only what is asked for is waited for" : "could not patch the game",
	        g_layout.table, g_layout.infos != 0u);
}

SyncLoadCounts TakeSyncLoadCounts()
{
	const SyncLoadCounts counts = g_counts;
	g_counts = {};
	return counts;
}

} // namespace mc::sim
