// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Moves the generated hook code of other modules away from the data it writes. Only under Wine. [SimThread], every tick.
void TickHookStubs();

// Looks for such hooks in the program and in samp.dll and moves them at once. Returns how many were moved.
uint32_t MoveHookStubsNow();

} // namespace mc::sim
