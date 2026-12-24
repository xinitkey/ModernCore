// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>

namespace mc {

// Names up to four code addresses outside this module found on the stack, nearest first ("samp.dll+0x1234 <- ...").
// The scan starts at `stackFrom`, or at the caller's return address. Slow: for rate-limited log lines only.
void FormatExternalCaller(char *out, size_t cap, const void *stackFrom = nullptr);

} // namespace mc
