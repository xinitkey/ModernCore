// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include <windows.h>
#include "core/debug_activity.h"

UINT OversizedDirectory(char *buffer, UINT size)
{
	GetModuleFileNameA(nullptr, buffer, size);
	return size + 1;
}

static HANDLE idleSeen = nullptr;
static void SamplerSleep(DWORD interval);

#define Sleep SamplerSleep
#define GetWindowsDirectoryA OversizedDirectory
#include "core/debug_cpu_profiler.cpp"
#undef GetWindowsDirectoryA
#undef Sleep

static void SamplerSleep(DWORD interval)
{
	// Observe the worker's own counter after the idle branch, without a cross-thread polling race.
	if (mc::g_sleepCnt) SetEvent(idleSeen);
	Sleep(interval);
}

namespace mc {
std::atomic<bool> g_debugSessionActive{false};
std::atomic<bool> g_simInPaceSleep{true};
bool IsGta10US() { return false; }
bool IsReadableRange(const void *, size_t) { return false; }
} // namespace mc

namespace {
int calls = 0;
void __cdecl Client()
{
	if (GetLastError() == 17) ++calls;
	SetLastError(42);
}

bool CheckDispatch()
{
	using namespace mc;
	g_debugCaptureId.store(1);
	for (bool manual : {false, true}) {
		g_manualTrace.store(manual);
		SetLastError(17);
		InvokeTimedGameEvent(Client);
		if (GetLastError() != 42 || g_tickTimers.event.forwarded != static_cast<uint32_t>(manual)) return false;
		g_tickTimers.Take(10000000);
		if (g_tickTimers.event.forwarded) return false;
	}
	g_manualTrace.store(false);
	g_debugCaptureId.store(0);
	return calls == 2;
}
}

int main()
{
	using namespace mc;
	if (!CheckDispatch()) return 10;
	const auto modules = SnapshotModules();
	const auto *self = FindMod(modules, reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)));
	if (!self || self->isSystem) {
		puts("FAIL oversized Windows path hid the application from the CPU profile");
		return 6;
	}
	// The worker can run before SessionStart publishes active. Keep the test on the idle branch.
	idleSeen = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	if (!idleSeen) return 13;
	for (int i = 0; i < 2; ++i) {
		ResetEvent(idleSeen);
		g_debugSessionActive.store(false);
		StartCpuProfiler(GetCurrentThreadId());
		if (!g_profThread || WaitForSingleObject(g_profThread, 50) != WAIT_TIMEOUT) {
			StopCpuProfiler();
			puts("FAIL sampler exited before session activation");
			return 1;
		}
		g_debugSessionActive.store(true);
		const DWORD observed = WaitForSingleObject(idleSeen, 2000);
		g_debugSessionActive.store(false);
		std::string out;
		AppendCpuProfilerReport(out, 0, nullptr, 0);
		if (observed != WAIT_OBJECT_0 || g_profThread || !g_sleepCnt || out.find("sampler=idle") == out.npos) return 2;
		out.clear();
		AppendCpuProfilerReport(out, 0, nullptr, 0);
		if (out.find("sampler=off") == out.npos || out.find("SimThread=") != out.npos) return 3;
	}
	CloseHandle(idleSeen);
	StartCpuProfiler(0);
	std::string failed;
	AppendCpuProfilerReport(failed, 0, nullptr, 0);
	if (failed.find("sampler=open_failed") == failed.npos) return 4;
	g_samples = {{100, {1}, 1}, {101, {2}, 1}, {350, {3}, 1}};
	g_requested = true;
	g_failure = nullptr;
	DebugSimCpuSample tick{};
	tick.frameId = 44;
	tick.activity.calls[TickActivity::GameEvent] = 6;
	tick.activity.us[TickActivity::GameEvent] = 337680;
	tick.activity.event.simOnly = 4;
	tick.activity.event.Record(101, 350, 10, 15);
	tick.activity.event.Record(401, 420, 2, 3);
	g_samples[0].sampleTicks = 500;
	g_samples[1].sampleTicks = 20;
	g_samples[2].sampleTicks = 500;
	if (ProfileScene(g_samples, 101, 350).sampleTicks != 20) return 11;
	tick.gameBeginQpc = 100;
	tick.sceneBeginQpc = 350;
	tick.sceneEndQpc = 380;
	tick.presentBeginQpc = 380;
	std::string phases;
	AppendCpuProfilerReport(phases, 0, &tick, 1);
	if (phases.find("f=44 phase=game samples=2") == phases.npos || phases.find("sceneSamples=1") == phases.npos) return 5;
	if (phases.find("entries=6 forwarded=2 simOnly=4 nested=0 totalUs=337680") == phases.npos ||
	    phases.find("peakUserUs=10 peakKernelUs=15 stackSamples=1 ") == phases.npos) return 12;
	// Arizona #175725 had four different stacks in the worst scene. A single most
	// frequent stack chose an arbitrary address and lost the order of the reads.
	std::vector<ProfSample> frozen;
	for (unsigned i = 0; i < 12; ++i) {
		ProfSample row{};
		row.qpc = 350 + i;
		row.depth = 1;
		row.frames[0] = 20 - i;
		row.readQpc = row.qpc + 1;
		row.readOps = 100 + i;
		row.readBytes = 5000000000ULL + i * 4096u;
		frozen.push_back(row);
	}
	auto report = [&](bool requested) {
		g_samples = frozen;
		g_requested = requested;
		std::string text;
		AppendCpuProfilerReport(text, 0, &tick, 1);
		return text;
	};
	tick.sceneEndQpc = tick.presentBeginQpc = 354;
	FrameReadbacks burst;
	for (int i = 0; i < 28; ++i)
		burst.Record(44, 10, 30, {12, 14, 28}, ReadbackKind::Surface, true, SurfaceReadPath::Submit, 512, 512);
	burst.Record(44, 10, 90, {20, 21, 80}, ReadbackKind::Vertex);
	tick.readbacks = burst.Sample(44, 0.1);
	const auto four = report(true);
	if (four.find("[MC_SURFACE frame=44 count=28 front=0 isolated=0 submit=28 direct=0 "
	              "peakPath=submit peakSize=512x512 peakMs=2.000]") == four.npos) {
		puts("FAIL surface burst missing from incident breakdown");
		return 16;
	}
	if (four.find("[MC_SCENE_SAMPLE frame=44 sample=1/4 ") == four.npos ||
	    four.find("[MC_SCENE_SAMPLE frame=44 sample=4/4 ") == four.npos ||
	    four.find("procReadOps=1 procReadBytes=4096]") == four.npos ||
	    four.find("procReadOps=-1 procReadBytes=-1]") == four.npos) {
		puts("FAIL scene report dropped distinct samples or attributed reads beyond the scene");
		return 13;
	}
	tick.sceneEndQpc = tick.presentBeginQpc = 380;
	burst.Record(45, 5, 10, {}, ReadbackKind::Surface, false, SurfaceReadPath::Isolated, 35, 24);
	burst.Record(45, 15, 20, {}, ReadbackKind::Surface, true, SurfaceReadPath::Direct, 40, 24);
	burst.Record(45, 25, 35, {}, ReadbackKind::Surface, true, SurfaceReadPath::Front, 96, 72);
	const auto next = burst.Sample(45, 0.1);
	if (next.surfaces.count != 3 || next.surfaces.submit || next.surfaces.isolated != 1 ||
	    next.surfaces.direct != 1 || next.surfaces.front != 1 || next.surfaces.peakWidth != 96 ||
	    next.peakSurfaceMs != 1 || next.failed != 1) return 17;
	const auto many = report(true);
	if (many.find("sample=12/12 ") == many.npos || many.find("sample=8/12 ") != many.npos ||
	    many.find("procReadOps=5 procReadBytes=20480]") == many.npos) return 14;
	const auto silent = report(false);
	if (silent.find("[MC_SCENE_SAMPLE") != silent.npos || silent.find("[MC_SURFACE") != silent.npos) return 15;
	puts("debug_sampler: PASS early start, stop, repeated sessions, unavailable thread, silent isolation");
}
