// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "slow_tick_watch.h"
#include "caller_scan.h"
#include "debug_cpu_profiler.h"
#include "debug_session.h"
#include "log.h"
#include "slow_tick_pace.h"
#include "../sim/code_copy.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace mc {

namespace {

constexpr uint32_t kStackWords = 4096u; // SA-MP and the client put large things on the stack

struct Look {
	uint32_t  phase = 0u;
	uint32_t  words = 0u;
	uintptr_t at    = 0u;
	uintptr_t stack[kStackWords];
};

HANDLE    g_gameThread = nullptr;
uintptr_t g_stackBase  = 0u;
Look      g_looks[SlowTickPace::kLooksPerPart]; // [WatchThread]
uint32_t  g_lookCount = 0u;

// Between suspending and resuming nothing may be called that takes a lock: the game thread could hold it.
void CopyStack(Look &look)
{
	look.words = 0u;
	look.at    = 0u;
	look.phase = g_simCpuPhase.load(std::memory_order_relaxed);
	if (SuspendThread(g_gameThread) == static_cast<DWORD>(-1)) return;
	CONTEXT context{};
	context.ContextFlags = CONTEXT_CONTROL;
	if (GetThreadContext(g_gameThread, &context)) {
		look.at = context.Eip;
		const uintptr_t from = context.Esp & ~static_cast<uintptr_t>(3u);
		if (from < g_stackBase && from != 0u) {
			const uintptr_t words = (g_stackBase - from) / sizeof(uintptr_t);
			const uint32_t  count = words < kStackWords ? static_cast<uint32_t>(words) : kStackWords;
			__try {
				for (; look.words < count; ++look.words) look.stack[look.words] = reinterpret_cast<const uintptr_t *>(from)[look.words];
			} __except (EXCEPTION_EXECUTE_HANDLER) {}
		}
	}
	ResumeThread(g_gameThread);
}

// GetTickCount moves in steps of 16 ms.
uint32_t NowMs()
{
	static LARGE_INTEGER perSecond{};
	if (perSecond.QuadPart == 0) QueryPerformanceFrequency(&perSecond);
	LARGE_INTEGER now{};
	QueryPerformanceCounter(&now);
	return static_cast<uint32_t>(now.QuadPart * 1000 / perSecond.QuadPart);
}

const char *PhaseName(uint32_t phase)
{
	switch (phase) {
	case kSimPhaseGame: return "game";
	case kSimPhaseScene: return "scene";
	case kSimPhaseEndToPres: return "end of the frame";
	default: return "present";
	}
}

void Report(uint32_t partMs)
{
	static char lines[SlowTickPace::kLooksPerPart][560]; // [WatchThread]
	for (uint32_t i = 0u; i < g_lookCount; ++i) {
		const Look &look = g_looks[i];
		char        here[96], callers[300], server[140];
		FormatCodeAddress(here, sizeof(here), sim::OriginalCodeAddress(look.at));
		FormatReturnAddresses(callers, sizeof(callers), look.stack, look.words, 8);
		// What the server asked for happens deep inside SA-MP. Its own calls say what it was.
		FormatReturnAddressesIn(server, sizeof(server), look.stack, look.words, 20, L"samp.dll");
		_snprintf_s(lines[i], sizeof(lines[i]), _TRUNCATE, "%s <- %s%s%s", here, callers, server[0] ? "; samp " : "", server);
	}
	for (uint32_t i = 0u; i < g_lookCount; ++i) {
		uint32_t same = 1u;
		while (i + same < g_lookCount && strcmp(lines[i], lines[i + same]) == 0) ++same;
		LogInfo("SLOW_TICK: %s took %u ms, look %u of %u%s: %s", PhaseName(g_looks[i].phase), partMs, i + 1u, g_lookCount, same > 1u ? " and on" : "", lines[i]);
		i += same - 1u;
	}
	g_lookCount = 0u;
}

DWORD WINAPI WatchThread(LPVOID everySlow)
{
	SlowTickPace pace(everySlow ? SlowTickPace::kEverySlowTick : SlowTickPace::kStopsOnly);
	for (;;) {
		Sleep(pace.SleepMs());
		const bool waiting = g_simInPaceSleep.load(std::memory_order_relaxed) || g_simCpuPhase.load(std::memory_order_relaxed) == kSimPhasePresent;
		switch (pace.Next(g_simCpuParts.load(std::memory_order_relaxed), waiting, NowMs())) {
		case SlowTickPace::Step::Look:
			if (g_lookCount < SlowTickPace::kLooksPerPart) CopyStack(g_looks[g_lookCount++]);
			break;
		case SlowTickPace::Step::Report:
			Report(pace.PartMs());
			break;
		case SlowTickPace::Step::Rest:
			break;
		}
	}
}

} // namespace

void StartSlowTickWatch(bool everySlow)
{
	static bool started = false;
	if (started) return;
	started      = true;
	g_stackBase  = __readfsdword(0x04u);
	g_gameThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, GetCurrentThreadId());
	const HANDLE thread = g_gameThread ? CreateThread(nullptr, 0, WatchThread, everySlow ? &g_gameThread : nullptr, 0, nullptr) : nullptr;
	if (thread) LogInfo("SLOW_TICK: parts of ticks of %u ms and more are written down", (everySlow ? SlowTickPace::kEverySlowTick : SlowTickPace::kStopsOnly).slowMs);
	else LogInfo("SLOW_TICK: could not start the watcher");
	if (thread) CloseHandle(thread);
}

} // namespace mc
