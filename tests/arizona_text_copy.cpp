// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Arizona draws a text into a 512x512 target and copies it to the final texture. The copy has to stay on the graphics
// card, give the same pixels, and leave everything it does not recognise to the client.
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
#include "gfx/d3d11_cmd_stream.h"
#include "gfx/d3d11_device9.h"
#include "gfx/d3d11_presenter.h"
#include "gfx/d3d11_resources.h"
#include "sim/arizona_text_copy_policy.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <wrl/client.h>
using namespace mc::gfx;

template<class Tag, auto member> struct Access {
	Access() { Tag::value = member; }
	static Access inst;
};
template<class Tag, auto member> Access<Tag, member> Access<Tag, member>::inst{};
struct Cur { inline static FrameCmdBuffer *ProxyD3D11Device9::*value{}; };
struct Presenter { inline static D3D11Presenter ProxyD3D11Device9::*value{}; };
struct Device { inline static ID3D11Device *D3D11Presenter::*value{}; };
struct Dirty { inline static bool ProxyD3D11Device9::*value{}; };
struct Off { inline static FrameCmdBuffer ProxyD3D11Device9::*value{}; };
struct Pending { inline static bool ProxyD3D11Device9::*value{}; };
template struct Access<Cur, &ProxyD3D11Device9::m_curCmd>;
template struct Access<Presenter, &ProxyD3D11Device9::m_presenter>;
template struct Access<Device, &D3D11Presenter::m_dev>;
template struct Access<Dirty, &ProxyD3D11Device9::m_mainColorDirtyThisFrame>;
template struct Access<Off, &ProxyD3D11Device9::m_offscreenCmd>;
template struct Access<Pending, &ProxyD3D11Device9::m_offscreenDirty>;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

static bool AllPixels(ID3D11Device *warp, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, DWORD want)
{
	D3D11_TEXTURE2D_DESC td{};
	tex->GetDesc(&td);
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	td.BindFlags = td.MiscFlags = 0;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
	if (FAILED(warp->CreateTexture2D(&td, nullptr, &staging))) return false;
	ctx->CopyResource(staging.Get(), tex);
	D3D11_MAPPED_SUBRESOURCE map{};
	if (FAILED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;
	bool ok = true;
	for (UINT y = 0; y < td.Height; ++y) {
		const auto *row = reinterpret_cast<const DWORD *>(static_cast<const BYTE *>(map.pData) + y * map.RowPitch);
		for (UINT x = 0; x < td.Width; ++x) ok &= row[x] == want;
	}
	ctx->Unmap(staging.Get(), 0);
	return ok;
}

// Two texts in one frame share the target, so each copy has to run right after its own drawing.
static void CheckCopies(ID3D11Device *warp, bool isolated)
{
	auto *dev  = new ProxyD3D11Device9(nullptr, nullptr, {}, 0, D3DDEVTYPE_HAL, D3DCREATE_MULTITHREADED);
	auto *main = new FrameCmdBuffer;
	main->Reset(1);
	dev->*Cur::value = main;
	(dev->*Presenter::value).*Device::value = warp;
	dev->*Dirty::value = isolated;

	IDirect3DTexture9 *target = nullptr, *plate = nullptr, *sign = nullptr, *big = nullptr, *other = nullptr;
	const bool made =
		SUCCEEDED(dev->CreateTexture(512, 512, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &target, nullptr)) &&
		SUCCEEDED(dev->CreateTexture(256, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &plate, nullptr)) &&
		SUCCEEDED(dev->CreateTexture(512, 512, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &sign, nullptr)) &&
		SUCCEEDED(dev->CreateTexture(1024, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &big, nullptr)) &&
		SUCCEEDED(dev->CreateTexture(256, 64, 1, 0, D3DFMT_R5G6B5, D3DPOOL_MANAGED, &other, nullptr));
	Check(made, "creating the textures");
	if (!made) return;
	auto tex = [](IDirect3DTexture9 *t) { return static_cast<D11Texture9 *>(t); };
	IDirect3DSurface9 *rt = nullptr;
	target->GetSurfaceLevel(0, &rt);

	const uint32_t before = tex(plate)->ContentRevision();
	dev->SetRenderTarget(0, rt);
	dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF345678, 1, 0);
	dev->SetRenderTarget(0, nullptr);
	Check(dev->CopyTargetToTexture(tex(target), tex(plate)), "copying the first text");
	dev->SetRenderTarget(0, rt);
	dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF90ABCD, 1, 0);
	dev->SetRenderTarget(0, nullptr);
	Check(dev->CopyTargetToTexture(tex(target), tex(sign)), "copying the second text");
	Check(tex(plate)->ContentRevision() != before, "the fast renderer has to see that the texture changed");
	Check(dev->*Pending::value == isolated, "the queue the copies went to");

	Check(!dev->CopyTargetToTexture(tex(target), tex(big)), "a texture larger than the target is left to the client");
	Check(!dev->CopyTargetToTexture(tex(target), tex(other)), "another pixel format is left to the client");
	Check(!dev->CopyTargetToTexture(tex(plate), tex(sign)), "only a render target can be the source");
	Check(!dev->CopyTargetToTexture(tex(target), tex(target)), "a texture is not copied to itself");
	Check(!dev->CopyTargetToTexture(nullptr, tex(sign)) && !dev->CopyTargetToTexture(tex(target), nullptr), "missing textures");
	tex(sign)->m_lastRetainFrame = main->FrameSeq();
	Check(!dev->CopyTargetToTexture(tex(target), tex(sign)), "a texture drawn in this frame keeps its old pixels");

	Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx;
	warp->GetImmediateContext(&ctx);
	auto *exec = new D3D11Executor;
	const bool ready = exec->Init(warp, ctx.Get());
	Check(ready, "starting the executor");
	if (ready) {
		exec->ExecuteIsolatedOffscreen(isolated ? dev->*Off::value : *main, nullptr);
		Check(AllPixels(warp, ctx.Get(), tex(plate)->D3DTex(), 0xFF345678), "pixels of the first text");
		Check(AllPixels(warp, ctx.Get(), tex(sign)->D3DTex(), 0xFF90ABCD), "pixels of the second text");
	}
	exec->Shutdown();
	delete exec;
	std::printf("copies isolated=%d checked\n", isolated ? 1 : 0);

	(dev->*Off::value).ReleaseRetained();
	dev->*Pending::value = false;
	main->ReleaseRetained();
	dev->*Cur::value = nullptr;
	delete main;
	rt->Release();
	target->Release(); plate->Release(); sign->Release(); big->Release(); other->Release();
	(dev->*Presenter::value).*Device::value = nullptr;
	dev->Release();
}

// The client's function with other addresses, as after loading it elsewhere.
static std::vector<uint8_t> MakeFunction()
{
	std::vector<uint8_t> out;
	const auto hex = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
	for (const char *p = mc::sim::kTextCopySignature; *p;) {
		if (*p == ' ') { ++p; continue; }
		if (*p == '?') { out.push_back(0x5Au); ++p; continue; }
		out.push_back(static_cast<uint8_t>(hex(p[0]) * 16 + hex(p[1])));
		p += 2;
	}
	const int32_t read = 0x1000, write = read - 13;
	memcpy(out.data() + 19, &read, 4);
	memcpy(out.data() + 32, &write, 4);
	return out;
}

static void CheckSite()
{
	using mc::sim::FindTextCopySite;
	const std::vector<uint8_t> fn = MakeFunction();
	Check(fn.size() == 202u, "length of the signature");
	std::vector<uint8_t> code(4096, 0xCCu);
	Check(FindTextCopySite(code.data(), code.size()).readReturn == 0u, "nothing in empty code");
	memcpy(code.data() + 1000, fn.data(), fn.size());
	const auto site = FindTextCopySite(code.data(), code.size());
	Check(site.readReturn == 1023u && site.lockCall == 1018u && site.done == 1185u, "offsets of the function");
	// The exit has to restore the registers of the function: mov ecx, [ebp - 4]; pop edi; pop esi.
	Check(code[site.done] == 0x8Bu && code[site.done + 3] == 0x5Fu && code[site.done + 4] == 0x5Eu, "the common exit");
	Check(code[site.lockCall] == 0xE8u, "the call that locks the target");

	auto changed = code;
	changed[1000 + 100] ^= 1u;
	Check(FindTextCopySite(changed.data(), changed.size()).readReturn == 0u, "a changed function");
	changed = code;
	changed[1000 + 32] ^= 1u;
	Check(FindTextCopySite(changed.data(), changed.size()).readReturn == 0u, "locks through different functions");
	changed = code;
	memcpy(changed.data() + 3000, fn.data(), fn.size());
	Check(FindTextCopySite(changed.data(), changed.size()).readReturn == 0u, "two matches");
	Check(FindTextCopySite(code.data() + 1000, fn.size() - 1).readReturn == 0u, "a cut function");
	Check(FindTextCopySite(code.data() + 1000, fn.size()).readReturn == 23u, "a function at the very end");
}

int main()
{
	CheckSite();
	ID3D11Device *warp = nullptr;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
	                             &warp, nullptr, nullptr))) return 2;
	CheckCopies(warp, true);
	CheckCopies(warp, false);
	warp->Release();
	std::printf("arizona_text_copy failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
