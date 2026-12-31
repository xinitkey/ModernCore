// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mc::gfx {

inline constexpr size_t kRawPoolMinBytes = 65536u;
inline constexpr size_t kRawPoolMaxBytes = 128u * 1024u * 1024u;

// Buffers waiting to be used again, the oldest first. Only the bookkeeping: the caller holds the lock and frees what falls out.
// There is a slot for every buffer the 128 MB can hold. With 24 of them a street of 500 textures of 128 KB found 3 MB here and took
// the rest from the system, which clears each page first: 3.0 s in 80 minutes of play, the copying itself took 1.1 s.
class RawPool {
public:
	static constexpr size_t kSlots = kRawPoolMaxBytes / kRawPoolMinBytes;
	struct Slot {
		uint8_t *ptr  = nullptr;
		size_t   size = 0u;
	};

	size_t Count() const noexcept { return m_count; }
	size_t Bytes() const noexcept { return m_bytes; }

	// The last one that came back: its pages are the least likely to have been compressed meanwhile.
	uint8_t *TakeExact(size_t size) noexcept
	{
		for (size_t i = m_count; i-- > 0u;)
			if (m_slots[i].size == size) return Take(i).ptr;
		return nullptr;
	}

	Slot TakeSmallestFitting(size_t size) noexcept
	{
		size_t best = m_count;
		for (size_t i = 0u; i < m_count; ++i)
			if (m_slots[i].size >= size && (best == m_count || m_slots[i].size < m_slots[best].size)) best = i;
		return best < m_count ? Take(best) : Slot{};
	}

	uint8_t *TakeOldest() noexcept { return m_count ? Take(0u).ptr : nullptr; }

	bool HasRoom(size_t size, size_t limit) const noexcept { return m_count < kSlots && size <= limit && m_bytes <= limit - size; }

	void Add(uint8_t *ptr, size_t size) noexcept
	{
		m_slots[m_count++] = { ptr, size };
		m_bytes += size;
	}

private:
	Slot Take(size_t i) noexcept
	{
		const Slot slot = m_slots[i];
		m_bytes -= slot.size;
		--m_count;
		memmove(m_slots + i, m_slots + i + 1u, (m_count - i) * sizeof(Slot));
		return slot;
	}

	Slot   m_slots[kSlots]{};
	size_t m_count = 0u, m_bytes = 0u;
};

} // namespace mc::gfx
