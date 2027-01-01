// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>

namespace mc::sim {

// Searches of the game that look at everything there is, one after the other: the nearest road for a new car, a file in an
// archive by its name, the triangles a shadow falls on. The answers stay the same. [startup]
void InstallGameSearches();

// [SimThread] What they did since the last call, false when nothing was asked.
bool DescribeGameSearches(char *out, uint32_t size);

} // namespace mc::sim
