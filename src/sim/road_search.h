// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <emmintrin.h>
#include <math.h>
#include <stdint.h>

namespace mc::sim {

// CPathNode of the game, places are in eighths.
struct RoadNode {
	uint8_t links[8];
	int16_t x, y, z;
	uint8_t rest[14];
};
static_assert(sizeof(RoadNode) == 28);

struct RoadNodeId {
	uint16_t area = 0xFFFFu, node = 0xFFFFu;
};

// The search of 0x44FCE0: the nearest road node, those ahead are preferred. Height counts three times.
class RoadSearch {
public:
	RoadSearch(float x, float y, float z, float dirX, float dirY) : m_x(x), m_y(y), m_z(z)
	{
		const float length = sqrtf(dirX * dirX + dirY * dirY);
		m_dirX = length != 0.0f ? dirX * (1.0f / length) : 1.0f;
		m_dirY = length != 0.0f ? dirY * (1.0f / length) : dirY;
	}

	// The nodes `i` to `count` of one area, in the order of the game: of two that are equally good the first stays.
	void Look(const RoadNode *nodes, int32_t i, int32_t count, uint16_t area)
	{
		const __m128 x = _mm_set1_ps(m_x), y = _mm_set1_ps(m_y), z = _mm_set1_ps(m_z);
		const __m128 eighth = _mm_set1_ps(0.125f), three = _mm_set1_ps(3.0f), sign = _mm_set1_ps(-0.0f);
		for (; i + 4 <= count; i += 4) {
			const __m128i a = _mm_unpacklo_epi16(Place(nodes[i]), Place(nodes[i + 1])), b = _mm_unpacklo_epi16(Place(nodes[i + 2]), Place(nodes[i + 3]));
			const __m128i xy = _mm_unpacklo_epi32(a, b), zw = _mm_unpackhi_epi32(a, b);
			const __m128  dx = _mm_andnot_ps(sign, _mm_sub_ps(_mm_mul_ps(Low(xy), eighth), x));
			const __m128  dy = _mm_andnot_ps(sign, _mm_sub_ps(_mm_mul_ps(High(xy), eighth), y));
			const __m128  dz = _mm_andnot_ps(sign, _mm_sub_ps(_mm_mul_ps(Low(zw), eighth), z));
			const __m128  d  = _mm_add_ps(_mm_add_ps(_mm_mul_ps(dz, three), dy), dx);
			if (_mm_movemask_ps(_mm_cmplt_ps(d, _mm_set1_ps(m_best))) == 0) continue;
			for (int32_t k = i; k < i + 4; ++k) Ask(nodes[k], k, area);
		}
		for (; i < count; ++i) Ask(nodes[i], i, area);
	}

	RoadNodeId Found() const { return m_found; }
	float      Best() const { return m_best; }

private:
	static __m128i Place(const RoadNode &node) { return _mm_loadl_epi64(reinterpret_cast<const __m128i *>(&node.x)); }
	static __m128  Low(__m128i v) { return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(v, v), 16)); }
	static __m128  High(__m128i v) { return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(v, v), 16)); }

	void Ask(const RoadNode &node, int32_t index, uint16_t area)
	{
		float       dx = static_cast<float>(node.x) * 0.125f - m_x, dy = static_cast<float>(node.y) * 0.125f - m_y;
		const float dz = static_cast<float>(node.z) * 0.125f - m_z;
		const float d  = (fabsf(dz) * 3.0f + fabsf(dy)) + fabsf(dx);
		if (!(d < m_best)) return;
		const float length = sqrtf(dy * dy + dx * dx);
		if (length != 0.0f) {
			dx *= 1.0f / length;
			dy *= 1.0f / length;
		} else {
			dx = 1.0f;
		}
		const float score = d - ((dx * m_dirX + dy * m_dirY) - 1.0f) * 20.0f;
		if (!(score < m_best)) return;
		m_best  = score;
		m_found = { area, static_cast<uint16_t>(index) };
	}

	float      m_x, m_y, m_z, m_dirX = 1.0f, m_dirY = 0.0f, m_best = 10000.0f;
	RoadNodeId m_found;
};

} // namespace mc::sim
