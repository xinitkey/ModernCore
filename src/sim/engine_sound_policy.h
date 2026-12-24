// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Tells an engine sound that nobody will ever stop from one that belongs to a car being driven. Plain reads of the game's
// records, so it can be tested without the game.
#pragma once

#include <stdint.h>
#include <string.h>

namespace mc::sim {

// CAESoundManager: 300 records of CAESound right after its first four bytes.
inline constexpr uint32_t kSoundCount        = 300u;
inline constexpr uint32_t kSoundStride       = 0x74u;
inline constexpr uint32_t kSoundsInManager   = 4u;
inline constexpr int16_t  kPlayerEngineSlot  = 40;   // the bank slot with the engine of the player's own car
inline constexpr int16_t  kEngineSoundIds    = 3;    // 0 accelerate, 1 cruise, 2 gas released
inline constexpr uint32_t kVehicleAudio      = 0x138u;
inline constexpr uint32_t kVehicleDriver     = 0x460u;
inline constexpr uint32_t kVehicleModel      = 0x22u;
inline constexpr uint32_t kEngineSlots       = 12u;
inline constexpr uint32_t kEngineSlotsAt     = 0xE8u; // CAEVehicleAudioEntity: twelve pointers, eight bytes apart
inline constexpr uint32_t kOtherSoundsAt[]   = { 0x158u, 0x160u, 0x168u, 0x170u, 0x178u, 0x17Cu, 0x180u };

template <class T> inline T ReadAt(uintptr_t base, uint32_t offset)
{
	T value{};
	memcpy(&value, reinterpret_cast<const void *>(base + offset), sizeof(value));
	return value;
}

struct EngineSound {
	int16_t   bankSlot = 0, id = 0;
	uintptr_t owner = 0u;
	bool      playing = false; // in use and not told to stop yet

	static EngineSound Read(uintptr_t sound)
	{
		EngineSound s;
		s.bankSlot = ReadAt<int16_t>(sound, 0u);
		s.id       = ReadAt<int16_t>(sound, 2u);
		s.owner    = ReadAt<uint32_t>(sound, 4u);
		s.playing  = ReadAt<int16_t>(sound, 0x58u) != 0 && ReadAt<int16_t>(sound, 0x68u) == 0;
		return s;
	}
	bool IsPlayerEngine() const { return playing && owner && bankSlot == kPlayerEngineSlot && id >= 0 && id < kEngineSoundIds; }
};

struct VehiclePool { uintptr_t objects = 0u, flags = 0u; int32_t size = 0, stride = 0; };

enum class SoundOwner : uint8_t { NotVehicle, Removed, NoDriver, Driven };

inline SoundOwner FindSoundOwner(const VehiclePool &pool, uintptr_t owner)
{
	if (!pool.objects || !pool.flags || pool.size <= 0 || pool.stride <= 0) return SoundOwner::NotVehicle;
	const uintptr_t at = owner - kVehicleAudio - pool.objects, stride = static_cast<uintptr_t>(pool.stride);
	if (at >= stride * static_cast<uintptr_t>(pool.size) || at % stride != 0u) return SoundOwner::NotVehicle;
	if ((ReadAt<uint8_t>(pool.flags, static_cast<uint32_t>(at / stride)) & 0x80u) != 0u) return SoundOwner::Removed;
	const uintptr_t vehicle = owner - kVehicleAudio;
	if (ReadAt<uint32_t>(owner, 4u) != vehicle) return SoundOwner::NotVehicle;
	return ReadAt<uint32_t>(vehicle, kVehicleDriver) ? SoundOwner::Driven : SoundOwner::NoDriver;
}

inline bool HoldsSound(uintptr_t vehicleAudio, uintptr_t sound)
{
	for (uint32_t i = 0u; i < kEngineSlots; ++i)
		if (ReadAt<uint32_t>(vehicleAudio, kEngineSlotsAt + 8u * i) == sound) return true;
	for (const uint32_t at : kOtherSoundsAt)
		if (ReadAt<uint32_t>(vehicleAudio, at) == sound) return true;
	return false;
}

enum class StrayReason : uint8_t { None, CarRemoved, Forgotten, NoDriver };

inline const char *Describe(StrayReason r)
{
	return r == StrayReason::CarRemoved ? "car removed" : r == StrayReason::Forgotten ? "forgotten by its car"
	     : r == StrayReason::NoDriver ? "car without a driver" : "none";
}

inline StrayReason WhyStray(const VehiclePool &pool, uintptr_t sound, const EngineSound &s)
{
	if (!s.IsPlayerEngine()) return StrayReason::None;
	const SoundOwner owner = FindSoundOwner(pool, s.owner);
	if (owner == SoundOwner::NotVehicle) return StrayReason::None;
	if (owner == SoundOwner::Removed) return StrayReason::CarRemoved;
	if (!HoldsSound(s.owner, sound)) return StrayReason::Forgotten;
	return owner == SoundOwner::NoDriver ? StrayReason::NoDriver : StrayReason::None;
}

// The game itself needs a tick or two to notice that the driver left, and a forgotten sound may be a short one that ends alone.
inline uint32_t StrayLimitMs(StrayReason r) { return r == StrayReason::Forgotten ? 3000u : 1000u; }

struct StrayWatch {
	uintptr_t   owner   = 0u;
	uint32_t    sinceMs = 0u, checks = 0u;
	StrayReason reason  = StrayReason::None;

	bool ShouldStop(StrayReason now, uintptr_t nowOwner, uint32_t nowMs)
	{
		if (now == StrayReason::None) { *this = {}; return false; }
		if (now != reason || nowOwner != owner) { *this = { nowOwner, nowMs, 1u, now }; return false; }
		return ++checks >= 5u && nowMs - sinceMs >= StrayLimitMs(now);
	}
};

} // namespace mc::sim
