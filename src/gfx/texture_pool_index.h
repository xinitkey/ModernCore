// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mc::gfx {

// The caller owns the device lock and the COM references. Index vector positions,
// not addresses: growth and swap-with-last removal must never leave dangling pointers.
template<class Entry, size_t Limit>
class TexturePoolIndex {
	static constexpr size_t kBlock = 32;
	static constexpr size_t kBlocks = (Limit + kBlock - 1u) / kBlock;
	static constexpr unsigned kBucketBits = 6;
	struct Minimum { uint64_t frame; size_t pos; };
	std::vector<Entry> m_entries;
	uint32_t m_mask[1u << kBucketBits][kBlocks]{};
	Minimum m_min[kBlocks]{};

	template<class Key>
	static size_t Bucket(const Key &k) noexcept
	{
		uint32_t h = k.w * 31u + k.h;
		h = (h * 31u + k.mips) * 31u + static_cast<uint32_t>(k.texFmt);
		h = (h * 31u + static_cast<uint32_t>(k.srvFmt)) * 31u + k.bindFlags;
		h = (h * 31u + k.miscFlags) * 2u + static_cast<uint32_t>(k.hasMip0);
		return (h * 2654435769u) >> (32u - kBucketBits);
	}

	static uint32_t Bit(size_t pos) noexcept { return 1u << (pos % kBlock); }

	void Refresh(size_t block) noexcept
	{
		const size_t begin = block * kBlock;
		if (begin >= size()) return;
		Minimum best{m_entries[begin].retireFrame, begin};
		for (size_t i = begin + 1u; i < size() && i < begin + kBlock; ++i)
			if (m_entries[i].retireFrame < best.frame) best = {m_entries[i].retireFrame, i};
		m_min[block] = best;
	}

public:
	size_t size() const noexcept { return m_entries.size(); }
	bool empty() const noexcept { return m_entries.empty(); }
	const Entry &operator[](size_t i) const noexcept { return m_entries[i]; }

	void Add(const Entry &entry)
	{
		const size_t pos = size();
		assert(pos < Limit);
		m_entries.push_back(entry);
		m_mask[Bucket(m_entries[pos].key)][pos / kBlock] |= Bit(pos);
		auto &best = m_min[pos / kBlock];
		if (pos % kBlock == 0 || m_entries[pos].retireFrame < best.frame) best = {m_entries[pos].retireFrame, pos};
	}

	template<class Key>
	size_t Find(const Key &key, uint64_t frame) const noexcept
	{
		// Visit candidates in the same order as a linear search. The mask is
		// only a filter: check the complete key and the retirement frame.
		if (empty()) return 0;
		const auto &row = m_mask[Bucket(key)];
		for (size_t block = 0; block * kBlock < size(); ++block) {
			uint32_t bits = row[block];
			if (!bits || m_min[block].frame > frame) continue;
			while (bits) {
				const size_t pos = block * kBlock + static_cast<size_t>(std::countr_zero(bits));
				const auto &e = m_entries[pos];
				if (e.retireFrame <= frame && e.key == key) return pos;
				bits &= bits - 1u;
			}
		}
		return size();
	}

	size_t Oldest() const noexcept
	{
		assert(!empty());
		Minimum best = m_min[0];
		for (size_t i = 1; i * kBlock < size(); ++i)
			if (m_min[i].frame < best.frame) best = m_min[i];
		return best.pos;
	}

	Entry Take(size_t pos) noexcept
	{
		assert(pos < size());
		const Entry removed = m_entries[pos];
		const size_t last = size() - 1u;
		const size_t block = pos / kBlock, tail = last / kBlock;
		m_mask[Bucket(removed.key)][block] &= ~Bit(pos);
		if (pos != last) {
			auto &row = m_mask[Bucket(m_entries[last].key)];
			row[tail] &= ~Bit(last);
			row[block] |= Bit(pos);
			m_entries[pos] = m_entries[last];
		}
		m_entries.pop_back();
		if (tail != block && m_min[tail].pos == last) Refresh(tail);
		auto &best = m_min[block];
		if (pos != last && (m_entries[pos].retireFrame < best.frame ||
		    (m_entries[pos].retireFrame == best.frame && pos <= best.pos))) {
			best = {m_entries[pos].retireFrame, pos};
		} else if (best.pos == pos || best.pos == last) {
			Refresh(block);
		}
		return removed;
	}

	void Drain(std::vector<Entry> &out) noexcept
	{
		assert(out.empty());
		out.swap(m_entries);
		std::memset(m_mask, 0, sizeof(m_mask));
		// Add initializes the minimum on the first insertion into each block.
	}
};

} // namespace mc::gfx
