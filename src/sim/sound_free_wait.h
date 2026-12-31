// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Looks for bass.dll for half a minute and then keeps its wait in BASS_StreamFree on the game's thread short.
void TickSoundFreeWait();
bool DescribeSoundFreeWait(char *out, uint32_t size);

} // namespace mc::sim
