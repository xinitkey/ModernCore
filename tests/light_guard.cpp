// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/light_guard.h"
#include <cstdio>

using mc::gfx::LightGuard;

namespace {
unsigned g_failures = 0;
void Check(bool ok, const char *label)
{
	if (!ok) { ++g_failures; std::printf("FAIL %s\n", label); }
}
} // namespace

int main()
{
	LightGuard calm;
	bool all = true;
	for (int i = 0; i < 1000; ++i) { all = calm.Enter() && all; if (i % 100 == 0) calm.Building(); calm.Leave(); }
	Check(all && !calm.Broken(), "a light that works is never stopped, however often its shaders are built");

	LightGuard build;
	Check(build.Enter(), "the first frame goes in");
	build.Building(); // and the fault comes here: no Leave()
	Check(!build.Enter() && build.Broken(), "shaders that failed once are not built again");
	Check(!build.Enter(), "and not on the next frame either");

	LightGuard draw;
	for (unsigned i = 0; i + 1u < LightGuard::kDrawFaults; ++i) {
		Check(draw.Enter(), "goes in");
		Check(draw.Enter(), "one fault while drawing is forgiven");
		draw.Leave();
	}
	Check(draw.Enter() && !draw.Broken(), "still drawing");
	Check(!draw.Enter() && draw.Broken(), "a light that keeps failing is stopped");

	LightGuard later;
	Check(later.Enter(), "in"); later.Building(); later.Leave();
	Check(later.Enter(), "in again"); // drawing only, a fault here is not one of building
	Check(later.Enter(), "building is over after Leave()");
	std::printf("light_guard: %u failures\n", g_failures);
	return g_failures ? 1 : 0;
}
