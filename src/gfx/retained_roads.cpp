// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Wet asphalt. D3D9 leaves no trace of what a pixel is made of, so in the rain the asphalt is drawn once more, only its depth and
// from the same camera. Where that depth meets the depth of the picture, the light finds asphalt and gives it a gloss.
#include "sun_state.h"
#include "../core/log.h"
#include <string.h>

namespace mc::gfx {

void RetainedGpuRenderer::SetLightView(const LightFrame &f)
{
	if (!m_sun) return;
	FrameCB &v = m_sun->roads.view;
	// The same way from the world to a pixel as projectPoint in light_shader.h.
	for (int i = 0; i < 3; ++i) {
		float *row = &v.mViewProj.m[i][0];
		row[0] = f.right[i] / f.proj[0] + f.forward[i] * f.proj[2];
		row[1] = f.up[i] / f.proj[1] + f.forward[i] * f.proj[3];
		row[2] = f.forward[i] * kRoadDepthA;
		row[3] = f.forward[i];
	}
	v.mViewProj._41 = v.mViewProj._42 = v.mViewProj._44 = 0.0f;
	v.mViewProj._43 = kRoadDepthB;
	memcpy(v.camPosDn, f.origin, 12);
}

bool RetainedGpuRenderer::CreateRoads(uint32_t w, uint32_t h)
{
	SunState::Roads &r = m_sun->roads;
	SunMap &m = r.map;
	if (m.size == w && m.high == h && m.srv[0]) return true;
	Drop(m.srv[0]); Drop(m.dsv[0]); Drop(m.tex[0]);
	m.size = w; m.high = h;
	m.eye = &r.view;
	m.live = false;
	D3D11_TEXTURE2D_DESC td{};
	td.Width = w; td.Height = h;
	td.MipLevels = td.ArraySize = 1u;
	td.Format = DXGI_FORMAT_R16_TYPELESS;
	td.SampleDesc.Count = 1u;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
	D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
	dv.Format = DXGI_FORMAT_D16_UNORM;
	dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
	D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
	sv.Format = DXGI_FORMAT_R16_UNORM;
	sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	sv.Texture2D.MipLevels = 1u;
	if (FAILED(m_dev->CreateTexture2D(&td, nullptr, &m.tex[0])) || FAILED(m_dev->CreateDepthStencilView(m.tex[0], &dv, &m.dsv[0])) ||
	    FAILED(m_dev->CreateShaderResourceView(m.tex[0], &sv, &m.srv[0])) || (!m.items && !MakeSunItems(m, kRoadItems))) return false;
	if (r.rs) return true;
	D3D11_RASTERIZER_DESC rd{};
	rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
	return SUCCEEDED(m_dev->CreateRasterizerState(&rd, &r.rs));
}

void RetainedGpuRenderer::FillRoads()
{
	SunState &s = *m_sun;
	SunState::Roads &r = s.roads;
	if (r.failed || r.seen.empty() || !s.env.rtWidth || !s.env.rtHeight) return;
	if (!CreateRoads((s.env.rtWidth + 1u) / 2u, (s.env.rtHeight + 1u) / 2u)) {
		LogWarn("WetRoads: could not make the picture of the asphalt, roads stay matte in the rain");
		r.failed = true;
		return;
	}
	m_sunPtrs.clear();
	for (const SunDraw &d : r.seen) {
		const float p[3] = { d.sphere[0] - s.env.camPos[0], d.sphere[1] - s.env.camPos[1], d.sphere[2] - s.env.camPos[2] };
		const float reach = 80.0f + d.sphere[3];
		if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < reach * reach) m_sunPtrs.push_back(&d);
	}
	if (m_sunPtrs.empty()) return;
	FillSunMap(r.map, nullptr);
	r.shown = !r.map.runs.empty();
}

void RetainedGpuRenderer::DrawRoads()
{
	SunState::Roads &r = m_sun->roads;
	if (m_recordingReplayCl) r.recorded = true;
	else if (!UploadSunView(m_ctx, r.map, 0u, m_subTickBackAlpha)) return;
	r.map.next = 0;
	DrawSunRuns(r.map, 0u, 0xFFFFFFFFu, true);
	r.map.next = 0;
}

} // namespace mc::gfx
