// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/scene_gap.h"
#include <math.h>
#include <stdio.h>

int main()
{
	using mc::gfx::SceneGap;
	int failed = 0;
	const auto check = [&](bool ok, const char *what) { if (!ok) { ++failed; printf("FAIL: %s\n", what); } };
	SceneGap gap;
	gap.Note(SceneGap::Call::kDraw, 7u, 50u);
	gap.End(7u, 60u);
	check(!gap.Last().calls && !gap.Last().whole, "nothing is counted outside of a scene");
	gap.Begin(100u, 0.0);
	gap.Note(SceneGap::Call::kTexture, 1u, 110u);
	gap.Note(SceneGap::Call::kIndexed, 2u, 115u);
	check(!gap.Last().calls, "an open scene is not reported");
	gap.Note(SceneGap::Call::kTarget, 3u, 175u);
	gap.Note(SceneGap::Call::kDraw, 4u, 170u); // a clock that ran backwards on another core
	gap.End(5u, 200u);
	const SceneGap::Longest &l = gap.Last();
	check(l.ticks == 60u && l.whole == 100u && l.before == 2u && l.after == 3u, "the longest pause and both its sides");
	check(l.from == SceneGap::Call::kIndexed && l.to == SceneGap::Call::kTarget && l.at == 3u && l.calls == 5u, "the calls on both sides");
	check(fabsf(l.Ms(20.0f) - 12.0f) < 0.001f, "the pause in milliseconds");
	gap.Begin(300u, 0.0);
	gap.End(6u, 340u);
	check(gap.Last().ticks == 40u && gap.Last().from == SceneGap::Call::kScene && gap.Last().to == SceneGap::Call::kEnd, "an empty scene is one pause");
	uintptr_t stack[300];
	for (uintptr_t i = 0; i < 300u; ++i) stack[i] = 1000u + i;
	gap.Begin(400u, 200.0); // 300 ticks in 200 ms, so 3 ms are 4 ticks
	gap.Note(SceneGap::Call::kDraw, 8u, 403u, stack, stack + 300);
	check(!gap.Last().words, "the last scene had no stack");
	gap.End(9u, 405u, stack, stack + 300);
	check(gap.Last().ticks == 3u && !gap.Last().stack, "a short pause is not worth a stack");
	gap.Begin(500u, 200.0 + 200.0 / 3.0);
	gap.Note(SceneGap::Call::kDraw, 8u, 520u, stack + 290, stack + 300);
	gap.Note(SceneGap::Call::kDraw, 8u, 590u, stack, stack + 300);
	gap.Note(SceneGap::Call::kDraw, 8u, 610u, stack + 5, stack + 300);
	gap.End(9u, 612u);
	const SceneGap::Longest seen = gap.Last();
	check(seen.ticks == 70u && seen.words == SceneGap::kWords && seen.stack[0] == 1000u && seen.stack[191] == 1191u, "the stack of the longest pause");
	gap.Begin(700u, 400.0);
	gap.Note(SceneGap::Call::kDraw, 8u, 750u, stack + 290, stack + 300);
	check(seen.stack[0] == 1000u && gap.Last().stack == seen.stack, "the next scene does not touch the stack that is being reported");
	gap.End(9u, 751u);
	check(gap.Last().words == 10u && gap.Last().stack[0] == 1290u, "no more than there is on the stack");
	SceneGap many;
	many.Begin(1000u, 0.0);
	many.Note(SceneGap::Call::kDraw, 1u, 90000u);
	many.End(1u, 91000u);
	check(!many.Last().pauses, "nothing is a pause before the clock is known");
	many.Begin(201000u, 200.0); // a thousand ticks are a millisecond
	many.Note(SceneGap::Call::kDraw, 1u, 201500u);
	many.Note(SceneGap::Call::kDraw, 2u, 203500u);
	many.Note(SceneGap::Call::kDraw, 3u, 204400u);
	many.End(4u, 210400u);
	check(many.Last().pauses == 2u && fabsf(many.Last().PausesMs(9.4f) - 8.0f) < 0.001f, "pauses of a millisecond and more together");
	check(SceneGap::Name(SceneGap::Call::kEnd)[0] == 'E' && SceneGap::Longest{}.Ms(5.0f) == 0.0f, "names and no scene at all");
	printf(failed ? "scene_gap: %d FAILED\n" : "scene_gap: PASS\n", failed);
	return failed ? 1 : 0;
}
