// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The game draws a part with alpha twice: first the texels of alpha 128 and more, writing depth, then the rest without. A
// body of a car whose texture is solid, or a pane of glass that is equally clear all over, fills one of the two passes only.
// The other one shades every pixel to throw it away. What the alpha can be tells which of them draws nothing.
#pragma once
#include "texture_alpha.h"

#include <stdint.h>

namespace mc::gfx {

struct AlphaRange {
	float lo = 0.0f, hi = 1.0f;
};

inline AlphaRange RangeOf(AlphaSpan span) { return { static_cast<float>(span.lo) / 255.0f, static_cast<float>(span.hi) / 255.0f }; }

struct AlphaStage {
	uint32_t   colorOp = 1u, alphaOp = 1u, arg1 = 0u, arg2 = 0u; // D3DTOP_*, D3DTA_*
	bool       bound = false;                                    // has a texture
	AlphaRange texture{};
};

struct AlphaPassIn {
	uint32_t   func = 8u, ref = 0u; // D3DCMP_*, 0..255
	AlphaRange diffuse{};           // what the vertex shader hands over
	float      factor = 1.0f;       // alpha of D3DRS_TEXTUREFACTOR
	AlphaStage stages[4]{};
};

enum class AlphaPass : uint8_t {
	Both,  // some pixels may pass, some may not
	None,  // no pixel passes: the draw changes nothing
	All,   // every pixel passes: the test is not needed
	Solid, // and all of them have alpha 1: neither is blending over what is there
};

// Goes through the stages the way PsFfp does. What it does not know counts as any alpha.
inline AlphaRange AlphaAfterStages(const AlphaPassIn &in)
{
	constexpr AlphaRange any{ 0.0f, 1.0f };
	AlphaRange           current = in.diffuse;
	for (const AlphaStage &s : in.stages) {
		if (s.colorOp <= 1u || s.alphaOp <= 1u) break; // D3DTOP_DISABLE: nothing after it changes alpha
		const auto pick = [&](uint32_t arg) -> AlphaRange {
			switch (arg) { // with D3DTA_COMPLEMENT or D3DTA_ALPHAREPLICATE it is none of these
			case 0u: return in.diffuse;
			case 1u: return current;
			case 2u: return s.texture;
			case 3u: return { in.factor, in.factor };
			default: return any;
			}
		};
		const bool first = s.alphaOp == 2u, second = s.alphaOp == 3u, product = s.alphaOp == 4u;
		if (!first && !second && !product) {
			current = any;
			continue;
		}
		const bool usesTexture = (!second && (s.arg1 & 15u) == 2u) || (!first && (s.arg2 & 15u) == 2u);
		if (usesTexture && !s.bound) continue; // a stage without its texture is left out
		const AlphaRange a = pick(s.arg1), b = pick(s.arg2);
		current = first ? a : second ? b : AlphaRange{ a.lo * b.lo, a.hi * b.hi };
	}
	return current;
}

inline AlphaPass JudgeAlphaPass(const AlphaPassIn &in)
{
	const AlphaRange a = AlphaAfterStages(in);
	if (!(a.lo >= 0.0f && a.hi <= 1.0f && a.lo <= a.hi)) return AlphaPass::Both;
	// The shader compares whole steps of 1/255. A tenth of a step is more than interpolation and filtering can be off by.
	const float low = a.lo * 255.0f + 0.4f, high = a.hi * 255.0f + 0.6f;
	const uint32_t lo = static_cast<uint32_t>(low), hi = high >= 255.0f ? 255u : static_cast<uint32_t>(high), ref = in.ref & 255u;
	bool none = false, all = false;
	switch (in.func) {
	case 1u: none = true; break;                                // NEVER
	case 2u: none = lo >= ref; all = hi < ref; break;           // LESS
	case 3u: none = ref < lo || ref > hi; break;                // EQUAL
	case 4u: none = lo > ref; all = hi <= ref; break;           // LESSEQUAL
	case 5u: none = hi <= ref; all = lo > ref; break;           // GREATER
	case 6u: all = ref < lo || ref > hi; break;                 // NOTEQUAL
	case 7u: none = hi < ref; all = lo >= ref; break;           // GREATEREQUAL
	default: break;                                             // ALWAYS is no test
	}
	if (none) return AlphaPass::None;
	if (!all) return AlphaPass::Both;
	return a.lo >= 1.0f ? AlphaPass::Solid : AlphaPass::All;
}

// Alpha 1 over what is there is the same as no blending.
inline bool BlendsByAlpha(bool enabled, uint32_t source, uint32_t target, uint32_t op, bool separate)
{
	return enabled && source == 5u && target == 6u && op == 1u && !separate; // SRCALPHA, INVSRCALPHA, ADD
}

// What the draw command carries: which of the two states the draw can do without.
enum AlphaPassHint : uint32_t { kAlphaPassAsSet = 0u, kAlphaPassNoTest = 1u, kAlphaPassNoBlend = 2u };

inline uint32_t AlphaPassHints(AlphaPass pass, bool blendsByAlpha)
{
	if (pass == AlphaPass::Solid) return kAlphaPassNoTest | (blendsByAlpha ? static_cast<uint32_t>(kAlphaPassNoBlend) : 0u);
	return pass == AlphaPass::All ? static_cast<uint32_t>(kAlphaPassNoTest) : static_cast<uint32_t>(kAlphaPassAsSet);
}

// Switches them off for the time of one draw. [RenderThread]
class AlphaPassStates {
public:
	static constexpr uint32_t kTestDirty = 0x0008u, kBlendDirty = 0x0080u; // see D3D11Executor::RsDirtyBits

	AlphaPassStates(uint32_t &test, uint32_t &blend, uint32_t &dirty, uint32_t hints) : m_test(test), m_blend(blend), m_dirty(dirty), m_hadTest(test), m_hadBlend(blend)
	{
		if (hints & kAlphaPassNoTest) test = 0u;
		if (hints & kAlphaPassNoBlend) blend = 0u;
		MarkChanged();
	}
	~AlphaPassStates()
	{
		MarkChanged();
		m_test  = m_hadTest;
		m_blend = m_hadBlend;
	}
	AlphaPassStates(const AlphaPassStates &)            = delete;
	AlphaPassStates &operator=(const AlphaPassStates &) = delete;

private:
	void MarkChanged()
	{
		if (m_test != m_hadTest) m_dirty |= kTestDirty;
		if (m_blend != m_hadBlend) m_dirty |= kBlendDirty;
	}
	uint32_t      &m_test, &m_blend, &m_dirty;
	const uint32_t m_hadTest, m_hadBlend;
};

} // namespace mc::gfx
