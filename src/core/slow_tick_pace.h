// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc {

// When the watcher of slow ticks looks at the game thread: not at all while ticks go by, every few milliseconds once a part of
// a tick takes long. Waiting for the next tick is not work, so it starts the time anew.
class SlowTickPace {
public:
	struct Limits {
		uint32_t restMs; // sleep between two glances at the counter
		uint32_t stepMs; // and between two looks at a slow part
		uint32_t slowMs;
	};
	static constexpr Limits   kEverySlowTick{ 8u, 3u, 15u };
	static constexpr Limits   kPlay{ 4u, 4u, 9u }; // for a watcher that is always there: a usual part of a tick takes 2 to 8 ms, 16 cost a tick
	static constexpr uint32_t kLooksPerPart   = 6u;
	static constexpr uint32_t kPartsPerMinute = 12u; // loading screens are slow all the time
	static constexpr uint32_t kQuietMs        = 5000u; // and over once ticks went by quickly for so long: what comes then is play

	enum class Step : uint8_t { Rest, Look, Report };

	explicit SlowTickPace(const Limits &limits = kEverySlowTick) : m_limits(limits) {}

	// `parts` counts the parts of ticks begun so far. Report: the part looked at is over, PartMs() says how long it took.
	Step Next(uint32_t parts, bool waiting, uint32_t nowMs)
	{
		if (parts != m_parts || waiting || !m_begun) {
			const bool looked = m_looks > 0u;
			m_partMs  = nowMs - m_startMs;
			m_parts   = parts;
			m_startMs = nowMs;
			m_looks   = 0u;
			m_begun   = true;
			return looked ? Step::Report : Step::Rest;
		}
		if (nowMs - m_startMs < m_limits.slowMs) return Step::Rest;
		const bool quiet = nowMs - m_lastSlowMs >= kQuietMs;
		m_lastSlowMs = nowMs;
		if (m_looks == kLooksPerPart) return Step::Rest;
		if (m_looks == 0u) {
			if (quiet || nowMs - m_minuteMs >= 60000u) {
				m_minuteMs    = nowMs;
				m_minuteParts = 0u;
			}
			if (m_minuteParts == kPartsPerMinute) return Step::Rest;
			++m_minuteParts;
		}
		++m_looks;
		return Step::Look;
	}

	uint32_t SleepMs() const { return m_looks > 0u ? m_limits.stepMs : m_limits.restMs; }
	uint32_t PartMs() const { return m_partMs; }

private:
	Limits   m_limits;
	uint32_t m_parts = 0u, m_startMs = 0u, m_partMs = 0u, m_looks = 0u, m_minuteMs = 0u, m_minuteParts = 0u, m_lastSlowMs = 0u;
	bool     m_begun = false;
};

} // namespace mc
