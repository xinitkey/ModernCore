// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <atomic>
#include <stdint.h>
#include <string>

namespace mc {

enum SimCpuPhase : uint8_t {
	kSimPhaseGame      = 0,
	kSimPhaseScene     = 1,
	kSimPhaseEndToPres = 2,
	kSimPhasePresent   = 3,
	kSimPhaseCount     = 4
};

extern std::atomic<uint8_t>  g_simCpuPhase;
extern std::atomic<uint32_t> g_simCpuParts; // parts of ticks begun so far, only the game thread writes it
extern std::atomic<uint32_t> g_renderThreadId;

inline void SetSimCpuPhase(SimCpuPhase p) noexcept
{
	g_simCpuPhase.store(static_cast<uint8_t>(p), std::memory_order_relaxed);
	g_simCpuParts.store(g_simCpuParts.load(std::memory_order_relaxed) + 1u, std::memory_order_relaxed);
}

inline void SetRenderThreadId(uint32_t tid) noexcept
{
	g_renderThreadId.store(tid, std::memory_order_relaxed);
}

void StartCpuProfiler(uint32_t simTid);
void RequestCpuProfilerStop();
void StopCpuProfiler();
struct DebugSimCpuSample;
void AppendCpuProfilerReport(std::string &out, double avgSimWorkMs, const DebugSimCpuSample *ticks, uint32_t count);

} // namespace mc
