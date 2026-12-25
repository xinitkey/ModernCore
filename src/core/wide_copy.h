// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <emmintrin.h>
#include <stdint.h>

namespace mc {

// A plain copy, 64 bytes at a time. `rep movsd` and the memcpy of the runtime, which uses `rep movsb` for larger blocks,
// are three to six times slower under Rosetta.
inline void WideCopy(uint8_t *dst, const uint8_t *src, uint32_t size)
{
	for (; size >= 64u; size -= 64u, src += 64, dst += 64) {
		const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src));
		const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + 16));
		const __m128i c = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + 32));
		const __m128i d = _mm_loadu_si128(reinterpret_cast<const __m128i *>(src + 48));
		_mm_storeu_si128(reinterpret_cast<__m128i *>(dst), a);
		_mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 16), b);
		_mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 32), c);
		_mm_storeu_si128(reinterpret_cast<__m128i *>(dst + 48), d);
	}
	for (; size >= 8u; size -= 8u, src += 8, dst += 8)
		_mm_storel_epi64(reinterpret_cast<__m128i *>(dst), _mm_loadl_epi64(reinterpret_cast<const __m128i *>(src)));
	for (; size > 0u; --size) *dst++ = *src++;
}

// Reads, or writes back, one byte of every page of a block, so that the time its pages take to appear can be told from the
// time of the copy itself.
inline void ReadPages(const uint8_t *p, uint32_t size)
{
	for (uint32_t at = 0u; at < size; at += 4096u) static_cast<void>(*static_cast<const volatile uint8_t *>(p + at));
	if (size) static_cast<void>(*static_cast<const volatile uint8_t *>(p + size - 1u));
}
inline void WritePages(uint8_t *p, uint32_t size)
{
	for (uint32_t at = 0u; at < size; at += 4096u) *static_cast<volatile uint8_t *>(p + at) = 0u;
	if (size) *static_cast<volatile uint8_t *>(p + size - 1u) = 0u;
}

} // namespace mc
