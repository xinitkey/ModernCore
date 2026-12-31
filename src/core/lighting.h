// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "sky.h"

namespace mc::lighting {

// Only the last observed world pass matters. Menus and loading screens do not replace it.
enum class Status : uint8_t { Off, Waiting, Drawn, Skipped, Fallback };
inline std::atomic<Status> g_lastWorldPass{Status::Waiting};
inline std::atomic<bool> g_enabled{false};
inline std::atomic<bool> g_shadows{true}; // real shadows of the sun, a part of the light
inline bool Enabled() { return g_enabled.load(std::memory_order_relaxed); }
inline void Set(bool enabled)
{
	if (enabled != Enabled()) g_lastWorldPass.store(Status::Waiting, std::memory_order_relaxed);
	g_enabled.store(enabled, std::memory_order_relaxed);
}
inline bool Shadows() { return g_shadows.load(std::memory_order_relaxed); }
// [RenderThread writes, SimThread reads] The shadows of the sun are in the picture: the game's own spots under cars and people
// would be second ones.
inline std::atomic<bool> g_sunShown{false};
inline bool SunShown() { return g_sunShown.load(std::memory_order_relaxed); }
inline void SetSunShown(bool on) { g_sunShown.store(on, std::memory_order_relaxed); }
// [RenderThread writes, SimThread reads] It is on but could not start: the picture has the light of the game.
inline std::atomic<bool> g_failed{false};
inline bool Failed() { return g_failed.load(std::memory_order_relaxed); }
inline void SetFailed(bool on) { g_failed.store(on, std::memory_order_relaxed); }
// Keep the user's selection separate from the light actually visible after a failure.
inline bool UsingGtaFallback() { return Enabled() && Failed(); }
inline void SetShadows(bool on) { g_shadows.store(on, std::memory_order_relaxed); }

inline void ReportWorldPass(bool drawn)
{
	g_lastWorldPass.store(drawn ? Status::Drawn : Status::Skipped, std::memory_order_relaxed);
}
inline Status CurrentStatus()
{
	if (!Enabled()) return Status::Off;
	if (Failed()) return Status::Fallback;
	return g_lastWorldPass.load(std::memory_order_relaxed);
}

inline int Parse(std::string_view word, bool current)
{
	if (word.empty() || sky::Matches(word, "toggle")) return current ? 0 : 1;
	if (sky::Matches(word, "on") || sky::Matches(word, "modern") || word == "1") return 1;
	if (sky::Matches(word, "off") || sky::Matches(word, "default") || word == "0") return 0;
	return -1;
}
} // namespace mc::lighting
