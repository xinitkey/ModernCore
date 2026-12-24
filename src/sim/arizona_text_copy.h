// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

struct TextCopyCounts {
	uint32_t gpu = 0u; // copied by the graphics card
	uint32_t cpu = 0u; // left to the client, which waits for the card
};

// [SimThread] Finds the client's text drawing once its module is loaded.
void TickArizonaTextCopy();
TextCopyCounts TakeArizonaTextCopyCounts();

} // namespace mc::sim
