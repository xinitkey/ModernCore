// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Shadows of street lamps. Each of the lamps chosen in lamps.h looks down on the kept geometry of the city, see retained_sun.cpp:
//  - the still world below it is drawn when the lamp gets its place and when something changed there, one lamp in a tick;
//  - people and cars go into a second picture for every frame on the screen.
#include "sun_state.h"
#include <string.h>

namespace mc::gfx {

bool RetainedGpuRenderer::MakeSunItems(SunMap &m, uint32_t items)
{
	m.itemCap = (std::min)(items, FrameMaxDraws());
	const D3D11_BUFFER_DESC bd{ m.itemCap * static_cast<UINT>(sizeof(GpuDrawItem)), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
	                            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(GpuDrawItem) };
	D3D11_SHADER_RESOURCE_VIEW_DESC bv{};
	bv.Format = DXGI_FORMAT_UNKNOWN;
	bv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	bv.Buffer.NumElements = m.itemCap;
	const D3D11_BUFFER_DESC cd{ (static_cast<UINT>(sizeof(FrameCB)) + 15u) & ~15u, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
	return SUCCEEDED(m_dev->CreateBuffer(&bd, nullptr, &m.items)) && SUCCEEDED(m_dev->CreateShaderResourceView(m.items, &bv, &m.itemsSrv)) &&
	       SUCCEEDED(m_dev->CreateBuffer(&cd, nullptr, &m.cb));
}

bool RetainedGpuRenderer::CreateLamps()
{
	SunState::Lamps &l = m_sun->lamps;
	for (uint32_t i = 0; i < 2u; ++i) {
		const uint32_t size = i ? kLampMovingSize : kLampStillSize;
		D3D11_TEXTURE2D_DESC td{};
		td.Width = td.Height = size;
		td.MipLevels = 1u;
		td.ArraySize = kShadowLamps;
		td.Format = DXGI_FORMAT_R16_TYPELESS;
		td.SampleDesc.Count = 1u;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
		sv.Format = DXGI_FORMAT_R16_UNORM;
		sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		sv.Texture2DArray.MipLevels = 1u;
		sv.Texture2DArray.ArraySize = kShadowLamps;
		if (FAILED(m_dev->CreateTexture2D(&td, nullptr, &l.tex[i])) || FAILED(m_dev->CreateShaderResourceView(l.tex[i], &sv, &l.srv[i]))) return false;
		for (uint32_t k = 0; k < kShadowLamps; ++k) {
			SunMap &m = i ? l.moving[k] : l.still[k];
			m.size = size;
			m.lamp = &l.slots.slot[k];
			m.live = i != 0u;
			D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
			dv.Format = DXGI_FORMAT_D16_UNORM;
			dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
			dv.Texture2DArray.FirstArraySlice = k;
			dv.Texture2DArray.ArraySize = 1u;
			if (FAILED(m_dev->CreateDepthStencilView(l.tex[i], &dv, &m.dsv[0])) || !MakeSunItems(m, i ? kLampMovingItems : kLampStillItems)) return false;
		}
	}
	D3D11_RASTERIZER_DESC rd{};
	// What is nearer than the map, the head of the lamp itself, has to be cut away here: it would darken everything below.
	rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
	rd.DepthBias = 1; rd.SlopeScaledDepthBias = 1.5f; rd.DepthBiasClamp = 0.0008f;
	return SUCCEEDED(m_dev->CreateRasterizerState(&rd, &l.rs));
}

void RetainedGpuRenderer::TickLamps()
{
	SunState &s = *m_sun;
	const WorldLightFrame *lights = s.lamps.lights;
	s.lamps.lights = nullptr;
	if (!lights || !lights->count || !(s.env.dnBalance > 0.05f) || s.env.camPos[2] > 900.0f) { s.lamps.slots.Clear(); return; }
	const float side = s.env.proj._34 < 0.0f ? -1.0f : 1.0f;
	const float forward[3] = { side * s.env.view._13, side * s.env.view._23, side * s.env.view._33 };
	s.lamps.slots.Tick(*lights, s.env.camPos, forward);
}

void RetainedGpuRenderer::FillLampMovers()
{
	SunState &s = *m_sun;
	SunState::Lamps &l = s.lamps;
	for (uint32_t k = 0; k < kShadowLamps; ++k) {
		SunMap &m = l.moving[k];
		m.runs.clear();
		l.moves[k] = false;
		const LampSlots::Slot &lamp = l.slots.slot[k];
		if (!lamp.Used() || !(lamp.level > 0.0f)) continue;
		m_sunPtrs.clear(); l.motion.clear();
		for (size_t i = 0; i < s.movers.size() && m_sunPtrs.size() < kLampMovingItems; ++i) {
			if (!lamp.Touches(s.movers[i].sphere)) continue;
			m_sunPtrs.push_back(&s.movers[i]);
			l.motion.push_back(s.moverMotion[i]);
		}
		if (!m_sunPtrs.empty()) FillSunMap(m, l.motion.data());
		l.moves[k] = !m.runs.empty();
		if (!m_frameCacheValid) continue;
		for (size_t b = 0; b < m_cachedSkinCount && !l.moves[k]; ++b)
			for (const SkinnedInstRun &r : m_cachedSkinned[b].runs)
				if (r.indexCount && r.instanceCount && r.zWrite && (!(r.boundSphere[3] > 0.0f) || lamp.Touches(r.boundSphere))) { l.moves[k] = true; break; }
	}
}

void RetainedGpuRenderer::DrawLampMovers()
{
	SunState::Lamps &l = m_sun->lamps;
	for (uint32_t k = 0; k < kShadowLamps; ++k) {
		if (!l.moves[k]) continue;
		SunMap &m = l.moving[k];
		if (m_recordingReplayCl) l.recorded[k] = true;
		else if (!UploadSunView(m_ctx, m, 0u, m_subTickBackAlpha)) continue;
		m.next = 0;
		DrawSunRuns(m, 0u, 0xFFFFFFFFu, true);
		m.next = 0;
		DrawSunSkins(m, kLampSkinsMost);
	}
}

// The end of a tick: the one lamp that needs a new picture of the still world the most.
bool RetainedGpuRenderer::UpdateLamps()
{
	SunState &s = *m_sun;
	SunState::Lamps &l = s.lamps;
	int pick = -1;
	for (uint32_t k = 0; k < kShadowLamps; ++k) {
		const LampSlots::Slot &a = l.slots.slot[k];
		if (!a.Used() || !a.dirty || (a.drawn && a.waited < kLampWait)) continue;
		if (pick >= 0) {
			const LampSlots::Slot &b = l.slots.slot[pick];
			if (a.drawn != b.drawn ? a.drawn : a.waited <= b.waited) continue;
		}
		pick = static_cast<int>(k);
	}
	if (pick < 0) return false;
	LampSlots::Slot &lamp = l.slots.slot[pick];
	SunMap &m = l.still[pick];
	m_sunPtrs.clear();
	for (const SunCasterSet::Caster &c : s.set.All())
		if (c.draw.sphere[3] >= 0.1f && lamp.Touches(c.draw.sphere)) m_sunPtrs.push_back(&c.draw);
	FillSunMap(m, nullptr);
	if (!UploadSunView(m_ctx, m, 0u, 0.0f)) return false;
	DrawSunRuns(m, 0u, 0xFFFFFFFFu, true);
	lamp.dirty = m.bare != 0u && lamp.retries < kSunRetries;
	if (lamp.dirty) ++lamp.retries;
	lamp.drawn = true;
	lamp.waited = 0u;
	++l.builds;
	return true;
}

} // namespace mc::gfx
