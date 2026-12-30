// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <atomic>
#include <stdint.h>
#include <string_view>

namespace mc::sky {

inline constexpr const char *kNames[] = {
	"off", "moth", "prism", "tempest", "eclipse",
	"clock", "aurora", "saturn", "lotus", "eye",
	"jelly", "moon", "volcano", "abyss", "alps",
	"galaxy", "twister", "earth", "halo", "comet",
	"frost", "nova", "dunes", "binary", "rainbow",
	"cyclone", "pillars", "mars", "cloudsea", "meteors",
	"fjord"
};
inline constexpr int kCount = 30;
static_assert(kCount < 32); // FfpShaders tracks attempted shader creation in a 32-bit mask.
static_assert(sizeof(kNames) / sizeof(kNames[0]) == kCount + 1);
inline constexpr int kInvalid = -1, kList = -2;

inline bool Matches(std::string_view arg, std::string_view word)
{
	if (arg.size() != word.size()) return false;
	for (size_t i = 0; i < arg.size(); ++i) {
		int ch = arg[i];
		if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
		if (ch != word[i]) return false;
	}
	return true;
}

inline int Parse(std::string_view arg, int current)
{
	if (arg.empty() || Matches(arg, "list")) return kList;
	if (Matches(arg, "next")) return current >= kCount ? 1 : current + 1;
	if (Matches(arg, "prev")) return current <= 1 ? kCount : current - 1;
	if (Matches(arg, "here")) return current ? current : kInvalid;
	if (arg.size() == 2 && arg[0] >= '1' && arg[0] <= '9' && arg[1] >= '0' && arg[1] <= '9') {
		const int id = (arg[0] - '0') * 10 + arg[1] - '0';
		return id <= kCount ? id : kInvalid;
	}
	if (arg.size() == 1 && arg[0] >= '0' && arg[0] <= '9') return arg[0] - '0';
	for (int i = 0; i <= kCount; ++i)
		if (Matches(arg, kNames[i])) return i;
	return kInvalid;
}

// [Atomic: SimThread -> RenderThread] The serial lets "here" re-anchor even the same scene.
alignas(64) inline std::atomic<uint32_t> g_request{0u};
inline uint32_t Request() { return g_request.load(std::memory_order_relaxed); }
inline uint32_t Current() { return Request() & 255u; }
inline void Set(int id)
{
	const uint32_t serial = (Request() + 256u) & ~255u;
	g_request.store(serial | (id >= 1 && id <= kCount ? static_cast<uint32_t>(id) : 0u), std::memory_order_relaxed);
}

} // namespace mc::sky
