// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <algorithm>
#include <stdint.h>

namespace mc::gfx {

// Every font has a picture its letters are put into. At 1024x1024 it took 4 MB twice over, filled with zeros and uploaded,
// and a dialog or a radial menu of Arizona RP makes up to 17 fonts in one frame. Most fonts need a sixteenth of that.
constexpr uint32_t kAtlasW    = 1024u;
constexpr uint32_t kAtlasMinH = 64u;
constexpr uint32_t kAtlasMaxH = 1024u;

// Room for the letters of two alphabets, digits and signs. Capitals are about half as wide again as the average.
inline uint32_t FirstAtlasHeight(int averageWidth, int height)
{
	constexpr uint32_t kLetters = 200u;
	const uint32_t w      = static_cast<uint32_t>((std::clamp)(averageWidth, 1, 256)) * 3u / 2u + 3u;
	const uint32_t h      = static_cast<uint32_t>((std::clamp)(height, 1, 256)) + 2u;
	const uint32_t perRow = (std::max)(1u, (kAtlasW - 3u) / w);
	const uint32_t needed = (kLetters + perRow - 1u) / perRow * h + 3u;
	uint32_t size = kAtlasMinH;
	while (size < needed && size < kAtlasMaxH) size *= 2u;
	return size;
}

} // namespace mc::gfx
