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
#include "gfx/d3d11_shaders.h"
#include "gfx/pipeline_build.h"
#include "gfx/pipeline_hooks.h"
#include "gfx/pipeline_learn.h"

#include <cstdio>
#include <cstring>

using namespace mc::gfx;

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	if (ok) return;
	std::printf("FAIL: %s\n", what);
	++g_failures;
}

static const char kSource[] = R"(
struct In { float3 pos : POSITION; float4 col : COLOR0; };
struct Out { float4 pos : SV_Position; float4 col : COLOR0; };
Out VsTestPipeline(In i) { Out o; o.pos = float4(i.pos, 1); o.col = i.col; return o; }
float4 VsTestNoLayout(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0.5, 1); }
float4 PsTestColor(Out o) : SV_Target { return o.col * 0.5; }
float4 PsTestPlain() : SV_Target { return 0.25; }
RWByteAddressBuffer store : register(u0);
[numthreads(1, 1, 1)] void CsTestStore() { store.Store(0, 1); }
)";

static bool Compile(const char *entry, const char *profile, std::vector<uint8_t> &out)
{
	return CompileHlsl(kSource, sizeof(kSource) - 1u, entry, profile, out, false); // names the result as well
}

struct Code { std::vector<uint8_t> vs, vsNoLayout, color, plain, cs; };

static bool CompileAll(Code &c)
{
	return Compile("VsTestPipeline", "vs_5_0", c.vs) && Compile("VsTestNoLayout", "vs_5_0", c.vsNoLayout) && Compile("PsTestColor", "ps_5_0", c.color) &&
	       Compile("PsTestPlain", "ps_5_0", c.plain) && Compile("CsTestStore", "cs_5_0", c.cs);
}

static bool MakeDevice(ID3D11Device **dev, ID3D11DeviceContext **ctx)
{
	return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, dev, nullptr, ctx));
}

static ID3D11Texture2D *Texture(ID3D11Device *dev, DXGI_FORMAT format, UINT samples, UINT bind)
{
	D3D11_TEXTURE2D_DESC d{ 64u, 64u, 1u, 1u, format, { samples, 0u }, D3D11_USAGE_DEFAULT, bind, 0u, 0u };
	ID3D11Texture2D *t = nullptr;
	return SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &t)) ? t : nullptr;
}

static std::vector<PipelineKey> Known()
{
	std::vector<uint8_t> bytes;
	std::vector<PipelineKey> keys;
	static std::vector<uint8_t> last;
	if (TakePipelinesToWrite(bytes)) last = bytes;
	PipelineList list;
	list.Read(last.data(), last.size());
	for (const auto &e : list.Entries()) keys.push_back(e.key);
	return keys;
}

int main()
{
	ID3D11Device *dev = nullptr, *side = nullptr;
	ID3D11DeviceContext *ctx = nullptr, *sideCtx = nullptr;
	if (!MakeDevice(&dev, &ctx) || !MakeDevice(&side, &sideCtx)) { std::printf("FAIL: no WARP device\n"); return 1; }
	void *const deviceMethods = *reinterpret_cast<void **>(dev), *const contextMethods = *reinterpret_cast<void **>(ctx);
	Check(WatchPipelineObjects(dev) && *reinterpret_cast<void **>(dev) != deviceMethods, "the device is watched");
	Check(*reinterpret_cast<void **>(side) == deviceMethods, "another device of the same class is not");

	Code code;
	if (!CompileAll(code)) { std::printf("FAIL: shaders\n"); return 1; }
	ID3D11VertexShader *vs = nullptr, *vsNoLayout = nullptr;
	ID3D11PixelShader *color = nullptr, *plain = nullptr;
	ID3D11ComputeShader *cs = nullptr;
	ID3D11InputLayout *layout = nullptr;
	const D3D11_INPUT_ELEMENT_DESC elements[] = { { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
	                                              { "COLOR", 0u, DXGI_FORMAT_B8G8R8A8_UNORM, 0u, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0u } };
	bool made = SUCCEEDED(dev->CreateVertexShader(code.vs.data(), code.vs.size(), nullptr, &vs)) &&
	            SUCCEEDED(dev->CreateVertexShader(code.vsNoLayout.data(), code.vsNoLayout.size(), nullptr, &vsNoLayout)) &&
	            SUCCEEDED(dev->CreatePixelShader(code.color.data(), code.color.size(), nullptr, &color)) &&
	            SUCCEEDED(dev->CreatePixelShader(code.plain.data(), code.plain.size(), nullptr, &plain)) &&
	            SUCCEEDED(dev->CreateComputeShader(code.cs.data(), code.cs.size(), nullptr, &cs)) &&
	            SUCCEEDED(dev->CreateInputLayout(elements, 2u, code.vs.data(), code.vs.size(), &layout));
	ID3D11Texture2D *target = Texture(dev, DXGI_FORMAT_R8G8B8A8_TYPELESS, 1u, D3D11_BIND_RENDER_TARGET);
	ID3D11Texture2D *smooth = Texture(dev, DXGI_FORMAT_B8G8R8A8_UNORM, 4u, D3D11_BIND_RENDER_TARGET);
	ID3D11Texture2D *deep = Texture(dev, DXGI_FORMAT_D32_FLOAT, 4u, D3D11_BIND_DEPTH_STENCIL);
	ID3D11RenderTargetView *targetView = nullptr, *smoothView = nullptr;
	ID3D11DepthStencilView *deepView = nullptr;
	const D3D11_RENDER_TARGET_VIEW_DESC srgb{ DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D11_RTV_DIMENSION_TEXTURE2D, {} };
	made = made && target && smooth && deep && SUCCEEDED(dev->CreateRenderTargetView(target, &srgb, &targetView)) &&
	       SUCCEEDED(dev->CreateRenderTargetView(smooth, nullptr, &smoothView)) && SUCCEEDED(dev->CreateDepthStencilView(deep, nullptr, &deepView));
	D3D11_BLEND_DESC blendDesc{};
	blendDesc.RenderTarget[0] = { TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 7u };
	ID3D11BlendState *blend = nullptr;
	made = made && SUCCEEDED(dev->CreateBlendState(&blendDesc, &blend));
	if (!made) { std::printf("FAIL: objects\n"); return 1; }

	// What was bound before the watching began counts too.
	ctx->OMSetRenderTargets(1u, &targetView, nullptr);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(vsNoLayout, nullptr, 0u);
	ctx->PSSetShader(plain, nullptr, 0u);
	ctx->Draw(3u, 0u);
	Check(Known().empty(), "nothing is learned while nobody watches");
	BeginPipelineLearning(ctx, false);
	Check(*reinterpret_cast<void **>(ctx) != contextMethods && LibraryMethodsOf(ctx) == contextMethods, "the context is watched, its library still known");
	ctx->Draw(3u, 0u);
	auto keys = Known();
	Check(keys.size() == 1u && keys[0].vertexShader == BuiltInShaderName("VsTestNoLayout", "vs_5_0") &&
	      keys[0].pixelShader == BuiltInShaderName("PsTestPlain", "ps_5_0"), "the shaders go by their names");
	Check(keys.size() == 1u && keys[0].colors == 1u && keys[0].colorFormat[0] == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB && keys[0].samples == 1u &&
	      keys[0].depthFormat == 0u && keys[0].topology == 3u && keys[0].elements == 0u && keys[0].blend[0].writeMask == 0xFu, "with the state as it was");
	ctx->Draw(3u, 0u);
	ctx->VSSetShader(vsNoLayout, nullptr, 0u);
	ctx->DrawInstanced(3u, 2u, 0u, 0u);
	Check(Known().size() == 1u, "the same again is nothing new");

	ctx->OMSetRenderTargets(1u, &smoothView, deepView);
	ctx->OMSetBlendState(blend, nullptr, 0xFFu);
	ctx->IASetInputLayout(layout);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx->VSSetShader(vs, nullptr, 0u);
	ctx->PSSetShader(color, nullptr, 0u);
	ctx->DrawIndexed(0u, 0u, 0);
	keys = Known();
	Check(keys.size() == 2u && keys[1].samples == 4u && keys[1].depthFormat == DXGI_FORMAT_D32_FLOAT && keys[1].colorFormat[0] == DXGI_FORMAT_B8G8R8A8_UNORM &&
	      keys[1].sampleMask == 0xFFu && keys[1].blend[0].enable == 1u && keys[1].blend[0].src == D3D11_BLEND_SRC_ALPHA && keys[1].blend[0].writeMask == 7u,
	      "smoothing, depth and blending are kept");
	Check(keys.size() == 2u && keys[1].elements == 2u && std::strcmp(keys[1].element[1].semantic, "COLOR") == 0 && keys[1].element[1].offset == 0xFFFFu,
	      "and the vertex layout");
	ctx->PSSetShader(nullptr, nullptr, 0u);
	ctx->DrawIndexed(0u, 0u, 0);
	Check(Known().size() == 3u && Known()[2].pixelShader == 0u, "depth alone, without a pixel shader");

	ctx->CSSetShader(cs, nullptr, 0u);
	ctx->Dispatch(0u, 0u, 0u);
	keys = Known();
	Check(keys.size() == 4u && keys[3].kind == static_cast<uint8_t>(PipelineKind::Compute) && keys[3].vertexShader == BuiltInShaderName("CsTestStore", "cs_5_0"),
	      "compute shaders are learned too");
	ctx->ClearState();
	ctx->Draw(3u, 0u);
	Check(Known().size() == 4u, "with nothing bound nothing is learned");
	EndPipelineLearning(ctx, false);
	Check(*reinterpret_cast<void **>(ctx) == contextMethods, "the context is as before");

	ID3D11DeviceContext *deferred = nullptr;
	ID3D11CommandList *list = nullptr;
	Check(SUCCEEDED(dev->CreateDeferredContext(0u, &deferred)), "deferred context");
	BeginPipelineLearning(deferred, true);
	deferred->OMSetRenderTargets(1u, &targetView, nullptr);
	deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
	deferred->VSSetShader(vsNoLayout, nullptr, 0u);
	deferred->PSSetShader(plain, nullptr, 0u);
	deferred->Draw(2u, 0u);
	EndPipelineLearning(deferred, true);
	Check(SUCCEEDED(deferred->FinishCommandList(FALSE, &list)) && list, "the recording is whole");
	Check(Known().size() == 5u && Known()[4].topology == 2u, "a recording is learned from as well");
	ctx->OMSetRenderTargets(1u, &targetView, nullptr);
	BeginPipelineLearning(ctx, false);
	ctx->VSSetShader(vs, nullptr, 0u);
	ctx->PSSetShader(plain, nullptr, 0u);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
	ctx->ExecuteCommandList(list, FALSE);
	ctx->Draw(1u, 0u);
	EndPipelineLearning(ctx, false);
	Check(Known().size() == 5u, "a command list leaves nothing bound");

	// The next start: the list comes from the disk, the shaders are compiled again, a device aside prepares it all.
	std::vector<uint8_t> file;
	BeginPipelineLearning(ctx, false);
	ctx->OMSetRenderTargets(1u, &smoothView, nullptr);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx->VSSetShader(vsNoLayout, nullptr, 0u);
	ctx->PSSetShader(plain, nullptr, 0u);
	ctx->Draw(3u, 0u);
	EndPipelineLearning(ctx, false);
	Check(TakePipelinesToWrite(file) && !TakePipelinesToWrite(file), "written once after a change");
	file.clear();
	{
		PipelineList all;
		for (const auto &k : keys) all.Seen(k);
		file = all.Write();
	}
	SetKnownPipelines(file.data(), file.size(), PipelineHash(&keys[2], sizeof(keys[2])));
	Check(KnownPipelines() == 4u && PipelineJobsLeft() == 3u, "the broken one is left out");
	PipelineJob job;
	Check(!TakePipelineJob(job), "nothing can be prepared before its shaders are compiled");
	Code again;
	Check(CompileAll(again), "second compilation");
	uint32_t prepared = 0u;
	while (TakePipelineJob(job)) prepared += BuildPipeline(side, sideCtx, job.key, job.vertexOrCompute, job.pixel) ? 1u : 0u;
	Check(prepared == 3u && PipelineJobsLeft() == 0u, "everything else is prepared");
	Check(!BuildPipeline(side, sideCtx, keys[0], again.cs, again.plain), "a shader of another kind is refused");
	Check(!BuildPipeline(side, sideCtx, keys[1], again.vsNoLayout, {}), "a missing pixel shader is refused");
	Check(SUCCEEDED(side->GetDeviceRemovedReason()) && SUCCEEDED(dev->GetDeviceRemovedReason()), "both devices are well");

	DisablePipelineLearning();
	BeginPipelineLearning(ctx, false);
	Check(*reinterpret_cast<void **>(ctx) == contextMethods && KnownPipelines() == 0u, "switched off means nothing is touched");
	std::printf("pipeline_warmup_device: %d failures\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
