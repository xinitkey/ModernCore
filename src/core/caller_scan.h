// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mc {

// Names up to four code addresses outside this module found on the stack, nearest first ("samp.dll+0x1234 <- ...").
// The scan starts at `stackFrom`, or at the caller's return address. Slow: for rate-limited log lines only.
void FormatExternalCaller(char *out, size_t cap, const void *stackFrom = nullptr);

// The same for a copy of some thread's stack, this module included. Code the mod runs from a copy is named by its place in the game.
void FormatReturnAddresses(char *out, size_t cap, const uintptr_t *words, size_t count, int maxNames);

// The same for one module alone, only the distances inside it ("B1A5E 9FAE4 ..."), empty when it is not on the stack.
void FormatReturnAddressesIn(char *out, size_t cap, const uintptr_t *words, size_t count, int maxNames, const wchar_t *module);

// "samp.dll+0x1234", or the bare address when it is in no module.
void FormatCodeAddress(char *out, size_t cap, uintptr_t address);

} // namespace mc
