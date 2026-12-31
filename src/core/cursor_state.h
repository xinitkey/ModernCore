// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <windows.h>
#include <atomic>

#include "wine_env.h"

namespace mc {

// The cursor of the system: whether it shows, its shape and its place on the screen.
struct CursorState {
	bool    ok      = false;
	bool    showing = false;
	HCURSOR shape   = nullptr;
	POINT   at{};

	bool Visible() const { return ok && showing && shape != nullptr; }
};

inline CursorState AskCursorState()
{
	CURSORINFO ci{};
	ci.cbSize = sizeof(ci);
	CursorState out;
	out.ok = GetCursorInfo(&ci) != FALSE;
	if (out.ok) {
		out.showing = (ci.flags & CURSOR_SHOWING) != 0;
		out.shape   = ci.hCursor;
		out.at      = ci.ptScreenPos;
	}
	return out;
}

// Asks on a thread of its own, every 8 ms while somebody wants to know, and hands out the last answer.
class CursorWatch {
public:
	using AskFn = CursorState (*)();

	explicit constexpr CursorWatch(AskFn ask) : m_ask(ask) {}
	CursorWatch(const CursorWatch &) = delete;
	CursorWatch &operator=(const CursorWatch &) = delete;

	// [Any thread]
	CursorState Read()
	{
		m_wantedMs.store(GetTickCount(), std::memory_order_relaxed);
		if (!m_ready.load(std::memory_order_acquire)) {
			if (!m_started.exchange(true, std::memory_order_acq_rel)) {
				if (const HANDLE thread = CreateThread(nullptr, 262144u, Loop, this, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) CloseHandle(thread);
			}
			return m_ask();
		}
		AcquireSRWLockShared(&m_lock);
		const CursorState out = m_last;
		ReleaseSRWLockShared(&m_lock);
		return out;
	}

private:
	static DWORD WINAPI Loop(void *self)
	{
		auto &w = *static_cast<CursorWatch *>(self);
		for (;;) {
			const CursorState now = w.m_ask();
			AcquireSRWLockExclusive(&w.m_lock);
			w.m_last = now;
			ReleaseSRWLockExclusive(&w.m_lock);
			w.m_ready.store(true, std::memory_order_release);
			const bool wanted = GetTickCount() - w.m_wantedMs.load(std::memory_order_relaxed) < 1000u;
			Sleep(wanted ? 8u : 100u);
		}
	}

	AskFn                 m_ask;
	SRWLOCK               m_lock = SRWLOCK_INIT;
	CursorState           m_last{};
	std::atomic<uint32_t> m_wantedMs{ 0u };
	std::atomic<bool>     m_started{ false };
	std::atomic<bool>     m_ready{ false };
};

// Wine asks the main thread of macOS (or the X server) for the place of a mouse that has not moved for 0.1 s, and the caller
// waits for the answer. One such wait took 87 ms in a recording, so there the game and the picture never ask themselves.
inline CursorState ReadCursorState()
{
	static CursorWatch s_watch(&AskCursorState);
	return IsRunningUnderWine() ? s_watch.Read() : AskCursorState();
}

} // namespace mc
