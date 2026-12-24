// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Counts models that are removed again and again and names who asks for it. Changes nothing.
void InstallModelRemovalWatch();

struct ModelRemovalCounts {
	uint32_t removed = 0u;
	uint32_t models  = 0u; // removed twice within ten seconds
	uint32_t txds    = 0u;
};
ModelRemovalCounts TakeModelRemovalCounts();

} // namespace mc::sim
