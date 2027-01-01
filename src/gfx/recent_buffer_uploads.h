// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <windows.h>
#include <cstdint>
#include <vector>

namespace mc::gfx {

// Static uploads often get edited again while streaming. Keep their existing storage, never a resource
// reference. A ticket expires on eviction, even if a different buffer immediately reuses the same slot.
class RecentBufferUploads {
public:
	static constexpr size_t kBudget = 16u * 1024u * 1024u;
	static constexpr size_t kSlots = 256u;

	// Whole static meshes have no page backup. A burst of 16 x 1.1 MB can
	// displace them before the next lock, forcing a synchronous Metal read.
	// Poll with the other VA budgets. Leave a gap to avoid trimming and
	// refilling the cache when free address space fluctuates near 1536 MB.
	void UpdateBudget(bool appleMetal, uint32_t freeVaMb)
	{
		AcquireSRWLockExclusive(&m_lock);
		const bool expanded = appleMetal && freeVaMb >= (m_budget > kBudget ? 1280u : 1536u);
		m_budget = expanded ? 4u * kBudget : kBudget;
		m_limit = expanded ? kCapacity : kSlots;
		MakeRoom(0u, 0u);
		ReleaseSRWLockExclusive(&m_lock);
	}

	RecentBufferUploads()
	{
		for (unsigned i = 0; i < kCapacity; ++i) m_slots[i].next = i + 1;
	}

	uint64_t Store(std::vector<uint8_t> &data)
	{
		const size_t bytes = data.capacity();
		if (data.empty() || bytes > kBudget) return 0;
		AcquireSRWLockExclusive(&m_lock);
		MakeRoom(1u, bytes);
		const unsigned id = m_free;
		if (id >= kCapacity || m_count >= m_limit || m_bytes + bytes > m_budget) {
			ReleaseSRWLockExclusive(&m_lock);
			return 0;
		}
		auto &slot = m_slots[id];
		m_free = slot.next;
		slot.prev = m_newest;
		slot.next = kCapacity;
		if (m_newest == kCapacity) m_oldest = id;
		else m_slots[m_newest].next = id;
		m_newest = id;
		const uint64_t ticket = m_generation++ * kCapacity + id;
		slot.ticket = ticket;
		slot.data.swap(data);
		++m_count;
		m_bytes += bytes;
		ReleaseSRWLockExclusive(&m_lock);
		return ticket;
	}

	bool Take(uint64_t &ticket, std::vector<uint8_t> *out)
	{
		if (!ticket) return false;
		AcquireSRWLockExclusive(&m_lock);
		const bool found = Remove(ticket, out);
		ReleaseSRWLockExclusive(&m_lock);
		ticket = 0;
		return found;
	}

	void Trim()
	{
		AcquireSRWLockExclusive(&m_lock);
		while (m_oldest != kCapacity) Remove(m_slots[m_oldest].ticket, nullptr);
		ReleaseSRWLockExclusive(&m_lock);
	}

private:
	// The ticket divisor never changes, even when a surviving entry is
	// above the new limit. The limit counts live entries, not slot indices.
	static constexpr unsigned kCapacity = 4u * kSlots;
	struct Entry {
		std::vector<uint8_t> data;
		uint64_t ticket = 0;
		unsigned prev = kCapacity, next = kCapacity;
	};
	// [SimThread/Worker] Leaf lock. Only live tickets count toward the eviction order.
	SRWLOCK m_lock = SRWLOCK_INIT;
	Entry m_slots[kCapacity]{};
	size_t m_bytes = 0, m_budget = kBudget;
	size_t m_count = 0, m_limit = kSlots;
	uint64_t m_generation = 1;
	unsigned m_free = 0, m_oldest = kCapacity, m_newest = kCapacity;

	void MakeRoom(size_t entries, size_t bytes)
	{
		while (m_oldest < kCapacity && (m_count + entries > m_limit || m_bytes + bytes > m_budget)) {
			if (!Remove(m_slots[m_oldest].ticket, nullptr)) break;
		}
	}

	bool Remove(uint64_t ticket, std::vector<uint8_t> *out)
	{
		const unsigned id = static_cast<unsigned>(ticket % kCapacity);
		auto &slot = m_slots[id];
		if (slot.ticket != ticket) return false;
		if (slot.prev == kCapacity) m_oldest = slot.next;
		else m_slots[slot.prev].next = slot.next;
		if (slot.next == kCapacity) m_newest = slot.prev;
		else m_slots[slot.next].prev = slot.prev;
		slot.next = m_free;
		m_free = id;
		--m_count;
		m_bytes -= slot.data.capacity();
		slot.ticket = 0;
		if (out) out->swap(slot.data);
		std::vector<uint8_t>().swap(slot.data);
		return true;
	}
};

} // namespace mc::gfx
