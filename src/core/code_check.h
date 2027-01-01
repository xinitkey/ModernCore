// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mc {

// FNV-1a. Says whether a function of the game is still the one a replacement was written for.
constexpr uint32_t CodeSum(const uint8_t *code, size_t size)
{
	uint32_t sum = 2166136261u;
	for (size_t i = 0u; i < size; ++i) sum = (sum ^ code[i]) * 16777619u;
	return sum;
}

} // namespace mc
