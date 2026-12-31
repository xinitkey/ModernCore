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
	gap.Begin(100u);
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
	gap.Begin(300u);
	gap.End(6u, 340u);
	check(gap.Last().ticks == 40u && gap.Last().from == SceneGap::Call::kScene && gap.Last().to == SceneGap::Call::kEnd, "an empty scene is one pause");
	check(SceneGap::Name(SceneGap::Call::kEnd)[0] == 'E' && SceneGap::Longest{}.Ms(5.0f) == 0.0f, "names and no scene at all");
	printf(failed ? "scene_gap: %d FAILED\n" : "scene_gap: PASS\n", failed);
	return failed ? 1 : 0;
}
