// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "core/slow_tick_pace.h"

#include <cstdio>

using mc::SlowTickPace;
using Step = SlowTickPace::Step;

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	if (ok) return;
	std::printf("FAIL: %s\n", what);
	++g_failures;
}

struct Clock {
	SlowTickPace pace;
	uint32_t     now = 0xFFFFF000u, part = 1u, looks = 0u, reports = 0u;

	// One part of a tick, watched the way the thread does it. The counter goes on at the end.
	void Part(uint32_t ms, bool waiting = false)
	{
		const uint32_t end = now + ms;
		for (; static_cast<int32_t>(end - now) > 0; now += pace.SleepMs()) Count(pace.Next(part, waiting, now));
		++part;
	}
	void Count(Step step)
	{
		looks += step == Step::Look ? 1u : 0u;
		reports += step == Step::Report ? 1u : 0u;
	}
};

int main()
{
	Clock usual;
	for (uint32_t i = 0u; i < 1000u; ++i) usual.Part(i % 2u ? 4u : 7u);
	Check(usual.looks == 0u && usual.reports == 0u, "quick ticks are never looked at");

	Clock slow;
	slow.Part(5u);
	slow.Part(30u);
	slow.Part(5u);
	slow.Part(5u);
	Check(slow.looks >= 2u && slow.looks <= SlowTickPace::kLooksPerPart, "a part of 30 ms is looked at more than once");
	Check(slow.reports == 1u, "and reported once");
	Check(slow.pace.PartMs() < 15u, "the parts after it are measured again");

	Clock measured;
	measured.Part(5u);
	measured.Part(40u);
	Step step = Step::Rest;
	for (uint32_t i = 0u; i < 4u && step != Step::Report; ++i, measured.now += measured.pace.SleepMs()) step = measured.pace.Next(measured.part, false, measured.now);
	Check(step == Step::Report && measured.pace.PartMs() >= 35u && measured.pace.PartMs() <= 50u, "with its length");

	Clock waiting;
	waiting.Part(5u);
	waiting.Part(400u, true);
	Check(waiting.looks == 0u, "waiting for the next tick is not work");

	Clock hung;
	hung.Part(5u);
	hung.Part(5000u);
	hung.Part(5u);
	hung.Part(20u);
	Check(hung.looks <= SlowTickPace::kLooksPerPart + 2u, "a long stop does not fill the log");

	Clock loading;
	for (uint32_t i = 0u; i < 100u; ++i) loading.Part(40u);
	Check(loading.reports <= SlowTickPace::kPartsPerMinute, "neither does a loading screen");
	loading.now += 60000u;
	const uint32_t before = loading.looks;
	loading.Part(5u);
	loading.Part(40u);
	Check(loading.looks > before, "a minute later it goes on");

	Clock played;
	for (uint32_t i = 0u; i < 100u; ++i) played.Part(40u);
	const uint32_t loaded = played.looks;
	for (uint32_t i = 0u; i < 400u; ++i) played.Part(5u);
	played.Part(40u);
	Check(played.looks == loaded, "three quick seconds are not the end of the loading");
	for (uint32_t i = 0u; i < 1100u; ++i) played.Part(5u);
	played.Part(40u);
	played.Part(5u);
	Check(played.looks > loaded, "a stop soon after the loading is seen, the loading does not use up the minute");

	Clock stops{ SlowTickPace(SlowTickPace::kStopsOnly) };
	for (uint32_t i = 0u; i < 100u; ++i) stops.Part(16u);
	Check(stops.looks == 0u, "the watcher that is always there does not mind a slow tick");
	stops.Part(110u);
	stops.Part(5u);
	stops.Part(20u);
	Check(stops.looks >= 4u && stops.reports == 1u, "but looks at a stop until it is over");
	for (uint32_t before40 = 1u; before40 <= 16u; ++before40) {
		Clock brief{ SlowTickPace(SlowTickPace::kStopsOnly) };
		brief.Part(before40);
		brief.Part(40u);
		brief.Part(9u);
		Check(brief.looks >= 1u && brief.reports == 1u, "a stop of 40 ms is seen whenever it begins");
	}

	std::printf("slow_tick_pace failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
