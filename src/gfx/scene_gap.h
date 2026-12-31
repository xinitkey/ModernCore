// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace mc::gfx {

// [SimThread] The longest pause between two calls of the device within a scene, and the code on both sides of it.
// A long scene says that the picture was put together slowly. This says where: in the game, in the client or in the mod.
class SceneGap {
public:
	enum class Call : uint8_t { kScene, kDraw, kIndexed, kUserDraw, kUserIndexed, kTarget, kClear, kTexture, kEnd };

	struct Longest {
		uint64_t  ticks = 0u, whole = 0u; // of the same clock: only their ratio is of use
		uintptr_t before = 0u, after = 0u;
		uint32_t  at = 0u, calls = 0u;
		Call      from = Call::kScene, to = Call::kScene;

		// `sceneMs` is the length of the scene by a clock that knows milliseconds.
		float Ms(float sceneMs) const
		{
			return whole ? static_cast<float>(static_cast<double>(ticks) / static_cast<double>(whole) * static_cast<double>(sceneMs)) : 0.0f;
		}
	};

	static const char *Name(Call call)
	{
		static constexpr const char *kNames[] = { "BeginScene", "Draw", "DrawIndexed", "DrawUP", "DrawIndexedUP", "SetTarget", "Clear", "SetTexture", "EndScene" };
		return kNames[static_cast<uint8_t>(call)];
	}

	void Begin(uint64_t now)
	{
		m_now = {};
		m_begin = m_last = now;
		m_from = 0u;
		m_call = Call::kScene;
		m_open = true;
	}

	void Note(Call call, uintptr_t from, uint64_t now)
	{
		if (!m_open) return;
		++m_now.calls;
		if (now > m_last && now - m_last > m_now.ticks) {
			m_now.ticks = now - m_last;
			m_now.before = m_from; m_now.after = from;
			m_now.from = m_call; m_now.to = call;
			m_now.at = m_now.calls;
		}
		m_last = now;
		m_from = from;
		m_call = call;
	}

	void End(uintptr_t from, uint64_t now)
	{
		if (!m_open) return;
		Note(Call::kEnd, from, now);
		m_now.whole = now > m_begin ? now - m_begin : 0u;
		m_done = m_now; // a second pair of the calls in the same picture goes on counting
	}

	const Longest &Last() const { return m_done; }

private:
	Longest   m_now, m_done;
	uint64_t  m_begin = 0u, m_last = 0u;
	uintptr_t m_from = 0u;
	Call      m_call = Call::kScene;
	bool      m_open = false;
};

} // namespace mc::gfx
