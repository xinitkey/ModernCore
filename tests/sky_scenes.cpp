// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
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
#include "core/sky.h"
#include "gfx/d3d11_shaders.h"
#include "gfx/sky_frame.h"
#include "gfx/sky_volume.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace mc::gfx;

// Draws every animated sky on a software device: the scene must be there, the ground must stay as it was.

static constexpr UINT kWidth = 96u, kHeight = 64u;
static constexpr float kPitch = 0.42f;
static int g_failures = 0;

static void Check(bool ok, const char *what, int id = 0)
{
	if (ok) return;
	std::printf("FAIL: %s (%d)\n", what, id);
	++g_failures;
}

struct Stage {
	ID3D11Device             *dev = nullptr;
	ID3D11DeviceContext      *ctx = nullptr;
	ID3D11VertexShader       *vs = nullptr;
	ID3D11Buffer             *cb = nullptr;
	ID3D11Texture2D          *target = nullptr, *readable = nullptr;
	ID3D11RenderTargetView   *view = nullptr;
	ID3D11ShaderResourceView *volume = nullptr;
	ID3D11SamplerState       *sampler = nullptr;
	ID3D11BlendState         *blend = nullptr;
	FfpShaders                shaders;
};

static bool Prepare(Stage &s)
{
	static const char kFull[] = "float4 VsFull(uint i : SV_VertexID) : SV_Position { return float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1); }";
	std::vector<uint8_t> code;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &s.dev, nullptr, &s.ctx)) ||
	    !CompileHlsl(kFull, sizeof(kFull) - 1u, "VsFull", "vs_5_0", code) || FAILED(s.dev->CreateVertexShader(code.data(), code.size(), nullptr, &s.vs)))
		return false;
	const D3D11_BUFFER_DESC cbd{ sizeof(SkyFrame), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0u, 0u, 0u };
	D3D11_TEXTURE2D_DESC td{ kWidth, kHeight, 1u, 1u, DXGI_FORMAT_R8G8B8A8_UNORM, { 1u, 0u }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0u, 0u };
	bool ok = SUCCEEDED(s.dev->CreateBuffer(&cbd, nullptr, &s.cb)) && SUCCEEDED(s.dev->CreateTexture2D(&td, nullptr, &s.target)) &&
	          SUCCEEDED(s.dev->CreateRenderTargetView(s.target, nullptr, &s.view));
	td.Usage = D3D11_USAGE_STAGING;
	td.BindFlags = 0u;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ok = ok && SUCCEEDED(s.dev->CreateTexture2D(&td, nullptr, &s.readable));

	std::vector<uint32_t> texels(cloud::kTexels);
	cloud::BuildVolume(texels.data());
	const D3D11_TEXTURE3D_DESC vd{ cloud::kSide, cloud::kSide, cloud::kSide, 1u, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0u, 0u };
	const D3D11_SUBRESOURCE_DATA init{ texels.data(), 4u * cloud::kSide, 4u * cloud::kSide * cloud::kSide };
	ID3D11Texture3D *volume = nullptr;
	ok = ok && SUCCEEDED(s.dev->CreateTexture3D(&vd, &init, &volume)) && SUCCEEDED(s.dev->CreateShaderResourceView(volume, nullptr, &s.volume));
	if (volume) volume->Release();
	D3D11_SAMPLER_DESC sd{};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	D3D11_BLEND_DESC bd{};
	bd.RenderTarget[0] = { TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, 7u };
	return ok && SUCCEEDED(s.dev->CreateSamplerState(&sd, &s.sampler)) && SUCCEEDED(s.dev->CreateBlendState(&bd, &s.blend));
}

// Looks up by kPitch towards the scene, or away from it.
static bool Draw(Stage &s, int id, bool away, uint64_t ms, std::vector<uint8_t> &out)
{
	ID3D11PixelShader *const ps = s.shaders.Sky(s.dev, static_cast<uint32_t>(id));
	if (!ps) return false;
	const float side = away ? -1.0f : 1.0f, c = cosf(kPitch), z = sinf(kPitch);
	SkyPose pose{};
	SkyFrame frame{};
	SkyCamera ahead{ { 1, 0, 0 }, { 0, -z, c }, { 0, c, z }, 1.0f, 1.5f, 0, 0, 0, 0, kWidth, kHeight };
	SkyCamera seen{ { side, 0, 0 }, { 0, -z * side, c }, { 0, c * side, z }, 1.0f, 1.5f, 0, 0, 0, 0, kWidth, kHeight };
	const uint32_t request = 256u + static_cast<uint32_t>(id);
	if (!MakeSkyFrame(frame, pose, ahead, request, 1000u) || !MakeSkyFrame(frame, pose, seen, request, 1000u + ms)) return false;
	static constexpr float kGround[4] = { 0.25f, 0.25f, 0.25f, 1.0f };
	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(kWidth), static_cast<float>(kHeight), 0, 1 };
	s.ctx->ClearRenderTargetView(s.view, kGround);
	s.ctx->UpdateSubresource(s.cb, 0u, nullptr, &frame, 0u, 0u);
	s.ctx->OMSetRenderTargets(1u, &s.view, nullptr);
	s.ctx->OMSetBlendState(s.blend, nullptr, 0xFFFFFFFFu);
	s.ctx->RSSetViewports(1u, &vp);
	s.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	s.ctx->VSSetShader(s.vs, nullptr, 0u);
	s.ctx->PSSetShader(ps, nullptr, 0u);
	s.ctx->PSSetConstantBuffers(11u, 1u, &s.cb);
	s.ctx->PSSetShaderResources(0u, 1u, &s.volume);
	s.ctx->PSSetSamplers(0u, 1u, &s.sampler);
	s.ctx->Draw(3u, 0u);
	s.ctx->CopyResource(s.readable, s.target);
	D3D11_MAPPED_SUBRESOURCE m{};
	if (FAILED(s.ctx->Map(s.readable, 0u, D3D11_MAP_READ, 0u, &m))) return false;
	out.resize(4u * kWidth * kHeight);
	for (UINT y = 0u; y < kHeight; ++y) std::memcpy(&out[4u * kWidth * y], static_cast<const uint8_t *>(m.pData) + m.RowPitch * y, 4u * kWidth);
	s.ctx->Unmap(s.readable, 0u);
	return true;
}

static uint32_t Difference(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) // pixels that are clearly not the same
{
	uint32_t n = 0u;
	for (size_t i = 0u; i < a.size(); i += 4u)
		n += std::abs(a[i] - b[i]) + std::abs(a[i + 1u] - b[i + 1u]) + std::abs(a[i + 2u] - b[i + 2u]) > 24 ? 1u : 0u;
	return n;
}

int main()
{
	Stage s;
	if (!Prepare(s)) { std::printf("FAIL: could not set up the software device\n"); return 1; }
	std::vector<uint8_t> scene, later, away, previous;
	for (int id = 1; id <= mc::sky::kCount; ++id) {
		if (!Draw(s, id, false, 5000u, scene) || !Draw(s, id, false, 7000u, later) || !Draw(s, id, true, 5000u, away)) {
			Check(false, "the sky is drawn", id);
			continue;
		}
		bool ground = true, faint = true;
		for (UINT x = 0u; x < kWidth; ++x)
			for (UINT i = 0u; i < 3u; ++i) ground = ground && std::abs(scene[4u * (kWidth * (kHeight - 1u) + x) + i] - 64) <= 1;
		std::vector<uint8_t> first;
		if (Draw(s, id, false, 0u, first))
			for (size_t i = 0u; i < first.size(); i += 4u) faint = faint && std::abs(first[i] - 64) <= 1;
		Check(ground, "below the horizon nothing is painted over", id);
		Check(faint, "it fades in from nothing", id);
		const uint32_t all = kWidth * kHeight;
		if (id != static_cast<int>(mc::sky::kDragon)) // its picture is a resource of the finished mod only
			Check(Difference(scene, away) > all / 12u, "the scene stands where the player looked", id);
		Check(Difference(scene, later) > all / 60u, "it moves", id);
		if (!previous.empty()) Check(Difference(scene, previous) > all / 5u, "it is not the one before", id);
		previous = scene;
	}
	Check(SUCCEEDED(s.dev->GetDeviceRemovedReason()), "the device is well");
	s.shaders.Shutdown();
	std::printf("sky_scenes: %d failures\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
