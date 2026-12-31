// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>

namespace mc::sim {

// Keeps the player beside the car when getting out of it. The game looks for a free place around the car and counts the
// things fixed to it, a tuned car's spoiler or roof box, as walls. When everything looks taken it moves the player to
// the nearest road. The road is now the last choice: first the search is repeated without what sits on the car, then
// comes its roof.
void InstallExitPlace();

// Called before and after the world is moved. Logs a player who jumps away shortly after leaving a car.
void WatchExit(const void *localPed, bool worldMoved);

} // namespace mc::sim
