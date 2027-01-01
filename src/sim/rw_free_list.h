// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>

namespace mc::sim {

// RenderWare takes its small things (frames, textures, atomics) from blocks of equal pieces and looked through all blocks for
// each one, bit after bit. Now it goes on where the first free piece was. The pieces are the same ones. [startup]
void InstallRwFreeList();

} // namespace mc::sim
