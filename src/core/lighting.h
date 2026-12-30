// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "sky.h"

namespace mc::lighting {

inline std::atomic<bool> g_enabled{false};
inline std::atomic<bool> g_shadows{true}; // real shadows of the sun, a part of the light
inline bool Enabled() { return g_enabled.load(std::memory_order_relaxed); }
inline void Set(bool enabled) { g_enabled.store(enabled, std::memory_order_relaxed); }
inline bool Shadows() { return g_shadows.load(std::memory_order_relaxed); }
inline void SetShadows(bool on) { g_shadows.store(on, std::memory_order_relaxed); }

inline int Parse(std::string_view word, bool current)
{
	if (word.empty() || sky::Matches(word, "toggle")) return current ? 0 : 1;
	if (sky::Matches(word, "on") || sky::Matches(word, "modern") || word == "1") return 1;
	if (sky::Matches(word, "off") || sky::Matches(word, "default") || word == "0") return 0;
	return -1;
}
} // namespace mc::lighting
