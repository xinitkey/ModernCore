// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "core/debug_activity.h"
#include "core/config.h"
#include "core/build_identity.h"
#include "core/frame_spikes.h"
#include "core/heap_probe.h"
#include "core/debug_diag.h"
#include "core/sim_tick_diagnostics.h"
#include "core/stall_progress.h"
#include "core/debug_session.h"
#include "core/gta_addrs.h"
#include "core/issue_reporter.h"
#include "core/job_system.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/samp_detect.h"
#include "core/sentinel.h"
#include "core/telemetry.h"
#include "gfx/d3d11_device9.h"
#include "gfx/d3d9_bridge.h"
#include "gfx/font_atlas.h"
#include "input/camera_1000hz.h"
#include "input/raw_input_thread.h"
#include "retained/leaf_capture.h"
#include "retained/local_live_pose.h"
#include "retained/motion_tracker.h"
#include "retained/ped_attach_lock.h"
#include "retained/ped_skin_batch.h"
#include "retained/world2d_anchors.h"
#include "retained/world_text_bridge.h"
#include "sim/arizona_api_cache.h"
#include "sim/arizona_graphics.h"
#include "sim/arizona_text_copy.h"
#include "sim/arizona_sjlj_fast.h"
#include "sim/code_copy.h"
#include "sim/hook_stub.h"
#include "sim/model_removal.h"
#include "sim/sync_load.h"
#include "sim/engine_sound.h"
#include "sim/script_sound_bank.h"
#include "sim/tick_average.h"
#include "sim/cpu_opt_gta.h"
#include "sim/decoupled_loop.h"
#include "sim/glass_pane_timing.h"
#include "sim/math_sse2.h"
#include "sim/ref_pool_fix.h"
#include "sim/renderer_opt.h"
#include "sim/rw_math_opt.h"
#include "sim/fx_parent_lifetime.h"
#include "sim/png_checksum.h"
#include "sim/sign_text_order.h"
#include "sim/stream_copy.h"
#include "sim/subtick_engine.h"
#include "sim/world_priority_budget.h"
#include "ui/overlay_controller.h"
#include "ui/overlay_renderer.h"

#include <stdio.h>
#include <windows.h>

namespace {

HANDLE                      g_instMutex          = nullptr;
bool                        g_inactive           = false;
mc::gfx::ProxyD3D11Device9 *g_activeDev  = nullptr;
DWORD                       g_lastStatMs = 0;
DWORD                       g_lastTelMs  = 0;
mc::SimTickWindow           g_simWindow{}; // [SimThread]

bool ProvideLiveView1000Hz(D3DMATRIX &outView, float &outSubTickAlpha, float &outProjScale, float &outRadarDYaw, int64_t nowQpc, uint64_t frameId)
{
	return mc::input::Camera1000Hz::Instance().BuildLiveView(outView, outSubTickAlpha, outProjScale, outRadarDYaw, nowQpc, frameId);
}

bool IsMenuActiveBridge()
{
	uint8_t m = 0;
	mc::SafeReadBytes(reinterpret_cast<const void *>(mc::gta::kFrontEndMenuActive), &m, 1);
	// Only suppress decoupled Replay in GTA's real 2D ESC pause menu; chat/dialogs/TAB/CEF/mimgui keep
	// full RenderFPS while Camera1000Hz freezes mouse-look and World2D skips UI anchors.
	return m != 0;
}

void PublishSimViewToCamera(const D3DMATRIX &simView, const D3DMATRIX &simProj, uint64_t frameId, bool has3DView, int64_t presentStartQpc)
{
	mc::sim::StopStrayEngineSounds();
	auto &loop = mc::sim::DecoupledLoop::Instance();
	auto &cam  = mc::input::Camera1000Hz::Instance();
	if (has3DView) {
		const auto &motion = mc::retained::MotionTracker::Instance();
		cam.SetFrameHasMovingEntities(motion.HasMovingEntities());
		const int64_t tickQpc = loop.IsActive() && !mc::sim::IsSubtickEngineActive() ? loop.LastSimTickQpc() : 0;
		cam.PublishSimView(simView, simProj, frameId, loop.SimPeriodQpc(), motion.SnappedLocalVehicle(frameId), tickQpc);
		if (g_activeDev) {
			const int64_t simPubQpc = cam.LastSimPublishQpc();
			const int64_t subPerQpc = cam.LastSubPeriodQpc();
			if (mc::sim::ConsumeSubtickExit()) {
				// Atomic Subtick -> origIdle exit handoff (e.g. opening SA-MP chat or exiting PedTick at 250 km/h):
				// seed MotionTracker AND local ped skinned bones with the exact displayed 100+Hz pose BEFORE
				// PatchHandoffUPrev & SubmitSlot, and defer live-pose deactivation until CurrentFrameSeq()!
				mc::retained::LiveRigidDelta exitPedDeltas[mc::retained::kMaxLocalLiveBones]{};
				uint32_t exitPedBoneCnt = 0u;
				const bool hasExitPed = mc::retained::EvalLocalPedExitBoneDeltas(
					simPubQpc, exitPedDeltas, mc::retained::kMaxLocalLiveBones, exitPedBoneCnt);
				mc::retained::HandoffLocalLivePoseOnExit(simPubQpc, g_activeDev->CurrentFrameSeq());
				mc::retained::HandoffWorldTextExitCarry(g_activeDev, simPubQpc);
				mc::retained::PedSkinBatcher::Instance().HandoffLocalPedExitCarry(
					g_activeDev, hasExitPed ? exitPedDeltas : nullptr, exitPedBoneCnt);
				mc::sim::FinishSubtickExit();
			} else {
				mc::retained::SyncLocalLivePoseFrameSeq(g_activeDev->CurrentFrameSeq(), simPubQpc, subPerQpc, cam.LastSimSnapped());
			}
			const float uPrev = cam.LastWorldHandoff().u;
			mc::retained::MotionTracker::Instance().PatchHandoffUPrev(g_activeDev, uPrev);
			mc::retained::PedSkinBatcher::Instance().PatchHandoffUPrev(g_activeDev, uPrev);
			mc::retained::PedAttachLock::Instance().PatchHandoffUPrev(uPrev);
			mc::retained::PatchWorldTextHandoffUPrev(g_activeDev, uPrev);
			if (mc::IsSubTickInterpActive() && !mc::SampIsUiActive() &&
			    !mc::input::RawInputThread::Instance().IsAnyCursorVisible()) {
				mc::retained::World2DAnchorCollector::Instance().FinalizeAndSubmit(
					g_activeDev, simView, simProj,
					g_activeDev->BackBufferWidth(), g_activeDev->BackBufferHeight(), uPrev);
			} else {
				mc::retained::World2DAnchorCollector::Instance().ResetFrame();
			}
		}
	} else {
		mc::retained::World2DAnchorCollector::Instance().ResetFrame();
	}
	loop.InstallSampFpsLimitHook();
	if (!mc::sim::IsSubtickEngineInstalled() && mc::sim::ShouldInstallSubtickEngine())
		mc::sim::InstallSubtickEngine();
	if (g_activeDev) mc::retained::TryActivateWorldTextL5(g_activeDev);
	mc::sim::TickArizonaSjljFast();
	mc::sim::TickArizonaGraphics();
	mc::sim::TickArizonaTextCopy();
	mc::sim::InstallModelRemovalWatch();
	mc::sim::InstallSyncLoad();
	mc::sim::TickHookStubs();
	if ((frameId & 0x3Fu) == 1u) {
		mc::sim::InstallDsoundAplCache();
		mc::sim::InstallVirtualProtectRwxCache();
	}
	mc::SampTickServerFps(g_activeDev ? g_activeDev->MeasuredRenderFps() : 0.0f);
	mc::ui::TickOverlayController();

	static LARGE_INTEGER s_qpcFreq{};
	static float s_maxSimGapMs = 0.0f;
	static mc::sim::TickAverage s_tickAverage;
	static DWORD s_lastSimSpikeLogMs = 0;
	if (s_qpcFreq.QuadPart == 0) QueryPerformanceFrequency(&s_qpcFreq);
	const DWORD now = GetTickCount();
	const bool focused = g_activeDev && g_activeDev->LastFocused();
	const auto prevStartQpc = g_simWindow.lastQpc;
	const auto tick = g_simWindow.Advance(mc::Diag(), presentStartQpc, s_qpcFreq.QuadPart, focused);
	if (tick.longGap && (tick.wasFocused || focused)) {
		const auto progress = mc::g_stallProgress.Sample(now);
		mc::LogInfo("SIM_GAP: dt=%.1fms frame=%llu focus=%d->%d has3D=%d rtAgeMs=%d returnAgeMs=%d acceptedAgeMs=%d frameLo31=%u replay=%d",
		            tick.gapMs, static_cast<unsigned long long>(frameId), tick.wasFocused, focused, has3DView,
		            progress.renderAge, progress.attemptAge, progress.acceptedAge, progress.acceptedFrame, progress.replay);
	}
	const bool manual = mc::g_manualTrace.load(std::memory_order_relaxed);
	if (manual && (!tick.ShouldProfile(focused) || !g_activeDev)) mc::g_tickTimers = {};
	if (tick.ShouldProfile(focused) && g_activeDev) {
		const float simGapMs = tick.gapMs;
		if (tick.active && simGapMs > s_maxSimGapMs) s_maxSimGapMs = simGapMs;
		const double inv = 1000.0 / static_cast<double>(s_qpcFreq.QuadPart);
		if (tick.active) {
			int64_t prevEnd = 0, sceneBegin = 0, sceneEnd = 0; float slotMs = 0.0f;
			g_activeDev->GetDebugSimPhaseQpc(prevEnd, sceneBegin, sceneEnd, slotMs);
			s_tickAverage.Add(prevStartQpc, prevEnd, sceneBegin, sceneEnd, presentStartQpc, inv, loop.LastPaceMs());
		}
		const float simSpikeThresh = (mc::g_cfg.simHz > 0u)
			? ((1500.0f / static_cast<float>(mc::g_cfg.simHz)) > 18.0f ? (1500.0f / static_cast<float>(mc::g_cfg.simHz)) : 18.0f)
			: 18.0f;
		const bool recording = mc::IsDebugSessionActive();
		const bool logSpike = tick.active && mc::IsFrameSpike(simGapMs, simSpikeThresh, loop.FullTickTargetHz()) &&
		                      ((now - s_lastSimSpikeLogMs) >= 250u || simGapMs >= 100.0f);
		if (recording || logSpike || tick.longGap) {
			const float fCr = static_cast<float>(tick.texCrQpc * inv);
			const float fUp = static_cast<float>(tick.texUpQpc * inv);
			const float fPr = static_cast<float>(tick.presQpc * inv);
			const float paceMs = loop.LastPaceMs();
			int64_t qPrevEnd = 0, qBeg = 0, qEnd = 0; float wSlotMs = 0.0f;
			g_activeDev->GetDebugSimPhaseQpc(qPrevEnd, qBeg, qEnd, wSlotMs);
			mc::DebugSimCpuSample cs{};
			cs.frameId    = frameId;
			cs.longGap    = tick.longGap;
			cs.paceMs     = paceMs;
			cs.workMs     = (simGapMs > paceMs) ? (simGapMs - paceMs) : 0.0f;
			cs.waitSlotMs = wSlotMs;
			cs.presentMs  = (fPr > wSlotMs) ? (fPr - wSlotMs) : fPr;
			cs.texCrMs    = fCr;
			cs.texUpMs    = fUp;
			const bool validScene = qPrevEnd >= prevStartQpc && qPrevEnd <= qBeg && qBeg <= qEnd && qEnd <= presentStartQpc;
			if (validScene && qBeg > qPrevEnd) {
				const float rawPre = static_cast<float>(static_cast<double>(qBeg - qPrevEnd) * inv);
				cs.gameMs = (rawPre > paceMs) ? (rawPre - paceMs) : 0.0f;
			}
			if (validScene)
				cs.sceneMs = static_cast<float>(static_cast<double>(qEnd - qBeg) * inv);
			if (validScene)
				cs.endToPreMs = static_cast<float>(static_cast<double>(presentStartQpc - qEnd) * inv);
			cs.readbacks = g_activeDev->DebugReadbacks(frameId, inv);
			if (recording) {
				if (tick.active)
					mc::DebugSessionRecordSimTick(simGapMs, fCr, fUp, fPr, tick.texCrCnt,
					                              tick.readbacks, tick.fonts, loop.FullTickTargetHz(), paceMs, frameId);
				const auto &motion = mc::retained::MotionTracker::Instance();
				if (manual) cs.activity = mc::g_tickTimers.Take(s_qpcFreq.QuadPart);
				cs.frameSeq = g_activeDev->CurrentFrameSeq();
				if (has3DView) {
					cs.cameraMode = cam.LastMode();
					cs.vehicleStepCm = motion.LocalVehicleStepCm(frameId);
					if (manual) cs.drive = motion.DriveSample(frameId);
					cs.vehicleCut = motion.SnappedLocalVehicle(frameId) != nullptr;
					cs.cameraCut = cam.LastSimSnapped();
				}
				if (manual) {
					cs.drive.progress = mc::g_stallProgress.Sample(now);
					cs.previousReplayBlock = g_activeDev->DebugReplayBlocks().Previous(frameId);
				}
				if (validScene && qBeg < qEnd) {
					cs.gameBeginQpc = qPrevEnd;
					cs.presentBeginQpc = presentStartQpc;
					cs.sceneBeginQpc = qBeg;
					cs.sceneEndQpc = qEnd;
				}
				const auto ds = g_activeDev->LastFrameDrawStats();
				cs.rigid = ds.rigid;
				cs.skinned = ds.skinned;
				cs.im3d = ds.im3d;
				cs.worldText = ds.worldText;
				cs.skin = ds.skin;
				cs.targetHz = tick.active ? loop.FullTickTargetHz() : 0u;
				cs.pass  = ds.passthrough;
				mc::DebugSessionRecordSimCpu(cs);
			}
			if (tick.longGap) {
				mc::LogInfo("SIM_GAP_PHASE: frame=%llu mode=%d game=%.2f scene=%.2f end2pre=%.2f pace=%.2f waitSlot=%.2f",
				            static_cast<unsigned long long>(frameId), has3DView ? cam.LastMode() : -1,
				            validScene ? cs.gameMs : -1.0f, validScene ? cs.sceneMs : -1.0f,
				            validScene ? cs.endToPreMs : -1.0f, cs.paceMs, cs.waitSlotMs);
			} else if (logSpike) {
				s_lastSimSpikeLogMs = now;
				const auto progress = mc::g_stallProgress.Sample(now);
				const int mode = has3DView ? cam.LastMode() : -1;
				// Present spans the previous submission. The scene can stall while the GPU replays it.
				mc::LogInfo("SIM_SPIKE: simDt=%.1fms [texCr=%.1fms(%u) texUp=%.1fms pres=%.1fms] dRB=%u dFnt=%u "
				            "frame=%llu mode=%d game=%.2f scene=%.2f end2pre=%.2f pace=%.2f waitSlot=%.2f "
				            "acceptedAgeMs=%d frameLo31=%u replay=%d prevReplayBlock=0x%X currentReplayBlock=0x%X",
				            simGapMs, fCr, tick.texCrCnt, fUp, fPr, tick.readbacks, tick.fonts,
				            static_cast<unsigned long long>(frameId), mode, validScene ? cs.gameMs : -1.0f,
				            validScene ? cs.sceneMs : -1.0f, validScene ? cs.endToPreMs : -1.0f,
				            cs.paceMs, cs.waitSlotMs, progress.acceptedAge, progress.acceptedFrame, progress.replay,
				            g_activeDev->DebugReplayBlocks().Previous(frameId), g_activeDev->DebugReplayBlocks().current);
			}
			// These timings overlap game/scene. The remainder of a tick also includes pacing, driver and mod work.
			const auto &rb = cs.readbacks;
			if ((logSpike || tick.longGap) && (tick.readbacks || rb.count || tick.texCrCnt)) {
				const auto &s = rb.surfaces;
				const auto &peak = tick.peakCreation;
				mc::LogInfo("SIM_GPU_IO: frame=%llu texCrMs=%.2f creates=%u peakCrMs=%.2f size=%ux%u fmt=0x%X mips=%u "
				            "rbAll=%u rbSim=%u rbMs=%.2f beforeCopyMs=%.2f mapMs=%.2f worstMs=%.2f failed=%u untimedMap=%u "
				            "front=%u isolated=%u submit=%u direct=%u vb=%u ib=%u peakSurface=%ux%u peakSurfaceMs=%.2f",
				            static_cast<unsigned long long>(frameId), fCr, tick.texCrCnt, peak.qpc * inv,
				            peak.width, peak.height, peak.format, peak.mips, tick.readbacks, rb.count, rb.totalMs,
				            rb.beforeCopyMs, rb.mapMs, rb.worstMs, rb.failed, rb.untimedMap,
				            s.front, s.isolated, s.submit, s.direct, rb.vertex, rb.index,
				            s.peakWidth, s.peakHeight, rb.peakSurfaceMs);
			}
		}
	}
	if (g_activeDev && (g_lastTelMs == 0 || (now - g_lastTelMs) >= 1000u)) {
		g_lastTelMs = now;
		const auto ds = g_activeDev->LastFrameDrawStats();
		const uint32_t freeVaMB = mc::SentinelQueryFreeVaMB();
		mc::TelemetrySetDrawsAndVa(ds.rigid, ds.skinned, ds.im3d, ds.passthrough, ds.worldText,
		                           static_cast<uint32_t>(mc::SentinelLevel()), freeVaMB);
	}
	if (g_lastStatMs == 0) {
		g_lastStatMs = now;
		return;
	}
	const DWORD dtMs = now - g_lastStatMs;
	if (dtMs >= 5000u && g_activeDev) {
		g_lastStatMs = now;
		const double secs = static_cast<double>(dtMs) / 1000.0;
		const uint32_t replays  = g_activeDev->TakeReplayCount();
		const uint32_t presents = g_activeDev->TakePresentCount();
		const float    maxRtDt  = g_activeDev->TakeMaxFrameDtMs();
		const float    maxSimDt = s_maxSimGapMs;
		s_maxSimGapMs = 0.0f;
		const uint32_t rawPkts  = mc::input::RawInputThread::Instance().TakePacketCount();
		const auto ds = g_activeDev->LastFrameDrawStats();
		const uint32_t freeVaMB = mc::SentinelQueryFreeVaMB();
		const auto &dg = mc::Diag();
		float simExMs = 0.0f, repExMs = 0.0f, presMs = 0.0f;
		g_activeDev->GetRenderTimingMs(simExMs, repExMs, presMs);
		float gpuBrk[5] = {};
		g_activeDev->GetGpuBreakdownMs(gpuBrk);
		mc::TelemetrySnapshot tel{};
		mc::TelemetryRead(tel);
		mc::gfx::ReplayDiagStats rd{};
		g_activeDev->GetReplayDiagStats(rd);
		if (s_tickAverage.ticks > 0u) {
			const auto pools = mc::sim::ReadPoolUsage();
			mc::LogInfo("SIM_AVG: ticks=%u game=%.1fms(max=%.1f) scene=%.1fms(max=%.1f) peds=%d vehicles=%d objects=%d buildings=%d",
			            s_tickAverage.ticks, s_tickAverage.GameMs(), s_tickAverage.gameMax, s_tickAverage.SceneMs(), s_tickAverage.sceneMax,
			            pools.peds, pools.vehicles, pools.objects, pools.buildings);
			const auto skins = mc::retained::TakeSkinPathCounts();
			const float ticks = static_cast<float>(s_tickAverage.ticks);
			mc::LogInfo("SKIN_PATH: per tick fast=%.1f native=%.1f (callbacks=%.1f shaders=%.1f)", static_cast<float>(skins.fast) / ticks, static_cast<float>(skins.native) / ticks,
			            static_cast<float>(skins.callbacks) / ticks, static_cast<float>(skins.shaders) / ticks);
			if (const auto texts = mc::sim::TakeArizonaTextCopyCounts(); texts.gpu + texts.cpu > 0u)
				mc::LogInfo("TEXT_COPY: gpu=%u cpu=%u", texts.gpu, texts.cpu);
			const float heap20 = mc::ProbeHeapUs(20u << 10), heap100 = mc::ProbeHeapUs(100u << 10), heap400 = mc::ProbeHeapUs(400u << 10);
			if (heap20 > 20.0f || heap100 > 20.0f || heap400 > 20.0f)
				mc::LogInfo("HEAP: a block of 20 KB %.1fus, 100 KB %.1fus, 400 KB %.1fus", heap20, heap100, heap400);
			if (const auto names = mc::sim::TakeModelNameCounts(); names.misses > 0u)
				mc::LogInfo("MODEL_NAMES: not found=%u, table made anew=%u", names.misses, names.rebuilds);
			if (const auto load = mc::sim::TakeSyncLoadCounts(); load.calls > 0u)
				mc::LogInfo("SYNC_LOAD: calls=%u (%.1fms, flush=%.1f, max=%.1f) trimmed=%u waited for=%u left=%u again=%u other callers=%u",
				            load.calls, load.ms, load.flushMs, load.maxMs, load.trimmed, load.asked, load.left, load.again, load.others);
			if (const auto gone = mc::sim::TakeModelRemovalCounts(); gone.removed + gone.skipped > 0u)
				mc::LogInfo("MODEL_REMOVAL: removed=%u, twice in 10 s: models=%u txds=%u, client cleaning: done=%u skipped=%u, used=%uMB",
				            gone.removed, gone.models, gone.txds, gone.cleaned, gone.skipped, gone.usedMb);
			s_tickAverage = {};
		}
		if (char copies[256]; mc::sim::DescribeCodeCopies(copies, sizeof(copies))) mc::LogInfo("CODE_COPY: %s", copies);
		if (static uint32_t s_untilMemory = 0u; g_activeDev && s_untilMemory-- == 0u) {
			s_untilMemory = 23u; // every two minutes, it walks over all of them
			const auto m = g_activeDev->CountGfxMemory();
			mc::LogInfo("GFX_MEMORY: textures %u = %u MB (not packed %u = %u MB, of a megabyte and more %u = %u MB), targets %u = %u MB, "
			            "vertices %u = %u MB, indices %u = %u MB, copies kept %u = %u MB",
			            m.textures.count, m.textures.Mb(), m.plain.count, m.plain.Mb(), m.large.count, m.large.Mb(), m.targets.count,
			            m.targets.Mb(), m.vertexBuffers.count, m.vertexBuffers.Mb(), m.indexBuffers.count, m.indexBuffers.Mb(),
			            m.copies.count, m.copies.Mb());
		}
		if (char reads[256]; mc::sim::DescribeStreamCopy(reads, sizeof(reads))) mc::LogInfo("STREAM_COPY: %s", reads);
		if (const auto az = mc::sim::GetArizonaGraphicsState(); az.present) {
			uint32_t reached = 0u, captured = 0u;
			mc::retained::TakeBuildingCaptureCounts(reached, captured);
			mc::LogInfo("ARZ_GFX: shadows=%d hdr=%d buildings/s stock=%.0f fast=%.0f", az.shadows, az.hdr, reached / secs, captured / secs);
		}
		mc::LogInfo("STAT L=L%u Sim=%.1fHz(max=%.1fms) Render=%.1fFPS(avg=%.1f,1%%=%.0f,0.1%%=%.0f,max=%.1fms,cap=%u) Replay/s=%.0f RTms=%.2f/%.2f/%.2f Gpu=%.2fms(R:%.2f S:%.2f C:%.2f F:%.2f O:%.2f) Focus=%d VA=%uMB | "
		            "Draws/f: Rigid=%u Skin=%u Im3D=%u Pass=%u WT=%u | Cam: ok=%d mode=%d rawPkt/s=%.0f | "
		            "Diag: il=%u shd=%u tex=%u haz=%u rb=%u oom=%u peak=%uKB dxgi=%u fnt=%u/%u/%u cam=%u/%u/%u | "
		            "Rep: gpu=%.2fms dc=%u(map=%u) dBb=%u cf=%u hud=%u(%u) cl=%u wsd=%u wait=%.2fms | "
		            "HiZ: single=%u msaa=%u occPct=%.1f",
		            static_cast<unsigned>(mc::SentinelLevel()),
		            loop.MeasuredSimHz(),
		            maxSimDt,
		            g_activeDev->MeasuredRenderFps(),
		            static_cast<double>(presents) / secs,
		            tel.fps1PctLow,
		            tel.fps01PctLow,
		            maxRtDt,
		            mc::GetMaxFps(),
		            static_cast<double>(replays) / secs,
		            simExMs, repExMs, presMs, tel.gpuMs,
		            gpuBrk[0], gpuBrk[1], gpuBrk[2], gpuBrk[3], gpuBrk[4],
		            g_activeDev->LastFocused() ? 1 : 0,
		            freeVaMB,
		            ds.rigid, ds.skinned, ds.im3d, ds.passthrough, ds.worldText,
		            cam.LastSubTickAllowed() ? 1 : 0,
		            static_cast<int>(cam.LastMode()),
		            static_cast<double>(rawPkts) / secs,
		            dg.ilFail.load(std::memory_order_relaxed),
		            dg.shaderFail.load(std::memory_order_relaxed),
		            dg.texCreateFail.load(std::memory_order_relaxed),
		            dg.rtvSrvHazard.load(std::memory_order_relaxed),
		            dg.readbackCnt.load(std::memory_order_relaxed),
		            dg.arenaFail.load(std::memory_order_relaxed),
		            dg.arenaPeakKB.load(std::memory_order_relaxed),
		            dg.dxgiErr.load(std::memory_order_relaxed),
		            dg.fontFast.load(std::memory_order_relaxed),
		            dg.fontReal.load(std::memory_order_relaxed),
		            dg.fontGdiErr.load(std::memory_order_relaxed),
		            dg.camApplied.load(std::memory_order_relaxed),
		            dg.camSnaps.load(std::memory_order_relaxed),
		            dg.camMismatch.load(std::memory_order_relaxed),
		            static_cast<double>(rd.repGpuMs),
		            rd.repDrawCalls, rd.repMapCalls,
		            static_cast<unsigned>(rd.directToBb),
		            static_cast<unsigned>(rd.cfFolded),
		            static_cast<unsigned>(rd.hudCached),
		            rd.hudSavedDraws,
		            static_cast<unsigned>(rd.clActive),
		            rd.wsdCount,
		            static_cast<double>(rd.avgWaitMs),
		            mc::TelemetryTakeHiZBuilds(false), mc::TelemetryTakeHiZBuilds(true),
		            static_cast<double>(mc::TelemetryTakeHiZOcclusionPct()));
	}
}

bool IsExternalD3DCursorVisibleBridge()
{
	return mc::gfx::IsExternalD3DCursorVisible();
}

bool IsD3DCursorVisibleBridge()
{
	return IsExternalD3DCursorVisibleBridge() || mc::UiIsMenuOpen();
}

bool ReadGtaCamPosBridge(float outPos[3])
{
	if (!mc::SentinelEnv().isGta10US || !outPos) return false;
	__try {
		const float *ccP = reinterpret_cast<const float *>(mc::gta::kTheCamera + 0x9A4u);
		if (!isfinite(ccP[0]) || !isfinite(ccP[1]) || !isfinite(ccP[2])) return false;
		outPos[0] = ccP[0]; outPos[1] = ccP[1]; outPos[2] = ccP[2];
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void FlushRwDirtyStatesBridge()
{
	if (!mc::SentinelEnv().isGta10US) return;
	if ((*reinterpret_cast<const uint32_t *>(mc::gta::kRwD3D9DirtyRsCount) |
	     *reinterpret_cast<const uint32_t *>(mc::gta::kRwD3D9DirtyTssCount)) == 0u) return;
	reinterpret_cast<void(__cdecl *)()>(mc::gta::kRwD3D9RenderStateFlush)();
}

void OnMainDeviceShutdown()
{
	mc::ui::ShutdownOverlayOnRenderThread();
	// Join after presentation stops, outside the DLL loader lock.
	mc::JobSystem::Instance().Shutdown();
	mc::input::RawInputThread::Instance().Stop();
	mc::ui::ShutdownOverlayController();
	g_activeDev = nullptr;
	mc::retained::DetachWorldTextDevice();
	mc::retained::DetachLeafCaptureDevice();
}

void RecordFontAtlasScreenAnchorBridge(float wx, float wy, float wz, float sx, float sy, float clipW)
{
	mc::retained::World2DAnchorCollector::Instance().RecordCalcScreenAnchor(wx, wy, wz, sx, sy, clipW);
}

void OnMainDeviceReady(mc::gfx::ProxyD3D11Device9 *dev)
{
	g_activeDev  = dev;
	g_simWindow = {};
	g_lastStatMs = GetTickCount();
	g_lastTelMs  = 0;
	mc::IssueReportUploadPendingCrashAsync();
	if (mc::SentinelHadPrevBootFail())
		mc::IssueReportNotifyBootOrDegradeAsync("[AUTO-BOOT-FAIL]", mc::SentinelBootReason());
	mc::JobSystem::Instance().InitLazy();
	mc::ui::InitOverlayController();
	mc::ui::SetOverlayCursorContext(dev->GameHwnd(), &IsExternalD3DCursorVisibleBridge);
	dev->SetOverlayCallbacks(&mc::ui::RenderOverlayOnRenderThread, &mc::ui::ShutdownOverlayOnRenderThread);
	dev->SetHostShutdownCallback(&OnMainDeviceShutdown);
	dev->SetGtaHostCallbacks(&ReadGtaCamPosBridge, &FlushRwDirtyStatesBridge);
	mc::gfx::SetWndProcFilter(&mc::ui::HandleOverlayWndProc);
	mc::sim::InstallRefPoolFix();
	mc::sim::InstallStaticShadowCache();
	mc::sim::InstallOcclusionOff();
	mc::sim::InstallBuildingDnVertColOpt(dev->IsRetainedReady(), &mc::retained::IsBuildingDnRetainedActive);
	mc::sim::InstallModelInfoHashOpt();
	mc::sim::InstallPngChecksum();
	mc::sim::InstallStreamCopy();
	mc::sim::InstallDsoundAplCache();
	mc::sim::InstallVirtualProtectRwxCache();
	mc::sim::InstallVehEnvMapCoeffCache();
	mc::sim::InstallBeatInfoAndFxOpt();
	mc::sim::InstallCodeCopies();
	mc::sim::InstallExactScriptSoundBank();
	mc::sim::InstallPedNoColLightFix();
	mc::sim::InstallMathSse2();
	mc::sim::InstallRendererOpt(dev->IsRetainedReady() && !dev->IsVirtualGpu());
	mc::sim::InstallRwMathOpt();
	mc::sim::InstallFxParentLifetimeFix();
	mc::sim::InstallGlassPaneTiming();
	mc::sim::InstallSignTextOrder();
	mc::sim::InstallArizonaSjljFast();
	mc::sim::InstallArizonaApiCaches();
	mc::sim::DecoupledLoop::Instance().InstallSampFpsLimitHook();
	mc::retained::InstallLeafCapture(dev);
	mc::retained::World2DAnchorCollector::Instance().Install();
	mc::retained::TryActivateWorldTextL5(dev);
	if (mc::g_cfg.decoupledTick && mc::SentinelLevel() >= mc::DegradeLevel::kL4UniversalUltra) {
		// Always publish game HWND & cursor checker so Camera1000Hz and DecoupledLoop menu/CEF boost work even when RawInput1000Hz=0.
		mc::input::RawInputThread::Instance().SetD3DCursorChecker(&IsD3DCursorVisibleBridge);
		mc::input::RawInputThread::Instance().SetGameHwnd(dev->GameHwnd());
		if (mc::g_cfg.rawInput1000Hz)
			mc::input::RawInputThread::Instance().Start(dev->GameHwnd());
		if (mc::WantsCameraHooks(mc::g_cfg))
			mc::input::Camera1000Hz::Instance().Install();
		auto &loop = mc::sim::DecoupledLoop::Instance();
		if (loop.IsActive() || loop.Install())
			dev->SetDecoupledCallbacks(&ProvideLiveView1000Hz, &PublishSimViewToCamera, &IsMenuActiveBridge);
	} else {
		dev->SetDecoupledCallbacks(nullptr, &PublishSimViewToCamera, &IsMenuActiveBridge);
	}
	// Defer SubtickEngine's 29 GTA .text hooks until PedTick or Downsample is enabled (#213).
	mc::sim::InstallWorldPriorityBudget();
	if (mc::sim::ShouldInstallSubtickEngine())
		mc::sim::InstallSubtickEngine();
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH) {
		DisableThreadLibraryCalls(hInst);
		// Single-instance process guard: if a duplicate ModernCore copy (e.g. "ModernCore (2).asi")
		// is sitting in the same game folder, stay completely inert so double-hooking never happens.
		char mtxName[64]{};
		_snprintf_s(mtxName, sizeof(mtxName), _TRUNCATE, "Local\\ModernCore_Inst_%lu",
		            static_cast<unsigned long>(GetCurrentProcessId()));
		g_instMutex = CreateMutexA(nullptr, FALSE, mtxName);
		if (g_instMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
			CloseHandle(g_instMutex);
			g_instMutex       = nullptr;
			g_inactive = true;
			return TRUE;
		}
		mc::InitPaths(hInst);
		mc::LoadConfig();
		if (!mc::g_cfg.enabled) {
			g_inactive = true;
			if (g_instMutex) {
				CloseHandle(g_instMutex);
				g_instMutex = nullptr;
			}
			return TRUE;
		}
		mc::LogInit();
		mc::LogInfo(MC_BUILD_LINE);
		if (mc::StartupDiagnosticsEnabled())
			mc::LogInfo("DIAG: startup build=%s %s pid=%lu", __DATE__, __TIME__, GetCurrentProcessId());
		mc::LogInfo("Config: En=%d Tear=%d Async=%d Bdl=%d Font=%d D3dxCopy=%d Ret=%d/%d/%d HiZ=%d Decoupled=%d Raw1000=%d SimHz=%u PedTick=%u MaxFps=%u",
		            mc::g_cfg.enabled ? 1 : 0, mc::g_cfg.allowTearing ? 1 : 0, mc::g_cfg.asyncPresent ? 1 : 0,
		            mc::g_cfg.borderless ? 1 : 0, mc::g_cfg.fontAtlas ? 1 : 0, mc::g_cfg.d3dxGpuCopy ? 1 : 0,
		            mc::g_cfg.retainedStatic ? 1 : 0, mc::g_cfg.retainedDynamic ? 1 : 0, mc::g_cfg.retainedIm3D ? 1 : 0,
		            mc::g_cfg.hiZCulling ? 1 : 0, mc::g_cfg.decoupledTick ? 1 : 0, mc::g_cfg.rawInput1000Hz ? 1 : 0,
		            mc::g_cfg.simHz, mc::g_cfg.pedTickHz, mc::g_cfg.maxFps);
		mc::InstallModloaderExceptionGuard();
		mc::InstallRxPipelineInitGuard();
		mc::InstallPassiveCrashObserver();
		mc::RecordLifecycle(mc::LifecycleEvent::Boot);
		mc::SentinelBootBegin();

		if (mc::SentinelLevel() == mc::DegradeLevel::kL1PassiveSafe) {
			// Never spawn worker threads from DllMain (OS Loader Lock). Log L1 reason synchronously.
			mc::LogWarn("Sentinel L1 passive-safe active: %s", mc::SentinelBootReason());
		} else {
			mc::InstallSupersededPluginGuard();
			mc::gfx::SetFontAtlasScreenAnchorCallback(&RecordFontAtlasScreenAnchorBridge);
			mc::gfx::SetDeviceReadyCallback(&OnMainDeviceReady);
			mc::gfx::InstallD3D9Bridge();
		}
		if (mc::StartupDiagnosticsEnabled())
			mc::LogInfo("DIAG: DLL_PROCESS_ATTACH complete sentinel=L%u", static_cast<unsigned>(mc::SentinelLevel()));
	} else if (reason == DLL_PROCESS_DETACH) {
		if (g_inactive)
			return TRUE;
		mc::LogMarkShutdown();
		// ExitProcess may have stopped the log lock owner. Clear the boot marker before any logging or joins.
		if (reserved) {
			mc::SentinelShutdown();
			mc::LogDiagnosticProcessExit();
			return TRUE;
		}
		mc::LogInfo("DLL_PROCESS_DETACH: shutting down");
		mc::RecordLifecycle(mc::LifecycleEvent::Shutdown);
		mc::sim::ShutdownSubtickEngine();
		mc::sim::ShutdownWorldPriorityBudget();
		mc::sim::DecoupledLoop::Instance().Shutdown();
		mc::input::Camera1000Hz::Instance().Shutdown();
		mc::input::RawInputThread::Instance().Stop();
		mc::ui::ShutdownOverlayController();
		mc::retained::ShutdownWorldTextL5();
		mc::retained::World2DAnchorCollector::Instance().Shutdown();
		mc::retained::ShutdownLeafCapture();
		mc::gfx::ShutdownD3D9Bridge();
		mc::ShutdownSupersededPluginGuard();
		mc::ShutdownRxPipelineInitGuard();
		mc::SentinelShutdown();
		mc::LogShutdown();
		if (g_instMutex) {
			CloseHandle(g_instMutex);
			g_instMutex = nullptr;
		}
	}
	return TRUE;
}
