// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// Where the instruction that failed lives.
enum class FaultOwner : uint8_t { ModernCore, MetalDriver, Other };

inline constexpr uint32_t kNoCommand = UINT32_MAX;

// A failure that leaves the rest of the process sound. Not a full stack, not a damaged heap, and not one inside another
// module, which may hold a lock.
inline bool IsPassingFault(uint32_t code, FaultOwner owner)
{
	constexpr uint32_t kAccessViolation = 0xC0000005u, kIllegal = 0xC000001Du, kIntDivide = 0xC0000094u;
	return owner != FaultOwner::Other && (code == kAccessViolation || code == kIllegal || code == kIntDivide);
}

// One bad command must not cost the whole device: a new device comes back without the pictures whose memory copy was
// already dropped, and they stay black. The render thread leaves out that one command and draws the rest of the frame.
inline bool MaySkipFaultyCommand(uint32_t code, FaultOwner owner, uint32_t cmdOff, uint32_t attempt)
{
	return attempt < 4u && cmdOff != kNoCommand && IsPassingFault(code, owner);
}

// A failure that keeps coming back is not worth hiding: past the limit the device is recreated as before.
class FaultBudget {
public:
	static constexpr uint32_t kMaxPerWindow = 20u;
	static constexpr uint64_t kWindowMs     = 60000ull;

	bool Take(uint64_t nowMs)
	{
		if (!m_count || nowMs - m_startMs >= kWindowMs) { m_startMs = nowMs; m_count = 0u; }
		if (m_count >= kMaxPerWindow) return false;
		++m_count;
		return true;
	}

private:
	uint64_t m_startMs = 0ull;
	uint32_t m_count   = 0u;
};

// The commands of one recorded frame that failed. In-between frames replay the same buffer and skip them too.
class SkippedCommands {
public:
	static constexpr uint32_t kMax = 8u;

	bool Active(const void *buf, uint64_t seq) const { return m_count && m_buf == buf && m_seq == seq; }

	bool Add(const void *buf, uint64_t seq, uint32_t cmdOff)
	{
		if (!Active(buf, seq)) { m_buf = buf; m_seq = seq; m_count = 0u; }
		if (Has(cmdOff)) return true;
		if (m_count == kMax) return false;
		m_off[m_count++] = cmdOff;
		return true;
	}

	bool Has(uint32_t cmdOff) const
	{
		for (uint32_t i = 0; i < m_count; ++i) if (m_off[i] == cmdOff) return true;
		return false;
	}

private:
	const void *m_buf   = nullptr;
	uint64_t    m_seq   = 0ull;
	uint32_t    m_count = 0u;
	uint32_t    m_off[kMax] = {};
};

} // namespace mc::gfx
