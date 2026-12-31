// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>

namespace mc::sim {

// The search for a texture that can be used again, made once for every texture that is loaded. [startup]
bool InstallFreeTextures();

// [SimThread] What it did since the last call, false when little was loaded.
bool DescribeFreeTextures(char *out, uint32_t size);

} // namespace mc::sim
