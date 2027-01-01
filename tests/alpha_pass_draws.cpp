// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Draws parts of a car in the two passes of the game: with a call that is never judged, with textures written a second
// time, which makes their alpha unknown, and with known ones. The pictures have to be the same, the last with fewer draws.
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>
#include <wrl/client.h>
#include "core/config.h"
#include "gfx/d3d11_device9.h"

using namespace mc::gfx;
using Microsoft::WRL::ComPtr;
using FrameDrawStats = ProxyD3D11Device9::FrameDrawStats;

static int failures;
static void Check(bool ok, const char *msg)
{
	if (ok) return;
	++failures;
	std::printf("FAILED: %s\n", msg);
}

template<auto member> struct StatsAccess {
	friend const FrameDrawStats &CurStats(const ProxyD3D11Device9 &dev) { return dev.*member; }
};
const FrameDrawStats &CurStats(const ProxyD3D11Device9 &);
template struct StatsAccess<&ProxyD3D11Device9::m_curStats>;

static constexpr int   kSize = 128, kColumns = 8, kTex = 16;
static constexpr DWORD kFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
struct Vertex { float x, y, z, nx, ny, nz, u, v; };
enum class Kind { Solid, Glass, Cutout, Soft };

// One level of 16x16: the alpha of a block depends on the kind, the colour on its place.
static std::vector<uint8_t> Texels(D3DFORMAT format, Kind kind)
{
	std::vector<uint8_t> out;
	const auto alphaOf = [&](int bx, int by) -> uint8_t {
		switch (kind) {
		case Kind::Solid: return 255u;
		case Kind::Glass: return 85u;                                          // always below 128
		case Kind::Soft: return static_cast<uint8_t>((bx + by) % 2 ? 153u : 255u); // never below
		default: return static_cast<uint8_t>((bx + by) % 2 ? 0u : 255u);
		}
	};
	if (format == D3DFMT_A8R8G8B8) {
		for (int y = 0; y < kTex; ++y)
			for (int x = 0; x < kTex; ++x) {
				const uint8_t texel[4] = { static_cast<uint8_t>(x * 15), static_cast<uint8_t>(y * 15), 200u, alphaOf(x / 4, y / 4) };
				out.insert(out.end(), texel, texel + 4);
			}
		return out;
	}
	for (int by = 0; by < kTex / 4; ++by)
		for (int bx = 0; bx < kTex / 4; ++bx) {
			const uint8_t a = alphaOf(bx, by);
			if (format == D3DFMT_DXT3) out.insert(out.end(), 8u, static_cast<uint8_t>((a / 17u) * 17u));
			if (format == D3DFMT_DXT5) { const uint8_t block[8] = { a, a, 0u, 0u, 0u, 0u, 0u, 0u }; out.insert(out.end(), block, block + 8); }
			const uint16_t c0 = static_cast<uint16_t>(0x8000u | bx << 8 | by << 3), c1 = static_cast<uint16_t>(0x0010u | bx << 5);
			const bool     hole = format == D3DFMT_DXT1 && a == 0u; // the smaller colour first, and only code 3
			const uint16_t first = hole ? c1 : c0, second = hole ? c0 : c1;
			const uint8_t  code = hole ? 0xFFu : 0x1Bu;
			const uint8_t  colour[8] = { static_cast<uint8_t>(first), static_cast<uint8_t>(first >> 8), static_cast<uint8_t>(second), static_cast<uint8_t>(second >> 8), code, code, code, code };
			out.insert(out.end(), colour, colour + 8);
		}
	return out;
}

struct Part {
	D3DFORMAT format;
	Kind      kind;
	float     material; // alpha
};
// A column of the picture for each.
static constexpr Part kParts[kColumns] = {
	{ D3DFMT_DXT1, Kind::Solid, 1.0f },  { D3DFMT_DXT1, Kind::Cutout, 1.0f }, { D3DFMT_DXT5, Kind::Solid, 1.0f }, { D3DFMT_DXT1, Kind::Solid, 90.0f / 255.0f },
	{ D3DFMT_DXT3, Kind::Glass, 1.0f },  { D3DFMT_DXT5, Kind::Cutout, 1.0f }, { D3DFMT_A8R8G8B8, Kind::Soft, 1.0f }, { D3DFMT_DXT3, Kind::Solid, 128.0f / 255.0f },
};

struct Scene {
	IDirect3DDevice9              *dev = nullptr;
	ComPtr<IDirect3DVertexBuffer9> vb;
	ComPtr<IDirect3DIndexBuffer9>  ib;
	ComPtr<IDirect3DSurface9>      main, cpu;
	ComPtr<IDirect3DTexture9>      known[kColumns], unknown[kColumns];
	std::vector<Vertex>            corners;
	bool                           judged = true;

	static bool Fill(IDirect3DTexture9 *tex, const std::vector<uint8_t> &data)
	{
		D3DLOCKED_RECT lr{};
		if (FAILED(tex->LockRect(0, &lr, nullptr, 0))) return false;
		memcpy(lr.pBits, data.data(), data.size());
		return SUCCEEDED(tex->UnlockRect(0));
	}
	bool Create()
	{
		if (FAILED(dev->CreateVertexBuffer(kColumns * 8 * sizeof(Vertex), 0, kFvf, D3DPOOL_MANAGED, &vb, nullptr)) ||
		    FAILED(dev->CreateIndexBuffer(6 * sizeof(WORD), 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib, nullptr)) || FAILED(dev->GetRenderTarget(0, &main)) ||
		    FAILED(dev->CreateOffscreenPlainSurface(kSize, kSize, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &cpu, nullptr))) return false;
		void *p = nullptr;
		if (FAILED(vb->Lock(0, 0, &p, 0))) return false;
		corners.resize(static_cast<size_t>(kColumns * 8));
		Vertex *v = corners.data();
		for (int pass = 0; pass < 2; ++pass) // the parts, and behind them a wall that comes last
			for (int c = 0; c < kColumns; ++c) {
				const float x0 = -1.0f + 2.0f * static_cast<float>(c) / kColumns, x1 = x0 + 2.0f / kColumns, z = pass ? 0.8f : 0.4f, top = pass ? 0.5f : 1.0f;
				*v++ = { x0, top, z, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f };
				*v++ = { x1, top, z, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f };
				*v++ = { x0, -1.0f, z, 0.0f, 0.0f, -1.0f, 0.0f, 4.0f };
				*v++ = { x1, -1.0f, z, 0.0f, 0.0f, -1.0f, 1.0f, 4.0f };
			}
		memcpy(p, corners.data(), corners.size() * sizeof(Vertex));
		vb->Unlock();
		if (FAILED(ib->Lock(0, 0, &p, 0))) return false;
		const WORD order[6] = { 0, 1, 2, 2, 1, 3 };
		memcpy(p, order, sizeof(order));
		ib->Unlock();
		for (int c = 0; c < kColumns; ++c) {
			const std::vector<uint8_t> data = Texels(kParts[c].format, kParts[c].kind);
			for (auto *set : { known, unknown })
				if (FAILED(dev->CreateTexture(kTex, kTex, 1, 0, kParts[c].format, D3DPOOL_MANAGED, &set[c], nullptr)) || !Fill(set[c].Get(), data)) return false;
			if (!Fill(unknown[c].Get(), data)) return false;
		}
		return true;
	}
	void Quad(int slot)
	{
		static const WORD order[6] = { 0, 1, 2, 2, 1, 3 };
		if (judged) { dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, slot * 4, 0, 4, 0, 2); return; }
		dev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, order, D3DFMT_INDEX16, &corners[static_cast<size_t>(slot * 4)], sizeof(Vertex));
		dev->SetStreamSource(0, vb.Get(), 0, sizeof(Vertex)); // the call has unbound both
		dev->SetIndices(ib.Get());
	}
	void Material(float alpha)
	{
		D3DMATERIAL9 m{};
		m.Diffuse = m.Ambient = { 1.0f, 1.0f, 1.0f, alpha };
		dev->SetMaterial(&m);
	}
	struct Counts { uint32_t drawn, empty, solid; };
	Counts Draw(ComPtr<IDirect3DTexture9> *textures, std::vector<DWORD> &picture)
	{
		const D3DMATRIX id{ { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } } };
		dev->BeginScene();
		dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF2040A0u, 1.0f, 0);
		for (auto t : { D3DTS_VIEW, D3DTS_PROJECTION, D3DTS_WORLD }) dev->SetTransform(t, &id);
		dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		dev->SetRenderState(D3DRS_ZENABLE, TRUE);
		dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		dev->SetRenderState(D3DRS_LIGHTING, TRUE);
		dev->SetRenderState(D3DRS_AMBIENT, 0xFFC0C0C0u);
		dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
		dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
		dev->SetRenderState(D3DRS_ALPHAREF, 128u);
		dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
		dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
		dev->SetFVF(kFvf);
		dev->SetStreamSource(0, vb.Get(), 0, sizeof(Vertex));
		dev->SetIndices(ib.Get());
		const FrameDrawStats before = CurStats(*static_cast<ProxyD3D11Device9 *>(dev));
		dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
		dev->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
		for (int c = 0; c < kColumns; ++c) {
			Material(kParts[c].material);
			dev->SetTexture(0, textures[c].Get());
			dev->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
			dev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
			Quad(c);
			dev->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_LESS);
			dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
			Quad(c);
		}
		const FrameDrawStats after = CurStats(*static_cast<ProxyD3D11Device9 *>(dev));
		dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
		dev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
		dev->SetTexture(0, nullptr);
		Material(1.0f);
		for (int c = 0; c < kColumns; ++c) Quad(kColumns + c);
		picture.clear();
		D3DLOCKED_RECT lr{};
		if (SUCCEEDED(dev->GetRenderTargetData(main.Get(), cpu.Get())) && SUCCEEDED(cpu->LockRect(&lr, nullptr, D3DLOCK_READONLY))) {
			for (int y = 0; y < kSize; ++y) {
				const auto *row = reinterpret_cast<const DWORD *>(static_cast<const uint8_t *>(lr.pBits) + lr.Pitch * y);
				picture.insert(picture.end(), row, row + kSize);
			}
			cpu->UnlockRect();
		}
		dev->EndScene();
		dev->Present(nullptr, nullptr, nullptr, nullptr);
		return { after.passthrough - before.passthrough, after.emptyPasses - before.emptyPasses, after.solidPasses - before.solidPasses };
	}
};

static int Channel(DWORD c, int k) { return static_cast<int>(c >> (k * 8) & 255u); }

static void Same(const std::vector<DWORD> &right, const std::vector<DWORD> &got, const char *what)
{
	if (right.size() != static_cast<size_t>(kSize * kSize) || got.size() != right.size()) { Check(false, "no picture"); return; }
	int worst[kColumns]{}, seen[kColumns]{};
	for (int i = 0; i < kSize * kSize; ++i) {
		const int c = i % kSize * kColumns / kSize;
		for (int k = 0; k < 3; ++k) {
			const int d = std::abs(Channel(right[static_cast<size_t>(i)], k) - Channel(got[static_cast<size_t>(i)], k));
			if (d > worst[c]) worst[c] = d;
		}
		if ((right[static_cast<size_t>(i)] & 0xFFFFFFu) != 0x2040A0u) ++seen[c];
	}
	for (int c = 0; c < kColumns; ++c) {
		if (worst[c] > 1 || seen[c] <= kSize * kSize / kColumns / 3) std::printf("  %s, part %d: differs by %d, %d pixels drawn\n", what, c, worst[c], seen[c]);
		Check(worst[c] <= 1, "the picture has changed");
		Check(seen[c] > kSize * kSize / kColumns / 3, "a part is missing");
	}
}

static void Compare(Scene &s)
{
	std::vector<DWORD> plain, all, fewer;
	s.judged = false;
	const Scene::Counts never = s.Draw(s.known, plain);
	s.judged = true;
	const Scene::Counts unknown = s.Draw(s.unknown, all), known = s.Draw(s.known, fewer);
	std::printf("unknown: %u drawn, %u empty, %u without a test; known: %u drawn, %u empty, %u without a test\n", unknown.drawn, unknown.empty, unknown.solid, known.drawn, known.empty, known.solid);
	Check(never.empty == 0u && never.solid == 0u, "the reference is drawn the usual way");
	Check(unknown.empty == 1u && unknown.drawn == 2u * kColumns - 1u && unknown.solid == 1u, "only the glass that is clear by its material is known without the texture");
	Check(known.empty == 6u && known.drawn == 2u * kColumns - 6u && known.solid == 6u, "one pass for each part but the two cutouts");
	Same(plain, all, "unknown");
	Same(plain, fewer, "known");
	if (fewer.size() != static_cast<size_t>(kSize * kSize)) return;
	// Behind a solid part the wall is hidden, behind clear glass it shows.
	const auto at = [&](int c, int y) { return fewer[static_cast<size_t>(y * kSize + c * kSize / kColumns + 4)]; };
	Check((at(0, kSize - 20) & 0xFFFFFFu) != (at(3, kSize - 20) & 0xFFFFFFu), "depth of a solid part");
}

int main()
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	HWND wnd = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, kSize, kSize, nullptr, nullptr, nullptr, nullptr);
	if (!wnd) return 2;
	mc::g_cfg.borderless          = false;
	mc::g_cfg.exclusiveFullscreen = false;
	mc::g_cfg.hudEnabled          = false;
	mc::g_cfg.worldMips           = false; // the chain of a cutout is another one
	D3DPRESENT_PARAMETERS pp{};
	pp.hDeviceWindow          = wnd;
	pp.Windowed               = TRUE;
	pp.BackBufferWidth        = kSize;
	pp.BackBufferHeight       = kSize;
	pp.BackBufferFormat       = D3DFMT_X8R8G8B8;
	pp.BackBufferCount        = 1u;
	pp.SwapEffect             = D3DSWAPEFFECT_DISCARD;
	pp.EnableAutoDepthStencil = TRUE;
	pp.AutoDepthStencilFormat = D3DFMT_D24S8;
	auto *dev = new ProxyD3D11Device9(nullptr, wnd, pp, 0, D3DDEVTYPE_HAL, 0);
	if (!dev->Initialize(pp)) { std::printf("FAILED: no device\n"); return 2; }
	Scene s;
	s.dev = dev;
	if (s.Create()) for (int i = 0; i < 3; ++i) Compare(s);
	else Check(false, "resources");
	std::printf("failures=%d\n", failures);
	std::fflush(stdout);
	TerminateProcess(GetCurrentProcess(), failures ? 1u : 0u);
	return 1;
}
