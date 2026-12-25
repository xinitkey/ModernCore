// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <algorithm>
#include <stdint.h>
#include <string.h>
#include <vector>

namespace mc::sim {

// The game finds a model by its name by reading all descriptions in turn. Collision files ask that way for every model
// inside, and many of those names are not in the range asked for: 24400 descriptions for nothing each time, 36 to 70 ms
// for one file. The table answers a name it has at once. That it does not have a name is only believed while the list of
// descriptions is still the one the table was made from and the table is young; otherwise it is made anew.
// Comparing the lists costs 7 us, and one file of Arizona RP has 2196 such names. While the game reads one file it adds no
// models, so the caller gives the file a number, and the lists are compared once per number. 0 stands for no file.
class ModelNameIndex {
public:
	static constexpr uint32_t kTrustMs = 100u; // a description may get its name after it got its place in the list

	uint32_t misses = 0u, rebuilds = 0u; // since the last look at them

	void Forget() { m_heads.clear(); m_file = 0u; }

	void *Find(void *const *list, int32_t count, uint32_t key, int32_t first, int32_t last, uint32_t nowMs, int32_t *index, uint32_t file = 0u)
	{
		if (!list || count <= 0) return nullptr;
		first = (std::max)(first, 0);
		last  = (std::min)(last, count - 1);
		if (first > last) return nullptr;
		const bool usable = !m_heads.empty() && m_list == list && m_seen.size() == static_cast<size_t>(count);
		if (usable) {
			if (void *found = Look(list, key, first, last, index)) return found;
			++misses;
			if (file != 0u && file == m_file) return nullptr;
			if (nowMs - m_madeMs <= kTrustMs && memcmp(m_seen.data(), list, m_seen.size() * sizeof(void *)) == 0) {
				m_file = file;
				return nullptr;
			}
		}
		Make(list, count, nowMs);
		m_file = file;
		return Look(list, key, first, last, index);
	}

private:
	static constexpr uint32_t kHeads = 65536u;

	static bool     IsDescription(const void *p) { return reinterpret_cast<uintptr_t>(p) >= 0x10000u; }
	static uint32_t KeyOf(const void *p)
	{
		uint32_t key = 0u;
		memcpy(&key, static_cast<const uint8_t *>(p) + 4u, 4);
		return key;
	}
	static uint32_t HeadOf(uint32_t key)
	{
		key ^= key >> 16u;
		key *= 0x85EBCA6Bu;
		key ^= key >> 13u;
		return key & (kHeads - 1u);
	}

	void Make(void *const *list, int32_t count, uint32_t nowMs)
	{
		++rebuilds;
		m_list   = list;
		m_madeMs = nowMs;
		m_seen.assign(list, list + count);
		m_heads.assign(kHeads, -1);
		m_next.assign(static_cast<size_t>(count), -1);
		for (int32_t i = count - 1; i >= 0; --i) {
			if (!IsDescription(m_seen[static_cast<size_t>(i)])) continue;
			int32_t &head = m_heads[HeadOf(KeyOf(m_seen[static_cast<size_t>(i)]))];
			m_next[static_cast<size_t>(i)] = head;
			head = i;
		}
	}

	// The chains are in rising order, so this is the one the game would find.
	void *Look(void *const *list, uint32_t key, int32_t first, int32_t last, int32_t *index) const
	{
		for (int32_t i = m_heads[HeadOf(key)]; i >= 0 && i <= last; i = m_next[static_cast<size_t>(i)]) {
			void *const p = list[i];
			if (i < first || !IsDescription(p) || KeyOf(p) != key) continue;
			if (index) *index = i;
			return p;
		}
		return nullptr;
	}

	void *const         *m_list   = nullptr;
	uint32_t             m_madeMs = 0u, m_file = 0u; // the file for which the list was looked at last
	std::vector<void *>  m_seen;
	std::vector<int32_t> m_heads, m_next;
};

// The key the game makes from a name in upper case. The game asks the C library about every letter. False for names with
// letters outside of ASCII: those are up to the game and its locale.
inline bool ModelNameKey(const uint32_t *table, const char *name, uint32_t &key)
{
	uint32_t k = ~0u;
	for (const char *p = name; *p; ++p) {
		uint8_t c = static_cast<uint8_t>(*p);
		if (c >= 0x80u) return false;
		if (c >= 'a' && c <= 'z') c = static_cast<uint8_t>(c - 0x20u);
		k = (k >> 8u) ^ table[(k ^ c) & 0xFFu];
	}
	key = k;
	return true;
}

} // namespace mc::sim
