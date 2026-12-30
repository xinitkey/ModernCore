// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <atomic>
#include <stdint.h>
#include <windows.h>

namespace mc::gfx {

// What texts cost, for the log. Ticks that draw new signs are the slow ones on Arizona, and fonts are the suspects.
struct FontWork {
	std::atomic<uint32_t> made{ 0u };    // fonts d3dx9 had to create
	std::atomic<uint32_t> kept{ 0u };    // fonts that were still there
	std::atomic<uint32_t> letters{ 0u }; // drawn by GDI
	std::atomic<uint32_t> remembered{ 0u }; // copied from the letters drawn before
	std::atomic<uint32_t> unloaded{ 0u };   // textures of fonts given back, their letters stay
	std::atomic<uint32_t> dropped{ 0u };    // fonts thrown away together with their letters
	std::atomic<uint32_t> fitted{ 0u };     // texts of signs made narrower to stay on their picture
	std::atomic<uint32_t> madeUs{ 0u }, lettersUs{ 0u };
};
inline FontWork g_fontWork;

class FontWorkTimer {
public:
	FontWorkTimer(std::atomic<uint32_t> &count, std::atomic<uint32_t> &us) : m_count(count), m_us(us) { QueryPerformanceCounter(&m_from); }
	~FontWorkTimer()
	{
		LARGE_INTEGER to{}, perSecond{};
		QueryPerformanceCounter(&to);
		QueryPerformanceFrequency(&perSecond);
		m_count.fetch_add(1u, std::memory_order_relaxed);
		m_us.fetch_add(static_cast<uint32_t>((to.QuadPart - m_from.QuadPart) * 1000000 / perSecond.QuadPart), std::memory_order_relaxed);
	}
	FontWorkTimer(const FontWorkTimer &)            = delete;
	FontWorkTimer &operator=(const FontWorkTimer &) = delete;

private:
	std::atomic<uint32_t> &m_count, &m_us;
	LARGE_INTEGER          m_from{};
};

} // namespace mc::gfx
