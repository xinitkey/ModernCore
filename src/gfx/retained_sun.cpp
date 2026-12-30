// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Shadows of the sun: the kept geometry of the city drawn once more, as the sun sees it.
//  - the still world goes into two maps, near and far, that are drawn anew only when something changed in them;
//  - cars, people and everything else that moves go into a third one, drawn for every picture on the screen, so a shadow
//    moves together with its owner between two ticks of the game.
#include "retained_gpu.h"
#include "sun_shadow.h"
#include "../core/lighting.h"
#include "../core/local_live_pose_iface.h"
#include "../core/log.h"
#include "../input/camera_1000hz.h"
#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>

namespace mc::gfx {

namespace {

constexpr uint32_t kSunMapSize      = 2048u;
constexpr uint32_t kSunMovingSize   = 1536u;
constexpr float    kSunNearHalf     = 46.0f;   // 4.5 cm a texel
constexpr float    kSunFarHalf      = 190.0f;  // 18.6 cm a texel
constexpr float    kSunMovingHalf   = 46.0f;   // 6 cm a texel
constexpr float    kSunMovingAhead  = 24.0f;
constexpr float    kSunDepth        = 260.0f;  // half of what a map covers along the light
constexpr float    kSunKeep         = 300.0f;  // casters further from the camera are forgotten
constexpr float    kSunEnd          = 165.0f;  // the shadows are gone at this distance from the camera
constexpr uint32_t kSunRunsPerTick  = 400u;    // a map is drawn over several ticks, never in one long one
constexpr uint32_t kSunMovingMax    = 2048u;
constexpr uint32_t kSunRetries      = 4u;      // leaves whose picture was not here yet get another try

// Adds the time spent in a scope: the shadows must not cost more of a tick than they are worth.
struct SunClock {
	int64_t &sum, &most;
	LARGE_INTEGER from{};
	SunClock(int64_t &total, int64_t &longest) : sum(total), most(longest) { QueryPerformanceCounter(&from); }
	~SunClock()
	{
		LARGE_INTEGER to{};
		QueryPerformanceCounter(&to);
		sum += to.QuadPart - from.QuadPart;
		most = (std::max)(most, static_cast<int64_t>(to.QuadPart - from.QuadPart));
	}
	SunClock(const SunClock &) = delete;
	SunClock &operator=(const SunClock &) = delete;
};

template <class T> void Drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

bool SunPerspective(const D3DMATRIX &p) { return fabsf(p._34) > 0.5f && fabsf(p._44) < 0.5f; }

} // namespace

struct RetainedGpuRenderer::SunMap {
	struct Run {
		uint32_t indexStart, indexCount, baseVertex, first, count;
		uint16_t bucket; // TexArrayHandle::kInvalidBucket = solid
	};
	ID3D11Texture2D          *tex[2]{};
	ID3D11DepthStencilView   *dsv[2]{};
	ID3D11ShaderResourceView *srv[2]{};
	SunArea                   area[2]{};
	ID3D11Buffer             *items = nullptr, *cb = nullptr;
	ID3D11ShaderResourceView *itemsSrv = nullptr;
	uint32_t                  itemCap = 0, size = 0;
	std::vector<Run>          runs;
	size_t                    next     = 0;
	int                       front    = -1;   // the finished picture of the two, -1 = none yet
	bool                      building = false, dirty = true, live = false;
	uint32_t                  waited   = 0, retries = 0, bare = 0;
	float                     half     = 0.0f;
	uint32_t Back() const { return front == 0 ? 1u : 0u; }
};

struct RetainedGpuRenderer::SunState {
	struct Pick { uint32_t from; uint16_t bucket, slice; };

	SunMap                  still[2]; // near, far
	SunMap                  moving;
	SunCasterSet            set;
	std::vector<SunDraw>    movers;
	std::vector<uint32_t>   moverMotion;
	std::vector<Pick>       picks;
	std::vector<GpuDrawItem> scratch;
	std::vector<SunCasterSet::Range> lostIndices;
	std::vector<uint32_t>   lostBases;
	struct Batch { const RetainedDrawSubmit *items; uint32_t count; };
	std::vector<Batch>      batches;
	RetainedFrameEnv        env{};
	float                   camera[3]{};
	bool                    world = false, hasEnv = false, prepared = false, ready = false, movingAny = false, recorded = false;
	float                   power = 0.0f;
	SunAxes                 axes{};
	ID3D11Buffer           *frameCb = nullptr; // what the light needs to read the maps
	ID3D11DepthStencilState *ds = nullptr;
	ID3D11RasterizerState  *rs = nullptr;
	ID3D11SamplerState     *compare = nullptr, *point = nullptr;
	uint32_t ticks = 0, builds[2] = {}, runsDrawn = 0, moversMost = 0; // a line in the log once a minute
	int64_t  spent = 0, longest = 0;
};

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
	const auto constants = [&](uint32_t bytes, ID3D11Buffer **out) {
		const D3D11_BUFFER_DESC d{ (bytes + 15u) & ~15u, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
		return SUCCEEDED(m_dev->CreateBuffer(&d, nullptr, out));
	};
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
		m.itemCap = (std::min)(items, FrameMaxDraws());
		const D3D11_BUFFER_DESC bd{ m.itemCap * static_cast<UINT>(sizeof(GpuDrawItem)), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
		                            D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(GpuDrawItem) };
		D3D11_SHADER_RESOURCE_VIEW_DESC bv{};
		bv.Format = DXGI_FORMAT_UNKNOWN;
		bv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		bv.Buffer.NumElements = m.itemCap;
		return SUCCEEDED(m_dev->CreateBuffer(&bd, nullptr, &m.items)) &&
		       SUCCEEDED(m_dev->CreateShaderResourceView(m.items, &bv, &m.itemsSrv)) && constants(sizeof(FrameCB), &m.cb);
	};
	if (!make(s.still[0], kSunNearHalf, kSunMapSize, 2u, 6000u) || !make(s.still[1], kSunFarHalf, kSunMapSize, 2u, SunCasterSet::kMax) ||
	    !make(s.moving, kSunMovingHalf, kSunMovingSize, 1u, kSunMovingMax) || !constants(sizeof(SunShadowCb), &s.frameCb)) return false;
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
	for (SunMap *m : { &s.still[0], &s.still[1], &s.moving }) {
		for (int i = 0; i < 2; ++i) { Drop(m->srv[i]); Drop(m->dsv[i]); Drop(m->tex[i]); }
		Drop(m->itemsSrv); Drop(m->items); Drop(m->cb);
	}
	Drop(s.frameCb); Drop(s.ds); Drop(s.rs); Drop(s.compare); Drop(s.point);
	lighting::SetSunShown(false);
	delete m_sun;
	m_sun = nullptr;
}

void RetainedGpuRenderer::BeginSunTick(const float *camera)
{
	if (!m_sun) return;
	SunState &s = *m_sun;
	s.batches.clear();
	s.hasEnv = s.prepared = s.recorded = false;
	s.world = camera != nullptr;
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
		s.picks.push_back({ i, th.bucketId, th.sliceIdx });
	}
	std::sort(s.picks.begin(), s.picks.end(), [&](const SunState::Pick &a, const SunState::Pick &b) {
		if (a.bucket != b.bucket) return a.bucket > b.bucket; // the solid ones first
		const SunDraw &x = *m_sunPtrs[a.from], &y = *m_sunPtrs[b.from];
		if (x.indexStart != y.indexStart) return x.indexStart < y.indexStart;
		if (x.baseVertex != y.baseVertex) return x.baseVertex < y.baseVertex;
		return x.indexCount < y.indexCount;
	});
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
	const SunArea &a = m.area[slot];
	FrameCB cb{};
	for (int i = 0; i < 3; ++i) {
		float *row = &cb.mViewProj.m[i][0];
		row[0] = a.axes.right[i] / a.half;
		row[1] = a.axes.up[i] / a.half;
		row[2] = a.axes.away[i] * 0.5f / a.depth;
	}
	cb.mViewProj._43 = 0.5f;
	cb.mViewProj._44 = 1.0f;
	memcpy(cb.camPosDn, a.centre, 12);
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
	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(m.size), static_cast<float>(m.size), 0, 1 };
	m_ctx->RSSetViewports(1, &vp);
	m_ctx->RSSetState(s.rs);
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
	};
	SunDraw  cur{};
	bool     has = false, curStill = false;
	uint32_t curMotion = 0u;
	const auto flush = [&] {
		if (!has) return;
		has = false;
		if (curStill) s.set.See(cur, changed);
		else if (movers && s.movers.size() < kSunMovingMax && s.moving.area[0].Touches(cur.sphere)) {
			s.movers.push_back(cur);
			s.moverMotion.push_back(curMotion);
		}
	};
	for (const SunState::Batch &b : s.batches) {
		for (uint32_t i = 0; i < b.count; ++i) {
			const RetainedDrawSubmit &in = b.items[i];
			const bool solid = in.pass == RetainedPass::SolidOpaque;
			// Glass, things that fade out and the soft edge of leaves throw no shadow.
			if (!solid && (!(in.flags & 1u) || !in.texKey || (in.flags & 524288u) || (in.matColor >> 24) < 128u)) continue;
			if (!(in.boundSphere[3] >= 0.1f) || !in.indexCount) continue;
			SunDraw d;
			memcpy(d.row[0], in.worldRow0, 16); memcpy(d.row[1], in.worldRow1, 16); memcpy(d.row[2], in.worldRow2, 16);
			memcpy(d.sphere, in.boundSphere, 16);
			d.indexStart = in.indexStart; d.indexCount = in.indexCount; d.baseVertex = in.baseVertex;
			d.texKey = solid ? 0u : in.texKey;
			const bool still = in.stillWorld != 0u && in.motionId == 0u;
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
	s.ready = false;
	if (!s.hasEnv) return;
	s.power = SunShadowPower(s.env.sunDir, s.env.sunColor, s.env.dnBalance);
	// The rooms of the game float high above the map, no sun shines into them.
	if (s.env.camPos[2] > 900.0f || !MakeSunAxes(s.env.sunDir, s.axes)) s.power = 0.0f;
	if (s.power <= 0.0f) {
		s.set.Clear(); s.lostIndices.clear(); s.lostBases.clear(); s.batches.clear();
		for (SunMap &m : s.still) { m.front = -1; m.building = false; m.dirty = true; }
		return;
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

	SunArea &area = s.moving.area[0];
	area.axes = s.axes; area.half = s.moving.half; area.depth = kSunDepth;
	// The map lies ahead of the camera: behind it only what can throw a shadow into the picture matters.
	const float ahead = (s.env.proj._34 < 0.0f ? -kSunMovingAhead : kSunMovingAhead);
	const float middle[3] = { s.env.camPos[0] + ahead * s.env.view._13, s.env.camPos[1] + ahead * s.env.view._23, s.env.camPos[2] + ahead * s.env.view._33 };
	SnapSunCentre(s.axes, middle, 2.0f * area.half / static_cast<float>(s.moving.size), area.centre);
	s.movers.clear(); s.moverMotion.clear();
	SortSunBatches(true);

	m_sunPtrs.clear();
	for (const SunDraw &d : s.movers) m_sunPtrs.push_back(&d);
	FillSunMap(s.moving, s.moverMotion.data());
	s.moversMost = (std::max)(s.moversMost, static_cast<uint32_t>(s.movers.size()));
	s.movingAny = !s.moving.runs.empty() || m_cachedSkinCount > 0u;
	s.ready = s.still[0].front >= 0 && s.still[1].front >= 0 && UploadSunFrame();
}

// What the light shader needs to know to read the maps.
bool RetainedGpuRenderer::UploadSunFrame()
{
	SunState &s = *m_sun;
	SunShadowCb cb{};
	const SunMap *maps[3] = { &s.still[0], &s.still[1], &s.moving };
	for (int k = 0; k < 3; ++k) {
		const int at = k < 2 ? maps[k]->front : 0;
		if (at < 0) return false;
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
	memcpy(cb.sun, s.axes.away, 12);
	cb.sun[3]  = s.power;
	cb.misc[0] = kSunEnd;
	cb.misc[1] = s.movingAny ? 1.0f : 0.0f;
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
	if (!s.movingAny) return true;
	// A recorded list may not map: its view is written before the list is played.
	if (m_recordingReplayCl) s.recorded = true;
	else if (!UploadSunView(m_ctx, s.moving, 0u, m_subTickBackAlpha)) return true;
	s.moving.next = 0;
	DrawSunRuns(s.moving, 0u, 0xFFFFFFFFu, true);
	s.moving.next = 0;

	if (m_frameCacheValid && m_cachedSkinCount && m_skinVb && m_skinIb && m_drawSrv[m_ringIdx] && m_boneSrv[m_ringIdx]) {
		const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(kSunMovingSize), static_cast<float>(kSunMovingSize), 0, 1 };
		m_ctx->RSSetViewports(1, &vp);
		m_ctx->RSSetState(s.rs);
		m_ctx->OMSetDepthStencilState(s.ds, 0);
		ID3D11Buffer *vbs[2] = { m_skinVb, m_identIdsVb };
		const UINT strides[2] = { sizeof(CanonicalSkinnedVertex), sizeof(uint32_t) }, offsets[2] = { 0, 0 };
		m_ctx->IASetInputLayout(m_shaders.ilSkinned);
		m_ctx->IASetVertexBuffers(0, 2, vbs, strides, offsets);
		m_ctx->IASetIndexBuffer(m_skinIb, DXGI_FORMAT_R32_UINT, 0);
		m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ID3D11ShaderResourceView *srvs[2] = { m_drawSrv[m_ringIdx], m_boneSrv[m_ringIdx] };
		m_ctx->VSSetShader(m_shaders.vsSkinned, nullptr, 0);
		m_ctx->VSSetConstantBuffers(0, 1, &s.moving.cb);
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
				if (!r.zWrite || (r.boundSphere[3] > 0.0f && !s.moving.area[0].Touches(r.boundSphere))) continue;
				const bool want = r.hasAlphaTest != 0u && r.bucketId != TexArrayHandle::kInvalidBucket;
				if (want) {
					if (!holes || r.bucketId != bucket) BindSunHoles(s.moving.cb, r.bucketId, !holes || firstHoles);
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
	FinishSunPass();
	return true;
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
	lighting::SetSunShown(s.ready && s.power > 0.5f);
	if (!s.hasEnv || s.power <= 0.0f) return false;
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
	s.set.EndTick(s.env.camPos, kSunKeep, inPicture, [&](const float *sphere) {
		for (SunMap &m : s.still) if (m.front < 0 || m.area[m.front].Touches(sphere)) { m.dirty = true; m.retries = 0u; }
	});

	bool drew = false, flipped = false;
	uint32_t left = kSunRunsPerTick;
	for (int k = 0; k < 2; ++k) {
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
				if ((m.dirty || SunDot(t, t) > 6e-6f) && m.waited >= (k ? 20u : 5u)) now = true;
			}
			if (!now) continue;
			const uint32_t back = m.Back();
			SunArea &a = m.area[back];
			a.axes = s.axes; a.half = m.half; a.depth = kSunDepth;
			SnapSunCentre(s.axes, s.env.camPos, 2.0f * m.half / static_cast<float>(m.size), a.centre);
			m_sunPtrs.clear();
			const float least = k ? 0.5f : 0.1f; // a flower pot is less than a texel of the far map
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
	if (drew) FinishSunPass();
	if (flipped) s.ready = s.still[0].front >= 0 && s.still[1].front >= 0 && UploadSunFrame();
	return drew;
}

void RetainedGpuRenderer::LogSun()
{
	SunState &s = *m_sun;
	LARGE_INTEGER hz{};
	QueryPerformanceFrequency(&hz);
	const double ms = hz.QuadPart > 0 ? 1000.0 / static_cast<double>(hz.QuadPart) : 0.0;
	LogInfo("SUN: kept=%u moving=%u drawings=%u maps near=%u far=%u runs=%u/%u without a picture=%u, %.2f ms a tick, longest %.1f",
	        static_cast<uint32_t>(s.set.All().size()), s.moversMost, s.runsDrawn, s.builds[0], s.builds[1],
	        static_cast<uint32_t>(s.still[0].runs.size()), static_cast<uint32_t>(s.still[1].runs.size()), s.still[1].bare,
	        static_cast<double>(s.spent) * ms / s.ticks, static_cast<double>(s.longest) * ms);
	s.ticks = s.runsDrawn = s.builds[0] = s.builds[1] = s.moversMost = 0u;
	s.spent = s.longest = 0;
}

bool RetainedGpuRenderer::UploadRecordedSunView(ID3D11DeviceContext *ctx, float backAlpha)
{
	return !m_sun || !m_sun->recorded || UploadSunView(ctx, m_sun->moving, 0u, backAlpha);
}

void RetainedGpuRenderer::BindSunShadows(bool on)
{
	ID3D11ShaderResourceView *srvs[3] = {};
	ID3D11Buffer *cb = nullptr;
	if (on && m_sun && m_sun->ready) {
		SunState &s = *m_sun;
		srvs[0] = s.still[0].srv[s.still[0].front]; srvs[1] = s.still[1].srv[s.still[1].front]; srvs[2] = s.moving.srv[0];
		cb = s.frameCb;
		ID3D11SamplerState *smp[2] = { s.compare, s.point };
		m_ctx->PSSetSamplers(kSunSamplerSlot, 2, smp);
	}
	m_ctx->PSSetConstantBuffers(kSunCbSlot, 1, &cb);
	m_ctx->PSSetShaderResources(kSunMapSlot, 3, srvs);
}

} // namespace mc::gfx
