// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// In-between frames through the real executor on WARP: which off-screen targets are drawn again.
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
#include "core/config.h"
#include "gfx/d3d11_cmd_stream.h"

#include <cstdio>
#include <cstring>
#include <wrl/client.h>

using namespace mc;
using namespace mc::gfx;
using Microsoft::WRL::ComPtr;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL: %s\n", what);
}

struct Target {
	ComPtr<ID3D11Texture2D>        tex;
	ComPtr<ID3D11RenderTargetView> rtv;
	UINT                           size = 0u;

	bool Create(ID3D11Device *dev, UINT side)
	{
		size = side;
		const D3D11_TEXTURE2D_DESC td{ side, side, 1u, 1u, DXGI_FORMAT_B8G8R8A8_UNORM, { 1u, 0u }, D3D11_USAGE_DEFAULT,
		                               D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0u, 0u };
		return SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &tex)) && SUCCEEDED(dev->CreateRenderTargetView(tex.Get(), nullptr, &rtv));
	}

	DWORD Pixel(ID3D11Device *dev, ID3D11DeviceContext *ctx) const
	{
		D3D11_TEXTURE2D_DESC td{};
		tex->GetDesc(&td);
		td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0u; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		ComPtr<ID3D11Texture2D> cpu;
		D3D11_MAPPED_SUBRESOURCE map{};
		if (FAILED(dev->CreateTexture2D(&td, nullptr, &cpu))) return 0u;
		ctx->CopyResource(cpu.Get(), tex.Get());
		if (FAILED(ctx->Map(cpu.Get(), 0u, D3D11_MAP_READ, 0u, &map))) return 0u;
		DWORD pixel = 0u;
		memcpy(&pixel, map.pData, sizeof(pixel));
		ctx->Unmap(cpu.Get(), 0u);
		return pixel;
	}
};

constexpr DWORD kRed = 0xFFFF0000u, kGreen = 0xFF00FF00u, kBlue = 0xFF0000FFu, kWhite = 0xFFFFFFFFu;

void Pass(FrameCmdBuffer &cmd, const Target &t, DWORD color)
{
	cmd.Emit(CmdOp::SetTargets, CmdSetTargets{ t.rtv.Get(), nullptr, nullptr, nullptr, t.size, t.size });
	cmd.Emit(CmdOp::Clear, CmdClear{ t.rtv.Get(), nullptr, D3DCLEAR_TARGET, color, 1.0f, 0u, 0u, {} });
}

// A frame with a shadow map drawn once and a second target drawn twice. Both are painted white after the game's own
// frame, so white afterwards means that the in-between frame left the target alone.
bool Run(ID3D11Device *dev, ID3D11DeviceContext *ctx, UINT mainSize, UINT twiceSize, bool keep, DWORD wantOnce, DWORD wantTwice)
{
	g_cfg.replayKeepTargets = keep;
	Target main, once, twice;
	if (!main.Create(dev, mainSize) || !once.Create(dev, 32u) || !twice.Create(dev, twiceSize)) return false;
	auto *exec = new D3D11Executor;
	bool ok = exec->Init(dev, ctx);
	if (ok) {
		FrameCmdBuffer cmd;
		cmd.Reset(1u);
		Pass(cmd, once, kRed);
		Pass(cmd, twice, kGreen);
		Pass(cmd, main, 0xFF101010u);
		Pass(cmd, twice, kBlue);
		cmd.Emit(CmdOp::SetTargets, CmdSetTargets{ main.rtv.Get(), nullptr, nullptr, nullptr, mainSize, mainSize });
		exec->Execute(cmd, false, nullptr, main.rtv.Get());
		ok = once.Pixel(dev, ctx) == kRed && twice.Pixel(dev, ctx) == kBlue;
		for (int replay = 0; ok && replay < 3; ++replay) {
			const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			ctx->ClearRenderTargetView(once.rtv.Get(), white);
			ctx->ClearRenderTargetView(twice.rtv.Get(), white);
			exec->Execute(cmd, true, nullptr, main.rtv.Get());
			const DWORD a = once.Pixel(dev, ctx), b = twice.Pixel(dev, ctx);
			if (a != wantOnce || b != wantTwice) {
				std::printf("main=%u twice=%u keep=%d replay=%d: once=%08lX twice=%08lX\n", mainSize, twiceSize, keep, replay, a, b);
				ok = false;
			}
		}
		cmd.ReleaseRetained();
	}
	exec->Shutdown();
	delete exec;
	return ok;
}

} // namespace

int main()
{
	ComPtr<ID3D11Device> dev;
	ComPtr<ID3D11DeviceContext> ctx;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0u,
	                             D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return 2;
	Check(Run(dev.Get(), ctx.Get(), 256u, 2048u, true, kWhite, kBlue), "a shadow map stays, the target drawn twice is drawn again");
	Check(Run(dev.Get(), ctx.Get(), 256u, 2048u, false, kRed, kBlue), "/mc keep off draws both again");
	Check(Run(dev.Get(), ctx.Get(), 256u, 512u, true, kWhite, kWhite), "a 512x512 target is copied on a small screen, nothing is drawn again");
	if (g_failures) {
		std::printf("replay_keep_targets: %d failure(s)\n", g_failures);
		return 1;
	}
	std::printf("replay_keep_targets: OK\n");
	return 0;
}
