// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <d3d11.h>

namespace mc::gfx {

// On a Mac a program for the graphics card is compiled when something is first drawn with a new combination of
// shaders and states, and the picture stands still for it: 50 to 350 ms each time. macOS keeps the result, but
// every new version of the mod or of the game's shaders starts from nothing. So the combinations met in the game
// are written down, and at the next start another thread has them compiled on a device of its own, before they
// are needed. On other systems the drivers do this well enough and nothing here runs.

// Right after the device is made, before the first shader is.
void StartPipelineWarmup(ID3D11Device *dev);

} // namespace mc::gfx
