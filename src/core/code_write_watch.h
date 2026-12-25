// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <algorithm>
#include <array>
#include <stdint.h>
#include <string.h>
#include <vector>

namespace mc {

// Finds code that somebody rewrites while the game runs. Rosetta translates such a page anew after every write, so a store
// that costs nothing on Windows costs the game thread up to half a millisecond here. Compares the code with a copy of it,
// one part at a time, and counts the places that changed.
class CodeWriteWatch {
public:
	static constexpr uint32_t kPage = 4096u, kSpots = 32u;
	struct Spot { uint32_t va = 0u, times = 0u; };

	void Start(const uint8_t *code, uint32_t va, uint32_t size)
	{
		m_code = code;
		m_va   = va;
		m_copy.assign(code, code + size);
		m_at = m_passes = m_count = m_lost = 0u;
	}
	void Stop()
	{
		m_code = nullptr;
		std::vector<uint8_t>().swap(m_copy);
	}

	// Looks at the next `pages` pages.
	void Look(uint32_t pages)
	{
		const uint32_t size = static_cast<uint32_t>(m_copy.size());
		if (!m_code || !size) return;
		for (; pages > 0u; --pages) {
			const uint32_t part = (std::min)(kPage, size - m_at);
			if (memcmp(m_code + m_at, m_copy.data() + m_at, part) != 0) Compare(part);
			m_at += part;
			if (m_at == size) { m_at = 0u; ++m_passes; }
		}
	}

	// The places seen changing, the busiest first. Returns how many.
	uint32_t Result(std::array<Spot, kSpots> &out) const
	{
		out = m_spots;
		std::sort(out.begin(), out.begin() + m_count, [](const Spot &a, const Spot &b) { return a.times > b.times; });
		return m_count;
	}
	uint32_t Passes() const { return m_passes; }
	uint32_t Lost() const { return m_lost; } // changes with no room to remember their place

private:
	void Compare(uint32_t part)
	{
		for (uint32_t i = 0u; i < part; i += 4u) {
			const uint32_t bytes = (std::min)(4u, part - i);
			uint8_t        now[4];
			memcpy(now, m_code + m_at + i, bytes);
			uint8_t *const was = m_copy.data() + m_at + i;
			if (memcmp(now, was, bytes) == 0) continue;
			memcpy(was, now, bytes);
			Note(m_va + m_at + i);
		}
	}
	void Note(uint32_t va)
	{
		for (uint32_t i = 0u; i < m_count; ++i)
			if (m_spots[i].va == va) { ++m_spots[i].times; return; }
		if (m_count == kSpots) { ++m_lost; return; }
		m_spots[m_count++] = { va, 1u };
	}

	const uint8_t           *m_code = nullptr;
	uint32_t                 m_va = 0u, m_at = 0u, m_passes = 0u, m_count = 0u, m_lost = 0u;
	std::vector<uint8_t>     m_copy;
	std::array<Spot, kSpots> m_spots{};
};

} // namespace mc
