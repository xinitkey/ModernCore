// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Which engine sounds count as left over, and how long one has to be left over before it is stopped.
#include "sim/engine_sound_policy.h"

#include <cstdio>

using namespace mc::sim;

static int g_failed = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failed;
	std::printf("FAILED: %s\n", what);
}

static constexpr int kStride = 0xA18, kCars = 3;
alignas(8) static uint8_t g_cars[kStride * kCars], g_flags[kCars], g_sound[kSoundStride];

static uintptr_t Va(const void *p) { return reinterpret_cast<uintptr_t>(p); }
template <class T> static void Put(uint8_t *at, uint32_t offset, T value) { memcpy(at + offset, &value, sizeof(value)); }
static uint8_t *Car(int i) { return g_cars + kStride * i; }
static uint8_t *Audio(int i) { return Car(i) + kVehicleAudio; }

static void Reset(int car, uint32_t heldAt)
{
	memset(g_cars, 0, sizeof(g_cars));
	memset(g_flags, 0, sizeof(g_flags));
	memset(g_sound, 0, sizeof(g_sound));
	for (int i = 0; i < kCars; ++i) {
		Put<uint32_t>(Audio(i), 4u, static_cast<uint32_t>(Va(Car(i))));
		Put<uint32_t>(Car(i), kVehicleDriver, 0x1234u);
	}
	Put<int16_t>(g_sound, 0u, kPlayerEngineSlot);
	Put<uint32_t>(g_sound, 4u, static_cast<uint32_t>(Va(Audio(car))));
	Put<int16_t>(g_sound, 0x58u, 1);
	if (heldAt) Put<uint32_t>(Audio(car), heldAt, static_cast<uint32_t>(Va(g_sound)));
}

static StrayReason Why()
{
	const VehiclePool pool{ Va(g_cars), Va(g_flags), kCars, kStride };
	return WhyStray(pool, Va(g_sound), EngineSound::Read(Va(g_sound)));
}

static void TestOwners()
{
	for (int car = 0; car < kCars; ++car) {
		for (uint32_t slot = 0u; slot < kEngineSlots; ++slot) {
			Reset(car, kEngineSlotsAt + 8u * slot);
			Check(Why() == StrayReason::None, "the sound of a driven car stays");
			Put<uint32_t>(Car(car), kVehicleDriver, 0u);
			Check(Why() == StrayReason::NoDriver, "nobody drives the car");
			g_flags[car] = 0x80u;
			Check(Why() == StrayReason::CarRemoved, "the car is gone");
		}
		for (const uint32_t at : kOtherSoundsAt) {
			Reset(car, at);
			Check(Why() == StrayReason::None, "a sound the car keeps elsewhere stays");
		}
		Reset(car, 0u);
		Check(Why() == StrayReason::Forgotten, "the car started another one instead");
	}
}

static void TestOthersStay()
{
	Reset(1, 0u); Put<int16_t>(g_sound, 0u, 39);
	Check(Why() == StrayReason::None, "another bank slot");
	Reset(1, 0u); Put<int16_t>(g_sound, 2u, 3);
	Check(Why() == StrayReason::None, "another sound of the slot");
	Reset(1, 0u); Put<int16_t>(g_sound, 0x58u, 0);
	Check(Why() == StrayReason::None, "a free record");
	Reset(1, 0u); Put<int16_t>(g_sound, 0x68u, 1);
	Check(Why() == StrayReason::None, "already told to stop");
	Reset(1, 0u); Put<uint32_t>(g_sound, 4u, 0u);
	Check(Why() == StrayReason::None, "no owner");
	Reset(1, 0u); Put<uint32_t>(g_sound, 4u, static_cast<uint32_t>(Va(Audio(1)) + 4u));
	Check(Why() == StrayReason::None, "an owner inside the pool that is no car");
	Reset(1, 0u); Put<uint32_t>(g_sound, 4u, static_cast<uint32_t>(Va(Audio(0)) + kStride * kCars));
	Check(Why() == StrayReason::None, "an owner behind the pool");
	Reset(1, 0u); Put<uint32_t>(g_sound, 4u, static_cast<uint32_t>(Va(Audio(0)) - kStride));
	Check(Why() == StrayReason::None, "an owner before the pool");
	Reset(1, 0u); Put<uint32_t>(Audio(1), 4u, 0u);
	Check(Why() == StrayReason::None, "a car whose sounds are not set up");
	Check(WhyStray(VehiclePool{}, Va(g_sound), EngineSound::Read(Va(g_sound))) == StrayReason::None, "no pool yet");
}

static uint32_t StoppedAfter(StrayReason reason, uint32_t start, uint32_t step)
{
	StrayWatch watch;
	for (uint32_t t = 0u; t < 20000u; t += step)
		if (watch.ShouldStop(reason, 1u, start + t)) return t;
	return UINT32_MAX;
}

static void TestPatience()
{
	Check(StoppedAfter(StrayReason::NoDriver, 5000u, 100u) == 1000u, "one second without a driver");
	Check(StoppedAfter(StrayReason::CarRemoved, 5000u, 100u) == 1000u, "one second without a car");
	Check(StoppedAfter(StrayReason::Forgotten, 5000u, 100u) == 3000u, "a forgotten one may be short, three seconds");
	Check(StoppedAfter(StrayReason::NoDriver, UINT32_MAX - 300u, 100u) == 1000u, "the clock runs over");
	Check(StoppedAfter(StrayReason::NoDriver, 5000u, 900u) == 3600u, "a slow game gets its five looks");
	Check(StoppedAfter(StrayReason::None, 5000u, 100u) == UINT32_MAX, "a good one is never stopped");

	StrayWatch watch;
	bool stopped = false;
	for (uint32_t t = 0u; t < 20000u; t += 100u)
		stopped |= watch.ShouldStop(t % 900u == 0u ? StrayReason::None : StrayReason::NoDriver, 1u, t);
	Check(!stopped, "a driver now and then starts the wait again");
	watch = {};
	for (uint32_t t = 0u; t < 20000u; t += 100u) stopped |= watch.ShouldStop(StrayReason::NoDriver, 1u + t / 900u, t);
	Check(!stopped, "another car starts the wait again");
}

int main()
{
	TestOwners();
	TestOthersStay();
	TestPatience();
	if (g_failed) return 1;
	std::printf("engine_sound: OK\n");
	return 0;
}
