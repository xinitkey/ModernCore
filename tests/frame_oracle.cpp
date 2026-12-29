// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Random frames through the whole device. Every picture that reaches the swap chain is compared with a CPU model.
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
#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "core/config.h"
#include "core/sentinel.h"
#include "gfx/d3d11_device9.h"

using namespace mc::gfx;
template<class Tag, auto member> struct Access {
	Access() { Tag::value = member; }
	static Access inst;
};
template<class Tag, auto member> Access<Tag, member> Access<Tag, member>::inst{};
struct Pres { inline static D3D11Presenter ProxyD3D11Device9::*value{}; };
struct Swap { inline static IDXGISwapChain *D3D11Presenter::*value{}; };
template struct Access<Pres, &ProxyD3D11Device9::m_presenter>;
template struct Access<Swap, &D3D11Presenter::m_swapChain>;
struct Exec { inline static D3D11Executor D3D11Presenter::*value{}; };
template struct Access<Exec, &D3D11Presenter::m_exec>;

namespace {
constexpr int kW = 320, kH = 240, kG = 16, kN = kG * kG;
constexpr float kNearZ = 0.1f, kFarZ = 100.0f, kViewZ = 5.0f;
struct Cell { uint32_t c; bool rt; };
struct Img { Cell p[kN]; };
struct Dep { float z[kN]; };
struct Oracle { uint32_t id; bool valid; Img img; std::string ops; };
struct Stats { uint32_t pics, sims, reps, torn, bad, rtBad, rtNext, unknown; };

SRWLOCK g_lock = SRWLOCK_INIT;
Oracle g_or[64];
Stats g_st{};
int g_shown = 0, g_shownRt = 0;
uint32_t g_lastId = 0u;
HWND g_wnd = nullptr;
D3DMATRIX g_view{}, g_proj{};
uint32_t g_seed = 1u;
ID3D11Texture2D *g_stage = nullptr;

uint32_t Rnd(uint32_t n)
{
	g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5;
	return n ? g_seed % n : 0u;
}
uint32_t Colour() { return 0xFF000000u | (Rnd(60u) * 4u + 8u) << 16 | (Rnd(60u) * 4u + 8u) << 8 | (Rnd(60u) * 4u + 8u); }
uint32_t IdColour(uint32_t id) { return 0xFF000000u | ((id & 63u) << 2) << 16 | (((id >> 6) & 63u) << 2) << 8 | (((id >> 12) & 63u) << 2); }
uint32_t ColourId(uint32_t c)
{
	return (((c >> 16 & 255u) + 1u) >> 2) | (((c >> 8 & 255u) + 1u) >> 2) << 6 | (((c & 255u) + 1u) >> 2) << 12;
}
bool Same(uint32_t a, uint32_t b)
{
	for (int s = 0; s < 24; s += 8) {
		const int d = static_cast<int>(a >> s & 255u) - static_cast<int>(b >> s & 255u);
		if (d > 2 || d < -2) return false;
	}
	return true;
}

void CheckPicture(const uint32_t *got)
{
	AcquireSRWLockExclusive(&g_lock);
	++g_st.pics;
	const uint32_t a = ColourId(got[0]), b = ColourId(got[1]);
	const Oracle *o = &g_or[a & 63u];
	if (!o->valid || o->id != a) o = &g_or[b & 63u];
	if (!o->valid || (o->id != a && o->id != b)) {
		++g_st.unknown;
		if (g_shown < 4) { ++g_shown; std::printf("  UNKNOWN picture %08X %08X last=%u\n", got[0], got[1], g_lastId); }
		ReleaseSRWLockExclusive(&g_lock);
		return;
	}
	const bool rep = o->id == g_lastId;
	g_lastId = o->id;
	++(rep ? g_st.reps : g_st.sims);
	const Oracle *n = &g_or[(o->id + 1u) & 63u];
	const bool hasNext = n->valid && n->id == o->id + 1u;
	int plain = 0, fromRt = 0, next = 0;
	char map[kN + kG + 1];
	int m = 0;
	for (int i = 0; i < kN; ++i) {
		const bool ok = Same(got[i], o->img.p[i].c);
		char ch = '.';
		if (!ok) {
			if (!o->img.p[i].rt) { ++plain; ch = 'x'; }
			else { ++fromRt; ch = 'r'; }
			if (hasNext && Same(got[i], n->img.p[i].c)) { ++next; ch = static_cast<char>(ch - 32); }
		}
		map[m++] = ch;
		if (i % kG == kG - 1) map[m++] = '\n';
	}
	map[m] = 0;
	if (a != b) ++g_st.torn;
	if (plain) ++g_st.bad;
	else if (fromRt) ++g_st.rtBad;
	if (next) ++g_st.rtNext;
	if ((plain && g_shown < 4) || (!plain && fromRt && g_shownRt < 2)) {
		++(plain ? g_shown : g_shownRt);
		std::printf("  BAD %s id=%u a=%u b=%u cells=%d rt=%d next=%d\n  ops=%s\n%s", rep ? "repeat" : "game", o->id, a, b,
		            plain, fromRt, next, o->ops.c_str(), map);
	}
	ReleaseSRWLockExclusive(&g_lock);
}

using PresentFn = HRESULT(STDMETHODCALLTYPE *)(IDXGISwapChain *, UINT, UINT);
PresentFn g_realPresent = nullptr; // called too when the second argument asks for it

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain *sc, UINT sync, UINT flags)
{
	if (flags & DXGI_PRESENT_TEST) return S_OK;
	ID3D11Texture2D *bb = nullptr;
	if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&bb)))) return S_OK;
	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	bb->GetDevice(&dev);
	dev->GetImmediateContext(&ctx);
	if (!g_stage) {
		D3D11_TEXTURE2D_DESC td{};
		bb->GetDesc(&td);
		td.Usage = D3D11_USAGE_STAGING;
		td.BindFlags = td.MiscFlags = 0u;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		dev->CreateTexture2D(&td, nullptr, &g_stage);
	}
	D3D11_MAPPED_SUBRESOURCE map{};
	if (g_stage) {
		ctx->CopyResource(g_stage, bb);
		if (SUCCEEDED(ctx->Map(g_stage, 0, D3D11_MAP_READ, 0, &map))) {
			uint32_t got[kN];
			for (int i = 0; i < kN; ++i) {
				const int x = (i % kG) * (kW / kG) + kW / kG / 2, y = (i / kG) * (kH / kG) + kH / kG / 2;
				got[i] = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(map.pData) + y * map.RowPitch)[x];
			}
			ctx->Unmap(g_stage, 0);
			CheckPicture(got);
		}
	}
	ctx->Release();
	dev->Release();
	bb->Release();
	if (g_realPresent) return g_realPresent(sc, sync, flags);
	Sleep(1);
	return S_OK;
}

HWND WINAPI FakeForeground() { return g_wnd; }
BOOL WINAPI FakeVisible(HWND) { return TRUE; }
bool PatchImport(const char *name, void *fn)
{
	auto *base = reinterpret_cast<uint8_t *>(GetModuleHandleW(nullptr));
	auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	void *want = reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("user32.dll"), name));
	for (auto *imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); imp->Name; ++imp) {
		for (auto **slot = reinterpret_cast<void **>(base + imp->FirstThunk); *slot; ++slot) {
			if (*slot != want) continue;
			DWORD old = 0;
			VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old);
			*slot = fn;
			VirtualProtect(slot, sizeof(void *), old, &old);
			return true;
		}
	}
	return false;
}

struct V { float x, y, z; DWORD c; float u, v; };
struct T { float x, y, z, w; DWORD c; float u, v; };
constexpr DWORD kFvf3d = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, kFvfHud = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
struct Quad { int x0, y0, x1, y1; float d; uint32_t c; bool valid; };
constexpr int kSlots = 16, kVbs = 9;
constexpr int kPlates = 4;
struct Mode { const char *name; bool preRead, midRead, mask, ownPass; int uploads; bool texts; int ring; int hud, wait; bool maskZ; int grab, open; };
// grab: copies of the main picture, drawn from later. open: 0 clears colour and depth, 1 depth and an opaque sky,
// 2 depth only, so that the last picture shows through.
// uploads: 1 dynamic buffers, 2 static ones, 3 both. ring: the length of a ring like the one RenderWare draws from.

struct Game {
	IDirect3DDevice9 *dev = nullptr;
	IDirect3DSurface9 *mainRt = nullptr, *mainDs = nullptr, *rt[3]{}, *ds[2]{}, *sys[2]{};
	IDirect3DTexture9 *tex[3]{}, *plate[kPlates]{}, *grab = nullptr;
	IDirect3DSurface9 *grabRt = nullptr;
	Img grabImg{};
	bool grabReady = false, useGrab = false;
	ProxyD3D11Device9 *proxy = nullptr;
	Img plateImg[kPlates]{};
	bool plateReady[kPlates]{};
	uint32_t copies = 0u, refused = 0u;
	static constexpr int kRingMax = 64;
	IDirect3DVertexBuffer9 *ring3d = nullptr, *ringHud = nullptr;
	int ringLen = 0, pos3d = 0, posHud = 0;
	bool ringOnly = false;
	IDirect3DVertexBuffer9 *vb[kVbs]{};
	IDirect3DIndexBuffer9 *ib = nullptr;
	Quad q[kVbs][kSlots]{};
	int used[kVbs]{};
	Img main{}, off[3]{};
	Dep mainD{}, offD[2]{};
	int cur = -1;
	bool offReady[3]{};
	uint32_t id = 0u, readBad = 0u, reads = 0u;
	std::string ops;

	static bool Dynamic(int b) { return b < 4; }
	Img &Target() { return cur < 0 ? main : off[cur]; }
	Dep &Depth() { return cur < 0 || cur == 2 ? mainD : offD[cur]; }
	void Note(const char *f, int a, int b = 0) { char t[24]; std::snprintf(t, sizeof(t), f, a, b); ops += t; }

	bool Init()
	{
		if (FAILED(dev->CreateTexture(kW, kH, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &grab, nullptr)) ||
		    FAILED(grab->GetSurfaceLevel(0, &grabRt))) return false;
		if (FAILED(dev->GetRenderTarget(0, &mainRt)) || FAILED(dev->GetDepthStencilSurface(&mainDs))) return false;
		const UINT w[3] = { 512u, 256u, kW }, h[3] = { 512u, 256u, kH };
		for (int i = 0; i < 3; ++i) {
			if (FAILED(dev->CreateTexture(w[i], h[i], 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &tex[i], nullptr)) ||
			    FAILED(tex[i]->GetSurfaceLevel(0, &rt[i]))) return false;
		}
		for (auto &p : plate)
			if (FAILED(dev->CreateTexture(512, 512, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &p, nullptr))) return false;
		for (int i = 0; i < 2; ++i) {
			if (FAILED(dev->CreateDepthStencilSurface(w[i], h[i], D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &ds[i], nullptr)) ||
			    FAILED(dev->CreateOffscreenPlainSurface(w[i], h[i], D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys[i], nullptr))) return false;
		}
		for (int b = 0; b < kVbs; ++b) {
			const DWORD usage = Dynamic(b) ? D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY : D3DUSAGE_WRITEONLY;
			if (FAILED(dev->CreateVertexBuffer(kSlots * 4 * sizeof(V), usage, kFvf3d, b < 7 ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED, &vb[b], nullptr)))
				return false;
		}
		if (FAILED(dev->CreateVertexBuffer(kRingMax * 4 * sizeof(V), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &ring3d, nullptr)) ||
		    FAILED(dev->CreateVertexBuffer(kRingMax * 4 * sizeof(T), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &ringHud, nullptr)))
			return false;
		if (FAILED(dev->CreateIndexBuffer(12, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib, nullptr))) return false;
		void *p = nullptr;
		if (FAILED(ib->Lock(0, 0, &p, 0))) return false;
		const uint16_t idx[6] = { 0, 1, 2, 2, 1, 3 };
		memcpy(p, idx, sizeof(idx));
		ib->Unlock();
		dev->SetIndices(ib);
		dev->SetRenderState(D3DRS_LIGHTING, FALSE);
		dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
		dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
		dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
		dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
		dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
		dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
		dev->SetTransform(D3DTS_VIEW, &g_view);
		dev->SetTransform(D3DTS_PROJECTION, &g_proj);
		for (int b = 0; b < kVbs; ++b) Fill(b);
		return true;
	}
	static Quad NewQuad(bool big)
	{
		Quad r{};
		r.x0 = static_cast<int>(Rnd(14u)); r.x1 = r.x0 + 1 + static_cast<int>(Rnd(static_cast<uint32_t>(big ? kG - r.x0 : 5)));
		r.y0 = 1 + static_cast<int>(Rnd(13u)); r.y1 = r.y0 + 1 + static_cast<int>(Rnd(static_cast<uint32_t>(big ? kG - r.y0 : 5)));
		if (r.x1 > kG) r.x1 = kG;
		if (r.y1 > kG) r.y1 = kG;
		r.d = 10.0f + static_cast<float>(Rnd(30000u)) * 0.001f;
		r.c = Colour();
		r.valid = true;
		return r;
	}
	static void Put(V *v, const Quad &r)
	{
		for (int i = 0; i < 4; ++i) {
			const int cx = i & 1 ? r.x1 : r.x0, cy = i & 2 ? r.y1 : r.y0;
			const float fx = static_cast<float>(cx) / kG, fy = static_cast<float>(cy) / kG;
			v[i] = { (fx * 2.0f - 1.0f) * r.d, (1.0f - fy * 2.0f) * r.d, r.d - kViewZ, r.c, fx, fy };
		}
	}
	void Fill(int b)
	{
		void *p = nullptr;
		if (Dynamic(b)) {
			const int add = 1 + static_cast<int>(Rnd(4u));
			const bool fresh = used[b] + add > kSlots || Rnd(3u) == 0u;
			if (fresh) { used[b] = 0; for (auto &s : q[b]) s.valid = false; }
			if (FAILED(vb[b]->Lock(static_cast<UINT>(used[b] * 4 * sizeof(V)), static_cast<UINT>(add * 4 * sizeof(V)), &p,
			                       fresh ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE))) return;
			for (int i = 0; i < add; ++i) { q[b][used[b] + i] = NewQuad(false); Put(static_cast<V *>(p) + i * 4, q[b][used[b] + i]); }
			used[b] += add;
			Note(fresh ? "U%d! " : "U%d+ ", b);
		} else {
			const bool all = !q[b][0].valid || Rnd(2u) == 0u;
			const int first = all ? 0 : static_cast<int>(Rnd(kSlots)), cnt = all ? kSlots : 1;
			if (FAILED(vb[b]->Lock(static_cast<UINT>(first * 4 * sizeof(V)), static_cast<UINT>(cnt * 4 * sizeof(V)), &p, 0))) return;
			for (int i = 0; i < cnt; ++i) { q[b][first + i] = NewQuad(b == 8); Put(static_cast<V *>(p) + i * 4, q[b][first + i]); }
			used[b] = kSlots;
			Note("U%d= ", b);
		}
		vb[b]->Unlock();
	}
	void Paint(const Quad &r, int sx, int sy, bool zen, bool zw, const Img *src, uint32_t flat, bool useFlat)
	{
		Img &t = Target();
		Dep &z = Depth();
		for (int y = r.y0 + sy; y < r.y1 + sy; ++y) for (int x = r.x0 + sx; x < r.x1 + sx; ++x) {
			if (x < 0 || y < 0 || x >= kG || y >= kG) continue;
			const int i = y * kG + x;
			if (zen && r.d > z.z[i]) continue;
			if (src) t.p[i] = { src->p[(y - sy) * kG + x - sx].c, src != &grabImg };
			else t.p[i] = { useFlat ? flat : r.c, false };
			if (zen && zw) z.z[i] = r.d;
		}
	}
	void Bind(int k)
	{
		cur = k;
		dev->SetRenderTarget(0, k < 0 ? mainRt : rt[k]);
		dev->SetDepthStencilSurface(k < 0 || k == 2 ? mainDs : ds[k]);
	}
	void Clear(bool colour, bool depth)
	{
		const uint32_t c = Colour();
		dev->Clear(0, nullptr, (colour ? D3DCLEAR_TARGET : 0u) | (depth ? D3DCLEAR_ZBUFFER : 0u), c, 1.0f, 0);
		if (colour) for (auto &p : Target().p) p = { c, false };
		if (depth) for (auto &z : Depth().z) z = 1.0e9f;
	}
	const Img *PickSource(uint32_t &flat, bool texOk)
	{
		int src = -1;
		const uint32_t k = Rnd(10u);
		if (texOk && k < 2u) { const int s = static_cast<int>(Rnd(3u)); if (s != cur && offReady[s]) src = s; }
		int pl = -1;
		if (texOk && k >= 2u && k < 4u) { const int s = static_cast<int>(Rnd(kPlates)); if (plateReady[s]) pl = s; }
		if (texOk && useGrab && grabReady && k == 4u) {
			dev->SetTexture(0, grab);
			flat = 0u;
			dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
			return &grabImg;
		}
		dev->SetTexture(0, src >= 0 ? tex[src] : (pl >= 0 ? plate[pl] : nullptr));
		flat = 0u;
		if (src < 0 && pl < 0 && k > 6u) { flat = Colour(); dev->SetRenderState(D3DRS_TEXTUREFACTOR, flat); }
		dev->SetTextureStageState(0, D3DTSS_COLORARG1, static_cast<DWORD>(src >= 0 || pl >= 0 ? D3DTA_TEXTURE : (flat ? D3DTA_TFACTOR : D3DTA_DIFFUSE)));
		return src >= 0 ? &off[src] : (pl >= 0 ? &plateImg[pl] : nullptr);
	}
	int RingPut(IDirect3DVertexBuffer9 *b, int &pos, const void *data, UINT quad, char mark)
	{
		const bool wrap = pos >= ringLen;
		if (wrap) { pos = 0; char t[4] = { mark, '!', ' ', 0 }; ops += t; }
		void *p = nullptr;
		if (FAILED(b->Lock(static_cast<UINT>(pos) * quad, quad, &p, wrap ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE))) return -1;
		memcpy(p, data, quad);
		b->Unlock();
		return pos++;
	}
	void Draw3d(bool zw)
	{
		uint32_t flat = 0u;
		const Img *const src = PickSource(flat, true);
		dev->SetRenderState(D3DRS_ZENABLE, TRUE);
		dev->SetRenderState(D3DRS_ZWRITEENABLE, zw);
		dev->SetFVF(kFvf3d);
		const int b = ringOnly ? kVbs : static_cast<int>(Rnd(kVbs + 1));
		Quad r{};
		int s = 0;
		if (b == kVbs) r = NewQuad(false);
		else { if (!used[b]) return; s = static_cast<int>(Rnd(static_cast<uint32_t>(used[b]))); r = q[b][s]; }
		if (!r.valid) return;
		const int sx = static_cast<int>(Rnd(5u)) - 2, sy = r.y0 > 2 ? static_cast<int>(Rnd(3u)) - 1 : 0;
		D3DMATRIX w{};
		w._11 = w._22 = w._33 = w._44 = 1.0f;
		w._41 = static_cast<float>(sx) * 2.0f / kG * r.d;
		w._42 = static_cast<float>(-sy) * 2.0f / kG * r.d;
		dev->SetTransform(D3DTS_WORLD, &w);
		if (b == kVbs) {
			V v[4];
			Put(v, r);
			if (ringLen) {
				const int at = RingPut(ring3d, pos3d, v, 4 * sizeof(V), 'r');
				if (at < 0) return;
				dev->SetStreamSource(0, ring3d, 0, sizeof(V));
				if (Rnd(2u)) dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, static_cast<UINT>(at * 4), 2);
				else { dev->SetIndices(ib); dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, at * 4, 0, 4, 0, 2); }
			} else dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(V));
		} else {
			dev->SetStreamSource(0, vb[b], 0, sizeof(V));
			if (Rnd(2u)) dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, static_cast<UINT>(s * 4), 2);
			else { dev->SetIndices(ib); dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, s * 4, 0, 4, 0, 2); }
		}
		Paint(r, sx, sy, true, zw, src, flat, flat != 0u);
	}
	void DrawHud(const Quad &r, bool mark)
	{
		uint32_t flat = 0u;
		const Img *const src = PickSource(flat, !mark);
		if (mark) { flat = 0u; dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE); }
		dev->SetRenderState(D3DRS_ZENABLE, FALSE);
		dev->SetFVF(kFvfHud);
		T v[4];
		for (int i = 0; i < 4; ++i) {
			const int cx = i & 1 ? r.x1 : r.x0, cy = i & 2 ? r.y1 : r.y0;
			v[i] = { static_cast<float>(cx * kW / kG), static_cast<float>(cy * kH / kG), 0.5f, 1.0f, r.c,
			         static_cast<float>(cx) / kG, static_cast<float>(cy) / kG };
		}
		if (ringLen) {
			const int at = RingPut(ringHud, posHud, v, 4 * sizeof(T), 'h');
			if (at < 0) return;
			dev->SetStreamSource(0, ringHud, 0, sizeof(T));
			dev->DrawPrimitive(D3DPT_TRIANGLESTRIP, static_cast<UINT>(at * 4), 2);
		} else dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(T));
		Paint(r, 0, 0, false, false, src, flat, flat != 0u);
	}
	void Mark(int x) { DrawHud({ x, 0, x + 1, 1, 0.0f, IdColour(id), true }, true); }
	static int PickVb(int uploads)
	{
		return uploads == 1 ? static_cast<int>(Rnd(4u)) : (uploads == 2 ? 4 + static_cast<int>(Rnd(kVbs - 4)) : static_cast<int>(Rnd(kVbs)));
	}
	void Many(int n, bool zw, int uploads)
	{
		for (int i = 0; i < n; ++i) {
			if (uploads && Rnd(4u) == 0u) Fill(PickVb(uploads));
			Draw3d(zw);
		}
	}
	void Read(int k)
	{
		++reads;
		Note("R%d ", k);
		if (FAILED(dev->GetRenderTargetData(rt[k], sys[k]))) { ++readBad; return; }
		D3DLOCKED_RECT lr{};
		if (FAILED(sys[k]->LockRect(&lr, nullptr, D3DLOCK_READONLY))) { ++readBad; return; }
		const int c = k ? 16 : 32;
		int bad = 0;
		for (int i = 0; i < kN; ++i) {
			const uint32_t g = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(lr.pBits) + ((i / kG) * c + c / 2) * lr.Pitch)[(i % kG) * c + c / 2];
			bad += !Same(g, off[k].p[i].c);
		}
		sys[k]->UnlockRect();
		if (bad && readBad++ < 4u) std::printf("  READ id=%u target=%d wrong cells=%d ops=%s\n", id, k, bad, ops.c_str());
	}
	void Texts()
	{
		for (uint32_t i = 1u + Rnd(4u); i; --i) {
			Pass(0, false, 0);
			const int p = static_cast<int>(Rnd(kPlates));
			if (proxy->CopyTargetToTexture(static_cast<D11Texture9 *>(tex[0]), static_cast<D11Texture9 *>(plate[p]))) {
				plateImg[p] = off[0];
				plateReady[p] = true;
				++copies;
				Note("T%d ", p);
			} else ++refused;
		}
	}
	bool maskZ = false;
	void Grab()
	{
		Note("S%d ", 0);
		dev->SetTexture(0, nullptr);
		dev->StretchRect(mainRt, nullptr, grabRt, nullptr, D3DTEXF_NONE);
		grabImg   = main;
		grabReady = true;
	}
	void Pass(int k, bool read, int uploads)
	{
		Bind(k);
		Note(k == 2 ? "M%d " : "P%d ", k);
		if (!offReady[k] || Rnd(5u)) Clear(true, k != 2);
		offReady[k] = true;
		Many(1 + static_cast<int>(Rnd(4u)), Rnd(2u) != 0u && (k != 2 || maskZ), uploads);
		if (read) Read(k);
	}
	void Frame(const Mode &m)
	{
		++id;
		ops.clear();
		maskZ = m.maskZ;
		if (m.wait) Sleep(static_cast<DWORD>(m.wait));
		if (ringLen != m.ring) { ringLen = m.ring; pos3d = posHud = kRingMax; }
		ringOnly = m.ring != 0 && m.uploads == 0;
		const auto rest = [] { if (Rnd(3u) == 0u) Sleep(Rnd(4u)); };
		dev->BeginScene();
		if (m.uploads) for (uint32_t i = Rnd(4u); i; --i) Fill(PickVb(m.uploads));
		if (m.ownPass) for (uint32_t i = Rnd(3u); i; --i) { Pass(static_cast<int>(Rnd(2u)), m.preRead && Rnd(3u), m.uploads); rest(); }
		if (m.texts && Rnd(3u) == 0u) Texts();
		Bind(-1);
		Note("C%d ", 0);
		useGrab = m.grab != 0;
		grabReady = false;
		Clear(m.open == 0, true);
		if (m.open == 1) DrawHud({ 0, 0, kG, kG, 0.0f, Colour(), true }, true);
		Mark(0);
		Many(3 + static_cast<int>(Rnd(6u)), true, m.uploads);
		rest();
		for (uint32_t i = Rnd(3u); i; --i) {
			if (m.mask && Rnd(2u)) { Pass(2, false, m.uploads); Bind(-1); }
			Note("w%d ", static_cast<int>(i));
			Many(2 + static_cast<int>(Rnd(4u)), Rnd(3u) != 0u, m.uploads);
			if (m.ownPass && Rnd(3u) == 0u) { Pass(static_cast<int>(Rnd(2u)), m.midRead && Rnd(2u), m.uploads); Bind(-1); }
			if (m.texts && Rnd(6u) == 0u) { Texts(); Bind(-1); }
			if (m.grab && Rnd(static_cast<uint32_t>(m.grab)) == 0u) Grab();
			rest();
		}
		if (m.grab) { Grab(); for (uint32_t i = 1u + Rnd(3u); i; --i) DrawHud(NewQuad(false), false); }
		Note("H%d ", 0);
		for (uint32_t i = 1u + Rnd(4u) + (m.hud && Rnd(4u) ? Rnd(static_cast<uint32_t>(m.hud)) : 0u); i; --i) DrawHud(NewQuad(false), false);
		Mark(1);
		dev->EndScene();
		AcquireSRWLockExclusive(&g_lock);
		Oracle &o = g_or[id & 63u];
		o.id = id; o.img = main; o.ops = ops; o.valid = true;
		ReleaseSRWLockExclusive(&g_lock);
		dev->Present(nullptr, nullptr, nullptr, nullptr);
	}
};
} // namespace

int main(int argc, char **argv)
{
	const DWORD perMode = argc > 1 ? static_cast<DWORD>(atoi(argv[1])) : 5000u;
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	timeBeginPeriod(1);
	g_view._11 = g_view._22 = g_view._33 = g_view._44 = 1.0f;
	g_view._43 = kViewZ;
	g_proj._11 = g_proj._22 = 1.0f;
	g_proj._33 = kFarZ / (kFarZ - kNearZ);
	g_proj._43 = -kNearZ * g_proj._33;
	g_proj._34 = 1.0f;
	g_wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, kW, kH, nullptr, nullptr, nullptr, nullptr);
	if (!g_wnd) return 2;
	std::printf("foreground=%d visible=%d level=%u\n", PatchImport("GetForegroundWindow", reinterpret_cast<void *>(&FakeForeground)),
	            PatchImport("IsWindowVisible", reinterpret_cast<void *>(&FakeVisible)), static_cast<unsigned>(mc::SentinelLevel()));
	mc::g_cfg.borderless = false;
	mc::g_cfg.exclusiveFullscreen = false;
	mc::g_cfg.hudEnabled = false;
	mc::g_cfg.cameraInterp = true;
	mc::g_cfg.decoupledTick = true;
	mc::g_cfg.simHz = 60u;
	mc::SetMaxFps(0, false);
	D3DPRESENT_PARAMETERS pp{};
	pp.hDeviceWindow = g_wnd;
	pp.Windowed = TRUE;
	pp.BackBufferWidth = kW;
	pp.BackBufferHeight = kH;
	pp.BackBufferFormat = D3DFMT_X8R8G8B8;
	pp.BackBufferCount = 1u;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
	pp.EnableAutoDepthStencil = TRUE;
	pp.AutoDepthStencilFormat = D3DFMT_D24S8;
	auto *dev = new ProxyD3D11Device9(nullptr, g_wnd, pp, 0, D3DDEVTYPE_HAL, 0);
	if (!dev->Initialize(pp)) { std::printf("Initialize failed\n"); return 2; }
	auto &pres = dev->*Pres::value;
	IDXGISwapChain *sc = pres.*Swap::value;
	if (!sc) return 2;
	void **vt = *reinterpret_cast<void ***>(sc);
	DWORD old = 0;
	VirtualProtect(vt + 8, sizeof(void *), PAGE_READWRITE, &old);
	if (argc > 2) g_realPresent = reinterpret_cast<PresentFn>(vt[8]);
	vt[8] = reinterpret_cast<void *>(&HookPresent);
	pres.SetLiveViewProvider([](D3DMATRIX &v, float &alpha, float &scale, float &yaw, int64_t, uint64_t) {
		v = g_view; alpha = 1.0f; scale = 1.0f; yaw = 0.0f;
		return true;
	});
	static Game g;
	g.dev = dev;
	g.proxy = dev;
	if (!g.Init()) { std::printf("resources failed\n"); return 2; }
	const Mode modes[] = {
		{ "static fill", false, false, false, false, 2, false, 0, 0, 14, false, 0, 0 },
		{ "dynamic fill", false, false, false, false, 1, false, 0, 0, 14, false, 0, 0 },
		{ "ring", false, false, false, false, 0, false, 40, 0, 16, false, 0, 0 },
		{ "ring+hud", false, false, false, false, 0, false, 60, 40, 16, false, 0, 0 },
		{ "mask", false, false, true, false, 0, false, 40, 0, 16, false, 0, 0 },
		{ "grab", false, false, false, false, 0, false, 40, 0, 16, false, 2, 0 },
		{ "grab+sky+hud", false, false, false, false, 0, false, 60, 40, 16, false, 2, 1 },
		{ "texts", false, false, false, false, 0, true, 40, 0, 16, false, 0, 0 },
		{ "pass", false, false, false, true, 0, false, 40, 0, 16, false, 0, 0 },
		{ "grab+texts+hud", false, false, true, false, 0, true, 60, 40, 16, false, 2, 0 },
		{ "grab+read", true, false, false, true, 0, false, 40, 0, 12, false, 2, 0 },
		{ "grab+read any", true, true, true, true, 0, true, 60, 40, 12, false, 2, 0 },
		{ "all+fill", true, true, true, true, 3, true, 60, 40, 12, false, 2, 0 },
	};
	uint32_t total = 0u;
	for (const Mode &m : modes) {
		AcquireSRWLockExclusive(&g_lock);
		g_st = {};
		g_shown = g_shownRt = 0;
		ReleaseSRWLockExclusive(&g_lock);
		g.reads = g.readBad = g.copies = g.refused = 0u;
		std::printf("== %s\n", m.name);
		const DWORD t0 = GetTickCount();
		uint32_t frames = 0u;
		while (GetTickCount() - t0 < perMode) { g.Frame(m); ++frames; }
		AcquireSRWLockExclusive(&g_lock);
		ReplayDiagStats rd{};
		(pres.*Exec::value).GetLastReplayExecDiag(rd);
		std::printf("%-16s dBb=%u cl=%u hudCached=%u calls=%u frames=%u pics=%u game=%u repeats=%u torn=%u BAD=%u rtBad=%u next=%u unknown=%u reads=%u readBad=%u copies=%u refused=%u\n", m.name, rd.directToBb, rd.clActive, rd.hudCached, rd.repDrawCalls, frames,
		            g_st.pics, g_st.sims, g_st.reps, g_st.torn, g_st.bad, g_st.rtBad, g_st.rtNext, g_st.unknown, g.reads, g.readBad, g.copies, g.refused);
		total += g_st.bad + g_st.torn + g_st.unknown + g.readBad;
		ReleaseSRWLockExclusive(&g_lock);
	}
	std::printf("frame_oracle problems=%u\n", total);
	std::fflush(stdout);
	TerminateProcess(GetCurrentProcess(), 1u);
	return 1;
}
