// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// One off-screen target drawn twice in a frame used to make every in-between frame draw all off-screen passes again,
// 2048x2048 shadow maps included. This scan finds the targets whose picture from the game's own frame is still right.
// A target is drawn again when it was drawn in more than one go, was also written by a copy or an outside clear,
// shares its texture or a depth buffer with a target that is drawn again, or shows something taken from the main view.
class ReplayTargetScan {
public:
	static constexpr uint32_t kMaxTargets = 32u, kMaxDepth = 64u, kMaxTainted = 32u;

	void SetMain(const void *mainRes) { if (mainRes) Taint(mainRes); }
	bool Knows(const void *rtv) const { return Find(rtv) >= 0; }

	// `res` is only read for a target that Knows() does not know yet.
	void Bind(const void *rtv, const void *res, const void *dsv, bool isMain)
	{
		if (isMain || !rtv) {
			m_cur = -1;
			AddDepth(-1, dsv);
			return;
		}
		int i = Find(rtv);
		if (i < 0) {
			if (m_count == kMaxTargets || !res) { m_overflow = true; m_cur = -1; return; }
			i = static_cast<int>(m_count++);
			m_targets[i] = { rtv, res, 0u, false };
		}
		if (i != m_cur && ++m_targets[i].spans > 1u) m_targets[i].again = true;
		m_cur = i;
		AddDepth(i, dsv);
	}

	void Unbind() { m_cur = -1; }

	void ClearOutside(const void *rtv)
	{
		const int i = Find(rtv);
		if (i < 0) m_overflow = true; // a target that no pass has bound so far
		else if (i != m_cur) m_targets[i].again = true;
	}

	void Copy(const void *src, const void *dst)
	{
		if (!dst) return;
		if (m_copyCount == kMaxTargets) { m_overflow = true; return; }
		m_copyDst[m_copyCount++] = dst;
		if (IsTainted(src)) Taint(dst);
	}

	// A texture that the current pass draws with.
	void Read(const void *res)
	{
		if (m_cur < 0 || m_targets[m_cur].fromMain || !IsTainted(res)) return;
		m_targets[m_cur].fromMain = true;
		Taint(m_targets[m_cur].res);
	}

	// Writes the targets that may be left alone and returns how many there are.
	uint32_t SelectKept(const void *out[kMaxTargets])
	{
		if (m_overflow) return 0u;
		for (uint32_t i = 0; i < m_count; ++i) {
			Target &t = m_targets[i];
			if (t.fromMain || IsTainted(t.res)) t.again = true;
			for (uint32_t c = 0; c < m_copyCount; ++c) if (m_copyDst[c] == t.res) t.again = true;
			for (uint32_t j = 0; j < m_count; ++j) if (j != i && m_targets[j].res == t.res) t.again = true;
		}
		for (bool changed = true; changed;) {
			changed = false;
			for (uint32_t a = 0; a < m_depthCount; ++a) {
				if (m_depth[a].target >= 0 && !m_targets[m_depth[a].target].again) continue;
				for (uint32_t b = 0; b < m_depthCount; ++b)
					if (m_depth[b].dsv == m_depth[a].dsv && m_depth[b].target >= 0 && !m_targets[m_depth[b].target].again) {
						m_targets[m_depth[b].target].again = true;
						changed = true;
					}
			}
		}
		uint32_t kept = 0u;
		for (uint32_t i = 0; i < m_count; ++i) if (!m_targets[i].again) out[kept++] = m_targets[i].rtv;
		return kept;
	}

	uint32_t Count() const { return m_count; }

	// False for a target filled by a copy or showing something taken from the main view.
	bool OwnPicture(const void *rtv) const
	{
		const int i = Find(rtv);
		if (i < 0 || m_overflow || m_targets[i].fromMain || IsTainted(m_targets[i].res)) return false;
		for (uint32_t c = 0; c < m_copyCount; ++c) if (m_copyDst[c] == m_targets[i].res) return false;
		return true;
	}

private:
	struct Target {
		const void *rtv = nullptr, *res = nullptr;
		uint32_t    spans = 0u;
		bool        again = false, fromMain = false;
	};
	struct Depth { int target = -1; const void *dsv = nullptr; };

	int Find(const void *rtv) const
	{
		for (uint32_t i = 0; i < m_count; ++i) if (m_targets[i].rtv == rtv) return static_cast<int>(i);
		return -1;
	}
	void AddDepth(int target, const void *dsv)
	{
		if (!dsv) return;
		for (uint32_t i = 0; i < m_depthCount; ++i) if (m_depth[i].target == target && m_depth[i].dsv == dsv) return;
		if (m_depthCount == kMaxDepth) { m_overflow = true; return; }
		m_depth[m_depthCount++] = { target, dsv };
	}
	bool IsTainted(const void *res) const
	{
		for (uint32_t i = 0; res && i < m_taintedCount; ++i) if (m_tainted[i] == res) return true;
		return false;
	}
	void Taint(const void *res)
	{
		if (IsTainted(res)) return;
		if (m_taintedCount == kMaxTainted) { m_overflow = true; return; }
		m_tainted[m_taintedCount++] = res;
	}

	Target      m_targets[kMaxTargets]{};
	Depth       m_depth[kMaxDepth]{};
	const void *m_copyDst[kMaxTargets]{};
	const void *m_tainted[kMaxTainted]{};
	uint32_t    m_count = 0u, m_depthCount = 0u, m_copyCount = 0u, m_taintedCount = 0u;
	int         m_cur = -1;
	bool        m_overflow = false;
};

} // namespace mc::gfx
