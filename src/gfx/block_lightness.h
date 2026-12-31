// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// How light a compressed picture is on the whole, 1..255, 0 = not known. The winter maps keep the names of the roads and
// paint snow into them, so the name alone does not tell asphalt from snow.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace mc::gfx {

inline uint32_t Lightness565(uint32_t c)
{
	const uint32_t r = (c >> 11u) * 255u / 31u, g = ((c >> 5u) & 63u) * 255u / 63u, b = (c & 31u) * 255u / 31u;
	return (r * 77u + g * 150u + b * 29u) >> 8u;
}

// blockBytes: 8 for DXT1, 16 for DXT2..5. The two end colours of up to 128 blocks spread over the picture are enough.
inline uint8_t BlockLightness(const uint8_t *data, size_t bytes, uint32_t blockBytes)
{
	if (!data || (blockBytes != 8u && blockBytes != 16u) || bytes < blockBytes) return 0u;
	const size_t blocks = bytes / blockBytes, step = blocks > 64u ? blocks / 64u : 1u;
	uint32_t sum = 0u, count = 0u;
	for (size_t i = 0; i < blocks; i += step) {
		const uint8_t *c = data + i * blockBytes + blockBytes - 8u;
		sum += Lightness565(c[0] | static_cast<uint32_t>(c[1]) << 8u) + Lightness565(c[2] | static_cast<uint32_t>(c[3]) << 8u);
		count += 2u;
	}
	const uint32_t mean = sum / count;
	return static_cast<uint8_t>(mean ? mean : 1u);
}

} // namespace mc::gfx
