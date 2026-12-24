// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// SA-MP blanks out a call inside CPed::ProcessControl before every remote player and puts it back after. On a processor that
// costs little. Rosetta has to translate the whole page again each time, 17 ms of a 40 ms tick with 60 players around.
// The function therefore runs from a copy on a page that nobody writes to. The bytes of the original are compared before
// every call: when they are not the ones that were copied, the original runs as it always did.
#pragma once

#include <atomic>
#include <stdint.h>

namespace mc::sim {

bool InstallCodeCopies();

struct CodeCopyRange { uintptr_t from, size, start; };
inline constexpr uint32_t    kMaxCodeCopyRanges = 32u;
inline CodeCopyRange         g_codeCopyRanges[kMaxCodeCopyRanges]{};
inline std::atomic<uint32_t> g_codeCopyRangeCount{ 0u };

// Where an address inside a copy belongs in the game, any other address as it is. For checks of the return address.
inline uintptr_t OriginalCodeAddress(uintptr_t addr)
{
	const uint32_t count = g_codeCopyRangeCount.load(std::memory_order_acquire);
	for (uint32_t i = 0u; i < count; ++i) {
		const CodeCopyRange &r = g_codeCopyRanges[i];
		if (addr - r.from < r.size) return r.start + (addr - r.from);
	}
	return addr;
}

// One line for the log: calls served by each copy and by the original since the last time. False when there is nothing to say.
bool DescribeCodeCopies(char *out, uint32_t size);

} // namespace mc::sim
