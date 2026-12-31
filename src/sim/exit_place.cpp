// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "exit_place.h"
#include "exit_place_policy.h"

#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

// Everybody who calls the search. The last argument allows the road.
constexpr uintptr_t kSearchCalls[] = { 0x0064781Cu, 0x00647896u, 0x00647ACAu, 0x00647B48u, 0x00647CF0u, 0x0064C542u, 0x004B4E27u };

constexpr uint32_t kUsesCollision = 1u;      // CEntity +0x1C
constexpr uint32_t kIsShifted     = 0x10000u; // CPhysical +0x40, set while the search tries a place
constexpr uint32_t kIsPlaced      = 1u;      // CPed +0x474, the search does nothing while it is set
constexpr uint32_t kInCar         = 0x100u;  // CPed +0x46C
constexpr uint8_t  kTypeObject    = 4u;
constexpr uint32_t kMostHidden    = 64u;

using SearchFn = bool(__thiscall *)(void *, int32_t, void *, bool);

ExitWatch   g_watch;
const void *g_watched = nullptr;

uint32_t &Word(void *entity, uint32_t at) { return *reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(entity) + at); }

float *Position(void *entity)
{
	auto *matrix = *reinterpret_cast<uint8_t **>(static_cast<uint8_t *>(entity) + 0x14u);
	return reinterpret_cast<float *>(matrix ? matrix + 0x30u : static_cast<uint8_t *>(entity) + 0x04u);
}

ExitSpot SpotOf(void *entity)
{
	const float *p = Position(entity);
	return { p[0], p[1], p[2] };
}

void Move(void *entity, const ExitSpot &to)
{
	float *p = Position(entity);
	p[0] = to.x;
	p[1] = to.y;
	p[2] = to.z;
}

// Takes the collision of what sits on a car away and gives it back.
class HiddenThings {
public:
	HiddenThings(void *car, float radius)
	{
		struct Pool { uint8_t *objects; const int8_t *flags; int32_t size; };
		const GtaPoolLayout layout = ProbeObjectPoolLayout();
		if (!layout.verified || layout.stride <= 0) return;
		const Pool *pool = *reinterpret_cast<const Pool *const *>(layout.poolPtrAddr);
		if (!pool || !pool->objects || !pool->flags || pool->size <= 0 || pool->size > 65536) return;
		const ExitSpot middle = SpotOf(car);
		for (int32_t i = 0; i < pool->size && m_count < kMostHidden; ++i) {
			if (pool->flags[i] < 0) continue;
			uint8_t *thing = pool->objects + static_cast<size_t>(i) * static_cast<size_t>(layout.stride);
			if ((thing[0x36] & 7u) != kTypeObject || (Word(thing, 0x1Cu) & kUsesCollision) == 0u) continue;
			const bool fixed = *reinterpret_cast<void *const *>(thing + 0xFCu) == car;
			if (!fixed && !IsOnCar(middle, SpotOf(thing), radius)) continue;
			Word(thing, 0x1Cu) &= ~kUsesCollision;
			m_things[m_count++] = thing;
		}
	}
	~HiddenThings()
	{
		for (uint32_t i = 0; i < m_count; ++i) Word(m_things[i], 0x1Cu) |= kUsesCollision;
	}
	HiddenThings(const HiddenThings &)            = delete;
	HiddenThings &operator=(const HiddenThings &) = delete;

	uint32_t Count() const { return m_count; }

private:
	uint8_t *m_things[kMostHidden]{};
	uint32_t m_count = 0u;
};

// The checks of the search itself: the car is not in the way of the look, the player must not touch anything.
bool IsFree(void *ped, void *car, const ExitSpot &to)
{
	using LookFn  = bool(__cdecl *)(const ExitSpot *, const ExitSpot *, bool, bool, bool, bool, bool, bool, bool);
	using TouchFn = bool(__thiscall *)(void *);
	auto **ignored = reinterpret_cast<void **>(gta::kWorldIgnoreEntity);
	void  *before  = *ignored;
	const ExitSpot from = SpotOf(car);
	*ignored = car;
	const bool seen = reinterpret_cast<LookFn>(gta::kWorldGetIsLineOfSightClear)(&from, &to, true, false, false, true, false, false, false);
	*ignored = before;
	if (!seen) return false;
	const uint32_t flags = Word(ped, 0x1Cu);
	Move(ped, to);
	Word(ped, 0x1Cu) = flags & ~kUsesCollision;
	Word(ped, 0x40u) |= kIsShifted;
	const bool touches = reinterpret_cast<TouchFn>(gta::kPhysicalCheckCollision)(ped);
	Word(ped, 0x40u) &= ~kIsShifted;
	Word(ped, 0x1Cu) = (Word(ped, 0x1Cu) & ~kUsesCollision) | (flags & kUsesCollision);
	return !touches;
}

bool __fastcall HkSearchPlace(void *ped, void *, int32_t door, void *vehicle, bool roadAllowed)
{
	const auto search = reinterpret_cast<SearchFn>(gta::kPedPlaceOutsideCar);
	if (!roadAllowed || !ped || ped != *reinterpret_cast<void *const *>(gta::kLocalPedPtr) || (Word(ped, 0x474u) & kIsPlaced) != 0u)
		return search(ped, door, vehicle, roadAllowed);
	void *car = vehicle ? vehicle : *reinterpret_cast<void **>(static_cast<uint8_t *>(ped) + 0x58Cu);
	if (!car) return search(ped, door, vehicle, roadAllowed);

	const ExitSpot start  = SpotOf(ped);
	const bool     placed = search(ped, door, vehicle, true);
	const auto    *size   = reinterpret_cast<const float *(__thiscall *)(void *)>(gta::kEntityGetColModel)(car);
	if (!placed || !size) return placed;
	const float    radius = size[9], top = size[5]; // the ball around it, the upper corner of its box
	const ExitSpot middle = SpotOf(car), road = SpotOf(ped);
	if (!IsExitFar(middle, road, radius)) return true;

	const char *where = "nowhere closer, left there";
	uint32_t    things = 0u;
	{
		const HiddenThings hidden(car, radius);
		things = hidden.Count();
		Move(ped, start);
		Word(ped, 0x474u) &= ~kIsPlaced;
		if (things != 0u && search(ped, door, vehicle, false) && !IsExitFar(middle, SpotOf(ped), radius)) {
			where = "beside the car";
		} else if (IsFree(ped, car, ExitRoof(middle, top, radius))) {
			where = "on the roof";
		} else {
			Move(ped, road);
		}
		Word(ped, 0x474u) |= kIsPlaced;
	}
	LogInfo("EXIT_PLACE: everything around the car looked taken, the game chose a road %.0f m away; things on the car=%u, now %s, %.1f m",
	        ExitDistance(middle, road), things, where, ExitDistance(middle, SpotOf(ped)));
	return true;
}

} // namespace

void InstallExitPlace()
{
	static bool s_done = false;
	if (s_done || !IsGta10US()) return;
	s_done = true;
	uint32_t installed = 0u;
	for (const uintptr_t at : kSearchCalls) {
		uint8_t now[5] = { 0xE8u }, then[5] = { 0xE8u };
		const uint32_t to   = static_cast<uint32_t>(gta::kPedPlaceOutsideCar - (at + 5u));
		const uint32_t hook = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&HkSearchPlace) - (at + 5u));
		memcpy(now + 1, &to, 4);
		memcpy(then + 1, &hook, 4);
		if (PatchBytes(at, now, then, sizeof(then))) ++installed;
	}
	LogInfo("EXIT_PLACE: %u of %u calls, the player stays beside the car", installed, static_cast<uint32_t>(sizeof(kSearchCalls) / sizeof(kSearchCalls[0])));
}

void WatchExit(const void *localPed, bool worldMoved)
{
	if (localPed != g_watched) {
		g_watched = localPed;
		g_watch.Forget();
	}
	if (!localPed) return;
	auto       *ped   = const_cast<void *>(localPed);
	const bool  inCar = (Word(ped, 0x46Cu) & kInCar) != 0u;
	const float moved = g_watch.Step(inCar, SpotOf(ped), GetTickCount());
	if (moved > 0.0f)
		LogInfo("EXIT_JUMP: the player moved %.0f m at once, %u ms after leaving the car, by %s", moved, static_cast<uint32_t>(GetTickCount()) - g_watch.leftAtMs,
		        worldMoved ? "the game's own step" : "the server or a script");
}

} // namespace mc::sim
