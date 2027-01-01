// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>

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

	// Buckets run newest first. Compare the actual byte count even on a hash collision.
	uint8_t *TakeExact(size_t size) noexcept
	{
		for (Index i = m_head[Bucket(size)]; i; i = m_nodes[i].next)
			if (m_nodes[i].slot.size == size) return Take(i).ptr;
		return nullptr;
	}

	// Only used after an allocation failure. In a tie keep the newest pages hot.
	Slot TakeSmallestFitting(size_t size) noexcept
	{
		Index best = 0;
		for (Index i = m_nodes[0].newer; i; i = m_nodes[i].newer) {
			const size_t bytes = m_nodes[i].slot.size;
			if (bytes >= size && (!best || bytes < m_nodes[best].slot.size)) best = i;
		}
		return best ? Take(best) : Slot{};
	}

	uint8_t *TakeOldest() noexcept { return m_count ? Take(m_nodes[0].newer).ptr : nullptr; }

	bool HasRoom(size_t size, size_t limit) const noexcept { return m_count < kSlots && size <= limit && m_bytes <= limit - size; }

	void Add(uint8_t *ptr, size_t size) noexcept
	{
		const Index i = m_free ? m_free : static_cast<Index>(m_count + 1u);
		Node &node = m_nodes[i];
		if (m_free) m_free = node.next;
		node.slot = {ptr, size};

		node.older = m_nodes[0].older;
		node.newer = 0;
		m_nodes[node.older].newer = i;
		m_nodes[0].older = i;

		Index &head = m_head[Bucket(size)];
		node.prev = 0;
		node.next = head;
		if (head) m_nodes[head].prev = i;
		head = i;
		++m_count;
		m_bytes += size;
	}

private:
	using Index = uint16_t;
	static_assert(kSlots <= UINT16_MAX);
	// Slot zero anchors the age list. Free slots reuse next, so a pool never
	// allocates, shifts entries or needs to initialize a free list under lock.
	struct Node {
		Slot slot;
		Index older, newer;
		Index prev, next;
	};

	static constexpr unsigned kBucketBits = 10;
	static size_t Bucket(size_t size) noexcept
	{
		// Use high bits of the product: common texture lengths have many trailing zeroes.
		return (static_cast<uint32_t>(size) * 2654435769u) >> (32u - kBucketBits);
	}

	Slot Take(Index i) noexcept
	{
		Node &node = m_nodes[i];
		m_nodes[node.older].newer = node.newer;
		m_nodes[node.newer].older = node.older;
		if (node.prev) m_nodes[node.prev].next = node.next;
		else m_head[Bucket(node.slot.size)] = node.next;
		if (node.next) m_nodes[node.next].prev = node.prev;
		node.next = m_free;
		m_free = i;
		--m_count;
		m_bytes -= node.slot.size;
		return node.slot;
	}

	Node m_nodes[kSlots + 1u]{};
	Index m_head[1u << kBucketBits]{};
	Index m_free = 0;
	size_t m_count = 0u, m_bytes = 0u;
};

} // namespace mc::gfx
