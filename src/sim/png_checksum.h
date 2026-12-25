// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::sim {

// Puts a faster checksum in place of crc32() of the zlib inside the game, which only its PNG reader uses. [startup]
bool InstallPngChecksum();

} // namespace mc::sim
