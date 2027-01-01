// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <emmintrin.h>
#include <stdint.h>

namespace mc::sim {

// An entry of CDirectory, the list of files in an IMG archive.
struct DirectoryEntry {
	uint32_t offset;
	uint16_t size, sizeInArchive;
	char     name[24];
};
static_assert(sizeof(DirectoryEntry) == 32);

// The search of 0x532450: the first entry with this name, letters of both sizes are the same. The game compares every
// entry with _stricmp. Here the first 16 letters of an entry are compared at once, and `same` is asked about the few that fit.
template <class Same>
const DirectoryEntry *FindDirectoryEntry(const DirectoryEntry *entries, int32_t count, const char *name, Same same)
{
	alignas(16) char key[16] = {};
	uint32_t         letters = 0u;
	while (letters < 16u && name[letters] != '\0') {
		key[letters] = name[letters];
		++letters;
	}
	// The end of a short name has to fit too, what follows it does not count.
	const int     ignored = letters < 15u ? static_cast<int>((0xFFFFu << (letters + 1u)) & 0xFFFFu) : 0;
	const __m128i small   = _mm_set1_epi8(0x20);
	const __m128i want    = _mm_or_si128(_mm_load_si128(reinterpret_cast<const __m128i *>(key)), small);
	for (int32_t i = 0; i < count; ++i) {
		const __m128i has = _mm_or_si128(_mm_loadu_si128(reinterpret_cast<const __m128i *>(entries[i].name)), small);
		if ((_mm_movemask_epi8(_mm_cmpeq_epi8(has, want)) | ignored) != 0xFFFF) continue;
		if (same(entries[i].name, name)) return entries + i;
	}
	return nullptr;
}

// Outside ASCII, which letters are the same depends on the language the game runs in.
inline bool IsPlainName(const char *name)
{
	for (; *name != '\0'; ++name)
		if (static_cast<unsigned char>(*name) >= 0x80u) return false;
	return true;
}

} // namespace mc::sim
