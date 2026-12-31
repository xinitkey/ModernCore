// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// A compressed texture that comes with one level gets the others compressed too, packed by the GPU: they have to look like
// the picture they are made of, leaves must not get dark edges, and the picture itself has to stay as it is.
#include "gfx/device_loss_policy.h"
#include "gfx/tex_array_pool.cpp"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
namespace mc {
void DebugSessionRecordTexPoolEvent(uint8_t) {}
void LogInfo(const char *, ...) {}
}

#include <d3dcompiler.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>

using namespace mc::gfx;

namespace {

int g_failures = 0;
void Check(bool ok, const char *fmt, ...)
{
	if (ok) return;
	++g_failures;
	std::printf("  FAIL: ");
	va_list ap;
	va_start(ap, fmt);
	std::vprintf(fmt, ap);
	va_end(ap);
	std::printf("\n");
}

struct Px { float r, g, b, a; };
using Image = std::vector<Px>;
using Bytes = std::vector<uint8_t>;

double Light(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double Code(double l) { return l <= 0.0031308 ? l * 12.92 : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055; }

uint16_t Pack(const Px &p) { return static_cast<uint16_t>((static_cast<int>(p.r * 31 + .5f) << 11) | (static_cast<int>(p.g * 63 + .5f) << 5) | static_cast<int>(p.b * 31 + .5f)); }
Px Unpack(uint16_t v)
{
	const int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
	return { ((r << 3) | (r >> 2)) / 255.f, ((g << 2) | (g >> 4)) / 255.f, ((b << 3) | (b >> 2)) / 255.f, 1.f };
}
Px Mix(const Px &a, const Px &b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1.f }; }

Image Decode(const Bytes &bytes, uint32_t w, uint32_t h, bool bc3)
{
	Image out(size_t(w) * h);
	const uint8_t *at = bytes.data();
	for (uint32_t by = 0; by < h; by += 4) for (uint32_t bx = 0; bx < w; bx += 4, at += bc3 ? 16 : 8) {
		const uint8_t *c = bc3 ? at + 8 : at;
		uint16_t ends[2]; uint32_t bits; uint64_t alpha = 0;
		memcpy(ends, c, 4); memcpy(&bits, c + 4, 4);
		if (bc3) memcpy(&alpha, at, 8);
		Px pal[4] = { Unpack(ends[0]), Unpack(ends[1]) };
		if (bc3 || ends[0] > ends[1]) { pal[2] = Mix(pal[0], pal[1], 1 / 3.f); pal[3] = Mix(pal[0], pal[1], 2 / 3.f); }
		else { pal[2] = Mix(pal[0], pal[1], .5f); pal[3] = { 0, 0, 0, 0 }; }
		for (uint32_t i = 0; i < 16; ++i) {
			Px p = pal[(bits >> (2 * i)) & 3];
			if (bc3) {
				const int a0 = at[0], a1 = at[1], k = static_cast<int>((alpha >> (16 + 3 * i)) & 7);
				const double v = k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1) / 7.0 : k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5.0;
				p.a = static_cast<float>(v / 255.0);
			}
			out[size_t(by + i / 4) * w + bx + i % 4] = p;
		}
	}
	return out;
}

// Good enough for the picture a test starts from: the brightest and the darkest texel of a block are its ends.
Bytes Encode(const Image &img, uint32_t w, uint32_t h, bool bc3)
{
	Bytes out;
	for (uint32_t by = 0; by < h; by += 4) for (uint32_t bx = 0; bx < w; bx += 4) {
		Px t[16]; Px lo{ 1, 1, 1, 1 }, hi{ 0, 0, 0, 0 }; bool holes = false; float aLo = 1, aHi = 0;
		for (int i = 0; i < 16; ++i) {
			t[i] = img[size_t(by + i / 4) * w + bx + i % 4];
			aLo = (std::min)(aLo, t[i].a); aHi = (std::max)(aHi, t[i].a);
			if (!bc3 && t[i].a < .5f) { holes = true; continue; }
			if (t[i].r + t[i].g + t[i].b < lo.r + lo.g + lo.b) lo = t[i];
			if (t[i].r + t[i].g + t[i].b > hi.r + hi.g + hi.b) hi = t[i];
		}
		uint16_t e[2] = { Pack(hi), Pack(lo) };
		if (holes ? e[0] > e[1] : e[0] < e[1]) std::swap(e[0], e[1]);
		const Px a = Unpack(e[0]), b = Unpack(e[1]);
		uint32_t bits = 0;
		const bool four = bc3 || e[0] > e[1];
		for (int i = 0; i < 16; ++i) {
			uint32_t best = 0; float least = 1e9f;
			for (uint32_t k = 0; k < (four ? 4u : 3u); ++k) {
				const Px p = k == 0 ? a : k == 1 ? b : four ? Mix(a, b, k == 2 ? 1 / 3.f : 2 / 3.f) : Mix(a, b, .5f);
				const float d = (p.r - t[i].r) * (p.r - t[i].r) + (p.g - t[i].g) * (p.g - t[i].g) + (p.b - t[i].b) * (p.b - t[i].b);
				if (d < least) { least = d; best = k; }
			}
			if (!bc3 && t[i].a < .5f) best = 3;
			bits |= best << (2 * i);
		}
		if (bc3) {
			const int a0 = static_cast<int>(aHi * 255 + .5f), a1 = static_cast<int>(aLo * 255 + .5f);
			uint64_t block = uint64_t(a0) | (uint64_t(a1) << 8);
			for (int i = 0; i < 16; ++i) {
				const int q = a0 == a1 ? 7 : static_cast<int>((t[i].a * 255 - a1) / (a0 - a1) * 7 + .5f);
				block |= uint64_t(q == 7 ? 0 : q == 0 ? 1 : 8 - q) << (16 + 3 * i);
			}
			out.insert(out.end(), reinterpret_cast<uint8_t *>(&block), reinterpret_cast<uint8_t *>(&block) + 8);
		}
		out.insert(out.end(), reinterpret_cast<uint8_t *>(e), reinterpret_cast<uint8_t *>(e) + 4);
		out.insert(out.end(), reinterpret_cast<uint8_t *>(&bits), reinterpret_cast<uint8_t *>(&bits) + 4);
	}
	return out;
}

// What a level should be: light averaged over the texels under it, each as much as it is seen.
Image Shrink(const Image &img, uint32_t w, uint32_t h, uint32_t level)
{
	const uint32_t n = 1u << level, lw = w >> level, lh = h >> level;
	Image out(size_t(lw) * lh);
	for (uint32_t y = 0; y < lh; ++y) for (uint32_t x = 0; x < lw; ++x) {
		double c[3]{}, weight = 0, alpha = 0;
		for (uint32_t j = 0; j < n; ++j) for (uint32_t i = 0; i < n; ++i) {
			const Px &p = img[size_t(y * n + j) * w + x * n + i];
			const double k = (1 + 15 * p.a) / 16;
			c[0] += Light(p.r) * k; c[1] += Light(p.g) * k; c[2] += Light(p.b) * k; weight += k; alpha += p.a;
		}
		out[size_t(y) * lw + x] = { float(Code(c[0] / weight)), float(Code(c[1] / weight)), float(Code(c[2] / weight)), float(alpha / (n * n)) };
	}
	return out;
}

struct Lab {
	ID3D11Device *dev = nullptr; ID3D11DeviceContext *ctx = nullptr;
	ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr;
	ID3D11SamplerState *smp = nullptr; ID3D11BlendState *bs = nullptr; ID3D11DepthStencilState *ds = nullptr; ID3D11RasterizerState *rs = nullptr;
	TexArrayPool pool;
	uint64_t key = 0;

	ID3DBlob *Compile(const char *src, const char *entry, const char *profile)
	{
		ID3DBlob *code = nullptr, *err = nullptr;
		if (FAILED(D3DCompile(src, strlen(src), entry, nullptr, nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err)))
			std::printf("%s: %s\n", entry, err ? static_cast<const char *>(err->GetBufferPointer()) : "?");
		if (err) err->Release();
		return code;
	}
	ID3D11PixelShader *Pixel(const char *entry)
	{
		ID3D11PixelShader *out = nullptr;
		if (ID3DBlob *code = Compile(kBcEncodeShader, entry, "ps_5_0")) { dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out); code->Release(); }
		return out;
	}
	bool Init()
	{
		const D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &fl, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return false;
		static const char kVs[] = "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1); }"
		                          "float4 ps() : SV_Target { return 0; }";
		ID3DBlob *code = Compile(kVs, "main", "vs_5_0"), *plain = Compile(kVs, "ps", "ps_5_0");
		if (!code || !plain) return false;
		dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs);
		dev->CreatePixelShader(plain->GetBufferPointer(), plain->GetBufferSize(), nullptr, &ps);
		code->Release(); plain->Release();
		const CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT); const CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
		CD3D11_DEPTH_STENCIL_DESC dd(D3D11_DEFAULT); dd.DepthEnable = FALSE;
		CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT); rd.CullMode = D3D11_CULL_NONE;
		dev->CreateSamplerState(&sd, &smp); dev->CreateBlendState(&bd, &bs); dev->CreateDepthStencilState(&dd, &ds); dev->CreateRasterizerState(&rd, &rs);
		pool.Init(dev, ctx);
		pool.SetMipGenPipeline(vs, ps, smp, bs, ds, rs);
		pool.SetBcEncoder(Pixel("PsMipSource"), Pixel("PsBcColour"), Pixel("PsBcAlpha"));
		return vs && ps && smp && bs && ds && rs;
	}
	ID3D11Texture2D *Source(const Bytes &bytes, uint32_t w, uint32_t h, bool bc3)
	{
		const CD3D11_TEXTURE2D_DESC td(bc3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC1_UNORM, w, h, 1, 1);
		const D3D11_SUBRESOURCE_DATA sd{ bytes.data(), w / 4 * (bc3 ? 16u : 8u), 0 };
		ID3D11Texture2D *tex = nullptr;
		dev->CreateTexture2D(&td, &sd, &tex);
		return tex;
	}
	Bytes Read(ID3D11Texture2D *tex, uint32_t slice, uint32_t level)
	{
		D3D11_TEXTURE2D_DESC td{};
		tex->GetDesc(&td);
		const uint32_t w = td.Width >> level, h = td.Height >> level, sub = D3D11CalcSubresource(level, slice, td.MipLevels);
		const bool bc3 = td.Format == DXGI_FORMAT_BC3_UNORM || td.Format == DXGI_FORMAT_BC3_TYPELESS;
		const CD3D11_TEXTURE2D_DESC rd(td.Format, w, h, 1, 1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
		ID3D11Texture2D *cpu = nullptr;
		Bytes out;
		if (FAILED(dev->CreateTexture2D(&rd, nullptr, &cpu))) return out;
		ctx->CopySubresourceRegion(cpu, 0, 0, 0, 0, tex, sub, nullptr);
		D3D11_MAPPED_SUBRESOURCE m{};
		if (SUCCEEDED(ctx->Map(cpu, 0, D3D11_MAP_READ, 0, &m))) {
			for (uint32_t y = 0; y < h / 4; ++y) {
				const uint8_t *row = static_cast<const uint8_t *>(m.pData) + size_t(y) * m.RowPitch;
				out.insert(out.end(), row, row + w / 4 * (bc3 ? 16 : 8));
			}
			ctx->Unmap(cpu, 0);
		}
		cpu->Release();
		return out;
	}

	// Puts a picture through the pool and compares every level with what it should be.
	void Run(const char *name, uint32_t w, uint32_t h, bool bc3, double colourMost, double alphaMost, const std::function<Px(uint32_t, uint32_t)> &paint,
	         double greenLeast = 0)
	{
		Image img(size_t(w) * h);
		for (uint32_t y = 0; y < h; ++y) for (uint32_t x = 0; x < w; ++x) img[size_t(y) * w + x] = paint(x, y);
		const Bytes bytes = Encode(img, w, h, bc3);
		img = Decode(bytes, w, h, bc3);
		ID3D11Texture2D *src = Source(bytes, w, h, bc3);
		// What was bound before has to be bound after.
		const D3D11_VIEWPORT vp{ 3, 4, 50, 60, 0, 1 };
		ctx->RSSetViewports(1, &vp);
		const TexArrayHandle at = pool.ResolveOrUpload(src, ++key, 1, 0);
		D3D11_VIEWPORT now{}; UINT count = 1;
		ctx->RSGetViewports(&count, &now);
		Check(memcmp(&vp, &now, sizeof(vp)) == 0, "%s: the state of the picture is left as it was", name);
		Check(at.Valid(), "%s: is in the pool", name);
		if (!at.Valid()) { src->Release(); return; }
		ID3D11Resource *res = nullptr;
		pool.BucketSrv(at.bucketId)->GetResource(&res);
		ID3D11Texture2D *tex = static_cast<ID3D11Texture2D *>(res);
		D3D11_TEXTURE2D_DESC td{};
		tex->GetDesc(&td);
		Check(td.Format == (bc3 ? DXGI_FORMAT_BC3_UNORM : DXGI_FORMAT_BC1_UNORM), "%s: stays compressed", name);
		Check(td.MipLevels == BcMipCount(w, h) && (w >> (td.MipLevels - 1)) >= 4 && (h >> (td.MipLevels - 1)) >= 4, "%s: %u levels", name, td.MipLevels);
		Check(Read(tex, at.sliceIdx, 0) == bytes, "%s: the picture itself is not touched", name);
		for (uint32_t level = 1; level < td.MipLevels; ++level) {
			const uint32_t lw = w >> level, lh = h >> level;
			const Image got = Decode(Read(tex, at.sliceIdx, level), lw, lh, bc3), want = Shrink(img, w, h, level);
			double alpha = 0, seen = 0, green = 0;
			for (size_t i = 0; i < got.size(); ++i) {
				const double k = bc3 ? 1.0 : got[i].a;
				alpha += got[i].a - want[i].a;
				green += k * got[i].g;
				seen += k;
			}
			const auto offBy = [&](const Image &shot) {
				double sum = 0, all = 0;
				for (size_t i = 0; i < shot.size(); ++i) {
					const Px &p = shot[i], &q = want[i];
					const double k = bc3 ? 1.0 : p.a;
					sum += k * ((p.r - q.r) * (p.r - q.r) + (p.g - q.g) * (p.g - q.g) + (p.b - q.b) * (p.b - q.b));
					all += k;
				}
				return 255 * std::sqrt(sum / (3 * (std::max)(all, 1.0)));
			};
			// A block holds colours of one line only. Where a small level changes in two ways within a block nobody can keep it,
			// so there the pool has to be as good as the plain way at least.
			const double colour = offBy(got), plain = offBy(Decode(Encode(want, lw, lh, bc3), lw, lh, bc3));
			alpha = 255 * std::fabs(alpha / got.size());
			std::printf("  %s level %u: colour %.1f (plain way %.1f), alpha %.1f of 255\n", name, level, colour, plain, alpha);
			Check(colour <= (std::max)(colourMost, plain), "%s: level %u is off by %.1f", name, level, colour);
			Check(seen > 0 && green / seen >= greenLeast, "%s: level %u is dark, %.2f", name, level, green / (std::max)(seen, 1.0));
			Check(alpha <= alphaMost, "%s: the alpha of level %u is off by %.1f", name, level, alpha);
		}
		res->Release();
		src->Release();
	}
};

} // namespace

int main()
{
	std::puts("[bc_encode]");
	Lab lab;
	if (!lab.Init()) { std::puts("FAIL: no device"); return 1; }

	const auto wall = [](uint32_t x, uint32_t y) { return Px{ .35f + .25f * std::sin(x * .05f), .4f + .2f * std::sin(y * .07f), .3f + .1f * std::sin((x + y) * .03f), 1.f }; };
	const auto bricks = [](uint32_t x, uint32_t y) { const bool gap = y % 16 < 2 || (x + (y / 16 % 2) * 16) % 32 < 2; return gap ? Px{ .75f, .74f, .7f, 1 } : Px{ .5f, .22f, .15f, 1 }; };
	const auto leaves = [](uint32_t x, uint32_t y) { const int dx = int(x % 24) - 12, dy = int(y % 24) - 12; return dx * dx + dy * dy < 90 ? Px{ .3f, .55f, .15f, 1 } : Px{ 0, 0, 0, 0 }; };
	const auto glass = [](uint32_t x, uint32_t y) { return Px{ .2f, .3f, .5f, .15f + .7f * (.5f + .5f * std::sin((x + 2 * y) * .04f)) }; };
	const auto unused = [](uint32_t x, uint32_t y) { return Px{ .3f + .3f * std::sin(x * .04f), .5f, .2f + .1f * std::sin(y * .05f), 0 }; };

	lab.Run("wall 256x256", 256, 256, false, 7, 1, wall);
	lab.Run("wall 1024x512", 1024, 512, false, 7, 1, wall);
	lab.Run("bricks 256x128", 256, 128, false, 12, 1, bricks);
	lab.Run("leaves 256x256", 256, 256, false, 16, 255, leaves, .5); // half of it is black holes, and it must not get dark
	lab.Run("glass 128x256", 128, 256, true, 7, 3, glass);
	lab.Run("alpha of no use 128x128", 128, 128, true, 12, 2, unused);
	lab.Run("wall again 256x256", 256, 256, false, 7, 1, wall); // the slice beside the first one
	Check(lab.pool.EstimatedMipGenBytes() == 0ull, "compressed levels do not count as unpacked ones");

	// The first of the two walls must still be what it was.
	const TexArrayHandle first = lab.pool.Peek(1);
	Check(first.Valid(), "the first wall is still there");

	std::puts("  sizes");
	Check(IsBcMipSource(DXGI_FORMAT_BC1_UNORM, 1024, 1024) && BcMipCount(1024, 1024) == kBcMaxLevels, "the largest size has a corner for every level");
	Check(!IsBcMipSource(DXGI_FORMAT_BC1_UNORM, 128, 16), "a line of a road sign is unpacked as before");
	Check(!IsBcMipSource(DXGI_FORMAT_BC2_UNORM, 256, 256) && !IsBcMipSource(DXGI_FORMAT_B8G8R8A8_UNORM, 256, 256), "other formats are not for it");
	Check(!IsBcMipSource(DXGI_FORMAT_BC1_UNORM, 768, 768), "a size that cannot be halved to the end is left alone");
	for (uint32_t a = 1; a < kBcMaxLevels; ++a) {
		const BcCorner p = BcLevelCorner(a); const uint32_t s = 256u >> a;
		Check(p.x + s <= kBcAtlasW && p.y + s <= kBcAtlasH, "level %u is inside of the target", a);
		for (uint32_t b = a + 1; b < kBcMaxLevels; ++b) {
			const BcCorner q = BcLevelCorner(b); const uint32_t t = 256u >> b;
			Check(p.x + s <= q.x || q.x + t <= p.x || p.y + s <= q.y || q.y + t <= p.y, "levels %u and %u do not overlap", a, b);
		}
	}
	lab.pool.Shutdown();
	std::printf("bc_encode: %d failure(s)\n", g_failures);
	return g_failures ? 1 : 0;
}
