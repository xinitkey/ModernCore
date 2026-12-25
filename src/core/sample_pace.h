// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc {

// When the profiler of a recording looks at the game thread: seldom while ticks go by, often once a part of a tick takes
// long. Looking every 30 ms leaves a hitch of 50 ms with one stack, which says little about where the time went.
class SamplePace {
public:
	static constexpr uint32_t kStepMs = 3u;
	static constexpr uint32_t kLongMs = 15u;

	enum class Look : uint8_t { No, Usual, Extra }; // Extra: left out of shares of time, those need even steps

	// After every kStepMs of sleep. `parts` counts the parts of ticks begun so far, `restMs` is the usual time between looks.
	Look Step(uint32_t parts, uint32_t restMs)
	{
		m_inPartMs = parts == m_parts ? m_inPartMs + kStepMs : 0u;
		m_parts    = parts;
		m_waitedMs += kStepMs;
		if (m_waitedMs < restMs) return m_inPartMs < kLongMs ? Look::No : Look::Extra;
		m_waitedMs = 0u;
		return Look::Usual;
	}

private:
	uint32_t m_parts = 0u, m_inPartMs = 0u, m_waitedMs = 0u;
};

} // namespace mc
