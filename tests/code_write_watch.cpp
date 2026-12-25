// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Code that is rewritten while the game runs is found, with its place, and a hitch gets more than one look.
#include "core/code_write_watch.h"
#include "core/sample_pace.h"
#include <cstdint>
#include <cstdio>
#include <vector>
using namespace mc;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

static void TestWatch()
{
	std::vector<uint8_t> code(5u * CodeWriteWatch::kPage + 6u);
	for (size_t i = 0u; i < code.size(); ++i) code[i] = static_cast<uint8_t>(i * 7u);
	const uint32_t size = static_cast<uint32_t>(code.size());
	CodeWriteWatch watch;
	std::array<CodeWriteWatch::Spot, CodeWriteWatch::kSpots> found{};
	watch.Look(3u);
	Check(watch.Passes() == 0u, "nothing to look at before the start");

	watch.Start(code.data(), 0x401000u, size);
	watch.Look(12u);
	Check(watch.Passes() == 2u && watch.Result(found) == 0u, "code that stays is not reported");
	for (int i = 0; i < 10; ++i) {
		code[0x2345u] ^= 0xFFu;
		if (i < 3) code[size - 1u] ^= 0xFFu;
		watch.Look(6u);
	}
	Check(watch.Result(found) == 2u, "two places changed");
	Check(found[0].va == 0x401000u + 0x2344u && found[0].times == 10u, "the busiest comes first");
	Check(found[1].va == 0x401000u + (size - 1u) / 4u * 4u && found[1].times == 3u, "the last bytes count as well");

	for (uint32_t i = 0u; i < CodeWriteWatch::kSpots + 8u; ++i) code[i * 4u] ^= 1u;
	watch.Look(6u);
	Check(watch.Result(found) == CodeWriteWatch::kSpots && watch.Lost() == 10u, "too many places are counted without their address");
	watch.Start(code.data(), 0x401000u, size);
	Check(watch.Result(found) == 0u && watch.Passes() == 0u, "a new recording starts empty");
	watch.Stop();
	watch.Look(6u);
	Check(watch.Passes() == 0u, "nothing is read after the end");
}

static void TestPace()
{
	constexpr SamplePace::Look No = SamplePace::Look::No;
	SamplePace pace;
	int        looks = 0;
	uint32_t   parts = 0u;
	for (uint32_t ms = 0u; ms < 3000u; ms += SamplePace::kStepMs) looks += pace.Step(++parts, 30u) != No ? 1 : 0;
	Check(looks == 100, "ticks that go by are looked at every 30 ms");
	looks = 0;
	int usual = 0;
	for (uint32_t ms = 0u; ms < 60u; ms += SamplePace::kStepMs) {
		const SamplePace::Look look = pace.Step(parts, 30u);
		looks += look != No ? 1 : 0;
		usual += look == SamplePace::Look::Usual ? 1 : 0;
	}
	Check(looks >= 15, "a part of 60 ms is looked at many times");
	Check(usual == 2, "the even steps go on under the extra looks");
	looks = 0;
	for (uint32_t ms = 0u; ms < 300u; ms += SamplePace::kStepMs) looks += pace.Step(++parts, 30u) != No ? 1 : 0;
	Check(looks == 10, "seldom again after it");
	Check(SamplePace().Step(1u, 2u) == SamplePace::Look::Usual, "a short rest is one step");
}

int main()
{
	TestWatch();
	TestPace();
	std::printf("code_write_watch failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
