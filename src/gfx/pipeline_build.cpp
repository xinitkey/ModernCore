// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "pipeline_build.h"

namespace mc::gfx {

namespace {

constexpr UINT      kTargetSize = 4u;
constexpr ULONGLONG kMaxWaitMs  = 10000ull;

template <class T> struct Held {
	T *p = nullptr;
	Held() = default;
	Held(const Held &) = delete;
	Held &operator=(const Held &) = delete;
	~Held() { if (p) p->Release(); }
};

bool MakeTarget(ID3D11Device *dev, DXGI_FORMAT format, UINT samples, UINT bind, Held<ID3D11Texture2D> &out)
{
	D3D11_TEXTURE2D_DESC d{};
	d.Width = d.Height = kTargetSize;
	d.MipLevels = d.ArraySize = 1u;
	d.Format           = format;
	d.SampleDesc.Count = samples;
	d.BindFlags        = bind;
	return SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &out.p));
}

bool MakeLayout(ID3D11Device *dev, const PipelineKey &key, const std::vector<uint8_t> &vs, Held<ID3D11InputLayout> &out)
{
	if (key.elements == 0u) return true;
	D3D11_INPUT_ELEMENT_DESC d[PipelineKey::kMaxElements]{};
	for (uint32_t i = 0u; i < key.elements; ++i) {
		const PipelineElement &e = key.element[i];
		d[i] = { e.semantic, e.index, static_cast<DXGI_FORMAT>(e.format), e.slot, e.offset == 0xFFFFu ? D3D11_APPEND_ALIGNED_ELEMENT : e.offset,
		         e.perInstance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA, e.stepRate };
	}
	return SUCCEEDED(dev->CreateInputLayout(d, key.elements, vs.data(), vs.size(), &out.p));
}

bool MakeBlend(ID3D11Device *dev, const PipelineKey &key, Held<ID3D11BlendState> &out)
{
	D3D11_BLEND_DESC d{};
	d.AlphaToCoverageEnable  = key.alphaToCoverage;
	d.IndependentBlendEnable = key.independentBlend;
	for (uint32_t i = 0u; i < PipelineKey::kMaxColors; ++i) {
		const PipelineBlendTarget &b = key.blend[key.independentBlend ? i : 0u];
		d.RenderTarget[i] = { b.enable, static_cast<D3D11_BLEND>(b.src), static_cast<D3D11_BLEND>(b.dst), static_cast<D3D11_BLEND_OP>(b.op),
		                      static_cast<D3D11_BLEND>(b.srcAlpha), static_cast<D3D11_BLEND>(b.dstAlpha),
		                      static_cast<D3D11_BLEND_OP>(b.opAlpha), b.writeMask };
	}
	return SUCCEEDED(dev->CreateBlendState(&d, &out.p));
}

// Arguments of zeros: the whole state is prepared and the card then draws nothing, so no shader reads what is not bound.
bool MakeEmptyArguments(ID3D11Device *dev, Held<ID3D11Buffer> &out)
{
	const uint32_t zeros[8]{};
	const D3D11_BUFFER_DESC d{ sizeof(zeros), D3D11_USAGE_DEFAULT, 0u, 0u, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0u };
	const D3D11_SUBRESOURCE_DATA init{ zeros, 0u, 0u };
	return SUCCEEDED(dev->CreateBuffer(&d, &init, &out.p));
}

bool WaitUntilDone(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	Held<ID3D11Query> query;
	const D3D11_QUERY_DESC d{ D3D11_QUERY_EVENT, 0u };
	if (FAILED(dev->CreateQuery(&d, &query.p))) return false;
	ctx->End(query.p);
	ctx->Flush();
	const ULONGLONG start = GetTickCount64();
	for (;;) {
		BOOL done = FALSE;
		const HRESULT hr = ctx->GetData(query.p, &done, sizeof(done), 0u);
		if (hr == S_OK && done) return true;
		if (FAILED(hr) || GetTickCount64() - start > kMaxWaitMs) return false;
		Sleep(1);
	}
}

} // namespace

bool BuildPipeline(ID3D11Device *dev, ID3D11DeviceContext *ctx, const PipelineKey &key,
                   const std::vector<uint8_t> &vertexOrCompute, const std::vector<uint8_t> &pixel)
{
	if (!dev || !ctx || !IsPlausiblePipelineKey(key) || vertexOrCompute.empty()) return false;
	Held<ID3D11Buffer> arguments;
	if (!MakeEmptyArguments(dev, arguments)) return false;
	ctx->ClearState();

	if (key.kind == static_cast<uint8_t>(PipelineKind::Compute)) {
		Held<ID3D11ComputeShader> cs;
		if (FAILED(dev->CreateComputeShader(vertexOrCompute.data(), vertexOrCompute.size(), nullptr, &cs.p))) return false;
		ctx->CSSetShader(cs.p, nullptr, 0u);
		ctx->DispatchIndirect(arguments.p, 0u);
		const bool ok = WaitUntilDone(dev, ctx);
		ctx->ClearState();
		return ok;
	}

	Held<ID3D11VertexShader> vs;
	Held<ID3D11PixelShader>  ps;
	Held<ID3D11InputLayout>  layout;
	Held<ID3D11BlendState>   blend;
	if (FAILED(dev->CreateVertexShader(vertexOrCompute.data(), vertexOrCompute.size(), nullptr, &vs.p))) return false;
	if (key.pixelShader != 0u && (pixel.empty() || FAILED(dev->CreatePixelShader(pixel.data(), pixel.size(), nullptr, &ps.p)))) return false;
	if (!MakeLayout(dev, key, vertexOrCompute, layout) || !MakeBlend(dev, key, blend)) return false;

	Held<ID3D11Texture2D>        colorTex[PipelineKey::kMaxColors], depthTex;
	Held<ID3D11RenderTargetView> color[PipelineKey::kMaxColors];
	Held<ID3D11DepthStencilView> depth;
	ID3D11RenderTargetView      *views[PipelineKey::kMaxColors]{};
	for (uint32_t i = 0u; i < key.colors; ++i) {
		if (key.colorFormat[i] == 0u) continue;
		if (!MakeTarget(dev, static_cast<DXGI_FORMAT>(key.colorFormat[i]), key.samples, D3D11_BIND_RENDER_TARGET, colorTex[i]) ||
		    FAILED(dev->CreateRenderTargetView(colorTex[i].p, nullptr, &color[i].p)))
			return false;
		views[i] = color[i].p;
	}
	if (key.depthFormat != 0u &&
	    (!MakeTarget(dev, static_cast<DXGI_FORMAT>(key.depthFormat), key.samples, D3D11_BIND_DEPTH_STENCIL, depthTex) ||
	     FAILED(dev->CreateDepthStencilView(depthTex.p, nullptr, &depth.p))))
		return false;

	static constexpr D3D11_PRIMITIVE_TOPOLOGY kTopology[4] = { D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST,
	                                                           D3D11_PRIMITIVE_TOPOLOGY_LINELIST, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST };
	const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(kTargetSize), static_cast<float>(kTargetSize), 0.0f, 1.0f };
	ctx->OMSetRenderTargets(key.colors, key.colors ? views : nullptr, depth.p);
	ctx->OMSetBlendState(blend.p, nullptr, key.sampleMask);
	ctx->RSSetViewports(1u, &viewport);
	ctx->IASetInputLayout(layout.p);
	ctx->IASetPrimitiveTopology(kTopology[key.topology]);
	ctx->VSSetShader(vs.p, nullptr, 0u);
	ctx->PSSetShader(ps.p, nullptr, 0u);
	ctx->DrawInstancedIndirect(arguments.p, 0u);
	const bool ok = WaitUntilDone(dev, ctx);
	ctx->ClearState();
	return ok;
}

} // namespace mc::gfx
