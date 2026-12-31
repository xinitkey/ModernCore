// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Shadows of the sun: the kept geometry of the city drawn once more, as the sun sees it.
//  - the still world goes into two maps, near and far, that are drawn anew only when something changed in them;
//  - cars, people and everything else that moves go into a third one, drawn for every picture on the screen, so a shadow
//    moves together with its owner between two ticks of the game.
#include "sun_state.h"
#include "../core/lighting.h"
#include "../core/log.h"
#include "../input/camera_1000hz.h"
#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>

namespace mc::gfx {

void RetainedGpuRenderer::SetSunShadows(bool on)
{
	if (on == (m_sun != nullptr) || (on && m_sunFailed)) return;
	if (!on) { ReleaseSun(); return; }
	if (!m_dev || !m_ctx || !m_identIdsVb) return;
	m_sun = new (std::nothrow) SunState();
	if (!m_sun || !CreateSun()) {
		LogWarn("SunShadows: could not make the maps, the light stays without them");
		ReleaseSun();
		m_sunFailed = true;
	}
}

bool RetainedGpuRenderer::CreateSun()
{
	SunState &s = *m_sun;
	const auto make = [&](SunMap &m, float half, uint32_t size, uint32_t textures, uint32_t items) {
		m.half = half; m.size = size;
		for (uint32_t i = 0; i < textures; ++i) {
			D3D11_TEXTURE2D_DESC td{};
			td.Width = td.Height = size;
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
			if (FAILED(m_dev->CreateTexture2D(&td, nullptr, &m.tex[i])) ||
			    FAILED(m_dev->CreateDepthStencilView(m.tex[i], &dv, &m.dsv[i])) ||
			    FAILED(m_dev->CreateShaderResourceView(m.tex[i], &sv, &m.srv[i]))) return false;
		}
		return MakeSunItems(m, items);
	};
	if (!make(s.still[0], kSunNearHalf, kSunMapSize, 2u, 6000u) || !make(s.still[1], kSunFarHalf, kSunMapSize, 2u, SunCasterSet::kMax) ||
	    !make(s.moving, kSunMovingHalf, kSunMovingSize, 1u, kSunMovingMax) || !CreateLamps()) return false;
	const D3D11_BUFFER_DESC cd{ sizeof(SunShadowCb), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
	if (FAILED(m_dev->CreateBuffer(&cd, nullptr, &s.frameCb))) return false;
	s.moving.live = true;

	D3D11_DEPTH_STENCIL_DESC dd{};
	dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS;
	D3D11_RASTERIZER_DESC rd{};
	// Many walls of the game have one side only, and the sun may stand behind it. Things nearer to the sun than the map are
	// pressed on its front side instead of being cut away.
	rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = FALSE;
	rd.DepthBias = 1; rd.SlopeScaledDepthBias = 1.5f; rd.DepthBiasClamp = 0.002f;
	D3D11_SAMPLER_DESC sd{};
	sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	D3D11_SAMPLER_DESC pd = sd;
	pd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; pd.ComparisonFunc = D3D11_COMPARISON_NEVER;
	return SUCCEEDED(m_dev->CreateDepthStencilState(&dd, &s.ds)) && SUCCEEDED(m_dev->CreateRasterizerState(&rd, &s.rs)) &&
	       SUCCEEDED(m_dev->CreateSamplerState(&sd, &s.compare)) && SUCCEEDED(m_dev->CreateSamplerState(&pd, &s.point));
}

void RetainedGpuRenderer::ReleaseSun()
{
	if (!m_sun) return;
	SunState &s = *m_sun;
	const auto drop = [](SunMap &m) {
		for (int i = 0; i < 2; ++i) { Drop(m.srv[i]); Drop(m.dsv[i]); Drop(m.tex[i]); }
		Drop(m.itemsSrv); Drop(m.items); Drop(m.cb);
	};
	for (SunMap *m : { &s.still[0], &s.still[1], &s.moving }) drop(*m);
	for (uint32_t k = 0; k < kShadowLamps; ++k) { drop(s.lamps.still[k]); drop(s.lamps.moving[k]); }
	for (int i = 0; i < 2; ++i) { Drop(s.lamps.srv[i]); Drop(s.lamps.tex[i]); }
	Drop(s.lamps.rs);
	drop(s.roads.map); Drop(s.roads.rs);
	Drop(s.frameCb); Drop(s.ds); Drop(s.rs); Drop(s.compare); Drop(s.point);
	lighting::SetSunShown(false);
	delete m_sun;
	m_sun = nullptr;
}

void RetainedGpuRenderer::BeginSunTick(const float *camera, const WorldLightFrame *lights)
{
	if (!m_sun) return;
	SunState &s = *m_sun;
	s.batches.clear();
	s.hasEnv = s.prepared = s.recorded = false;
	s.world = camera != nullptr;
	s.lamps.lights = camera ? lights : nullptr;
	for (bool &r : s.lamps.recorded) r = false;
	s.roads.recorded = s.roads.shown = false;
	s.counting = ++s.turn % kSunStillEvery == 0u;
	if (camera) memcpy(s.camera, camera, sizeof(s.camera));
}

void RetainedGpuRenderer::NoteSunBatch(const RetainedFrameEnv &env, const RetainedDrawSubmit *items, uint32_t count)
{
	if (!m_sun || !m_sun->world || !items || !SunPerspective(env.proj)) return;
	SunState &s = *m_sun;
	// A reflection or a model turned in a window of the interface has a camera of its own: it stands in no street.
	const float dx = env.camPos[0] - s.camera[0], dy = env.camPos[1] - s.camera[1], dz = env.camPos[2] - s.camera[2];
	if (!(dx * dx + dy * dy + dz * dz < 0.01f)) return;
	if (!s.hasEnv) { s.env = env; s.hasEnv = true; }
	s.batches.push_back({ items, count });
}

// Right after BeginSunTick: these stand outside of the order of the picture.
void RetainedGpuRenderer::NoteShadowOnly(const ShadowOnlyPool &pool)
{
	if (!m_sun || !m_sun->world) return;
	SunState &s = *m_sun;
	uint32_t taken = 0u;
	for (const ShadowOnlyPool::Span &p : pool.spans) {
		const float dx = p.camera[0] - s.camera[0], dy = p.camera[1] - s.camera[1], dz = p.camera[2] - s.camera[2];
		if (!(dx * dx + dy * dy + dz * dz < 0.01f) || p.from + p.count > pool.items.size()) continue;
		s.batches.push_back({ pool.items.data() + p.from, p.count });
		taken += p.count;
	}
	s.bodiesMost = (std::max)(s.bodiesMost, taken);
}

void RetainedGpuRenderer::NoteSunMesh(bool indices, uint32_t start, uint32_t count)
{
	if (!indices) {
		m_sunLost.clear();
		m_sunVertices.Upload(start, count, m_sunLost);
		if (m_sun) for (uint32_t b : m_sunLost) m_sun->lostBases.push_back(b);
	} else if (m_sun) {
		m_sun->lostIndices.push_back({ start, count });
	}
}

// Sorts the casters in m_sunPtrs into runs of the same model and hands their places to the GPU.
void RetainedGpuRenderer::FillSunMap(SunMap &m, const uint32_t *motion)
{
	SunState &s = *m_sun;
	m.runs.clear();
	m.next = 0;
	m.bare = 0;
	s.picks.clear();
	for (uint32_t i = 0; i < m_sunPtrs.size() && s.picks.size() < m.itemCap; ++i) {
		TexArrayHandle th{};
		if (m_sunPtrs[i]->texKey) {
			th = m_texPool.Peek(m_sunPtrs[i]->texKey);
			if (!th.Valid()) { ++m.bare; continue; } // leaves without their picture would be a wall
		}
		s.picks.push_back({ SunSortKey(th.bucketId, *m_sunPtrs[i]), i, th.bucketId, th.sliceIdx });
	}
	std::sort(s.picks.begin(), s.picks.end(), [](const SunState::Pick &a, const SunState::Pick &b) { return a.key < b.key; });
	s.scratch.resize(s.picks.size());
	for (uint32_t i = 0; i < s.picks.size(); ++i) {
		const SunState::Pick &p = s.picks[i];
		const SunDraw &d = *m_sunPtrs[p.from];
		GpuDrawItem gd{};
		memcpy(gd.worldRow0, d.row[0], 16); memcpy(gd.worldRow1, d.row[1], 16); memcpy(gd.worldRow2, d.row[2], 16);
		gd.texSlice   = p.slice;
		gd.matColor   = 0xFFFFFFFFu;
		gd.flags      = d.texKey ? 9u : 0u; // a picture, and its holes
		gd.alphaRef   = 0.5f;
		gd.indexStart = d.indexStart; gd.indexCount = d.indexCount; gd.baseVertex = d.baseVertex;
		gd.motionId   = motion ? motion[p.from] : 0u;
		s.scratch[i] = gd;
		if (!m.runs.empty()) {
			SunMap::Run &r = m.runs.back();
			if (r.bucket == p.bucket && r.indexStart == d.indexStart && r.baseVertex == d.baseVertex && r.indexCount == d.indexCount) { ++r.count; continue; }
		}
		m.runs.push_back({ d.indexStart, d.indexCount, d.baseVertex, i, 1u, p.bucket });
	}
	if (!s.scratch.empty()) {
		const D3D11_BOX box{ 0, 0, 0, static_cast<UINT>(s.scratch.size() * sizeof(GpuDrawItem)), 1, 1 };
		m_ctx->UpdateSubresource(m.items, 0, &box, s.scratch.data(), 0, 0);
	}
}

bool RetainedGpuRenderer::UploadSunView(ID3D11DeviceContext *ctx, SunMap &m, uint32_t slot, float backAlpha)
{
	FrameCB cb{};
	if (m.eye) {
		cb.mViewProj = m.eye->mViewProj;
		memcpy(cb.camPosDn, m.eye->camPosDn, 12);
	} else if (m.lamp) {
		LampMatrix(cb.mViewProj.m);
		memcpy(cb.camPosDn, m.lamp->at, 12);
	} else {
		const SunArea &a = m.area[slot];
		for (int i = 0; i < 3; ++i) {
			float *row = &cb.mViewProj.m[i][0];
			row[0] = a.axes.right[i] / a.half;
			row[1] = a.axes.up[i] / a.half;
			row[2] = a.axes.away[i] * 0.5f / a.depth;
		}
		cb.mViewProj._43 = 0.5f;
		cb.mViewProj._44 = 1.0f;
		memcpy(cb.camPosDn, a.centre, 12);
	}
	cb.sunDirFlags[3]  = m_motionInvalid[m_ringIdx] ? -1.0f : 0.0f;
	cb.motionParams[0] = backAlpha;
	cb.motionParams[1] = cb.motionParams[2] = cb.motionParams[3] = 1.0f;
	cb.localAimRot[3]  = 1.0f;
	if (m.live) mc::input::Camera1000Hz::Instance().ReadRtLocalAim(cb.localAimRot);
	D3D11_MAPPED_SUBRESOURCE ms{};
	if (FAILED(ctx->Map(m.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) return false;
	if (ms.pData) memcpy(ms.pData, &cb, sizeof(cb));
	ctx->Unmap(m.cb, 0);
	++m_frameMapCalls;
	return ms.pData != nullptr;
}

void RetainedGpuRenderer::DrawSunRuns(SunMap &m, uint32_t slot, uint32_t most, bool clear)
{
	SunState &s = *m_sun;
	m_ctx->OMSetRenderTargets(0, nullptr, m.dsv[slot]);
	if (clear) m_ctx->ClearDepthStencilView(m.dsv[slot], D3D11_CLEAR_DEPTH, 1.0f, 0);
	if (m.next >= m.runs.size()) return;
	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(m.size), static_cast<float>(m.high ? m.high : m.size), 0, 1 };
	m_ctx->RSSetViewports(1, &vp);
	m_ctx->RSSetState(m.eye ? s.roads.rs : m.lamp ? s.lamps.rs : s.rs);
	m_ctx->OMSetDepthStencilState(s.ds, 0);
	ID3D11Buffer *vbs[2] = { m_megaVb, m_identIdsVb };
	const UINT strides[2] = { sizeof(CanonicalRigidVertex), sizeof(uint32_t) }, offsets[2] = { 0, 0 };
	m_ctx->IASetInputLayout(m_shaders.ilRigid);
	m_ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
	m_ctx->IASetIndexBuffer(m_megaIb, DXGI_FORMAT_R32_UINT, 0);
	m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_ctx->VSSetShader(m_shaders.vsRigid, nullptr, 0);
	m_ctx->VSSetConstantBuffers(0, 1, &m.cb);
	m_ctx->VSSetShaderResources(0, 1, &m.itemsSrv);
	if (m_motionSrv[m_ringIdx]) m_ctx->VSSetShaderResources(7, 1, &m_motionSrv[m_ringIdx]);
	m_ctx->PSSetShader(nullptr, nullptr, 0); // depth alone needs no colours

	uint16_t bucket = TexArrayHandle::kInvalidBucket;
	for (uint32_t done = 0; m.next < m.runs.size() && done < most; ++m.next) {
		const SunMap::Run &r = m.runs[m.next];
		if (!r.count) continue;
		if (r.bucket != bucket) {
			BindSunHoles(m.cb, r.bucket, bucket == TexArrayHandle::kInvalidBucket);
			bucket = r.bucket;
		}
		m_ctx->DrawIndexedInstanced(r.indexCount, r.count, r.indexStart, static_cast<INT>(r.baseVertex), r.first);
		++done; ++s.runsDrawn; ++m_frameDrawCalls;
	}
}

void RetainedGpuRenderer::BindSunHoles(ID3D11Buffer *cb, uint32_t bucket, bool first)
{
	if (first) {
		m_ctx->PSSetShader(m_shaders.psArray, nullptr, 0);
		m_ctx->PSSetConstantBuffers(0, 1, &cb);
		ID3D11SamplerState *smp = m_smpTrilinear ? m_smpTrilinear : ActiveWorldSampler();
		m_ctx->PSSetSamplers(0, 1, &smp);
	}
	ID3D11ShaderResourceView *srv = m_texPool.BucketSrv(bucket);
	m_ctx->PSSetShaderResources(2, 1, &srv);
}

// Sorts the drawings of this tick into what stays and what moves.
void RetainedGpuRenderer::SortSunBatches(bool movers)
{
	SunState &s = *m_sun;
	const auto changed = [&](const float *sphere) {
		for (SunMap &m : s.still) {
			const int at = m.building ? static_cast<int>(m.Back()) : m.front;
			if (at < 0 || m.area[at].Touches(sphere)) { m.dirty = true; m.retries = 0u; }
		}
		for (LampSlots::Slot &l : s.lamps.slots.slot) if (l.Touches(sphere)) { l.dirty = true; l.retries = 0u; }
	};
	const bool wet = movers && s.env.wetRoads > 0.01f;
	SunDraw  cur{};
	bool     has = false, curStill = false;
	uint32_t curMotion = 0u;
	const auto matters = [&](const float *sphere) {
		if (s.casting && s.moving.area[0].Touches(sphere)) return true;
		for (const LampSlots::Slot &l : s.lamps.slots.slot) if (l.Touches(sphere)) return true;
		return false;
	};
	const auto flush = [&] {
		if (!has) return;
		has = false;
		if (curStill) s.set.See(cur, changed);
		else if (movers && s.movers.size() < kSunMovingMax && matters(cur.sphere)) {
			s.movers.push_back(cur);
			s.moverMotion.push_back(curMotion);
		}
	};
	for (const SunState::Batch &b : s.batches) {
		for (uint32_t i = 0; i < b.count; ++i) {
			const RetainedDrawSubmit &in = b.items[i];
			const bool still = in.stillWorld != 0u && in.motionId == 0u;
			const bool road = wet && (in.stillWorld & 2u) && s.roads.seen.size() < kRoadItems;
			if (still && !s.counting && !road) continue;
			const bool solid = in.pass == RetainedPass::SolidOpaque;
			// Glass, things that fade out and the soft edge of leaves throw no shadow.
			if (!solid && (!(in.flags & 1u) || !in.texKey || (in.flags & 524288u) || (in.matColor >> 24) < 128u)) continue;
			if (!(in.boundSphere[3] >= 0.1f) || !in.indexCount) continue;
			SunDraw d;
			memcpy(d.row[0], in.worldRow0, 16); memcpy(d.row[1], in.worldRow1, 16); memcpy(d.row[2], in.worldRow2, 16);
			memcpy(d.sphere, in.boundSphere, 16);
			d.indexStart = in.indexStart; d.indexCount = in.indexCount; d.baseVertex = in.baseVertex;
			d.texKey = solid ? 0u : in.texKey;
			if (road) { SunDraw r = d; r.texKey = 0u; s.roads.seen.push_back(r); }
			if (still && !s.counting) continue;
			if (has && curStill == still && curMotion == in.motionId && JoinSunDraw(cur, d)) continue;
			flush();
			cur = d; has = true; curStill = still; curMotion = in.motionId;
		}
	}
	flush();
	s.batches.clear();
}

void RetainedGpuRenderer::PrepareSunTick()
{
	SunState &s = *m_sun;
	const SunClock clock(s.spent, s.longest);
	s.prepared = true;
	s.ready = s.sunReady = s.lampsReady = false;
	if (!s.hasEnv) return;
	// The rooms of the game float high above the map, neither the sun nor the moon shines into them.
	const bool outside = !(s.env.camPos[2] > 900.0f), moon = s.env.dnBalance >= kMoonFrom;
	s.power = moon ? 0.0f : SunShadowPower(s.env.sunDir, s.env.sunColor, 2.0f * s.env.dnBalance);
	if (moon != s.moon) {
		s.moon = moon; s.moonFade = 0.0f;
		for (SunMap &m : s.still) { m.front = -1; m.building = false; m.dirty = true; }
	}
	s.casting = outside && (moon || s.power > 0.0f) && MakeSunAxes(moon ? kMoonWay : s.env.sunDir, s.axes);
	if (moon && s.casting) {
		// The light changes softly once the maps are there.
		if (s.still[0].front >= 0 && s.still[1].front >= 0) s.moonFade = (std::min)(1.0f, s.moonFade + 1.0f / 60.0f);
		s.power = s.moonFade * MoonShadowPower(s.env.dnBalance);
	}
	if (!s.casting) s.power = s.moonFade = 0.0f;
	TickLamps();
	const bool wet = outside && s.env.wetRoads > 0.01f;
	s.roads.seen.clear();
	// The maps outlive a short darkness: drawn anew they would come back one by one, a second later.
	s.dark = s.casting ? 0u : s.dark + 1u;
	if (!s.casting) {
		const bool gone = s.dark > kSunDarkTicks;
		if (gone) for (SunMap &m : s.still) { m.front = -1; m.building = false; m.dirty = true; }
		if (!s.lamps.slots.Any()) {
			if (gone) { s.set.Clear(); s.lostIndices.clear(); s.lostBases.clear(); }
			if (!wet) { s.batches.clear(); return; }
		}
	}

	if (!s.lostIndices.empty() || !s.lostBases.empty()) {
		s.set.Overwrite(s.lostIndices, s.lostBases);
		for (SunMap &m : s.still) {
			for (size_t i = m.next; m.building && i < m.runs.size(); ++i) {
				SunMap::Run &r = m.runs[i];
				for (const auto &l : s.lostIndices) if (r.indexStart < l.start + l.count && l.start < r.indexStart + r.indexCount) r.count = 0;
				for (uint32_t b : s.lostBases) if (r.baseVertex == b) r.count = 0;
			}
		}
		s.lostIndices.clear(); s.lostBases.clear();
	}

	if (s.casting) {
		SunArea &area = s.moving.area[0];
		area.axes = s.axes; area.half = s.moving.half; area.depth = kSunDepth;
		// The map lies ahead of the camera: behind it only what can throw a shadow into the picture matters.
		const float ahead = (s.env.proj._34 < 0.0f ? -kSunMovingAhead : kSunMovingAhead);
		const float middle[3] = { s.env.camPos[0] + ahead * s.env.view._13, s.env.camPos[1] + ahead * s.env.view._23, s.env.camPos[2] + ahead * s.env.view._33 };
		SnapSunCentre(s.axes, middle, 2.0f * area.half / static_cast<float>(s.moving.size), area.centre);
	}
	s.movers.clear(); s.moverMotion.clear();
	if (s.set.All().empty()) s.counting = true; // nothing is known yet, the first map must not come out empty
	SortSunBatches(true);
	s.moversMost = (std::max)(s.moversMost, static_cast<uint32_t>(s.movers.size()));

	s.movingAny = false;
	if (s.casting) {
		m_sunPtrs.clear();
		for (const SunDraw &d : s.movers) m_sunPtrs.push_back(&d);
		FillSunMap(s.moving, s.moverMotion.data());
		s.movingAny = !s.moving.runs.empty() || m_cachedSkinCount > 0u;
	}
	FillLampMovers();
	if (wet) FillRoads();
	s.ready = UploadSunFrame();
}

// What the light shader needs to know to read the maps.
bool RetainedGpuRenderer::UploadSunFrame()
{
	SunState &s = *m_sun;
	s.sunReady = s.casting && s.still[0].front >= 0 && s.still[1].front >= 0;
	s.lampsReady = s.lamps.slots.Shown();
	if (!s.sunReady && !s.lampsReady && !s.roads.shown) return false;
	SunShadowCb cb{};
	const SunMap *maps[3] = { &s.still[0], &s.still[1], &s.moving };
	for (int k = 0; k < 3 && s.sunReady; ++k) {
		const int at = k < 2 ? maps[k]->front : 0;
		const SunArea &a = maps[k]->area[at];
		SunShadowCb::Map &o = cb.map[k];
		for (int i = 0; i < 3; ++i) {
			o.right[i] = a.axes.right[i] * 0.5f / a.half;
			o.up[i]    = -a.axes.up[i] * 0.5f / a.half;
			o.away[i]  = a.axes.away[i] * 0.5f / a.depth;
			o.centre[i] = a.centre[i];
		}
		o.right[3]  = 0.5f / a.half;
		o.up[3]     = 2.0f * a.depth;
		o.away[3]   = 1.0f / static_cast<float>(maps[k]->size);
		o.centre[3] = 2.0f * a.half / static_cast<float>(maps[k]->size);
	}
	if (s.sunReady) { memcpy(cb.sun, s.axes.away, 12); cb.sun[3] = s.power; }
	cb.misc[0] = kSunEnd;
	cb.misc[1] = s.movingAny ? 1.0f : 0.0f;
	cb.misc[2] = s.lampsReady ? 1.0f : 0.0f;
	cb.misc[3] = s.sunReady && s.moon ? 1.0f : 0.0f;
	for (uint32_t k = 0; k < kShadowLamps; ++k) {
		const LampSlots::Slot &l = s.lamps.slots.slot[k];
		cb.lampIndex[k] = l.Used() ? l.index : 0xFFFFFFFFu;
		memcpy(cb.lampAt[k], l.at, 12);
		cb.lampAt[k][3] = l.level;
		cb.lampMoves[k] = s.lamps.moves[k] ? 1.0f : 0.0f;
	}
	cb.lampMap[0] = kLampWide; cb.lampMap[1] = kLampDepthA; cb.lampMap[2] = kLampDepthB; cb.lampMap[3] = kLampNear;
	cb.rain[0] = s.roads.shown ? s.env.wetRoads : 0.0f; cb.rain[1] = kRoadDepthA; cb.rain[2] = kRoadDepthB;
	D3D11_MAPPED_SUBRESOURCE ms{};
	if (FAILED(m_ctx->Map(s.frameCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) return false;
	if (ms.pData) memcpy(ms.pData, &cb, sizeof(cb));
	m_ctx->Unmap(s.frameCb, 0);
	return ms.pData != nullptr;
}

bool RetainedGpuRenderer::DrawSunMovers()
{
	if (!m_sun) return false;
	SunState &s = *m_sun;
	if (!m_curIsReplay && !s.prepared) PrepareSunTick();
	if (!s.ready) return false;
	// A recorded list may not map: its view is written before the list is played.
	if (s.sunReady && s.movingAny) {
		if (m_recordingReplayCl) s.recorded = true;
		if (m_recordingReplayCl || UploadSunView(m_ctx, s.moving, 0u, m_subTickBackAlpha)) {
			s.moving.next = 0;
			DrawSunRuns(s.moving, 0u, 0xFFFFFFFFu, true);
			s.moving.next = 0;
			DrawSunSkins(s.moving, 0xFFFFFFFFu);
		}
	}
	if (s.lampsReady) DrawLampMovers();
	if (s.roads.shown) DrawRoads();
	FinishSunPass();
	return true;
}

// People: a map gets those that stand in it, `most` drawings at the most.
void RetainedGpuRenderer::DrawSunSkins(SunMap &m, uint32_t most)
{
	SunState &s = *m_sun;
	if (!(m_frameCacheValid && m_cachedSkinCount && m_skinVb && m_skinIb && m_drawSrv[m_ringIdx] && m_boneSrv[m_ringIdx])) return;
	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(m.size), static_cast<float>(m.size), 0, 1 };
	m_ctx->RSSetViewports(1, &vp);
	m_ctx->RSSetState(m.lamp ? s.lamps.rs : s.rs);
	m_ctx->OMSetDepthStencilState(s.ds, 0);
	ID3D11Buffer *vbs[2] = { m_skinVb, m_identIdsVb };
	const UINT strides[2] = { sizeof(CanonicalSkinnedVertex), sizeof(uint32_t) }, offsets[2] = { 0, 0 };
	m_ctx->IASetInputLayout(m_shaders.ilSkinned);
	m_ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
	m_ctx->IASetIndexBuffer(m_skinIb, DXGI_FORMAT_R32_UINT, 0);
	m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11ShaderResourceView *srvs[2] = { m_drawSrv[m_ringIdx], m_boneSrv[m_ringIdx] };
	m_ctx->VSSetShader(m_shaders.vsSkinned, nullptr, 0);
	m_ctx->VSSetConstantBuffers(0, 1, &m.cb);
	m_ctx->VSSetShaderResources(0, 2, srvs);
	if (m_motionSrv[m_ringIdx]) m_ctx->VSSetShaderResources(7, 1, &m_motionSrv[m_ringIdx]);
	m_ctx->PSSetShader(nullptr, nullptr, 0);
	uint32_t bucket = TexArrayHandle::kInvalidBucket;
	bool holes = false, firstHoles = true;
	// A recorded list draws the player in the pose of the moment, each part from a slot of its own, in this same order.
	const bool live = m_recordingReplayCl && m_clLocalPedDrawCount && m_localPedDrawSrv && m_localPedBoneSrv;
	ID3D11ShaderResourceView *liveSrvs[2] = { m_localPedDrawSrv, m_localPedBoneSrv };
	uint32_t slot = 0u;
	for (size_t b = 0; b < m_cachedSkinCount; ++b) {
		for (const SkinnedInstRun &r : m_cachedSkinned[b].runs) {
			if (!r.indexCount || !r.instanceCount) continue;
			const uint32_t own = (live && r.isLocalPed) ? slot++ : 0xFFFFFFFFu;
			if (!r.zWrite || (r.boundSphere[3] > 0.0f && !m.Touches(r.boundSphere))) continue;
			if (!most--) return;
			const bool want = r.hasAlphaTest != 0u && r.bucketId != TexArrayHandle::kInvalidBucket;
			if (want) {
				if (!holes || r.bucketId != bucket) BindSunHoles(m.cb, r.bucketId, !holes || firstHoles);
				bucket = r.bucketId; holes = true; firstHoles = false;
			} else if (holes) {
				m_ctx->PSSetShader(nullptr, nullptr, 0);
				holes = false;
			}
			if (own < m_clLocalPedDrawCount) {
				m_ctx->VSSetShaderResources(0, 2, liveSrvs);
				m_ctx->DrawIndexedInstanced(r.indexCount, 1u, r.indexStart, static_cast<INT>(r.baseVertex), own);
				m_ctx->VSSetShaderResources(0, 2, srvs);
			} else {
				m_ctx->DrawIndexedInstanced(r.indexCount, r.instanceCount, r.indexStart, static_cast<INT>(r.baseVertex), r.startInstance);
			}
			++s.runsDrawn; ++m_frameDrawCalls;
		}
	}
}

void RetainedGpuRenderer::FinishSunPass()
{
	ID3D11ShaderResourceView *none[2] = {};
	m_ctx->VSSetShaderResources(0, 2, none);
	m_ctx->PSSetShaderResources(2, 2, none);
	m_ctx->OMSetRenderTargets(0, nullptr, nullptr);
}

// The end of a tick, outside of any picture: brings the maps of the still world up to date, a part of them at a time.
bool RetainedGpuRenderer::UpdateSunMaps()
{
	if (!m_sun) return false;
	SunState &s = *m_sun;
	if (!s.prepared) PrepareSunTick();
	lighting::SetSunShown(s.sunReady && s.power > 0.5f);
	if (!s.hasEnv || (!s.casting && !s.lamps.slots.Any())) return false;
	if (++s.ticks >= 3600u) LogSun();
	const SunClock clock(s.spent, s.longest);
	if (!s.batches.empty()) SortSunBatches(false); // what came after the picture was lit

	const D3DMATRIX vp = [&] {
		D3DMATRIX out{};
		for (int r = 0; r < 4; ++r)
			for (int c = 0; c < 4; ++c)
				for (int k = 0; k < 4; ++k) out.m[r][c] += s.env.view.m[r][k] * s.env.proj.m[k][c];
		return out;
	}();
	const auto inPicture = [&](const float *p) {
		const float w = p[0] * vp._14 + p[1] * vp._24 + p[2] * vp._34 + vp._44;
		if (!(w > 1.0f)) return false;
		const float x = p[0] * vp._11 + p[1] * vp._21 + p[2] * vp._31 + vp._41, y = p[0] * vp._12 + p[1] * vp._22 + p[2] * vp._32 + vp._42;
		return fabsf(x) < 0.95f * w && fabsf(y) < 0.95f * w;
	};
	if (s.counting) s.set.EndTick(s.env.camPos, s.casting ? kSunKeep : kLampKeep, inPicture, [&](const float *sphere) {
		for (LampSlots::Slot &l : s.lamps.slots.slot) if (l.Touches(sphere)) { l.dirty = true; l.retries = 0u; }
		for (SunMap &m : s.still) if (m.front < 0 || m.area[m.front].Touches(sphere)) { m.dirty = true; m.retries = 0u; }
	});

	bool drew = false, flipped = false, sorted = false;
	uint32_t left = kSunRunsPerTick;
	for (int k = 0; k < 2 && s.casting; ++k) {
		SunMap &m = s.still[k];
		size_t from = m.building ? m.next : 0u;
		++m.waited;
		if (!m.building) {
			bool now = m.front < 0;
			if (!now) {
				const SunArea &a = m.area[m.front];
				const float d[3] = { s.env.camPos[0] - a.centre[0], s.env.camPos[1] - a.centre[1], s.env.camPos[2] - a.centre[2] };
				const float x = SunDot(d, a.axes.right), y = SunDot(d, a.axes.up), z = SunDot(d, a.axes.away);
				const float guard = (k ? 0.12f : 0.2f) * a.half;
				now = x * x + y * y > guard * guard || fabsf(z) > 60.0f;
				const float t[3] = { s.axes.away[0] - a.axes.away[0], s.axes.away[1] - a.axes.away[1], s.axes.away[2] - a.axes.away[2] };
				if ((m.dirty || SunDot(t, t) > 6e-6f) && m.waited >= (k ? kSunFarWait : kSunNearWait)) now = true;
			}
			// Sorting the city for a map takes a while: never for both in one tick.
			if (!now || sorted) continue;
			sorted = true;
			const uint32_t back = m.Back();
			SunArea &a = m.area[back];
			a.axes = s.axes; a.half = m.half; a.depth = kSunDepth;
			SnapSunCentre(s.axes, s.env.camPos, 2.0f * m.half / static_cast<float>(m.size), a.centre);
			m_sunPtrs.clear();
			const float least = k ? 1.0f : 0.1f; // a bench is a few texels of the far map
			for (const SunCasterSet::Caster &c : s.set.All())
				if (c.draw.sphere[3] >= least && a.Touches(c.draw.sphere)) m_sunPtrs.push_back(&c.draw);
			FillSunMap(m, nullptr);
			if (!UploadSunView(m_ctx, m, back, 0.0f)) continue;
			m.building = true;
			m.dirty = m.bare != 0u && m.retries < kSunRetries;
			if (m.dirty) ++m.retries;
			DrawSunRuns(m, back, left, true);
		} else {
			DrawSunRuns(m, m.Back(), left, false);
		}
		drew = true;
		left -= (std::min)(left, static_cast<uint32_t>(m.next - from)); // the far map takes what the near one leaves
		if (m.next >= m.runs.size()) {
			m.front = static_cast<int>(m.Back());
			m.building = false; m.waited = 0; ++s.builds[k];
			flipped = true;
		}
		if (!left) break;
	}
	drew = UpdateLamps() || drew;
	if (drew) FinishSunPass();
	if (flipped) s.ready = UploadSunFrame();
	return drew;
}

void RetainedGpuRenderer::LogSun()
{
	SunState &s = *m_sun;
	LARGE_INTEGER hz{};
	QueryPerformanceFrequency(&hz);
	const double ms = hz.QuadPart > 0 ? 1000.0 / static_cast<double>(hz.QuadPart) : 0.0;
	LogInfo("SUN: kept=%u moving=%u bodies=%u drawings=%u maps near=%u far=%u runs=%u/%u without a picture=%u, lamps=%u, %.2f ms a tick, longest %.1f",
	        static_cast<uint32_t>(s.set.All().size()), s.moversMost, s.bodiesMost, s.runsDrawn, s.builds[0], s.builds[1],
	        static_cast<uint32_t>(s.still[0].runs.size()), static_cast<uint32_t>(s.still[1].runs.size()), s.still[1].bare, s.lamps.builds,
	        static_cast<double>(s.spent) * ms / s.ticks, static_cast<double>(s.longest) * ms);
	s.ticks = s.runsDrawn = s.builds[0] = s.builds[1] = s.moversMost = s.bodiesMost = 0u;
	s.spent = s.longest = 0;
	s.lamps.builds = 0u;
}

bool RetainedGpuRenderer::UploadRecordedSunView(ID3D11DeviceContext *ctx, float backAlpha)
{
	if (!m_sun) return true;
	SunState &s = *m_sun;
	if (s.recorded && !UploadSunView(ctx, s.moving, 0u, backAlpha)) return false;
	for (uint32_t k = 0; k < kShadowLamps; ++k)
		if (s.lamps.recorded[k] && !UploadSunView(ctx, s.lamps.moving[k], 0u, backAlpha)) return false;
	return !s.roads.recorded || UploadSunView(ctx, s.roads.map, 0u, backAlpha);
}

bool RetainedGpuRenderer::SunNeedsDark() const
{
	return m_sun && m_sun->ready && (m_sun->lampsReady || m_sun->roads.shown || (m_sun->sunReady && m_sun->moon));
}

void RetainedGpuRenderer::BindSunShadows(bool on)
{
	ID3D11ShaderResourceView *srvs[6] = {};
	ID3D11Buffer *cb = nullptr;
	if (on && m_sun && m_sun->ready) {
		SunState &s = *m_sun;
		if (s.sunReady) { srvs[0] = s.still[0].srv[s.still[0].front]; srvs[1] = s.still[1].srv[s.still[1].front]; srvs[2] = s.moving.srv[0]; }
		if (s.roads.shown) srvs[5] = s.roads.map.srv[0];
		if (s.lampsReady) { srvs[3] = s.lamps.srv[0]; srvs[4] = s.lamps.srv[1]; }
		cb = s.frameCb;
		ID3D11SamplerState *smp[2] = { s.compare, s.point };
		m_ctx->PSSetSamplers(kSunSamplerSlot, 2, smp);
	}
	m_ctx->PSSetConstantBuffers(kSunCbSlot, 1, &cb);
	m_ctx->PSSetShaderResources(kSunMapSlot, 6, srvs);
}

} // namespace mc::gfx
