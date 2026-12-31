// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
// Where a player ends up who gets out of a car. The game tries the places around the car and, when all of them look
// taken, puts the player on the nearest point of a road, however far away that is.
#include <cmath>
#include <cstdint>

namespace mc::sim {

struct ExitSpot { float x = 0.0f, y = 0.0f, z = 0.0f; };

inline float ExitDistance(const ExitSpot &a, const ExitSpot &b) noexcept
{
	const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The places the game tries lie next to the doors, in front, behind and on top. None is further from the middle of the
// car than its own size and a few steps.
inline float ExitReach(float carRadius) noexcept
{
	const float radius = carRadius > 0.5f && carRadius < 60.0f ? carRadius : 4.0f;
	return radius + 5.0f;
}

inline bool IsExitFar(const ExitSpot &car, const ExitSpot &ped, float carRadius) noexcept
{
	return ExitDistance(car, ped) > ExitReach(carRadius);
}

// What is fixed to a car sits inside the ball around it.
inline bool IsOnCar(const ExitSpot &car, const ExitSpot &thing, float carRadius) noexcept
{
	return ExitDistance(car, thing) <= (carRadius > 0.5f && carRadius < 60.0f ? carRadius : 4.0f);
}

// The middle of a standing player is one unit above the ground. `top` is the highest point of the car above its middle.
inline ExitSpot ExitRoof(const ExitSpot &car, float top, float carRadius) noexcept
{
	const float height = top > 0.0f && top <= carRadius ? top : carRadius;
	return { car.x, car.y, car.z + height + 1.1f };
}

// Finds a jump of a player on foot shortly after leaving a car. Fed twice in a tick, before and after the world is
// moved, so the log can say on which side it happened: outside of it are the server and the client's scripts.
struct ExitWatch {
	static constexpr uint32_t kWatchMs  = 4000u;
	static constexpr float    kJump     = 6.0f; // nobody on foot covers this in half a tick

	ExitSpot last{};
	uint32_t leftAtMs = 0u;
	bool     haveLast = false, wasInCar = false, watching = false;

	// Returns how far the player jumped since the last call, 0 when nothing happened.
	float Step(bool inCar, const ExitSpot &now, uint32_t nowMs) noexcept
	{
		if (wasInCar && !inCar) {
			watching = true;
			leftAtMs = nowMs;
		}
		if (inCar || nowMs - leftAtMs > kWatchMs) watching = false;
		const float moved = haveLast && watching ? ExitDistance(last, now) : 0.0f;
		last     = now;
		haveLast = true;
		wasInCar = inCar;
		return moved > kJump ? moved : 0.0f;
	}

	void Forget() noexcept { *this = ExitWatch{}; }
};

} // namespace mc::sim
