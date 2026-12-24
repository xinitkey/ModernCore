// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// Large pictures go through a ring of staging textures where updating a texture directly can wait for the GPU. DXMT never
// waits there, it copies into memory it already has. Mapping a staging texture that the GPU still reads makes it allocate
// a new one instead, as large as the largest picture so far, however small this one is. Measured with DXMT, 76 pictures in
// one frame: 320 to 450 ms through the ring, 16 to 27 ms directly.
inline bool UploadThroughStaging(bool blockCompressed, bool bgra8, bool virtualGpu, bool appleMetal, uint64_t bytes, uint32_t w, uint32_t h)
{
	return !blockCompressed && bgra8 && !virtualGpu && !appleMetal && bytes >= 64u * 1024u && w <= 4096u && h <= 4096u;
}

// Rows that lie closer together than they are wide, or a picture that would end beyond the address space.
inline bool UploadSourceFits(uintptr_t src, uint32_t rowPitch, uint32_t rowBytes, uint32_t rows)
{
	if (rows == 0u || rowPitch < rowBytes) return false;
	const uint64_t last = static_cast<uint64_t>(rowPitch) * (rows - 1u) + rowBytes;
	return last == 0u || last - 1u <= UINTPTR_MAX - src;
}

} // namespace mc::gfx
