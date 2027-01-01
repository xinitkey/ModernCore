// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "gfx/texture_alpha.h"

#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using namespace mc::gfx;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

static std::mt19937 rng(20270101u);
static uint32_t     Below(uint32_t n) { return static_cast<uint32_t>(rng() % n); }

// Every texel by the book, without any short cut.
static AlphaSpan SlowBc1(const std::vector<uint8_t> &d)
{
	AlphaSpan s{ 255u, 0u };
	for (size_t b = 0; b < d.size(); b += 8u) {
		const uint32_t c0 = d[b] | d[b + 1u] << 8, c1 = d[b + 2u] | d[b + 3u] << 8;
		for (uint32_t k = 0u; k < 16u; ++k) {
			const uint32_t code = d[b + 4u + k / 4u] >> (k % 4u * 2u) & 3u, a = c0 <= c1 && code == 3u ? 0u : 255u;
			s.Add(a, a);
		}
	}
	return s;
}
static AlphaSpan SlowBc2(const std::vector<uint8_t> &d)
{
	AlphaSpan s{ 255u, 0u };
	for (size_t b = 0; b < d.size(); b += 16u)
		for (uint32_t k = 0u; k < 16u; ++k) {
			const uint32_t a = (d[b + k / 2u] >> (k % 2u * 4u) & 15u) * 17u;
			s.Add(a, a);
		}
	return s;
}
static AlphaSpan SlowBc3(const std::vector<uint8_t> &d)
{
	AlphaSpan s{ 255u, 0u };
	for (size_t b = 0; b < d.size(); b += 16u) {
		const uint32_t a0 = d[b], a1 = d[b + 1u];
		for (uint32_t k = 0u; k < 16u; ++k) {
			const uint32_t bit = k * 3u, word = d[b + 2u + bit / 8u] | (bit / 8u < 5u ? d[b + 3u + bit / 8u] << 8 : 0), code = word >> (bit % 8u) & 7u;
			uint32_t       a   = code == 0u ? a0 : a1;
			if (code > 1u) a = a0 > a1 ? ((8u - code) * a0 + (code - 1u) * a1) / 7u : code == 6u ? 0u : code == 7u ? 255u : ((6u - code) * a0 + (code - 1u) * a1) / 5u;
			s.Add(a, a);
		}
	}
	return s;
}

static bool Same(AlphaSpan a, AlphaSpan b) { return a.lo == b.lo && a.hi == b.hi; }
static bool Holds(AlphaSpan outer, AlphaSpan inner) { return outer.lo <= inner.lo && outer.hi >= inner.hi; }

static void CheckBlocks()
{
	bool bc1 = true, bc2 = true, bc3 = true, bc3Exact = true, solid = true;
	for (uint32_t round = 0u; round < 20000u; ++round) {
		const size_t         count = 1u + Below(21u);
		std::vector<uint8_t> one(count * 8u), two(count * 16u);
		for (auto &b : one) b = static_cast<uint8_t>(rng());
		if (round % 2u) // most blocks of a solid picture name the greater colour first
			for (size_t b = 0; b < count; ++b) { one[b * 8u + 1u] |= 0x80u; one[b * 8u + 3u] &= 0x7Fu; }
		if (round % 8u == 3u) { one[count * 8u - 7u] = 0u; one[count * 8u - 8u] = 0u; }
		const AlphaSpan right = SlowBc1(one), got = AlphaOfBc1(one.data(), count);
		bc1 = bc1 && (right.lo == 255u ? Same(got, kSolidAlpha) : got.Everything());

		const uint32_t from = Below(16u), width = 1u + Below(16u - from);
		for (auto &b : two) b = static_cast<uint8_t>((from + Below(width)) | (from + Below(width)) << 4);
		bc2 = bc2 && Same(AlphaOfBc2(two.data(), count), SlowBc2(two));

		for (auto &b : two) b = static_cast<uint8_t>(rng());
		const uint32_t low = Below(256u), span = 1u + Below(256u - low);
		for (size_t b = 0; b < count; ++b) {
			two[b * 16u]      = static_cast<uint8_t>(low + Below(span));
			two[b * 16u + 1u] = static_cast<uint8_t>(low + Below(span));
			if (Below(3u) == 0u) std::memset(&two[b * 16u + 2u], 0, 6u);
		}
		const AlphaSpan slow = SlowBc3(two), fast = AlphaOfBc3(two.data(), count);
		bc3      = bc3 && Holds(fast, slow);
		bc3Exact = bc3Exact && Same(fast, slow);

		// The ways in which compressors write a solid block.
		for (size_t b = 0; b < count; ++b) {
			const uint32_t way = Below(4u);
			two[b * 16u]      = way == 3u ? 0u : 255u;
			two[b * 16u + 1u] = way == 0u ? static_cast<uint8_t>(Below(255u)) : 255u;
			std::memset(&two[b * 16u + 2u], way == 0u ? 0 : way == 3u ? 255 : 0, 6u);
			if (way == 1u) two[b * 16u + 2u] = 1u;
		}
		solid = solid && Same(AlphaOfBc3(two.data(), count), kSolidAlpha);
	}
	Check(bc1, "DXT1: a transparent texel is never missed and never made up");
	Check(bc2, "DXT3: lowest and highest");
	Check(bc3, "DXT5: nothing lies outside of what is told");
	Check(bc3Exact, "DXT5: and what is told is there");
	Check(solid, "DXT5: solid is solid however it is written");
	const uint8_t none[16]{};
	Check(AlphaOfBc3(none, 0u).Everything() && AlphaOfBgra(none, 0u).Everything(), "no data, no knowledge");
}

static void CheckTexels()
{
	bool right = true;
	for (uint32_t round = 0u; round < 4000u; ++round) {
		const size_t         count = 1u + Below(round % 50u ? 40u : 5000u);
		const uint32_t       from = Below(256u), width = 1u + Below(256u - from);
		std::vector<uint8_t> texels(count * 4u);
		AlphaSpan            slow{ 255u, 0u };
		for (size_t i = 0; i < count; ++i) {
			for (uint32_t k = 0u; k < 3u; ++k) texels[i * 4u + k] = static_cast<uint8_t>(rng());
			const uint32_t a = from + Below(width);
			texels[i * 4u + 3u] = static_cast<uint8_t>(a);
			slow.Add(a, a);
		}
		right = right && Same(AlphaOfBgra(texels.data(), count), slow);
	}
	Check(right, "unpacked texels: colours do not count");
}

static void CheckKnowledge()
{
	TextureAlpha t;
	uint32_t     revision = 1u;
	Check(t.Of(revision, 3u).Everything() && t.Wants(0u, revision), "a new texture is not known, and worth a look");
	t.NoteLevel(0u, ++revision, { 200u, 255u });
	t.NoteLevel(1u, ++revision, { 180u, 250u });
	Check(t.Of(revision, 3u).Everything(), "a level is missing");
	Check(Same(t.Of(revision, 2u), { 180u, 255u }), "two levels are both");
	t.NoteLevel(2u, ++revision, { 190u, 190u });
	Check(Same(t.Of(revision, 3u), { 180u, 255u }), "all levels together");
	Check(!t.Wants(1u, revision), "a level that comes again is not looked at");
	++revision;
	Check(t.Of(revision, 3u).Everything() && !t.Wants(2u, revision), "written to by someone else: not known");
	t.NoteLevel(3u, ++revision, kSolidAlpha);
	Check(t.Of(revision, 4u).Everything(), "and it stays so");

	TextureAlpha again;
	again.NoteLevel(0u, 2u, kSolidAlpha);
	again.NoteLevel(0u, 3u, kSolidAlpha);
	Check(again.Of(3u, 1u).Everything(), "a picture that is replaced is not followed");

	TextureAlpha full;
	full.NoteLevel(0u, 2u, kAnyAlpha);
	Check(!full.Wants(1u, 2u), "nothing more to learn after one level with everything");

	TextureAlpha huge;
	huge.NoteLevel(40u, 2u, kSolidAlpha);
	Check(huge.Of(2u, 32u).Everything() && huge.Of(1u, 0u).Everything() && !huge.Wants(40u, 1u), "levels out of range");
}

int main()
{
	CheckBlocks();
	CheckTexels();
	CheckKnowledge();
	std::printf("texture_alpha failures=%d\n", failures);
	return failures ? 1 : 0;
}
