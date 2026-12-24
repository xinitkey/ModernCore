// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// On Apple GPUs batches are mapped: no UpdateSubresource between draws, one buffer behind all ring slots, and frames drawn
// again append instead of asking the driver for fresh memory with every batch.
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winhttp.lib")

#include <d3d11.h>
#include <d3d9.h>
#include <unordered_map>
#include <vector>
#include <cstdio>
#include <cstring>

#define private public
#include "gfx/retained_gpu.h"
#undef private

namespace {
using namespace mc::gfx;

constexpr size_t kMapSlot = 14u, kUpdateSlot = 48u, kSlots = 160u;
using MapFn    = HRESULT(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11Resource *, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE *);
using UpdateFn = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11Resource *, UINT, const D3D11_BOX *, const void *, UINT, UINT);

MapFn    g_map;
UpdateFn g_update;
void    *g_vtable[kSlots];
const ID3D11Resource *g_bones, *g_draws;
struct Uploads { unsigned fresh, appended, updates; } g_seen;
int g_failures;

bool Watched(const ID3D11Resource *res) { return res && (res == g_bones || res == g_draws); }

HRESULT STDMETHODCALLTYPE CountMap(ID3D11DeviceContext *ctx, ID3D11Resource *res, UINT sub, D3D11_MAP mode, UINT flags,
                                   D3D11_MAPPED_SUBRESOURCE *out)
{
	if (Watched(res)) ++(mode == D3D11_MAP_WRITE_DISCARD ? g_seen.fresh : g_seen.appended);
	return g_map(ctx, res, sub, mode, flags, out);
}

void STDMETHODCALLTYPE CountUpdate(ID3D11DeviceContext *ctx, ID3D11Resource *res, UINT sub, const D3D11_BOX *box,
                                   const void *data, UINT row, UINT depth)
{
	if (Watched(res)) ++g_seen.updates;
	g_update(ctx, res, sub, box, data, row, depth);
}

void Check(bool ok, const char *what)
{
	if (ok) return;
	printf("FAIL: %s (fresh=%u appended=%u updates=%u)\n", what, g_seen.fresh, g_seen.appended, g_seen.updates);
	++g_failures;
}

D3D11_USAGE UsageOf(ID3D11Buffer *buf)
{
	D3D11_BUFFER_DESC desc{};
	buf->GetDesc(&desc);
	return desc.Usage;
}

constexpr uint32_t kBones = 4u, kPeds = 3u;

// Three characters, each a batch of its own.
Uploads DrawPeds(RetainedGpuRenderer &renderer, bool again)
{
	g_seen = {};
	float bones[kBones * 12u]{};
	for (uint32_t b = 0; b < kBones; ++b) bones[b * 12u] = bones[b * 12u + 5u] = bones[b * 12u + 10u] = 1.0f;
	SkinnedDrawSubmit item{};
	item.boundSphere[3] = 1.0f;
	item.indexCount = 3u;
	item.matColor = 0xFFFFFFFFu;
	item.zWrite = 1u;
	const RetainedFrameEnv env{};
	for (uint32_t p = 0; p < kPeds; ++p)
		renderer.ExecuteSkinnedBatch(env, &item, 1u, bones, kBones * 3u, again, 100u + p);
	return g_seen;
}

void TestMapped(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	auto *renderer = new RetainedGpuRenderer;
	renderer->SetMapUploads(true);
	if (!renderer->Init(dev, ctx, true)) { Check(false, "renderer starts with mapped uploads"); return; }
	Check(renderer->m_ringCount == 4u, "the cautious ring stays");
	Check(renderer->m_drawBuf[3] == renderer->m_drawBuf[0] && renderer->m_drawSrv[3] == renderer->m_drawSrv[0] &&
	      renderer->m_boneBuf[3] == renderer->m_boneBuf[0] && renderer->m_boneSrv[3] == renderer->m_boneSrv[0] &&
	      renderer->m_im3dVb[3] == renderer->m_im3dVb[0] && renderer->m_im3dIb[3] == renderer->m_im3dIb[0] &&
	      renderer->m_initArgsBuf[3] == renderer->m_initArgsBuf[0] && renderer->m_sbInitArgsBuf[3] == renderer->m_sbInitArgsBuf[0],
	      "one buffer behind all ring slots");
	Check(UsageOf(renderer->m_drawBuf[0]) == D3D11_USAGE_DYNAMIC && UsageOf(renderer->m_boneBuf[0]) == D3D11_USAGE_DYNAMIC,
	      "the buffers can be mapped");
	g_bones = renderer->m_boneBuf[0];
	g_draws = renderer->m_drawBuf[0];

	renderer->BeginFrame(1u, false);
	Uploads seen = DrawPeds(*renderer, false);
	Check(seen.updates == 0u && seen.fresh == 2u && seen.appended == 2u * (kPeds - 1u), "a new frame asks for fresh memory once");
	Check(renderer->m_cachedSkinCount == kPeds && renderer->m_frameCacheValid, "the frame can be drawn again");

	renderer->BeginFrame(1u, true);
	seen = DrawPeds(*renderer, true);
	Check(seen.updates + seen.fresh + seen.appended == 0u, "a frame drawn again uploads nothing");

	renderer->m_frameCacheValid = false; // What a texture arriving in the pool does
	renderer->BeginFrame(1u, true);
	seen = DrawPeds(*renderer, true);
	Check(seen.updates == 0u && seen.fresh == 0u && seen.appended == 2u * kPeds, "a stale frame appends");

	renderer->m_frameBoneCursor = RetainedGpuRenderer::kMaxBoneFloat4s - 1u;
	seen = DrawPeds(*renderer, true);
	Check(seen.updates == 0u && seen.fresh == 2u && seen.appended == 2u * (kPeds - 1u), "a full buffer starts over once");
	Check(renderer->m_frameBoneCursor == kPeds * kBones * 3u && renderer->m_frameDrawCursor == kPeds, "and goes on from there");

	renderer->BeginFrame(2u, false);
	seen = DrawPeds(*renderer, false);
	Check(seen.updates == 0u && seen.fresh == 2u, "the next frame does not touch memory in use");
	renderer->Shutdown();
	delete renderer;
}

void TestUpdated(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	auto *renderer = new RetainedGpuRenderer;
	if (!renderer->Init(dev, ctx, true)) { Check(false, "renderer starts the cautious way"); return; }
	Check(renderer->m_boneBuf[1] != renderer->m_boneBuf[0] && UsageOf(renderer->m_boneBuf[0]) == D3D11_USAGE_DEFAULT,
	      "virtual GPUs keep separate slots");
	renderer->BeginFrame(1u, false);
	g_bones = renderer->m_boneBuf[renderer->m_ringIdx];
	g_draws = renderer->m_drawBuf[renderer->m_ringIdx];
	const Uploads seen = DrawPeds(*renderer, false);
	Check(seen.updates == 2u * kPeds && seen.fresh + seen.appended == 0u, "virtual GPUs keep UpdateSubresource");
	renderer->Shutdown();
	delete renderer;
}
} // namespace

int main()
{
	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return 1;
	D3D11_FEATURE_DATA_D3D11_OPTIONS opts{};
	if (FAILED(dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &opts, sizeof(opts))) || !opts.MapNoOverwriteOnDynamicBufferSRV) {
		puts("FAIL: this device cannot append to mapped buffers");
		return 2;
	}
	void **real = *reinterpret_cast<void ***>(ctx);
	memcpy(g_vtable, real, sizeof(g_vtable));
	g_map    = reinterpret_cast<MapFn>(real[kMapSlot]);
	g_update = reinterpret_cast<UpdateFn>(real[kUpdateSlot]);
	g_vtable[kMapSlot]    = reinterpret_cast<void *>(CountMap);
	g_vtable[kUpdateSlot] = reinterpret_cast<void *>(CountUpdate);
	*reinterpret_cast<void ***>(ctx) = g_vtable;

	TestMapped(dev, ctx);
	TestUpdated(dev, ctx);

	*reinterpret_cast<void ***>(ctx) = real;
	ctx->Release();
	dev->Release();
	if (!g_failures) puts("retained_map_uploads: OK");
	return g_failures ? 3 : 0;
}
