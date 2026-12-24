// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Watches the animation blocks the game loads and removes, and keeps the ones that go round in circles.
void InstallAnimKeep();

struct AnimKeepCounts {
	uint32_t loads   = 0u;
	uint32_t removed = 0u;
	uint32_t kept    = 0u;
	float    loadMs  = 0.0f;
	float    loadMax = 0.0f;
	uint32_t models  = 0u; // other models removed twice within ten seconds
	uint32_t txds    = 0u;
};
AnimKeepCounts TakeAnimKeepCounts();

} // namespace mc::sim
