// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The looped engine sound of a car stops only when its car says so. A car that the server takes away or puts the player into
// again may never do that, and the game drops leftover engine sounds only when the next car has a different engine: the old
// acceleration then plays on under the new one until the game is closed. This finds such sounds and stops them.
#pragma once

namespace mc::sim {

// On the game thread, any number of times per second. Looks at the sounds ten times per second.
void StopStrayEngineSounds();

} // namespace mc::sim
