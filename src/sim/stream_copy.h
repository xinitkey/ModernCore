// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// The copy inside RwStreamRead for streams in memory, which every model and texture goes through. [startup]
bool InstallStreamCopy();

// [SimThread] What it did since the last call, false when nothing took long.
bool DescribeStreamCopy(char *out, uint32_t size);

} // namespace mc::sim
