// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Runs one recorded frame and gets over a command that fails.
#include "d3d11_cmd_stream.h"
#include "render_fault.h"
#include "pipeline_hooks.h"

#include "../core/debug_drive.h"
#include "../core/log.h"

#include <stdio.h>

namespace mc::gfx {

namespace {

// Commands that must not run again when a frame is started over: their source is released, or the work is done.
bool RunsOnce(CmdOp op)
{
	return op == CmdOp::UploadTex2D || op == CmdOp::RetainedEvictTex || op == CmdOp::RetainedTrimPools;
}

} // namespace

bool D3D11Executor::LeaveOutOnRetry(CmdOp op, uint32_t cmdOff, bool isReplay) const
{
	return m_skippedCmds.Has(cmdOff) || (!isReplay && cmdOff < m_doneUpTo && RunsOnce(op));
}

int D3D11Executor::FilterFrameFault(const EXCEPTION_POINTERS *ep, RenderFault &fault, uint32_t attempt)
{
	CaptureRenderFault(ep, fault);
	const uintptr_t driver = (m_isAppleMetal && m_ctx) ? ImageOf(LibraryMethodsOf(m_ctx)) : 0u;
	return MaySkipFaultyCommand(fault.code, OwnerOfFault(fault, driver), m_execCmdOff, attempt) &&
	       m_faultBudget.Take(GetTickCount64()) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

void D3D11Executor::PrepareRetry(const RenderFault &fault, const FrameCmdBuffer &buf, bool isReplay, bool preserveReplay,
                                 ID3D11DeviceContext *immCtx, ID3D11DeviceContext1 *immCtx1)
{
	char what[96] = {};
	_snprintf_s(what, sizeof(what), _TRUNCATE, "command=%u offset=%u of %zu frame=%u%s, left out",
	            static_cast<unsigned>(m_execOp), m_execCmdOff, buf.CmdBytes(), buf.FrameSeq(), isReplay ? " in-between" : "");
	LogRenderFault(fault, what);

	m_skippedCmds.Add(&buf, buf.FrameSeq(), m_execCmdOff);
	if (!isReplay) m_doneUpTo = m_execCmdOff;

	if (m_recordingReplayCl) {
		m_ctx  = immCtx;
		m_ctx1 = immCtx1;
		bool  trans = false;
		float cam[3] = {};
		if (m_retainedReady) { m_retained.SetContext(immCtx); m_retained.EndReplayClRecord(trans, cam); }
		m_recordingReplayCl = false; m_clAbort = false; m_clAbortReason = nullptr;
		ID3D11CommandList *cl = nullptr;
		if (m_defCtx && SUCCEEDED(m_defCtx->FinishCommandList(FALSE, &cl)) && cl) cl->Release();
		m_replayClFailedSeq = buf.FrameSeq();
	}
	InvalidateReplayCl();

	// Start the frame over from the state it began with.
	if (!isReplay && !preserveReplay) RestorePodState(m_simStartPod);
	m_hudCapturing = false; m_hudLayers[0].valid = false; m_hudLayers[1].valid = false;
	m_simBatchActive = false; m_canCoalesceDynPrim = false; m_prepSkipDraw = false;
	if (m_curRtRes) { m_curRtRes->Release(); m_curRtRes = nullptr; }
	m_curRtv = nullptr; m_curDsv = nullptr; m_curRoDsv = nullptr; m_curDsSrv = nullptr; m_dsvBoundRo = false;
	m_ctx->OMSetRenderTargets(0u, nullptr, nullptr);
	m_needBindReset = true;
}

bool D3D11Executor::Execute(const FrameCmdBuffer &buf, bool isReplay,
                            const D3DMATRIX *liveViewOverride, ID3D11RenderTargetView *mainRtv,
                            ID3D11RenderTargetView *overrideMainRtv, ID3D11Texture2D *overrideMainTex,
                            float subTickAlpha, bool preserveReplay, float projScale, float radarDYaw, bool prepareOnly, bool willPinReplay, bool allowMsaa2d)
{
	ID3D11DeviceContext  *const immCtx  = m_ctx;
	ID3D11DeviceContext1 *const immCtx1 = m_ctx1;
	DebugDriveExec *const       drive   = g_driveExec;
	RenderFault fault;
	for (uint32_t attempt = 0u;; ++attempt) {
		m_execCmdOff = kNoCommand;
		__try {
			m_inFrame = true;
			const bool direct = ExecuteFrame(buf, isReplay, liveViewOverride, mainRtv, overrideMainRtv, overrideMainTex,
			                                 subTickAlpha, preserveReplay, projScale, radarDYaw, prepareOnly, willPinReplay, allowMsaa2d);
			m_inFrame = false;
			return direct;
		} __except (FilterFrameFault(GetExceptionInformation(), fault, attempt)) {
		}
		g_driveExec = drive; // the frame that failed left a pointer to its own stack
		PrepareRetry(fault, buf, isReplay, preserveReplay, immCtx, immCtx1);
	}
}

} // namespace mc::gfx
