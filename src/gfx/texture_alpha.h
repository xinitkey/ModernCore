// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The lowest and the highest alpha of a texture, 0..255, found out while it is uploaded. The game draws everything whose
// texture has room for alpha in two passes, also when all of it is solid, see alpha_pass.h.
#pragma once
#include <emmintrin.h>
#include <stddef.h>
#include <stdint.h>

namespace mc::gfx {

struct AlphaSpan {
	uint8_t lo = 0u, hi = 255u;

	bool Everything() const { return lo == 0u && hi == 255u; }
	void Add(uint32_t from, uint32_t to)
	{
		if (from < lo) lo = static_cast<uint8_t>(from);
		if (to > hi) hi = static_cast<uint8_t>(to);
	}
};

constexpr AlphaSpan kAnyAlpha{ 0u, 255u };
constexpr AlphaSpan kSolidAlpha{ 255u, 255u };

// DXT1: a block whose first colour is not the greater one has a transparent fourth colour.
inline AlphaSpan AlphaOfBc1(const uint8_t *blocks, size_t count)
{
	const __m128i low = _mm_set1_epi32(0xFFFF), pairs = _mm_set1_epi32(0x55555555), none = _mm_setzero_si128();
	size_t i = 0;
	for (; i + 4u <= count; i += 4u) {
		const __m128 a = _mm_castsi128_ps(_mm_loadu_si128(reinterpret_cast<const __m128i *>(blocks + i * 8u)));
		const __m128 b = _mm_castsi128_ps(_mm_loadu_si128(reinterpret_cast<const __m128i *>(blocks + i * 8u + 16u)));
		const __m128i ends  = _mm_castps_si128(_mm_shuffle_ps(a, b, _MM_SHUFFLE(2, 0, 2, 0)));
		const __m128i codes = _mm_castps_si128(_mm_shuffle_ps(a, b, _MM_SHUFFLE(3, 1, 3, 1)));
		const __m128i four  = _mm_cmpgt_epi32(_mm_and_si128(ends, low), _mm_srli_epi32(ends, 16));
		const __m128i third = _mm_and_si128(_mm_and_si128(codes, _mm_srli_epi32(codes, 1)), pairs);
		if (_mm_movemask_epi8(_mm_or_si128(four, _mm_cmpeq_epi32(third, none))) != 0xFFFF) return kAnyAlpha;
	}
	for (; i < count; ++i) {
		const uint8_t *p     = blocks + i * 8u;
		const uint32_t codes = p[4] | static_cast<uint32_t>(p[5]) << 8u | static_cast<uint32_t>(p[6]) << 16u | static_cast<uint32_t>(p[7]) << 24u;
		if ((p[0] | p[1] << 8) <= (p[2] | p[3] << 8) && (codes & codes >> 1u & 0x55555555u) != 0u) return kAnyAlpha;
	}
	return kSolidAlpha;
}

// DXT2 and DXT3: four bits for every texel.
inline AlphaSpan AlphaOfBc2(const uint8_t *blocks, size_t count)
{
	uint32_t lo = 15u, hi = 0u;
	for (size_t i = 0; i < count && (lo > 0u || hi < 15u); ++i)
		for (size_t k = 0; k < 8u; ++k) {
			const uint32_t a = blocks[i * 16u + k] & 15u, b = blocks[i * 16u + k] >> 4u;
			const uint32_t least = a < b ? a : b, most = a < b ? b : a;
			if (least < lo) lo = least;
			if (most > hi) hi = most;
		}
	return { static_cast<uint8_t>(lo * 17u), static_cast<uint8_t>(hi * 17u) };
}

// The eight values a DXT4 or DXT5 block can name.
inline void Bc3AlphaValues(uint32_t a0, uint32_t a1, uint8_t out[8])
{
	out[0] = static_cast<uint8_t>(a0);
	out[1] = static_cast<uint8_t>(a1);
	if (a0 > a1) {
		for (uint32_t c = 2u; c < 8u; ++c) out[c] = static_cast<uint8_t>(((8u - c) * a0 + (c - 1u) * a1) / 7u);
	} else {
		for (uint32_t c = 2u; c < 6u; ++c) out[c] = static_cast<uint8_t>(((6u - c) * a0 + (c - 1u) * a1) / 5u);
		out[6] = 0u;
		out[7] = 255u;
	}
}

inline AlphaSpan AlphaOfBc3(const uint8_t *blocks, size_t count)
{
	AlphaSpan span{ 255u, 0u };
	for (size_t i = 0; i < count && !span.Everything(); ++i) {
		const uint8_t *p  = blocks + i * 16u;
		const uint32_t a0 = p[0], a1 = p[1];
		const uint32_t low = p[2] | static_cast<uint32_t>(p[3]) << 8u | static_cast<uint32_t>(p[4]) << 16u | static_cast<uint32_t>(p[5]) << 24u;
		const uint32_t high = p[6] | static_cast<uint32_t>(p[7]) << 8u;
		if (low == 0u && high == 0u) {
			span.Add(a0, a0);
			continue;
		}
		if (a0 > a1 && a1 >= span.lo && a0 <= span.hi) continue; // whatever it names lies between its ends
		uint8_t values[8];
		Bc3AlphaValues(a0, a1, values);
		uint64_t codes = low | static_cast<uint64_t>(high) << 32u;
		for (uint32_t k = 0u; k < 16u; ++k, codes >>= 3u) span.Add(values[codes & 7u], values[codes & 7u]);
	}
	return count ? span : kAnyAlpha;
}

// Four bytes for a texel, alpha is the last.
inline AlphaSpan AlphaOfBgra(const uint8_t *texels, size_t count)
{
	const __m128i colour = _mm_set1_epi32(0x00FFFFFF);
	AlphaSpan     span{ 255u, 0u };
	size_t        i = 0;
	while (i + 4u <= count && !span.Everything()) {
		__m128i least = _mm_set1_epi8(-1), most = _mm_setzero_si128();
		for (const size_t end = count - i > 1024u ? i + 1024u : count; i + 4u <= end; i += 4u) {
			const __m128i four = _mm_loadu_si128(reinterpret_cast<const __m128i *>(texels + i * 4u));
			least = _mm_min_epu8(least, _mm_or_si128(four, colour));
			most  = _mm_max_epu8(most, _mm_andnot_si128(colour, four));
		}
		alignas(16) uint8_t a[16], b[16];
		_mm_store_si128(reinterpret_cast<__m128i *>(a), least);
		_mm_store_si128(reinterpret_cast<__m128i *>(b), most);
		for (uint32_t k = 3u; k < 16u; k += 4u) {
			span.Add(a[k], a[k]);
			span.Add(b[k], b[k]);
		}
	}
	for (; i < count; ++i) span.Add(texels[i * 4u + 3u], texels[i * 4u + 3u]);
	return count ? span : kAnyAlpha;
}

// What is known of one texture. Every way to write into a texture raises its revision. Only a level that was uploaded whole
// and for the first time is looked at, so a revision nobody spoke for means that the alpha is not known any more.
class TextureAlpha {
public:
	// `revision` is the one the upload has led to.
	void NoteLevel(uint32_t level, uint32_t revision, AlphaSpan span)
	{
		if (level >= 32u || revision != m_revision + 1u || (m_levels & (1u << level)) != 0u) return;
		m_revision = revision;
		m_levels |= 1u << level;
		m_span.Add(span.lo, span.hi);
	}
	// Whether looking at the upload that is about to raise `revision` is worth it.
	bool Wants(uint32_t level, uint32_t revision) const
	{
		return level < 32u && revision == m_revision && (m_levels & (1u << level)) == 0u && !(m_levels != 0u && m_span.Everything());
	}
	AlphaSpan Of(uint32_t revision, uint32_t levels) const
	{
		const uint32_t all = levels >= 32u ? ~0u : (1u << levels) - 1u;
		return revision == m_revision && levels > 0u && (m_levels & all) == all ? m_span : kAnyAlpha;
	}

private:
	uint32_t  m_revision = 1u; // a new texture has this one
	uint32_t  m_levels   = 0u;
	AlphaSpan m_span{ 255u, 0u };
};

} // namespace mc::gfx
