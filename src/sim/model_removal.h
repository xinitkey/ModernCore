// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Counts models that are removed again and again and names who asks for it, and skips the client's cleaning of all unused
// models while there is plenty of memory for them.
void InstallModelRemovalWatch();

struct ModelRemovalCounts {
	uint32_t removed = 0u;
	uint32_t models  = 0u; // removed twice within ten seconds
	uint32_t txds    = 0u;
	uint32_t cleaned = 0u; // the client's cleaning, done and skipped
	uint32_t skipped = 0u;
	uint32_t usedMb  = 0u;
};
ModelRemovalCounts TakeModelRemovalCounts();

} // namespace mc::sim
