// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc {

// Writes to the log what the game thread was doing when a part of a tick took 15 ms or more (`everySlow`, SlowTickStacks=1),
// or only when it stood still: 24 ms and more, from 40 ms on it is never missed. Call it on the game thread, later calls do nothing.
void StartSlowTickWatch(bool everySlow);

} // namespace mc
