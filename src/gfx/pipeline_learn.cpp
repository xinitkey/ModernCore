// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "pipeline_learn.h"
#include "d3d11_method_index.h"
#include "d3d11_shaders.h"
#include "method_table.h"
#include "pipeline_hooks.h"
#include "../core/srw_seh_guard.h"

#include <atomic>
#include <unordered_map>

namespace mc::gfx {

namespace {

constexpr ULONGLONG kLearnEveryMs = 100ull;  // one frame out of twelve at 120 FPS
constexpr ULONGLONG kForgetSeenMs = 10000ull;
constexpr uint32_t  kSeenSlots    = 4096u;   // power of two

struct LayoutDesc {
	uint8_t         count = 0u;
	bool            usable = false;
	PipelineElement element[PipelineKey::kMaxElements]{};
};

struct Knowledge {
	std::unordered_map<uint64_t, uint64_t>             nameOfContent;
	std::unordered_map<const void *, uint64_t>         contentOfShader;
	std::unordered_map<const void *, LayoutDesc>       layouts;
	std::unordered_map<uint64_t, std::vector<uint8_t>> wanted; // shader name -> bytes, empty until it is compiled
	std::vector<PipelineKey>                           jobs;
	PipelineList                                       list;
	bool                                               changed = false;
};

std::atomic<bool> g_off{ false };
SRWLOCK           g_lock = SRWLOCK_INIT; // guards g_known
Knowledge         g_known;
MethodTable       g_deviceTable;

void NoteLocked(uint64_t content, uint64_t name, const void *bytes, size_t size)
{
	const uint64_t called = g_known.nameOfContent.emplace(content, name).first->second;
	for (const uint64_t n : { called, name }) {
		const auto it = g_known.wanted.find(n);
		if (it != g_known.wanted.end() && it->second.empty())
			it->second.assign(static_cast<const uint8_t *>(bytes), static_cast<const uint8_t *>(bytes) + size);
	}
}

void Note(uint64_t name, const std::vector<uint8_t> &dxbc)
{
	if (dxbc.empty()) return;
	const uint64_t content = PipelineHash(dxbc.data(), dxbc.size());
	WithSrwExclusiveSeh(&g_lock, [&] { NoteLocked(content, name, dxbc.data(), dxbc.size()); });
}

// ---- what the device makes ----

using CreateShaderFn = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *, const void *, SIZE_T, ID3D11ClassLinkage *, ID3D11DeviceChild **);
using CreateLayoutFn = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *, const D3D11_INPUT_ELEMENT_DESC *, UINT, const void *, SIZE_T, ID3D11InputLayout **);

template <DeviceMethod M>
HRESULT STDMETHODCALLTYPE OnCreateShader(ID3D11Device *self, const void *code, SIZE_T size, ID3D11ClassLinkage *linkage, ID3D11DeviceChild **out)
{
	const HRESULT hr = reinterpret_cast<CreateShaderFn>(g_deviceTable.Original(static_cast<uint32_t>(M)))(self, code, size, linkage, out);
	if (SUCCEEDED(hr) && out && *out && code && !g_off.load(std::memory_order_relaxed)) {
		const uint64_t content = PipelineHash(code, size);
		WithSrwExclusiveSeh(&g_lock, [&] {
			g_known.contentOfShader[*out] = content;
			// A shader nobody named is known by its content, good until it is compiled differently.
			if (g_known.nameOfContent.find(content) == g_known.nameOfContent.end()) {
				const auto it = g_known.wanted.find(content);
				if (it != g_known.wanted.end() && it->second.empty())
					it->second.assign(static_cast<const uint8_t *>(code), static_cast<const uint8_t *>(code) + size);
			}
		});
	}
	return hr;
}

LayoutDesc Describe(const D3D11_INPUT_ELEMENT_DESC *d, UINT count)
{
	LayoutDesc l{};
	if (!d || count == 0u || count > PipelineKey::kMaxElements) return l;
	for (UINT i = 0u; i < count; ++i) {
		PipelineElement &e = l.element[i];
		const size_t length = d[i].SemanticName ? strlen(d[i].SemanticName) : 0u;
		if (length == 0u || length >= sizeof(e.semantic) || (d[i].AlignedByteOffset >= 0xFFFFu && d[i].AlignedByteOffset != D3D11_APPEND_ALIGNED_ELEMENT) ||
		    d[i].InstanceDataStepRate > 0xFFu)
			return l;
		memcpy(e.semantic, d[i].SemanticName, length);
		e.format      = static_cast<uint16_t>(d[i].Format);
		e.offset      = static_cast<uint16_t>(d[i].AlignedByteOffset & 0xFFFFu);
		e.index       = static_cast<uint8_t>(d[i].SemanticIndex);
		e.slot        = static_cast<uint8_t>(d[i].InputSlot);
		e.perInstance = d[i].InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA ? 1u : 0u;
		e.stepRate    = static_cast<uint8_t>(d[i].InstanceDataStepRate);
	}
	l.count  = static_cast<uint8_t>(count);
	l.usable = true;
	return l;
}

HRESULT STDMETHODCALLTYPE OnCreateInputLayout(ID3D11Device *self, const D3D11_INPUT_ELEMENT_DESC *d, UINT count, const void *code, SIZE_T size,
                                              ID3D11InputLayout **out)
{
	const HRESULT hr = reinterpret_cast<CreateLayoutFn>(g_deviceTable.Original(static_cast<uint32_t>(DeviceMethod::CreateInputLayout)))(
		self, d, count, code, size, out);
	if (SUCCEEDED(hr) && out && *out && !g_off.load(std::memory_order_relaxed)) {
		const LayoutDesc layout = Describe(d, count);
		WithSrwExclusiveSeh(&g_lock, [&] { g_known.layouts[*out] = layout; });
	}
	return hr;
}

// ---- what is drawn with [RenderThread] ----

struct Bound {
	const void               *vs = nullptr, *ps = nullptr, *cs = nullptr, *layout = nullptr;
	bool                      gs = false;
	ID3D11BlendState         *blend = nullptr;
	UINT                      sampleMask = 0xFFFFFFFFu, colors = 0u;
	ID3D11RenderTargetView   *color[PipelineKey::kMaxColors]{};
	ID3D11DepthStencilView   *depth = nullptr;
	uint32_t                  topology = 0u;
	bool                      drawChanged = true, dispatchChanged = true;
};

struct Learner {
	MethodTable table;
	Bound       bound;
	bool        active = false;
	ULONGLONG   last   = 0ull;
};

Learner   g_learners[2]; // immediate, deferred
uint64_t  g_seen[kSeenSlots]{};
uint32_t  g_seenCount = 0u;
ULONGLONG g_seenSince = 0ull;

bool SeenBefore(uint64_t tuple)
{
	if (tuple == 0u) tuple = 1u;
	if (g_seenCount > kSeenSlots / 2u) { memset(g_seen, 0, sizeof(g_seen)); g_seenCount = 0u; }
	for (uint32_t i = static_cast<uint32_t>(tuple ^ (tuple >> 32u));; ++i) {
		uint64_t &slot = g_seen[i & (kSeenSlots - 1u)];
		if (slot == tuple) return true;
		if (slot == 0u) { slot = tuple; ++g_seenCount; return false; }
	}
}

// With g_lock held. 0 = made before the device was watched.
uint64_t NameOf(const void *shader)
{
	const auto content = g_known.contentOfShader.find(shader);
	if (content == g_known.contentOfShader.end()) return 0u;
	const auto name = g_known.nameOfContent.find(content->second);
	return name == g_known.nameOfContent.end() ? content->second : name->second;
}

void Remember(const PipelineKey &key)
{
	if (g_known.list.Seen(key)) g_known.changed = true;
}

template <class View> uint16_t FormatOf(View *view, DXGI_FORMAT format, uint8_t &samples)
{
	ID3D11Resource  *resource = nullptr;
	ID3D11Texture2D *texture  = nullptr;
	view->GetResource(&resource);
	if (resource) {
		if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture))) && texture) {
			D3D11_TEXTURE2D_DESC d{};
			texture->GetDesc(&d);
			if (format == DXGI_FORMAT_UNKNOWN) format = d.Format;
			samples = static_cast<uint8_t>(d.SampleDesc.Count);
			texture->Release();
		}
		resource->Release();
	}
	return static_cast<uint16_t>(format);
}

void DescribeBlend(ID3D11BlendState *state, PipelineKey &key)
{
	D3D11_BLEND_DESC d{};
	for (auto &t : d.RenderTarget) t = { FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 0xFu };
	if (state) state->GetDesc(&d);
	key.alphaToCoverage  = d.AlphaToCoverageEnable ? 1u : 0u;
	key.independentBlend = d.IndependentBlendEnable ? 1u : 0u;
	for (uint32_t i = 0u; i < PipelineKey::kMaxColors; ++i) {
		const D3D11_RENDER_TARGET_BLEND_DESC &t = d.RenderTarget[d.IndependentBlendEnable ? i : 0u];
		key.blend[i] = { static_cast<uint8_t>(t.BlendEnable ? 1u : 0u), static_cast<uint8_t>(t.SrcBlend), static_cast<uint8_t>(t.DestBlend),
		                 static_cast<uint8_t>(t.BlendOp), static_cast<uint8_t>(t.SrcBlendAlpha), static_cast<uint8_t>(t.DestBlendAlpha),
		                 static_cast<uint8_t>(t.BlendOpAlpha), t.RenderTargetWriteMask };
	}
}

void LookAtDraw(Bound &b)
{
	if (!b.drawChanged) return;
	b.drawChanged = false;
	const uint8_t topology = PipelineTopologyClass(b.topology);
	if (!b.vs || b.gs || topology == 0u) return;
	uint64_t tuple = PipelineHash(b.color, sizeof(b.color));
	const uintptr_t rest[] = { reinterpret_cast<uintptr_t>(b.vs), reinterpret_cast<uintptr_t>(b.ps), reinterpret_cast<uintptr_t>(b.layout),
	                           reinterpret_cast<uintptr_t>(b.blend), reinterpret_cast<uintptr_t>(b.depth), b.sampleMask, b.colors, topology };
	tuple = PipelineHash(rest, sizeof(rest), tuple);
	if (SeenBefore(tuple)) return;

	PipelineKey key{};
	key.kind       = static_cast<uint8_t>(PipelineKind::Draw);
	key.topology   = topology;
	key.samples    = 1u;
	key.colors     = static_cast<uint8_t>(b.colors);
	key.sampleMask = b.sampleMask;
	for (UINT i = 0u; i < b.colors; ++i) {
		if (!b.color[i]) continue;
		D3D11_RENDER_TARGET_VIEW_DESC d{};
		b.color[i]->GetDesc(&d);
		key.colorFormat[i] = FormatOf(b.color[i], d.Format, key.samples);
	}
	if (b.depth) {
		D3D11_DEPTH_STENCIL_VIEW_DESC d{};
		b.depth->GetDesc(&d);
		key.depthFormat = FormatOf(b.depth, d.Format, key.samples);
	}
	DescribeBlend(b.blend, key);
	WithSrwExclusiveSeh(&g_lock, [&] {
		key.vertexShader = NameOf(b.vs);
		key.pixelShader  = b.ps ? NameOf(b.ps) : 0u;
		if (key.vertexShader == 0u || (b.ps && key.pixelShader == 0u)) return;
		if (b.layout) {
			const auto it = g_known.layouts.find(b.layout);
			if (it == g_known.layouts.end() || !it->second.usable) return;
			key.elements = it->second.count;
			memcpy(key.element, it->second.element, sizeof(key.element));
		}
		Remember(key);
	});
}

void LookAtDispatch(Bound &b)
{
	if (!b.dispatchChanged) return;
	b.dispatchChanged = false;
	if (!b.cs || SeenBefore(PipelineHash(&b.cs, sizeof(b.cs)))) return;
	PipelineKey key{};
	key.kind = static_cast<uint8_t>(PipelineKind::Compute);
	WithSrwExclusiveSeh(&g_lock, [&] {
		key.vertexShader = NameOf(b.cs);
		if (key.vertexShader != 0u) Remember(key);
	});
}

using SetShaderFn = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, const void *, ID3D11ClassInstance *const *, UINT);

template <uint32_t L, class Fn> Fn Original(ContextMethod m)
{
	return reinterpret_cast<Fn>(g_learners[L].table.Original(static_cast<uint32_t>(m)));
}

template <uint32_t L> void STDMETHODCALLTYPE OnVSSetShader(ID3D11DeviceContext *c, const void *s, ID3D11ClassInstance *const *i, UINT n)
{
	g_learners[L].bound.vs = s; g_learners[L].bound.drawChanged = true;
	Original<L, SetShaderFn>(ContextMethod::VSSetShader)(c, s, i, n);
}
template <uint32_t L> void STDMETHODCALLTYPE OnPSSetShader(ID3D11DeviceContext *c, const void *s, ID3D11ClassInstance *const *i, UINT n)
{
	g_learners[L].bound.ps = s; g_learners[L].bound.drawChanged = true;
	Original<L, SetShaderFn>(ContextMethod::PSSetShader)(c, s, i, n);
}
template <uint32_t L> void STDMETHODCALLTYPE OnGSSetShader(ID3D11DeviceContext *c, const void *s, ID3D11ClassInstance *const *i, UINT n)
{
	g_learners[L].bound.gs = s != nullptr; g_learners[L].bound.drawChanged = true;
	Original<L, SetShaderFn>(ContextMethod::GSSetShader)(c, s, i, n);
}
template <uint32_t L> void STDMETHODCALLTYPE OnCSSetShader(ID3D11DeviceContext *c, const void *s, ID3D11ClassInstance *const *i, UINT n)
{
	g_learners[L].bound.cs = s; g_learners[L].bound.dispatchChanged = true;
	Original<L, SetShaderFn>(ContextMethod::CSSetShader)(c, s, i, n);
}
template <uint32_t L> void STDMETHODCALLTYPE OnIASetInputLayout(ID3D11DeviceContext *c, ID3D11InputLayout *l)
{
	g_learners[L].bound.layout = l; g_learners[L].bound.drawChanged = true;
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11InputLayout *)>(ContextMethod::IASetInputLayout)(c, l);
}
template <uint32_t L> void STDMETHODCALLTYPE OnIASetPrimitiveTopology(ID3D11DeviceContext *c, D3D11_PRIMITIVE_TOPOLOGY t)
{
	g_learners[L].bound.topology = static_cast<uint32_t>(t); g_learners[L].bound.drawChanged = true;
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, D3D11_PRIMITIVE_TOPOLOGY)>(ContextMethod::IASetPrimitiveTopology)(c, t);
}
template <uint32_t L> void STDMETHODCALLTYPE OnOMSetBlendState(ID3D11DeviceContext *c, ID3D11BlendState *s, const FLOAT *f, UINT mask)
{
	g_learners[L].bound.blend = s; g_learners[L].bound.sampleMask = mask; g_learners[L].bound.drawChanged = true;
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11BlendState *, const FLOAT *, UINT)>(ContextMethod::OMSetBlendState)(c, s, f, mask);
}

void SetTargets(Bound &b, UINT count, ID3D11RenderTargetView *const *views, ID3D11DepthStencilView *depth)
{
	b.colors = count < PipelineKey::kMaxColors ? count : PipelineKey::kMaxColors;
	for (UINT i = 0u; i < PipelineKey::kMaxColors; ++i) b.color[i] = views && i < b.colors ? views[i] : nullptr;
	while (b.colors > 0u && !b.color[b.colors - 1u]) --b.colors;
	b.depth       = depth;
	b.drawChanged = true;
}
template <uint32_t L> void STDMETHODCALLTYPE OnOMSetRenderTargets(ID3D11DeviceContext *c, UINT n, ID3D11RenderTargetView *const *v, ID3D11DepthStencilView *d)
{
	SetTargets(g_learners[L].bound, n, v, d);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *)>(
		ContextMethod::OMSetRenderTargets)(c, n, v, d);
}
template <uint32_t L> void STDMETHODCALLTYPE OnOMSetTargetsAndUavs(ID3D11DeviceContext *c, UINT n, ID3D11RenderTargetView *const *v, ID3D11DepthStencilView *d,
                                                                   UINT from, UINT uavs, ID3D11UnorderedAccessView *const *u, const UINT *counts)
{
	if (n != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) SetTargets(g_learners[L].bound, n, v, d);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *, UINT, UINT,
	                                      ID3D11UnorderedAccessView *const *, const UINT *)>(
		ContextMethod::OMSetRenderTargetsAndUnorderedAccessViews)(c, n, v, d, from, uavs, u, counts);
}

template <uint32_t L> void STDMETHODCALLTYPE OnDraw(ID3D11DeviceContext *c, UINT n, UINT start)
{
	LookAtDraw(g_learners[L].bound);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT)>(ContextMethod::Draw)(c, n, start);
}
template <uint32_t L> void STDMETHODCALLTYPE OnDrawIndexed(ID3D11DeviceContext *c, UINT n, UINT start, INT base)
{
	LookAtDraw(g_learners[L].bound);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, INT)>(ContextMethod::DrawIndexed)(c, n, start, base);
}
template <uint32_t L> void STDMETHODCALLTYPE OnDrawInstanced(ID3D11DeviceContext *c, UINT n, UINT times, UINT start, UINT first)
{
	LookAtDraw(g_learners[L].bound);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, UINT, UINT)>(ContextMethod::DrawInstanced)(c, n, times, start, first);
}
template <uint32_t L> void STDMETHODCALLTYPE OnDrawIndexedInstanced(ID3D11DeviceContext *c, UINT n, UINT times, UINT start, INT base, UINT first)
{
	LookAtDraw(g_learners[L].bound);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, UINT, INT, UINT)>(ContextMethod::DrawIndexedInstanced)(c, n, times, start, base, first);
}
using IndirectFn = void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11Buffer *, UINT);
template <uint32_t L, ContextMethod M> void STDMETHODCALLTYPE OnDrawIndirect(ID3D11DeviceContext *c, ID3D11Buffer *args, UINT at)
{
	LookAtDraw(g_learners[L].bound);
	Original<L, IndirectFn>(M)(c, args, at);
}
template <uint32_t L> void STDMETHODCALLTYPE OnDispatch(ID3D11DeviceContext *c, UINT x, UINT y, UINT z)
{
	LookAtDispatch(g_learners[L].bound);
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, UINT, UINT, UINT)>(ContextMethod::Dispatch)(c, x, y, z);
}
template <uint32_t L> void STDMETHODCALLTYPE OnDispatchIndirect(ID3D11DeviceContext *c, ID3D11Buffer *args, UINT at)
{
	LookAtDispatch(g_learners[L].bound);
	Original<L, IndirectFn>(ContextMethod::DispatchIndirect)(c, args, at);
}
template <uint32_t L> void STDMETHODCALLTYPE OnExecuteCommandList(ID3D11DeviceContext *c, ID3D11CommandList *list, BOOL restore)
{
	if (!restore) g_learners[L].bound = Bound{};
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *, ID3D11CommandList *, BOOL)>(ContextMethod::ExecuteCommandList)(c, list, restore);
}
template <uint32_t L> void STDMETHODCALLTYPE OnClearState(ID3D11DeviceContext *c)
{
	g_learners[L].bound = Bound{};
	Original<L, void(STDMETHODCALLTYPE *)(ID3D11DeviceContext *)>(ContextMethod::ClearState)(c);
}

template <uint32_t L> bool PrepareTable(ID3D11DeviceContext *ctx)
{
	MethodTable &t = g_learners[L].table;
	if (!t.CopyFrom(ctx, static_cast<uint32_t>(ContextMethod::ClearState) + 1u)) return false;
	const auto put = [&](ContextMethod m, auto *fn) { t.Replace(static_cast<uint32_t>(m), reinterpret_cast<void *>(fn)); };
	put(ContextMethod::VSSetShader, &OnVSSetShader<L>);
	put(ContextMethod::PSSetShader, &OnPSSetShader<L>);
	put(ContextMethod::GSSetShader, &OnGSSetShader<L>);
	put(ContextMethod::CSSetShader, &OnCSSetShader<L>);
	put(ContextMethod::IASetInputLayout, &OnIASetInputLayout<L>);
	put(ContextMethod::IASetPrimitiveTopology, &OnIASetPrimitiveTopology<L>);
	put(ContextMethod::OMSetBlendState, &OnOMSetBlendState<L>);
	put(ContextMethod::OMSetRenderTargets, &OnOMSetRenderTargets<L>);
	put(ContextMethod::OMSetRenderTargetsAndUnorderedAccessViews, &OnOMSetTargetsAndUavs<L>);
	put(ContextMethod::Draw, &OnDraw<L>);
	put(ContextMethod::DrawIndexed, &OnDrawIndexed<L>);
	put(ContextMethod::DrawInstanced, &OnDrawInstanced<L>);
	put(ContextMethod::DrawIndexedInstanced, &OnDrawIndexedInstanced<L>);
	put(ContextMethod::DrawInstancedIndirect, &OnDrawIndirect<L, ContextMethod::DrawInstancedIndirect>);
	put(ContextMethod::DrawIndexedInstancedIndirect, &OnDrawIndirect<L, ContextMethod::DrawIndexedInstancedIndirect>);
	put(ContextMethod::Dispatch, &OnDispatch<L>);
	put(ContextMethod::DispatchIndirect, &OnDispatchIndirect<L>);
	put(ContextMethod::ExecuteCommandList, &OnExecuteCommandList<L>);
	put(ContextMethod::ClearState, &OnClearState<L>);
	return true;
}

// The context keeps what is bound alive, so the references these calls add can go at once.
template <class T> T *Peek(T *p)
{
	if (p) p->Release();
	return p;
}

void ReadBound(ID3D11DeviceContext *ctx, Bound &b)
{
	b = Bound{};
	ID3D11VertexShader      *vs = nullptr;
	ID3D11PixelShader       *ps = nullptr;
	ID3D11GeometryShader    *gs = nullptr;
	ID3D11ComputeShader     *cs = nullptr;
	ID3D11InputLayout       *layout = nullptr;
	D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
	FLOAT                    factor[4]{};
	ctx->VSGetShader(&vs, nullptr, nullptr);
	ctx->PSGetShader(&ps, nullptr, nullptr);
	ctx->GSGetShader(&gs, nullptr, nullptr);
	ctx->CSGetShader(&cs, nullptr, nullptr);
	ctx->IAGetInputLayout(&layout);
	ctx->IAGetPrimitiveTopology(&topology);
	ctx->OMGetBlendState(&b.blend, factor, &b.sampleMask);
	ID3D11RenderTargetView *views[PipelineKey::kMaxColors]{};
	ID3D11DepthStencilView *depth = nullptr;
	ctx->OMGetRenderTargets(PipelineKey::kMaxColors, views, &depth);
	b.vs       = Peek(vs);
	b.ps       = Peek(ps);
	b.gs       = Peek(gs) != nullptr;
	b.cs       = Peek(cs);
	b.layout   = Peek(layout);
	b.topology = static_cast<uint32_t>(topology);
	Peek(b.blend);
	for (auto *v : views) Peek(v);
	SetTargets(b, PipelineKey::kMaxColors, views, Peek(depth));
}

void NoteBuiltInShader(const char *entry, const char *profile, const std::vector<uint8_t> &dxbc)
{
	if (!g_off.load(std::memory_order_relaxed)) Note(BuiltInShaderName(entry, profile), dxbc);
}

void NoteGameShader(const TranspiledShader &shader)
{
	if (g_off.load(std::memory_order_relaxed)) return;
	Note(GameShaderName(shader.hash, shader.isPixelShader, false), shader.dxbc);
	if (shader.isPixelShader) Note(GameShaderName(shader.hash, true, true), shader.dxbcAlphaTest);
}

const void *LibraryMethods(ID3D11DeviceContext *ctx) { return g_learners[0].table.TableOf(ctx); }

void FrameShown(ID3D11DeviceContext *ctx)
{
	Learner &l = g_learners[0];
	if (l.active) { EndPipelineLearning(ctx, false); return; } // also when it was switched off meanwhile
	if (g_off.load(std::memory_order_relaxed)) return;
	const ULONGLONG now = GetTickCount64();
	if (now - l.last < kLearnEveryMs) return;
	l.last = now;
	BeginPipelineLearning(ctx, false);
}

void RecordingBegins(ID3D11DeviceContext *deferred)
{
	if (g_off.load(std::memory_order_relaxed)) return;
	Learner &l = g_learners[1];
	const ULONGLONG now = GetTickCount64();
	if (now - l.last < kLearnEveryMs) { EndPipelineLearning(deferred, true); return; } // one that was given up halfway
	l.last = now;
	BeginPipelineLearning(deferred, true);
}

void RecordingEnds(ID3D11DeviceContext *deferred) { EndPipelineLearning(deferred, true); }

} // namespace

bool WatchPipelineObjects(ID3D11Device *dev)
{
	if (!dev || g_off.load(std::memory_order_relaxed) || !g_deviceTable.CopyFrom(dev, static_cast<uint32_t>(DeviceMethod::CreateComputeShader) + 1u)) return false;
	const auto put = [](DeviceMethod m, auto *fn) { g_deviceTable.Replace(static_cast<uint32_t>(m), reinterpret_cast<void *>(fn)); };
	put(DeviceMethod::CreateInputLayout, &OnCreateInputLayout);
	put(DeviceMethod::CreateVertexShader, &OnCreateShader<DeviceMethod::CreateVertexShader>);
	put(DeviceMethod::CreatePixelShader, &OnCreateShader<DeviceMethod::CreatePixelShader>);
	put(DeviceMethod::CreateComputeShader, &OnCreateShader<DeviceMethod::CreateComputeShader>);
	WithSrwExclusiveSeh(&g_lock, [&] { g_known.contentOfShader.clear(); g_known.layouts.clear(); });
	g_deviceTable.PlaceOn(dev);
	g_pipelineHooks = { &NoteBuiltInShader, &NoteGameShader, &FrameShown, &RecordingBegins, &RecordingEnds, &LibraryMethods };
	return true;
}

void DisablePipelineLearning()
{
	g_off.store(true, std::memory_order_relaxed);
	WithSrwExclusiveSeh(&g_lock, [&] { g_known = Knowledge{}; });
}

void BeginPipelineLearning(ID3D11DeviceContext *ctx, bool deferred)
{
	if (!ctx || g_off.load(std::memory_order_relaxed)) return;
	Learner &l = g_learners[deferred ? 1u : 0u];
	if (!l.active && !(deferred ? PrepareTable<1u>(ctx) : PrepareTable<0u>(ctx))) return;
	const ULONGLONG now = GetTickCount64();
	if (now - g_seenSince > kForgetSeenMs) { // an object may have come to the address of another one
		memset(g_seen, 0, sizeof(g_seen));
		g_seenCount = 0u;
		g_seenSince = now;
	}
	if (deferred) l.bound = Bound{}; // a recording begins with nothing bound
	else          ReadBound(ctx, l.bound);
	l.active = true;
	l.table.PlaceOn(ctx);
}

void EndPipelineLearning(ID3D11DeviceContext *ctx, bool deferred)
{
	Learner &l = g_learners[deferred ? 1u : 0u];
	if (!l.active || !ctx) return;
	l.table.RemoveFrom(ctx);
	l.active = false;
}

void SetKnownPipelines(const uint8_t *data, size_t size, uint64_t brokenKey)
{
	WithSrwExclusiveSeh(&g_lock, [&] {
		g_known.list.Read(data, size);
		if (brokenKey != 0u) g_known.changed = g_known.list.MarkBroken(brokenKey);
		g_known.jobs.clear();
		g_known.wanted.clear();
		for (const auto &e : g_known.list.Entries()) {
			if (e.flags & PipelineList::kBroken) continue;
			g_known.jobs.push_back(e.key);
			g_known.wanted[e.key.vertexShader];
			if (e.key.pixelShader != 0u) g_known.wanted[e.key.pixelShader];
		}
	});
}

bool TakePipelinesToWrite(std::vector<uint8_t> &out)
{
	bool changed = false;
	WithSrwExclusiveSeh(&g_lock, [&] {
		changed         = g_known.changed;
		g_known.changed = false;
		if (changed) out = g_known.list.Write();
	});
	return changed;
}

uint32_t KnownPipelines()
{
	uint32_t n = 0u;
	WithSrwSharedSeh(&g_lock, [&] { n = static_cast<uint32_t>(g_known.list.Entries().size()); });
	return n;
}

uint32_t PipelineJobsLeft()
{
	uint32_t n = 0u;
	WithSrwSharedSeh(&g_lock, [&] { n = static_cast<uint32_t>(g_known.jobs.size()); });
	return n;
}

bool TakePipelineJob(PipelineJob &out)
{
	bool found = false;
	WithSrwExclusiveSeh(&g_lock, [&] {
		for (size_t i = 0u; i < g_known.jobs.size() && !found; ++i) {
			const PipelineKey &key = g_known.jobs[i];
			const auto &first = g_known.wanted[key.vertexShader];
			if (first.empty()) continue;
			if (key.pixelShader != 0u) {
				const auto &second = g_known.wanted[key.pixelShader];
				if (second.empty()) continue;
				out.pixel = second;
			} else {
				out.pixel.clear();
			}
			out.key             = key;
			out.vertexOrCompute = g_known.wanted[key.vertexShader];
			g_known.jobs.erase(g_known.jobs.begin() + static_cast<ptrdiff_t>(i));
			found = true;
		}
		if (g_known.jobs.empty() && !g_known.wanted.empty()) g_known.wanted = {};
	});
	return found;
}

void MarkPipelineBroken(uint64_t keyHash)
{
	WithSrwExclusiveSeh(&g_lock, [&] { if (g_known.list.MarkBroken(keyHash)) g_known.changed = true; });
}

} // namespace mc::gfx
