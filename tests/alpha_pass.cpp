// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "gfx/alpha_pass.h"

#include <cmath>
#include <cstdio>
#include <random>

using namespace mc::gfx;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

// PassFfpAlphaTest and the alpha part of PsFfp in d3d11_shaders.cpp, for one pixel.
static bool Passes(uint32_t func, uint32_t ref, float a)
{
	const uint32_t a8 = static_cast<uint32_t>(std::floor((a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a) * 255.0f + 0.5f));
	switch (func) {
	case 1u: return false;
	case 2u: return a8 < ref;
	case 3u: return a8 == ref;
	case 4u: return a8 <= ref;
	case 5u: return a8 > ref;
	case 6u: return a8 != ref;
	case 7u: return a8 >= ref;
	default: return true;
	}
}
static float Pick(uint32_t arg, float cur, float diff, float tex, float factor)
{
	const uint32_t base = arg & 15u;
	float          v    = base == 0u ? diff : base == 2u ? tex : base == 3u ? factor : base == 4u ? 0.3f : cur;
	return arg & 16u ? 1.0f - v : v;
}
static float Shade(const AlphaPassIn &in, const float tex[4], float diff)
{
	float cur = diff;
	for (uint32_t s = 0u; s < 4u; ++s) {
		const AlphaStage &st = in.stages[s];
		if (st.colorOp <= 1u || st.alphaOp <= 1u) break;
		const bool uses = (st.alphaOp != 3u && (st.arg1 & 15u) == 2u) || (st.alphaOp >= 3u && (st.arg2 & 15u) == 2u);
		if (uses && !st.bound) continue;
		const float a = Pick(st.arg1, cur, diff, tex[s], in.factor), b = Pick(st.arg2, cur, diff, tex[s], in.factor);
		cur = st.alphaOp == 2u ? a : st.alphaOp == 3u ? b : st.alphaOp == 4u ? a * b : a + b > 1.0f ? 1.0f : a + b; // 7: ADD
	}
	return cur;
}

static AlphaPassIn Car(uint32_t func, uint32_t ref, AlphaSpan texture, float material)
{
	AlphaPassIn in;
	in.func = func;
	in.ref  = ref;
	in.diffuse = { material, material };
	in.stages[0] = { 4u, 4u, 2u, 0u, true, RangeOf(texture) };
	in.stages[1] = { 25u, 1u, 2u, 1u, true, {} }; // the reflection adds colour only
	return in;
}

int main()
{
	constexpr uint32_t kAtLeast = 7u, kLess = 2u, kGreater = 5u;
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, kSolidAlpha, 1.0f)) == AlphaPass::Solid, "a solid body: the first pass is a plain draw");
	Check(JudgeAlphaPass(Car(kLess, 128u, kSolidAlpha, 1.0f)) == AlphaPass::None, "and the second one is empty");
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, kSolidAlpha, 90.0f / 255.0f)) == AlphaPass::None, "clear glass: the first pass is empty");
	Check(JudgeAlphaPass(Car(kLess, 128u, kSolidAlpha, 90.0f / 255.0f)) == AlphaPass::All, "the second one needs no test");
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, kSolidAlpha, 128.0f / 255.0f)) == AlphaPass::All, "glass of exactly 128 belongs to the first");
	Check(JudgeAlphaPass(Car(kLess, 128u, kSolidAlpha, 128.0f / 255.0f)) == AlphaPass::None, "only");
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, { 130u, 255u }, 1.0f)) == AlphaPass::All, "soft but never below 128");
	Check(JudgeAlphaPass(Car(kLess, 128u, { 130u, 255u }, 1.0f)) == AlphaPass::None, "leaves nothing for the second");
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, kAnyAlpha, 1.0f)) == AlphaPass::Both, "a real cutout needs both");
	Check(JudgeAlphaPass(Car(kLess, 128u, kAnyAlpha, 1.0f)) == AlphaPass::Both, "passes");
	Check(JudgeAlphaPass(Car(kGreater, 0u, kSolidAlpha, 1.0f)) == AlphaPass::Solid, "more than nothing");
	Check(JudgeAlphaPass(Car(kGreater, 0u, { 0u, 255u }, 1.0f)) == AlphaPass::Both, "but 0 is left out");
	Check(JudgeAlphaPass(Car(8u, 0u, kSolidAlpha, 1.0f)) == AlphaPass::Both, "no test, nothing to say");
	Check(JudgeAlphaPass(Car(kAtLeast, 128u, kSolidAlpha, NAN)) == AlphaPass::Both, "a broken material is left alone");
	AlphaPassIn modified = Car(kLess, 128u, kSolidAlpha, 1.0f);
	modified.stages[0].arg1 = 2u | 16u;
	Check(JudgeAlphaPass(modified) == AlphaPass::Both, "1 - alpha is not followed");

	// Whatever is claimed has to be true of every pixel.
	std::mt19937 rng(7u);
	const auto   below = [&](uint32_t n) { return static_cast<uint32_t>(rng() % n); };
	uint32_t     wrong = 0u, none = 0u, all = 0u, solid = 0u;
	for (uint32_t round = 0u; round < 300000u; ++round) {
		AlphaPassIn in;
		in.func   = below(10u);
		in.ref    = below(4u) ? (below(2u) ? 128u : below(4u)) : below(256u);
		in.factor = static_cast<float>(below(3u) ? 255u : below(256u)) / 255.0f;
		const float d0 = static_cast<float>(below(2u) ? 255u : below(256u)) / 255.0f, d1 = below(3u) ? d0 : static_cast<float>(below(256u)) / 255.0f;
		in.diffuse = { d0 < d1 ? d0 : d1, d0 < d1 ? d1 : d0 };
		constexpr uint32_t ops[]{ 1u, 2u, 3u, 4u, 4u, 4u, 7u }, args[]{ 0u, 1u, 2u, 2u, 3u, 18u, 4u };
		const uint32_t     count = 1u + below(3u);
		for (uint32_t s = 0u; s < count; ++s) {
			const uint32_t a = below(2u) ? 255u : below(256u), b = below(2u) ? a : below(256u);
			in.stages[s] = { below(12u) ? 4u : 1u, ops[below(7u)], args[below(7u)], args[below(7u)], below(5u) != 0u,
				             RangeOf({ static_cast<uint8_t>(a < b ? a : b), static_cast<uint8_t>(a < b ? b : a) }) };
		}
		const AlphaPass pass = JudgeAlphaPass(in);
		none += pass == AlphaPass::None;
		all += pass == AlphaPass::All;
		solid += pass == AlphaPass::Solid;
		for (uint32_t pixel = 0u; pixel < 12u; ++pixel) {
			const auto between = [&](AlphaRange r) { // the ends most of all, and off by what filtering and interpolation may add
				const float t = pixel < 2u ? static_cast<float>(pixel) : static_cast<float>(below(1001u)) / 1000.0f;
				return (r.lo + (r.hi - r.lo) * t) * (1.0f + (static_cast<float>(below(3u)) - 1.0f) * 1e-6f);
			};
			float tex[4];
			for (uint32_t s = 0u; s < 4u; ++s) tex[s] = between(in.stages[s].texture);
			const float a      = Shade(in, tex, between(in.diffuse));
			const bool  passes = Passes(in.func, in.ref, a);
			if (pass == AlphaPass::None && passes) ++wrong;
			if ((pass == AlphaPass::All || pass == AlphaPass::Solid) && !passes) ++wrong;
			if (pass == AlphaPass::Solid && std::fabs(a - 1.0f) > 1e-4f) ++wrong;
		}
	}
	std::printf("none %u, all %u, solid %u, wrong %u\n", none, all, solid, wrong);
	Check(wrong == 0u, "a claim that is not true of every pixel");
	Check(none > 20000u && all > 5000u && solid > 2000u, "claims are made");

	Check(BlendsByAlpha(true, 5u, 6u, 1u, false) && !BlendsByAlpha(false, 5u, 6u, 1u, false), "the usual blending");
	Check(!BlendsByAlpha(true, 5u, 2u, 1u, false) && !BlendsByAlpha(true, 5u, 6u, 2u, false) && !BlendsByAlpha(true, 5u, 6u, 1u, true), "adding light or anything else stays");
	Check(AlphaPassHints(AlphaPass::Both, true) == kAlphaPassAsSet && AlphaPassHints(AlphaPass::None, true) == kAlphaPassAsSet, "no hint");
	Check(AlphaPassHints(AlphaPass::All, true) == kAlphaPassNoTest && AlphaPassHints(AlphaPass::Solid, false) == kAlphaPassNoTest, "blending stays");
	Check(AlphaPassHints(AlphaPass::Solid, true) == (kAlphaPassNoTest | kAlphaPassNoBlend), "neither is needed");

	uint32_t test = 1u, blend = 1u, dirty = 0u;
	{ const AlphaPassStates states(test, blend, dirty, kAlphaPassAsSet); Check(test == 1u && blend == 1u, "nothing asked"); }
	Check(dirty == 0u, "nothing to bind again");
	{
		const AlphaPassStates states(test, blend, dirty, kAlphaPassNoTest | kAlphaPassNoBlend);
		Check(test == 0u && blend == 0u && dirty == (AlphaPassStates::kTestDirty | AlphaPassStates::kBlendDirty), "off for the draw");
		dirty = 0u; // the draw binds them
	}
	Check(test == 1u && blend == 1u && dirty == (AlphaPassStates::kTestDirty | AlphaPassStates::kBlendDirty), "and as before after it");
	blend = dirty = 0u;
	{ const AlphaPassStates states(test, blend, dirty, kAlphaPassNoTest | kAlphaPassNoBlend); dirty = 0u; }
	Check(test == 1u && blend == 0u && dirty == AlphaPassStates::kTestDirty, "only what was on");

	std::printf("alpha_pass failures=%d\n", failures);
	return failures ? 1 : 0;
}
