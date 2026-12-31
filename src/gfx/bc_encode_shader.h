// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>

namespace mc::gfx {

// The smaller pictures of a compressed texture stay compressed: unpacked they take eleven times the memory, and a city of
// single-level textures does not fit. Every level but the first is packed here, all of them into one small target, one
// after another, and copied from there. See TexArrayPool::BuildBcMips.
constexpr uint32_t kBcAtlasW = 192u, kBcAtlasH = 128u; // blocks: the second level of 1024x1024 with the rest beside it
constexpr uint32_t kBcMaxLevels = 9u;                  // 1024 down to 4

struct BcCorner { uint32_t x, y; };
// Where a level lies in that target, the same place for every size of texture.
constexpr BcCorner BcLevelCorner(uint32_t level) noexcept
{
	return level < 2u ? BcCorner{ 0u, 0u } : BcCorner{ 128u, 128u - (256u >> (level - 1u)) };
}

inline constexpr char kBcEncodeShader[] = R"HLSL(
Texture2D<float4> source : register(t0);
cbuffer BcLevel : register(b0) { uint4 job; }; // the level, the corner of its blocks in the target

float3 ToLight(float3 c) { return c <= 0.04045f ? c / 12.92f : pow(max(c + 0.055f, 0.0f) / 1.055f, 2.4f); }
float3 ToCode(float3 l) { l = saturate(l); return l <= 0.0031308f ? l * 12.92f : 1.055f * pow(max(l, 1e-6f), 1.0f / 2.4f) - 0.055f; }

// A hole in a leaf is mostly black: averaged as it is it would darken every distant tree. A texel counts as much as it is
// seen, a sixteenth at the least, because some textures keep nothing of use in their alpha.
float4 PsMipSource(float4 pos : SV_Position) : SV_Target
{
	const float4 c = source.Load(int3(pos.xy, 0));
	const float weight = (1.0f + 15.0f * saturate(c.a)) / 16.0f;
	return float4(ToCode(ToLight(c.rgb) * weight), weight);
}

float4 Texel(uint2 at)
{
	const float4 c = source.Load(int3(at, job.x)); // through a view that gives light, not codes
	return float4(ToCode(c.rgb / max(c.a, 1.0f / 16.0f)), saturate((16.0f * c.a - 1.0f) / 15.0f));
}

uint Pack565(float3 c)
{
	const uint3 q = uint3(saturate(c) * float3(31.0f, 63.0f, 31.0f) + 0.5f);
	return (q.r << 11) | (q.g << 5) | q.b;
}

float3 Unpack565(uint v)
{
	const uint3 q = uint3(v >> 11, (v >> 5) & 63u, v & 31u);
	return float3((q.r << 3) | (q.r >> 2), (q.g << 2) | (q.g >> 4), (q.b << 3) | (q.b >> 2)) / 255.0f;
}

// The two ends of the line that runs through the colours of a block.
void Ends(float3 c[16], float seen[16], out float3 a, out float3 b)
{
	uint i;
	float3 mid = 0.0f;
	float n = 0.0f;
	[unroll] for (i = 0u; i < 16u; ++i) { mid += c[i] * seen[i]; n += seen[i]; }
	mid /= max(n, 1.0f);
	float3 same = 0.0f, mixed = 0.0f; // rr gg bb, rg rb gb
	[unroll] for (i = 0u; i < 16u; ++i) {
		const float3 d = (c[i] - mid) * seen[i];
		same += d * d;
		mixed += d.rrg * d.gbb;
	}
	float3 axis = same.r >= max(same.g, same.b) ? float3(same.r, mixed.r, mixed.g)
	            : same.g >= same.b ? float3(mixed.r, same.g, mixed.b) : float3(mixed.g, mixed.b, same.b);
	[unroll] for (i = 0u; i < 4u; ++i) {
		axis = float3(dot(axis, float3(same.r, mixed.r, mixed.g)), dot(axis, float3(mixed.r, same.g, mixed.b)),
		              dot(axis, float3(mixed.g, mixed.b, same.b)));
		axis /= max(max(abs(axis.r), abs(axis.g)), max(abs(axis.b), 1e-12f));
	}
	float lo = 0.0f, hi = 0.0f;
	const float len = max(dot(axis, axis), 1e-6f);
	[unroll] for (i = 0u; i < 16u; ++i) {
		const float t = seen[i] > 0.0f ? dot(c[i] - mid, axis) / len : 0.0f;
		lo = min(lo, t);
		hi = max(hi, t);
	}
	a = saturate(mid + axis * hi);
	b = saturate(mid + axis * lo);
}

// The same colours again: with the steps they took, which ends would have fitted best?
void Refine(float3 c[16], float seen[16], float steps, inout float3 a, inout float3 b)
{
	const float3 along = a - b;
	const float len = dot(along, along);
	if (len < 1e-5f) return;
	float aa = 0.0f, bb = 0.0f, ab = 0.0f;
	float3 ax = 0.0f, bx = 0.0f;
	[unroll] for (uint i = 0u; i < 16u; ++i) {
		const float t = round(saturate(dot(c[i] - b, along) / len) * steps) / steps, u = 1.0f - t;
		aa += seen[i] * t * t;
		bb += seen[i] * u * u;
		ab += seen[i] * t * u;
		ax += seen[i] * t * c[i];
		bx += seen[i] * u * c[i];
	}
	const float det = aa * bb - ab * ab;
	if (abs(det) < 1e-3f) return;
	a = saturate((ax * bb - bx * ab) / det);
	b = saturate((bx * aa - ax * ab) / det);
}

// holes: a block with transparent texels has three colours instead of four, and is told apart by the order of its ends.
uint2 ColourBlock(float3 c[16], float seen[16], bool holes)
{
	const float steps = holes ? 2.0f : 3.0f;
	float3 a, b;
	Ends(c, seen, a, b);
	Refine(c, seen, steps, a, b);
	uint first = Pack565(a), second = Pack565(b);
	if (holes ? first > second : first < second) { const uint t = first; first = second; second = t; }
	a = Unpack565(first);
	b = Unpack565(second);
	const float3 along = a - b;
	const float len = dot(along, along);
	uint bits = 0u;
	[unroll] for (uint i = 0u; i < 16u; ++i) {
		const uint t = first == second ? (uint)steps : (uint)(saturate(dot(c[i] - b, along) / max(len, 1e-6f)) * steps + 0.5f);
		uint code = holes ? (t == 2u ? 0u : t == 1u ? 2u : 1u) : (t == 3u ? 0u : t == 2u ? 2u : t == 1u ? 3u : 1u);
		if (holes && seen[i] <= 0.0f) code = 3u;
		bits |= code << (2u * i);
	}
	return uint2(first | (second << 16), bits);
}

uint2 PsBcColour(float4 pos : SV_Position) : SV_Target
{
	const uint2 corner = (uint2(pos.xy) - job.yz) * 4u;
	float3 c[16];
	float seen[16];
	bool holes = false;
	[unroll] for (uint i = 0u; i < 16u; ++i) {
		const float4 t = Texel(corner + uint2(i & 3u, i >> 2));
		c[i] = t.rgb;
		seen[i] = t.a < 0.4f ? 0.0f : 1.0f; // near what the game compares with
		holes = holes || t.a < 0.4f;
	}
	return ColourBlock(c, seen, holes);
}

uint4 PsBcAlpha(float4 pos : SV_Position) : SV_Target
{
	const uint2 corner = (uint2(pos.xy) - job.yz) * 4u;
	float3 c[16];
	float seen[16], alpha[16];
	float lo = 1.0f, hi = 0.0f;
	uint i;
	[unroll] for (i = 0u; i < 16u; ++i) {
		const float4 t = Texel(corner + uint2(i & 3u, i >> 2));
		c[i] = t.rgb;
		seen[i] = 1.0f;
		alpha[i] = t.a;
		lo = min(lo, t.a);
		hi = max(hi, t.a);
	}
	const uint first = (uint)(hi * 255.0f + 0.5f), second = (uint)(lo * 255.0f + 0.5f);
	uint low = first | (second << 8), high = 0u;
	[unroll] for (i = 0u; i < 16u; ++i) {
		// 7 is the first end, 0 the second one; in the block they are 0 and 1, and 2 to 7 lie between them.
		const uint t = first == second ? 7u : (uint)(saturate((alpha[i] * 255.0f - second) / (float)(first - second)) * 7.0f + 0.5f);
		const uint code = t == 7u ? 0u : t == 0u ? 1u : 8u - t;
		const uint at = 16u + 3u * i;
		if (at < 32u) low |= code << at;
		if (at >= 32u) high |= code << (at - 32u);
		else if (at > 29u) high |= code >> (32u - at);
	}
	return uint4(low, high, ColourBlock(c, seen, false));
}
)HLSL";

} // namespace mc::gfx
