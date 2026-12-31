// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
// What stands in the game's code where a hook expects something else. A hook that stays off says so by a zero in the
// log; without the bytes nobody can tell whether another table was put there or another program's jump.
#include <cstddef>
#include <cstdint>

namespace mc::sim {

struct OtherBytes {
	static constexpr size_t kMost = 24u;

	char text[kMost * 3u + 1u] = {};

	// Hexadecimal, the bytes that differ marked by a star. False when nothing differs.
	bool Describe(const uint8_t *found, const uint8_t *expected, size_t count) noexcept
	{
		static constexpr char kDigits[] = "0123456789ABCDEF";
		bool   other = false;
		size_t at    = 0u;
		if (count > kMost) count = kMost;
		for (size_t i = 0; i < count; ++i) {
			const bool differs = found[i] != expected[i];
			other = other || differs;
			text[at++] = kDigits[found[i] >> 4];
			text[at++] = kDigits[found[i] & 15u];
			text[at++] = differs ? '*' : ' ';
		}
		text[at ? at - (text[at - 1u] == ' ' ? 1u : 0u) : 0u] = '\0';
		return other;
	}
};

} // namespace mc::sim
