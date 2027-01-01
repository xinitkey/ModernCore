// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <emmintrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace mc::sim {

// Parts of CCollisionData. Places are in 128ths, directions in 4096ths.
struct ShadowTriangle {
	uint16_t corner[3];
	uint8_t  material, light;
};
struct ShadowPlane {
	int16_t normal[3], distance;
	uint16_t side;
};
struct ShadowCorner {
	int16_t place[3];
};
static_assert(sizeof(ShadowTriangle) == 8 && sizeof(ShadowPlane) == 10 && sizeof(ShadowCorner) == 6);

// Where the shadow falls, seen from the model. Every side lies outside the box.
struct ShadowBox {
	float fromX, toX, fromY, toY, fromZ, toZ;
};

// The tests 0x7086B0 makes for each triangle before it cuts one: too steep, or beside the shadow. Gives the next triangle
// from `i` on that passes, or `count`.
inline int32_t NextShadowTriangle(const ShadowTriangle *triangles, const ShadowPlane *planes, const ShadowCorner *corners, int32_t i,
                                  int32_t count, const ShadowBox &box)
{
	const float from[3] = { box.fromX, box.fromY, box.fromZ }, to[3] = { box.toX, box.toY, box.toZ };
	int16_t     first[8] = {}, last[8] = {};
	for (int k = 0; k < 3; ++k) {
		const float lo = floorf(from[k] * 128.0f) + 1.0f, hi = ceilf(to[k] * 128.0f) - 1.0f;
		if (!(lo <= 32767.0f) || !(hi >= -32768.0f)) return count;
		first[k] = static_cast<int16_t>(lo < -32768.0f ? -32768.0f : lo);
		last[k]  = static_cast<int16_t>(hi > 32767.0f ? 32767.0f : hi);
	}
	const __m128i lowest = _mm_loadu_si128(reinterpret_cast<const __m128i *>(first)), highest = _mm_loadu_si128(reinterpret_cast<const __m128i *>(last));
	const auto    corner = [corners](uint32_t index) {
		int32_t xy;
		memcpy(&xy, corners[index].place, sizeof(xy));
		return _mm_insert_epi16(_mm_cvtsi32_si128(xy), corners[index].place[2], 2);
	};
	for (; i < count; ++i) {
		const int32_t up = planes[i].normal[2];
		if ((up < 0 ? -up : up) < 410) continue; // 0.1 of 4096
		const __m128i a = corner(triangles[i].corner[0]), b = corner(triangles[i].corner[1]), c = corner(triangles[i].corner[2]);
		const __m128i most  = _mm_max_epi16(_mm_max_epi16(a, b), c), least = _mm_min_epi16(_mm_min_epi16(a, b), c);
		const __m128i apart = _mm_or_si128(_mm_cmpgt_epi16(lowest, most), _mm_cmpgt_epi16(least, highest));
		if ((_mm_movemask_epi8(apart) & 0x3F) == 0) return i;
	}
	return count;
}

} // namespace mc::sim
