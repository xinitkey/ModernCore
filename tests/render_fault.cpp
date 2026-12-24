// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// A failure on the render thread: the bad command is left out, the rest of the frame is drawn, the device stays.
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
#include "gfx/d3d11_presenter.h"
#include "gfx/render_fault.h"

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

constexpr DWORD kRed = 0xFFFF0000u, kGreen = 0xFF00FF00u, kBlue = 0xFF0000FFu;

struct Target {
	ComPtr<ID3D11Texture2D>        tex;
	ComPtr<ID3D11RenderTargetView> rtv;

	bool Create(ID3D11Device *dev)
	{
		const D3D11_TEXTURE2D_DESC td{ 16u, 16u, 1u, 1u, DXGI_FORMAT_B8G8R8A8_UNORM, { 1u, 0u }, D3D11_USAGE_DEFAULT,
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

void Pass(FrameCmdBuffer &cmd, const Target &t, DWORD color)
{
	cmd.Emit(CmdOp::SetTargets, CmdSetTargets{ t.rtv.Get(), nullptr, nullptr, nullptr, 16u, 16u });
	cmd.Emit(CmdOp::Clear, CmdClear{ t.rtv.Get(), nullptr, D3DCLEAR_TARGET, color, 1.0f, 0u, 0u, {} });
}

void *Unreadable()
{
	static void *const page = VirtualAlloc(nullptr, 0x10000u, MEM_RESERVE, PAGE_NOACCESS);
	return page;
}

// The executor reads the owner of a texture while it runs the command, so a bad owner fails right there.
void BadCommand(FrameCmdBuffer &cmd)
{
	CmdSetTexture c{ 0u, nullptr, nullptr, 0u };
	c.mipOwner = static_cast<D11Texture9 *>(Unreadable());
	cmd.Emit(CmdOp::SetTexture, c);
}

DWORD g_pixels[16 * 16];
int   g_released = 0;

void ReleasePixels(void *)
{
	++g_released;
	for (DWORD &p : g_pixels) p = kRed; // what a reused block would hold
}

DWORD ExecuteCode(D3D11Executor &exec, const FrameCmdBuffer &cmd, ID3D11RenderTargetView *main)
{
	__try {
		exec.Execute(cmd, false, nullptr, main);
		return 0u;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return GetExceptionCode();
	}
}

void TestExecutor(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	Target main, before, after, uploaded;
	auto *exec = new D3D11Executor;
	if (!main.Create(dev) || !before.Create(dev) || !after.Create(dev) || !uploaded.Create(dev) || !exec->Init(dev, ctx)) {
		Check(false, "executor starts");
		delete exec;
		return;
	}
	FrameCmdBuffer cmd;
	cmd.Reset(1u);
	for (DWORD &p : g_pixels) p = kGreen;
	CmdUploadTex2D up{ uploaded.tex.Get(), 0u, 0u, 0u, 16u, 16u, FrameCmdBuffer::kInvalidArenaOff, 64u, 6u };
	up.extData   = reinterpret_cast<const uint8_t *>(g_pixels);
	up.retainIdx = cmd.RetainCustom(g_pixels, &ReleasePixels);
	cmd.Emit(CmdOp::UploadTex2D, up);
	Pass(cmd, before, kRed);
	BadCommand(cmd);
	Pass(cmd, after, kGreen);
	Pass(cmd, main, kBlue);
	Check(ExecuteCode(*exec, cmd, main.rtv.Get()) == 0u, "a bad command does not end the frame");
	Check(!exec->InFrame(), "the frame is finished");
	Check(before.Pixel(dev, ctx) == kRed && after.Pixel(dev, ctx) == kGreen && main.Pixel(dev, ctx) == kBlue,
	      "everything around the bad command is drawn");
	Check(g_released == 1 && uploaded.Pixel(dev, ctx) == kGreen, "an upload is not repeated from a released block");

	const float black[4] = {};
	ctx->ClearRenderTargetView(main.rtv.Get(), black);
	exec->Execute(cmd, true, nullptr, main.rtv.Get());
	Check(main.Pixel(dev, ctx) == kBlue, "the in-between frame skips the bad command too");
	cmd.ReleaseRetained();

	cmd.Reset(2u);
	Pass(cmd, main, kGreen);
	Check(ExecuteCode(*exec, cmd, main.rtv.Get()) == 0u && main.Pixel(dev, ctx) == kGreen, "the next frame is drawn as usual");

	DWORD code = 0u;
	uint32_t frames = 0u;
	for (; !code && frames < 40u; ++frames) {
		cmd.Reset(3u + frames);
		BadCommand(cmd);
		Pass(cmd, main, kBlue);
		code = ExecuteCode(*exec, cmd, main.rtv.Get());
	}
	Check(code == 0xC0000005u && frames == FaultBudget::kMaxPerWindow, "a failure that never stops is reported");
	exec->Shutdown();
	delete exec;
}

void FailingTask(void *, ID3D11Device *, ID3D11DeviceContext *)
{
	*static_cast<volatile int *>(Unreadable()) = 1;
}

void TestRenderThread()
{
	const HWND hwnd = CreateWindowExA(0u, "STATIC", "render_fault", WS_POPUP, 0, 0, 128, 128, nullptr, nullptr, nullptr, nullptr);
	auto *pres = new D3D11Presenter;
	if (!hwnd || !pres->Init(hwnd, 128u, 128u)) {
		std::printf("render thread: no device here, skipped\n");
		return;
	}
	ID3D11Device *const dev = pres->Device();
	pres->RunSyncOnRenderThread(&FailingTask, nullptr);
	Check(!pres->IsDeviceRemoved() && pres->Device() == dev, "the device outlives a failed task");
	int ran = 0;
	pres->RunSyncOnRenderThread([](void *u, ID3D11Device *, ID3D11DeviceContext *) { ++*static_cast<int *>(u); }, &ran);
	Check(ran == 1, "the render thread goes on");
	for (uint32_t i = 0; i < FaultBudget::kMaxPerWindow; ++i) pres->RunSyncOnRenderThread(&FailingTask, nullptr);
	Check(pres->IsDeviceRemoved(), "after too many failures the device is recreated as before");
	pres->Shutdown();
	delete pres;
	DestroyWindow(hwnd);
	std::printf("render thread: checked\n");
}

} // namespace

int main()
{
	ComPtr<ID3D11Device>        dev;
	ComPtr<ID3D11DeviceContext> ctx;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0u,
	                             D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return 2;
	TestExecutor(dev.Get(), ctx.Get());
	TestRenderThread();
	std::printf("Render thread failures: %s\n", g_failures ? "FAILED" : "PASSED");
	return g_failures ? 1 : 0;
}
