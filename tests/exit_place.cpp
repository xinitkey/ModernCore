// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/exit_place_policy.h"
#include <cstdio>

using namespace mc::sim;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

int main()
{
	const ExitSpot car{ 100.0f, 200.0f, 10.0f };
	Check(!IsExitFar(car, { 102.0f, 200.0f, 10.0f }, 3.0f), "beside the door is near");
	Check(!IsExitFar(car, { 100.0f, 204.5f, 10.5f }, 3.0f), "behind the boot is near");
	Check(IsExitFar(car, { 140.0f, 200.0f, 10.0f }, 3.0f), "a road 40 away is far");
	Check(!IsExitFar(car, { 114.0f, 200.0f, 10.0f }, 12.0f), "beside a long truck is near");
	Check(IsExitFar(car, { 140.0f, 200.0f, 10.0f }, 1.0e9f), "a broken size does not hide a far place");
	Check(IsExitFar(car, { 140.0f, 200.0f, 10.0f }, 0.0f) && !IsExitFar(car, { 102.0f, 200.0f, 10.0f }, 0.0f), "no size, an ordinary car");

	Check(IsOnCar(car, { 100.0f, 202.5f, 11.0f }, 3.0f), "a spoiler is on the car");
	Check(!IsOnCar(car, { 100.0f, 206.0f, 10.0f }, 3.0f), "the car behind is not");

	const ExitSpot roof = ExitRoof(car, 0.9f, 3.0f);
	Check(roof.x == car.x && roof.y == car.y && roof.z > 11.9f && roof.z < 12.1f, "on the roof, feet just above it");
	Check(ExitRoof(car, -1.0f, 3.0f).z > 14.0f, "an unknown height, above the whole car");
	Check(!IsExitFar(car, roof, 3.0f), "the roof is near");

	ExitWatch w;
	uint32_t  t = 5000u;
	ExitSpot  p{ 0.0f, 0.0f, 0.0f };
	Check(w.Step(true, p, t) == 0.0f, "the first look has nothing to compare with");
	p.x += 300.0f;
	Check(w.Step(true, p, t += 8u) == 0.0f, "a car that is moved by the server is not our business");
	p.x += 1.5f;
	Check(w.Step(false, p, t += 8u) == 0.0f, "getting out beside the car is no jump");
	p.x += 45.0f;
	const float far = w.Step(false, p, t += 8u);
	Check(far > 44.0f && far < 46.0f, "a jump right after getting out is seen");
	Check(w.Step(false, p, t += 8u) == 0.0f, "and told once");
	p.x += 45.0f;
	Check(w.Step(false, p, t += ExitWatch::kWatchMs) == 0.0f, "much later it is something else, a house or a teleport");
	Check(w.Step(true, p, t += 8u) == 0.0f, "back in");
	p.y += 80.0f;
	Check(w.Step(false, p, t += 8u) > 79.0f, "a jump in the very step of getting out is seen");
	w.Forget();
	p.y += 80.0f;
	Check(w.Step(false, p, t += 8u) == 0.0f, "a new player starts anew");

	ExitWatch wrap;
	wrap.Step(true, p, 0xFFFFFFF0u);
	wrap.Step(false, p, 0xFFFFFFF8u);
	p.z += 30.0f;
	Check(wrap.Step(false, p, 8u) > 29.0f, "the clock may start again from zero");

	if (!failures) std::puts("Exit place: PASS");
	return failures ? 1 : 0;
}
