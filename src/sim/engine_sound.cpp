// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "engine_sound.h"
#include "engine_sound_policy.h"

#include "../core/log.h"
#include "../core/patch.h"

#include <stdio.h>
#include <windows.h>

namespace mc::sim {

namespace {

constexpr uintptr_t kSoundManager    = 0x00B62CB0u; // AESoundManager
constexpr uintptr_t kPlayerPed       = 0x00B6F5F0u;
constexpr uintptr_t kPlayerDriver    = 0x00B6B990u; // CAEVehicleAudioEntity::s_pPlayerDriver, cleared by the call below
constexpr uintptr_t kPauseFlags      = 0x00B7CB48u; // two bytes: paused by code, paused by the user
constexpr uintptr_t kSetSoundFlags   = 0x004EF2B0u; // CAESound::SetFlags(mask, on)
constexpr uintptr_t kStopSound       = 0x004EF1C0u; // CAESound::StopSoundAndForget()
constexpr uintptr_t kCancelSlot      = 0x004F55C0u; // CAEVehicleAudioEntity::CancelVehicleEngineSound(slot)
constexpr uintptr_t kDriverLeft      = 0x004FCF40u; // CAEVehicleAudioEntity::JustGotOutOfVehicleAsDriver()
constexpr uint32_t  kTellOwner       = 4u;          // flag: the owner is called back with the play position
constexpr uint32_t  kCheckEveryMs    = 100u;
constexpr uint32_t  kReportEveryMs   = 5000u;
constexpr uint32_t  kMaxLogLines     = 60u;

struct CodeStart { uintptr_t at; uint8_t bytes[5]; };
constexpr CodeStart kExpected[] = {
	{ kSetSoundFlags, { 0x66u, 0x83u, 0x7Cu, 0x24u, 0x08u } }, { kStopSound, { 0x56u, 0x8Du, 0x71u, 0x08u, 0x90u } },
	{ kCancelSlot, { 0x53u, 0x55u, 0x66u, 0x8Bu, 0x6Cu } }, { kDriverLeft, { 0x51u, 0x53u, 0x56u, 0x8Bu, 0xF1u } },
};

StrayWatch g_watch[kSoundCount];
uint32_t   g_stopped = 0u, g_logged = 0u, g_lastReportMs = 0u, g_severalSinceMs = 0u;
int        g_ready = 0; // 0 not looked yet, 1 yes, -1 this game is different or something failed

bool Ready()
{
	if (g_ready != 0) return g_ready > 0;
	g_ready = -1;
	if (!IsGta10US() || !IsReadableRange(reinterpret_cast<const void *>(kSoundManager), kSoundsInManager + kSoundCount * kSoundStride)) return false;
	for (const CodeStart &c : kExpected) {
		uint8_t live[sizeof(c.bytes)]{};
		// The fifth byte of StopSoundAndForget differs between the releases of this version.
		const size_t count = c.at == kStopSound ? 4u : sizeof(live);
		if (SafeReadBytes(reinterpret_cast<const void *>(c.at), live, sizeof(live)) && memcmp(live, c.bytes, count) == 0) continue;
		LogInfo("ENGINE_SOUND: the code at %08X is different here, stray sounds are left alone", static_cast<unsigned>(c.at));
		return false;
	}
	if (!ProbeVehiclePoolLayout().verified) return false;
	g_ready = 1;
	return true;
}

VehiclePool ReadPool()
{
	const GtaPoolLayout layout = ProbeVehiclePoolLayout();
	const uintptr_t pool = ReadAt<uint32_t>(layout.poolPtrAddr, 0u);
	if (!pool) return {};
	return { ReadAt<uint32_t>(pool, 0u), ReadAt<uint32_t>(pool, 4u), ReadAt<int32_t>(pool, 8u), layout.stride };
}

void Stop(uintptr_t sound, const EngineSound &s, StrayReason reason)
{
	if (reason == StrayReason::NoDriver) {
		// What the game does when the driver gets out. SA-MP calls it the same way.
		auto *playerDriver = reinterpret_cast<uint32_t *>(kPlayerDriver);
		const uint32_t driver = *playerDriver;
		reinterpret_cast<void(__thiscall *)(uintptr_t)>(kDriverLeft)(s.owner);
		*playerDriver = driver;
		for (uint32_t i = 0u; i < kEngineSlots; ++i)
			if (ReadAt<uint32_t>(s.owner, kEngineSlotsAt + 8u * i) == sound)
				reinterpret_cast<void(__thiscall *)(uintptr_t, int)>(kCancelSlot)(s.owner, static_cast<int>(i));
	}
	if (!EngineSound::Read(sound).playing) return;
	reinterpret_cast<void(__thiscall *)(uintptr_t, uint32_t, uint32_t)>(kSetSoundFlags)(sound, kTellOwner, 0u);
	reinterpret_cast<void(__thiscall *)(uintptr_t)>(kStopSound)(sound);
}

// Two accelerations at once although every rule above is satisfied: worth knowing about, nothing is stopped.
void ReportSeveral(const uintptr_t *sounds, uint32_t count, uint32_t nowMs)
{
	if (count < 2u) { g_severalSinceMs = 0u; return; }
	if (!g_severalSinceMs) g_severalSinceMs = nowMs | 1u;
	if (nowMs - g_severalSinceMs < 3000u || nowMs - g_lastReportMs < kReportEveryMs || g_logged >= kMaxLogLines) return;
	g_lastReportMs = nowMs;
	++g_logged;
	char line[320];
	int at = 0;
	const uint32_t player = ReadAt<uint32_t>(kPlayerPed, 0u);
	for (uint32_t i = 0u; i < count && at >= 0 && at < static_cast<int>(sizeof(line)); ++i) {
		const uintptr_t vehicle = ReadAt<uint32_t>(sounds[i], 4u) - kVehicleAudio;
		const uint32_t driver = ReadAt<uint32_t>(vehicle, kVehicleDriver);
		at += snprintf(line + at, sizeof(line) - static_cast<size_t>(at), " [model=%u driver=%s volume=%.1f speed=%.2f position=%d]",
		               ReadAt<uint16_t>(vehicle, kVehicleModel), !driver ? "none" : driver == player ? "player" : "other",
		               static_cast<double>(ReadAt<float>(sounds[i], 0x14u)), static_cast<double>(ReadAt<float>(sounds[i], 0x1Cu)),
		               ReadAt<int16_t>(sounds[i], 0x5Cu));
	}
	LogInfo("ENGINE_SOUND: several accelerations at once:%s", line);
}

void Check(uint32_t nowMs)
{
	const VehiclePool pool = ReadPool();
	if (!pool.objects) return;
	uintptr_t accelerating[4]{};
	uint32_t several = 0u;
	for (uint32_t i = 0u; i < kSoundCount; ++i) {
		const uintptr_t sound = kSoundManager + kSoundsInManager + i * kSoundStride;
		const EngineSound s = EngineSound::Read(sound);
		const StrayReason reason = WhyStray(pool, sound, s);
		StrayWatch &watch = g_watch[i];
		if (!watch.ShouldStop(reason, s.owner, nowMs)) {
			if (reason == StrayReason::None && s.IsPlayerEngine() && s.id == 0 && several < 4u &&
			    FindSoundOwner(pool, s.owner) == SoundOwner::Driven) accelerating[several++] = sound;
			continue;
		}
		const uint32_t heldMs = nowMs - watch.sinceMs;
		watch = {};
		++g_stopped;
		const unsigned model = ReadAt<uint16_t>(s.owner - kVehicleAudio, kVehicleModel);
		Stop(sound, s, reason);
		if (g_logged < kMaxLogLines) {
			++g_logged;
			LogInfo("ENGINE_SOUND: stopped a stray one, %s, sound=%d model=%u after %u ms, %u in all",
			        Describe(reason), s.id, model, heldMs, g_stopped);
		}
	}
	ReportSeveral(accelerating, several, nowMs);
}

} // namespace

void StopStrayEngineSounds()
{
	static uint32_t s_lastMs = 0u;
	const uint32_t nowMs = GetTickCount();
	if (nowMs - s_lastMs < kCheckEveryMs || !Ready()) return;
	s_lastMs = nowMs;
	__try {
		if (ReadAt<uint16_t>(kPauseFlags, 0u) == 0u) Check(nowMs);
		else for (StrayWatch &w : g_watch) w = {};
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		g_ready = -1;
		LogInfo("ENGINE_SOUND: could not read the sounds, stray ones are left alone from now on");
	}
}

} // namespace mc::sim
