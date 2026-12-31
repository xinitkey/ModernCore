// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace mc::gfx {

// [SimThread] The longest pause between two calls of the device within a scene, and the code on both sides of it.
// A long scene says that the picture was put together slowly. This says where: in the game, in the client or in the mod.
class SceneGap {
public:
	enum class Call : uint8_t { kScene, kDraw, kIndexed, kUserDraw, kUserIndexed, kTarget, kClear, kTexture, kEnd };

	static constexpr size_t kWords = 192u;
	static constexpr double kWorthMs = 3.0; // only a pause of this length is worth a copy of the stack

	struct Longest {
		uint64_t  ticks = 0u, whole = 0u; // of the same clock: only their ratio is of use
		uintptr_t before = 0u, after = 0u;
		uint32_t  at = 0u, calls = 0u;
		uint64_t  pauseTicks = 0u; // all pauses of a third of kWorthMs and more together
		uint32_t  pauses = 0u;
		Call      from = Call::kScene, to = Call::kScene;
		const uintptr_t *stack = nullptr; // of the call after the pause: whoever was busy is still in it. Good until the next scene ends.
		size_t    words = 0u;

		// `sceneMs` is the length of the scene by a clock that knows milliseconds.
		float Ms(float sceneMs) const { return Part(ticks, sceneMs); }
		float PausesMs(float sceneMs) const { return Part(pauseTicks, sceneMs); }

	private:
		float Part(uint64_t some, float sceneMs) const
		{
			return whole ? static_cast<float>(static_cast<double>(some) / static_cast<double>(whole) * static_cast<double>(sceneMs)) : 0.0f;
		}
	};

	static const char *Name(Call call)
	{
		static constexpr const char *kNames[] = { "BeginScene", "Draw", "DrawIndexed", "DrawUP", "DrawIndexedUP", "SetTarget", "Clear", "SetTexture", "EndScene" };
		return kNames[static_cast<uint8_t>(call)];
	}

	// `ms` is the same moment by a clock that knows milliseconds: from the two follows how fast the other one runs.
	void Begin(uint64_t now, double ms)
	{
		if (!m_firstTicks) { m_firstTicks = now; m_firstMs = ms; }
		else if (ms > m_firstMs + 100.0 && now > m_firstTicks)
			m_worth = static_cast<uint64_t>(static_cast<double>(now - m_firstTicks) / (ms - m_firstMs) * kWorthMs);
		m_now = {};
		m_begin = m_last = now;
		m_from = 0u;
		m_call = Call::kScene;
		m_open = true;
	}

	// `stack` to `stackEnd` is what the calling thread has on its stack.
	void Note(Call call, uintptr_t from, uint64_t now, const uintptr_t *stack = nullptr, const uintptr_t *stackEnd = nullptr)
	{
		if (!m_open) return;
		++m_now.calls;
		if (m_worth && now > m_last && now - m_last >= m_worth / 3u) {
			++m_now.pauses;
			m_now.pauseTicks += now - m_last;
		}
		if (now > m_last && now - m_last > m_now.ticks) {
			m_now.ticks = now - m_last;
			m_now.before = m_from; m_now.after = from;
			m_now.from = m_call; m_now.to = call;
			m_now.at = m_now.calls;
			if (stack < stackEnd && m_worth && m_now.ticks >= m_worth) {
				const size_t left = static_cast<size_t>(stackEnd - stack);
				m_now.words = left < kWords ? left : kWords;
				m_now.stack = m_stack[m_side];
				memcpy(m_stack[m_side], stack, m_now.words * sizeof(uintptr_t));
			}
		}
		m_last = now;
		m_from = from;
		m_call = call;
	}

	void End(uintptr_t from, uint64_t now, const uintptr_t *stack = nullptr, const uintptr_t *stackEnd = nullptr)
	{
		if (!m_open) return;
		Note(Call::kEnd, from, now, stack, stackEnd);
		m_now.whole = now > m_begin ? now - m_begin : 0u;
		if (m_now.words) m_side ^= 1u;
		m_done = m_now; // a second pair of the calls in the same picture goes on counting
	}

	const Longest &Last() const { return m_done; }

private:
	Longest   m_now, m_done;
	uint64_t  m_begin = 0u, m_last = 0u, m_firstTicks = 0u, m_worth = 0u;
	double    m_firstMs = 0.0;
	uintptr_t m_stack[2][kWords]{};
	uint32_t  m_side = 0u;
	uintptr_t m_from = 0u;
	Call      m_call = Call::kScene;
	bool      m_open = false;
};

} // namespace mc::gfx

// [SimThread] At the top of a method of the device. The frame of the caller is only known there, so it cannot be a function.
#define MC_NOTE_SCENE_CALL(call) \
	m_sceneGap.Note(call, reinterpret_cast<uintptr_t>(_ReturnAddress()), __rdtsc(), \
	                static_cast<const uintptr_t *>(_AddressOfReturnAddress()), reinterpret_cast<const uintptr_t *>(__readfsdword(0x04u)))
