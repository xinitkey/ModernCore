// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace mc {

inline constexpr uint32_t kMaxStackDepth = 10u;

struct ProfSample {
	int64_t   qpc = 0;
	uintptr_t frames[kMaxStackDepth]{};
	uint8_t   depth = 0;
	uint8_t   phase = 0;
	bool      extra = false; // taken between the even steps, inside a hitch
	int64_t   readQpc = 0, sampleTicks = 0;
	uint64_t  readOps = 0, readBytes = 0;
};

struct SceneProfile {
	static constexpr uint32_t kTraceLimit = 8;
	const ProfSample *chronological[kTraceLimit]{};
	const ProfSample *stack = nullptr;
	uint32_t total = 0, matching = 0;
	int64_t readSpan = 0, sampleTicks = 0;
	uint64_t readOps = 0, readBytes = 0;
};

// [Report worker] Count complete sampled stacks, never splice unrelated inclusive buckets into a path.
inline SceneProfile ProfileScene(const std::vector<ProfSample> &samples, int64_t start, int64_t end)
{
	SceneProfile result{};
	if (start <= 0 || start >= end) return result;
	auto it = std::lower_bound(samples.begin(), samples.end(), start,
	                           [](const ProfSample &s, int64_t qpc) { return s.qpc < qpc; });
	std::vector<const ProfSample *> rows;
	const ProfSample *first = nullptr;
	for (; it != samples.end() && it->qpc < end; ++it) {
		if (!it->depth) continue;
		rows.push_back(&*it);
		result.sampleTicks += it->sampleTicks;
		// Process I/O is sampled after the stack. Never charge reads beyond this phase.
		if (it->readQpc < it->qpc || it->readQpc >= end) continue;
		if (!first) first = &*it;
		if (it->readOps < first->readOps || it->readBytes < first->readBytes) continue;
		result.readSpan = it->readQpc - first->readQpc;
		result.readOps = it->readOps - first->readOps;
		result.readBytes = it->readBytes - first->readBytes;
	}
	result.total = static_cast<uint32_t>(rows.size());
	// Save the beginning and the last sample before the frequency sort destroys temporal order.
	for (uint32_t i = 0; i < result.total && i < SceneProfile::kTraceLimit; ++i)
		result.chronological[i] = (i + 1 == SceneProfile::kTraceLimit) ? rows.back() : rows[i];
	const auto less = [](const ProfSample *a, const ProfSample *b) {
		return std::lexicographical_compare(a->frames, a->frames + a->depth, b->frames, b->frames + b->depth);
	};
	std::sort(rows.begin(), rows.end(), less);
	for (uint32_t i = 0; i < result.total;) {
		uint32_t j = i + 1;
		while (j < result.total && !less(rows[i], rows[j])) ++j;
		if (j - i > result.matching) {
			result.stack = rows[i];
			result.matching = j - i;
		}
		i = j;
	}
	return result;
}

} // namespace mc
