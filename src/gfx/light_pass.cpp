// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "d3d11_cmd_stream.h"
#include "light_shader.h"
#include "../core/lighting.h"
#include "../core/log.h"
#include <cstring>

namespace mc::gfx {

namespace {
constexpr UINT kSoftSlot = 10u; // t10 to t13
constexpr int  kSoftDay = 2, kSoftAll = 4; // the last two belong to lamps

// Where the camera of a view stands.
void EyeOf(const D3DMATRIX &v, float out[3])
{
	out[0] = -(v._41 * v._11 + v._42 * v._12 + v._43 * v._13);
	out[1] = -(v._41 * v._21 + v._42 * v._22 + v._43 * v._23);
	out[2] = -(v._41 * v._31 + v._42 * v._32 + v._43 * v._33);
}
} // namespace

void D3D11Executor::ReleaseLighting()
{
	const auto drop = [](auto *&p) { if (p) { p->Release(); p = nullptr; } };
	for (int i = 0; i < 2; ++i) { drop(m_glowPs[i]); drop(m_glowRtv[i]); drop(m_glowSrv[i]); }
	for (int i = 0; i < kSoftAll; ++i) { drop(m_softPs[i]); drop(m_softRtv[i]); drop(m_softSrv[i]); }
	m_lightWarm = false;
	drop(m_lightSrv);
	drop(m_lightColor);
	drop(m_lightSources);
	drop(m_lightCb);
	drop(m_lightBlend);
	for (auto &ps : m_lightPs) drop(ps);
	m_lightFailed = false;
	lighting::SetFailed(false);
	m_clLightView = {};
}

bool D3D11Executor::PrepareLighting(DXGI_FORMAT format, bool msaa)
{
	const auto prepare = [&](ID3D11PixelShader *&ps, const char *entry) {
		if (ps) return true;
		m_lightWarm = false;
		m_lightGuard.Building();
		std::vector<uint8_t> dxbc;
		return CompileHlsl(kLightShader, sizeof(kLightShader)-1u, entry, "ps_5_0", dxbc) &&
		       SUCCEEDED(m_dev->CreatePixelShader(dxbc.data(), dxbc.size(), nullptr, &ps));
	};
	if (!prepare(m_glowPs[0], "PsModernGlow") || !prepare(m_glowPs[1], "PsModernSpread") ||
	    !prepare(m_softPs[msaa ? 1 : 0], msaa ? "PsModernSoftMs" : "PsModernSoft") ||
	    !prepare(m_softPs[msaa ? 3 : 2], msaa ? "PsModernSoftDarkMs" : "PsModernSoftDark") ||
	    !prepare(m_lightPs[msaa ? 1 : 0], msaa ? "PsModernLightMs" : "PsModernLight") ||
	    !prepare(m_lightPs[msaa ? 3 : 2], msaa ? "PsModernLightDarkMs" : "PsModernLightDark")) return false;
	if (!m_lightCb) {
		D3D11_BUFFER_DESC cb{};
		cb.ByteWidth = sizeof(LightFrame);
		cb.Usage = D3D11_USAGE_DYNAMIC;
		cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(m_dev->CreateBuffer(&cb, nullptr, &m_lightCb))) return false;
	}
	if (!m_lightSources) {
		D3D11_BUFFER_DESC cb{};
		cb.ByteWidth = sizeof(WorldLightGrid);
		cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		if (FAILED(m_dev->CreateBuffer(&cb, nullptr, &m_lightSources))) return false;
	}
	if (!m_lightBlend) {
		// Post effects and vehicle windows can consume the original target alpha.
		D3D11_BLEND_DESC blend{};
		blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED |
			D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		if (FAILED(m_dev->CreateBlendState(&blend, &m_lightBlend))) return false;
	}
	D3D11_TEXTURE2D_DESC td{};
	if (m_lightColor) {
		m_lightColor->GetDesc(&td);
		if (td.Width == m_curRtW && td.Height == m_curRtH && td.Format == format &&
		    m_lightSrv && m_softSrv[kSoftAll - 1]) return true;
		for (int i = 0; i < 2; ++i) {
			if (m_glowRtv[i]) { m_glowRtv[i]->Release(); m_glowRtv[i] = nullptr; }
			if (m_glowSrv[i]) { m_glowSrv[i]->Release(); m_glowSrv[i] = nullptr; }
		}
		for (int i = 0; i < kSoftAll; ++i) {
			if (m_softRtv[i]) { m_softRtv[i]->Release(); m_softRtv[i] = nullptr; }
			if (m_softSrv[i]) { m_softSrv[i]->Release(); m_softSrv[i] = nullptr; }
		}
		if (m_lightSrv) { m_lightSrv->Release(); m_lightSrv = nullptr; }
		m_lightColor->Release();
		m_lightColor = nullptr;
	}
	td.Width = m_curRtW;
	td.Height = m_curRtH;
	td.MipLevels = td.ArraySize = 1u;
	td.Format = format;
	td.SampleDesc.Count = 1u;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(m_dev->CreateTexture2D(&td, nullptr, &m_lightColor)) ||
	    FAILED(m_dev->CreateShaderResourceView(m_lightColor, nullptr, &m_lightSrv))) return false;
	td.BindFlags |= D3D11_BIND_RENDER_TARGET;
	const auto target = [&](UINT part, DXGI_FORMAT as, ID3D11RenderTargetView *&rtv, ID3D11ShaderResourceView *&srv) {
		td.Width = (m_curRtW + part - 1u)/part;
		td.Height = (m_curRtH + part - 1u)/part;
		td.Format = as;
		ID3D11Texture2D *tex = nullptr;
		if (FAILED(m_dev->CreateTexture2D(&td, nullptr, &tex))) return false;
		const bool made = SUCCEEDED(m_dev->CreateRenderTargetView(tex, nullptr, &rtv)) &&
		                  SUCCEEDED(m_dev->CreateShaderResourceView(tex, nullptr, &srv));
		tex->Release();
		return made;
	};
	bool ok = true;
	for (int i = 0; i < 2 && ok; ++i) ok = target(4u, DXGI_FORMAT_R8G8B8A8_UNORM, m_glowRtv[i], m_glowSrv[i]);
	for (int i = 0; i < kSoftAll && ok; ++i)
		ok = target(2u, i < kSoftDay ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R11G11B10_FLOAT, m_softRtv[i], m_softSrv[i]);
	if (ok) LogInfo("ModernLighting: active at %ux%u%s", m_curRtW, m_curRtH, msaa ? " MSAA" : "");
	return ok;
}

bool D3D11Executor::UploadLighting(const LightView &frame, const D3DMATRIX *live, float scale, uint32_t &maps)
{
	const D3DMATRIX &v = live ? *live : frame.view;
	const D3DMATRIX &p = frame.proj;
	const LightCamera cam{
		{v._11, v._21, v._31}, {v._12, v._22, v._32}, {v._13, v._23, v._33},
		{v._41, v._42, v._43}, p._11, p._22, p._31, p._32, p._33, p._34, p._43
	};
	LightFrame constants{};
	if (!m_lightCb || !MakeLightFrame(constants, cam, frame.env, frame.w, frame.h, live ? scale : 1.f,
	                                  frame.sky, frame.fogEnd)) return false;
	static_assert(sizeof(constants.haloAt) == sizeof(frame.halos.at) && sizeof(constants.haloRgb) == sizeof(frame.halos.rgb));
	std::memcpy(constants.haloAt, frame.halos.at, sizeof(constants.haloAt));
	std::memcpy(constants.haloRgb, frame.halos.rgb, sizeof(constants.haloRgb));
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(m_ctx->Map(m_lightCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
	std::memcpy(mapped.pData, &constants, sizeof(constants));
	if (m_retainedReady) m_retained.SetLightView(constants);
	m_ctx->Unmap(m_lightCb, 0);
	++maps;
	return true;
}

bool D3D11Executor::BindLightingSources(const FrameCmdBuffer &buf)
{
	const auto &sources = buf.WorldLights();
	if (sources.count && m_retainedReady) {
		m_retained.BindWorldLights(sources, buf.FrameSeq(), m_preserveReplayActive);
		return true;
	}
	bool any = sources.count != 0u;
	if (any) {
		m_ctx->UpdateSubresource(m_lightSources, 0, nullptr, &sources.grid, 0, 0);
	} else {
		// Some renderers provide only fixed-function lights. Each cell gets the
		// same small candidate mask and the shader still tests the radius and cone.
		WorldLightGrid grid{};
		uint32_t mask = 0;
		for (unsigned i=0; i<8u; ++i) {
			const auto &l = m_lights[i];
			if (!m_lightEn[i] || (l.Type!=D3DLIGHT_POINT && l.Type!=D3DLIGHT_SPOT) ||
			    !(l.Range>.001f) || !std::isfinite(l.Range) || !std::isfinite(l.Position.x) ||
			    !std::isfinite(l.Position.y) || !std::isfinite(l.Position.z)) continue;
			auto &dst = grid.lights[i];
			const float radius = LightClamp(l.Range, 500.f);
			dst.posInvR2[0]=l.Position.x; dst.posInvR2[1]=l.Position.y; dst.posInvR2[2]=l.Position.z;
			dst.posInvR2[3]=1.f/(radius*radius);
			dst.rgbSpot[0]=LightClamp(l.Diffuse.r,16.f);
			dst.rgbSpot[1]=LightClamp(l.Diffuse.g,16.f);
			dst.rgbSpot[2]=LightClamp(l.Diffuse.b,16.f);
			if (l.Type==D3DLIGHT_SPOT) {
				const auto &d = l.Direction;
				const float len = std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
				if (!(len>1e-6f) || !std::isfinite(len)) continue;
				dst.rgbSpot[3]=1.f;
				dst.dir[0]=d.x/len; dst.dir[1]=d.y/len; dst.dir[2]=d.z/len;
			}
			mask |= 1u<<i;
		}
		any = mask != 0u;
		if (any) {
			grid.xy[0]=grid.xy[1]=-32768.f;
			grid.xy[2]=grid.xy[3]=1.f/4096.f;
			for (auto &cell : grid.cells) cell[0]=mask;
		}
		m_ctx->UpdateSubresource(m_lightSources, 0, nullptr, &grid, 0, 0);
	}
	m_ctx->PSSetConstantBuffers(kWorldLightSlot, 1, &m_lightSources);
	return any;
}

bool D3D11Executor::DrawLighting(const FrameCmdBuffer &buf, const MainTargetInfo &info, const D3DMATRIX *live, float scale)
{
	if (m_lightFailed) return false;
	if (!m_lightGuard.Enter()) {
		m_lightFailed = true;
		lighting::SetFailed(true);
		LogError("ModernLighting: it failed on this computer, the original lighting stays until the game is started again");
		return false;
	}
	const bool drawn = DrawLightPass(buf, info, live, scale);
	m_lightGuard.Leave();
	return drawn;
}

bool D3D11Executor::DrawLightPass(const FrameCmdBuffer &buf, const MainTargetInfo &info,
                                 const D3DMATRIX *live, float scale)
{
	if (!m_blitSmp || !m_blitRast || !m_blitDs || !m_shaders.vsBlit || m_curRtW < 32 || m_curRtH < 32)
		return false;
	D3D11_RENDER_TARGET_VIEW_DESC target{};
	D3D11_SHADER_RESOURCE_VIEW_DESC depth{};
	m_curRtv->GetDesc(&target);
	m_curDsSrv->GetDesc(&depth);
	const bool ms = target.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DMS;
	if (ms ? depth.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2DMS :
	    (target.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || target.Texture2D.MipSlice != 0 ||
	     depth.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || depth.Texture2D.MostDetailedMip != 0)) return false;
	if (target.Format != DXGI_FORMAT_B8G8R8A8_UNORM && target.Format != DXGI_FORMAT_R8G8B8A8_UNORM &&
	    target.Format != DXGI_FORMAT_B8G8R8X8_UNORM && target.Format != DXGI_FORMAT_R10G10B10A2_UNORM) return false;
	if (!PrepareLighting(target.Format, ms)) {
		ReleaseLighting();
		m_lightFailed = true;
		lighting::SetFailed(true);
		LogWarn("ModernLighting: could not prepare shader or targets, using original lighting");
		return false;
	}

	ID3D11Resource *src = nullptr;
	m_curRtv->GetResource(&src);
	if (!src) return false;
	D3D11_TEXTURE2D_DESC colorDesc{};
	static_cast<ID3D11Texture2D *>(src)->GetDesc(&colorDesc);
	if (colorDesc.Width != m_curRtW || colorDesc.Height != m_curRtH) {
		src->Release();
		return false;
	}
	LightView frame{info.last3dView, info.last3dProj, info.lightEnv, info.last3dFogEnd,
	                      m_curRtW, m_curRtH, m_skyRequest & 255u};
	// An external renderer can leave only the D3D9 fixed-function environment for this view.
	if (frame.env.sunColor[0] == 0.f && frame.env.sunColor[1] == 0.f && frame.env.sunColor[2] == 0.f) {
		for (unsigned i=0; i<8u; ++i) {
			const auto &light = m_lights[i];
			if (!m_lightEn[i] || light.Type != D3DLIGHT_DIRECTIONAL) continue;
			frame.env.sunColor[0] = light.Diffuse.r;
			frame.env.sunColor[1] = light.Diffuse.g;
			frame.env.sunColor[2] = light.Diffuse.b;
			frame.env.sunDir[0] = light.Direction.x;
			frame.env.sunDir[1] = light.Direction.y;
			frame.env.sunDir[2] = light.Direction.z;
			break;
		}
	}
	if (frame.env.night > 0.f) {
		float eye[3];
		EyeOf(frame.view, eye);
		PickHalos(buf.WorldLights(), eye, frame.halos);
	}
	if (m_recordingReplayCl) {
		m_clLightView = frame;
	} else if (!UploadLighting(frame, live, scale, m_curRepMapCnt)) {
		src->Release();
		return false;
	}

	if (m_gpuProfActive) SwitchGpuProfBucket(GpuProfBucket::Light);
	// The colour and light grid used by a recorded draw must belong to the frame being replayed.
	m_ctx->OMSetRenderTargets(0, nullptr, nullptr);
	if (ms) m_ctx->ResolveSubresource(m_lightColor, 0, src, 0, target.Format);
	else m_ctx->CopySubresourceRegion(m_lightColor, 0, 0, 0, 0, src, 0, nullptr);
	src->Release();
	ID3D11Buffer *nullCb = nullptr;
	bool dark = BindLightingSources(buf) || !(frame.env.night <= 0.f);
	if (m_retainedReady) {
		if (m_gpuProfActive) SwitchGpuProfBucket(GpuProfBucket::Sun);
		m_retained.BindSunShadows(m_retained.DrawSunMovers());
		if (m_gpuProfActive) SwitchGpuProfBucket(GpuProfBucket::Light);
		dark = dark || m_retained.SunNeedsDark();
	}
	const D3D11_VIEWPORT vp{0.f,0.f,static_cast<float>(frame.w),static_cast<float>(frame.h),0.f,1.f};
	const D3D11_VIEWPORT quarter{0.f,0.f,static_cast<float>((frame.w+3u)/4u),static_cast<float>((frame.h+3u)/4u),0.f,1.f};
	const D3D11_VIEWPORT half{0.f,0.f,static_cast<float>((frame.w+1u)/2u),static_cast<float>((frame.h+1u)/2u),0.f,1.f};
	const float black[4]{};
	// Nothing of the old picture is needed: a cleared target does not have to be read back first.
	for (ID3D11RenderTargetView *rtv : m_glowRtv) m_ctx->ClearRenderTargetView(rtv, black);
	m_ctx->RSSetViewports(1, &quarter);
	m_ctx->RSSetState(m_blitRast);
	m_ctx->OMSetDepthStencilState(m_blitDs, 0);
	m_ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
	m_ctx->OMSetRenderTargets(1, &m_glowRtv[0], nullptr);
	m_ctx->IASetInputLayout(nullptr);
	m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_ctx->VSSetShader(m_shaders.vsBlit, nullptr, 0);
	m_ctx->PSSetConstantBuffers(0, 1, &m_lightCb);
	m_ctx->PSSetSamplers(0, 1, &m_blitSmp);
	m_ctx->PSSetShader(m_glowPs[0], nullptr, 0);
	m_ctx->PSSetShaderResources(0, 1, &m_lightSrv);
	m_ctx->Draw(3, 0);
	m_ctx->OMSetRenderTargets(1, &m_glowRtv[1], nullptr);
	m_ctx->PSSetShader(m_glowPs[1], nullptr, 0);
	m_ctx->PSSetShaderResources(3, 1, &m_glowSrv[0]);
	m_ctx->Draw(3, 0);
	ID3D11ShaderResourceView *inputs[3] = {ms ? nullptr : m_curDsSrv, ms ? m_curDsSrv : nullptr, m_glowSrv[1]};
	const int kind = (ms ? 1 : 0) + (dark ? 2 : 0);
	ID3D11ShaderResourceView *empty[4]{};
	// The very first time the other pair of shaders draws too, and is drawn over at once: otherwise the driver would build it
	// at the first dusk, in the middle of the game.
	for (int turn = m_lightWarm ? 1 : 0; turn < 2; ++turn) {
		const int use = turn ? kind : kind ^ 2, targets = use & 2 ? kSoftAll : kSoftDay;
		for (int i = 0; i < targets; ++i) m_ctx->ClearRenderTargetView(m_softRtv[i], black);
		m_ctx->OMSetRenderTargets(targets, m_softRtv, nullptr);
		m_ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
		m_ctx->RSSetViewports(1, &half);
		m_ctx->PSSetShader(m_softPs[use], nullptr, 0);
		m_ctx->PSSetShaderResources(1, 3, inputs);
		m_ctx->Draw(3, 0);
		m_ctx->OMSetRenderTargets(1, &m_curRtv, nullptr);
		m_ctx->OMSetBlendState(m_lightBlend, nullptr, 0xFFFFFFFFu);
		m_ctx->RSSetViewports(1, &vp);
		m_ctx->PSSetShader(m_lightPs[use], nullptr, 0);
		m_ctx->PSSetShaderResources(kSoftSlot, targets, m_softSrv);
		m_ctx->Draw(3, 0);
		m_ctx->PSSetShaderResources(kSoftSlot, kSoftAll, empty);
	}
	m_lightWarm = true;
	m_ctx->PSSetShaderResources(0, 4, empty);
	m_ctx->PSSetConstantBuffers(kWorldLightSlot, 1, &nullCb);
	m_ctx->PSSetConstantBuffers(0, 1, &nullCb);
	if (m_retainedReady) m_retained.BindSunShadows(false);
	InvalidateBindCache();
	m_ctx->OMSetRenderTargets(1, &m_curRtv, m_curDsv);
	if (m_gpuProfActive) SwitchGpuProfBucket(GpuProfBucket::Off);
	return true;
}

void D3D11Executor::SettleSun(MainTargetInfo &info, bool tick)
{
	if (!m_lightActive || !info.has3dAoWorld) return;
	const float object = info.lightEnv.sunColor[0];
	if (!(m_lightSeen.high >= object)) m_lightSeen.high = object;
	if (!(m_lightSeen.low <= object)) m_lightSeen.low = object;
	float camera[3];
	EyeOf(info.last3dView, camera);
	m_frameSun.Settle(info.lightEnv, info.gameSun, camera, tick);
}

void D3D11Executor::BeginSunTick(const FrameCmdBuffer &buf, const MainTargetInfo &info)
{
	if (!m_retainedReady) return;
	const bool want = m_lightActive && !m_lightFailed && lighting::Shadows();
	if (want != m_retained.SunShadows()) {
		m_retained.SetSunShadows(want);
		if (want == m_retained.SunShadows()) InvalidateReplayCl();
	}
	float camera[3];
	EyeOf(info.last3dView, camera);
	m_retained.BeginSunTick(info.has3dAoWorld ? camera : nullptr, &buf.WorldLights());
	m_retained.NoteShadowOnly(buf.ShadowOnly());
}

void D3D11Executor::EndSunTick()
{
	if (!m_retainedReady || !m_retained.SunShadows()) return;
	D3D11_VIEWPORT vp{};
	UINT count = 1u;
	m_ctx->RSGetViewports(&count, &vp);
	if (m_gpuProfActive) SwitchGpuProfBucket(GpuProfBucket::Sun);
	if (!m_retained.UpdateSunMaps()) return;
	InvalidateBindCache();
	m_ctx->OMSetRenderTargets(m_curRtv ? 1u : 0u, m_curRtv ? &m_curRtv : nullptr, m_curDsv);
	if (count) m_ctx->RSSetViewports(1, &vp);
}
} // namespace mc::gfx
