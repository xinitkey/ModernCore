// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// While the game thread waits for pixels, the render thread may show one more replayed frame. For a big surface
// that hides the wait. For a small one (number plates, material text, previews up to 512x512) the pixels are ready
// in about 1 ms, and the extra frame makes the game thread wait for the whole frame instead.
inline bool ReadMayInterleaveReplay(uint32_t width, uint32_t height)
{
	return static_cast<uint64_t>(width) * height > 512ull * 512ull;
}

} // namespace mc::gfx
