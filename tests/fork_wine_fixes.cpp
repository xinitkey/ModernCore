// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "gfx/readback_policy.h"
#include "gfx/render_fault_policy.h"
#include "gfx/replay_keep_policy.h"
#include "gfx/small_off_policy.h"
#include "sim/arizona_graphics_policy.h"
#include "sim/hotpatch_head.h"
#include "sim/subtick_policy.h"
#include "sim/tick_average.h"

#include <cstdio>

namespace {
int g_failures = 0;
void Check(bool cond, const char *what)
{
	if (!cond) { ++g_failures; std::printf("  FAIL: %s\n", what); }
}

// World ticks per second when game logic takes `logicUs` and everything else in a full tick `restUs`.
double WorldHz(int64_t logicUs, int64_t restUs, bool rescue)
{
	using namespace mc::sim;
	constexpr int64_t f = 1000000, end = 20 * f, minSafe = 1015, head = 350, period = f / 60;
	int64_t now = f, nextSim = 0, nextRender = 0, lastTimer = 0, ema = 0, lastFull = 0, prevStart = 0;
	int full = 0, since = 0; uint8_t probe = 0; bool active = false; float hz = 60.0f; CpuBoundPedLatch latch;
	auto fullTick = [&] {
		const int64_t start = now; lastTimer = now; now += logicUs + restUs; lastFull = now - start; ++full;
		if (prevStart) hz += (static_cast<float>(f) / static_cast<float>(start - prevStart) - hz) * 0.1f;
		prevStart = start; return start;
	};
	while (now < end + f) {
		const bool slow = rescue && latch.Update(now, f, lastFull, 60u, 60u, hz, false);
		if (!slow) {
			active = false;
			if (prevStart && now < prevStart + period) now = prevStart + period;
			fullTick();
			continue;
		}
		if (!active) { active = true; nextSim = nextRender = now; since = 0; }
		const auto step = DecideSubtickStep(now, nextSim, nextRender, lastTimer, minSafe, period, period, ema, head, since, 3);
		if (step.waitTargetQpc > now) now = step.waitTargetQpc;
		if (step.dueForRender) {
			since = 0;
			const int64_t start = fullTick();
			AdvanceSubtickAfterFullIdle(true, 60u, 60u, 60u, f, start, now, lastFull, period, period, period, minSafe, head, ema, probe, nextRender, nextSim);
		} else {
			const int64_t start = now; lastTimer = now; now += logicUs; ++since;
			ema = UpdateSubtickEmaDur(ema, now - start, period, f);
			nextSim = (nextSim + period > now) ? nextSim + period : now;
		}
	}
	return full / 20.0;
}
} // namespace

void TestRenderFaults()
{
	using namespace mc::gfx;
	constexpr uint32_t av = 0xC0000005u;
	Check(MaySkipFaultyCommand(av, FaultOwner::ModernCore, 64u, 0u), "a bad pointer in our code is skipped");
	Check(MaySkipFaultyCommand(av, FaultOwner::MetalDriver, 64u, 3u), "a bad pointer inside DXMT is skipped");
	Check(!MaySkipFaultyCommand(av, FaultOwner::Other, 64u, 0u), "a fault in the heap or another module is not");
	Check(!MaySkipFaultyCommand(av, FaultOwner::ModernCore, kNoCommand, 0u), "nothing to skip outside of a command");
	Check(!MaySkipFaultyCommand(av, FaultOwner::ModernCore, 64u, 4u), "a frame is not started over forever");
	Check(!MaySkipFaultyCommand(0xC00000FDu, FaultOwner::ModernCore, 64u, 0u), "a full stack is not skipped");

	FaultBudget budget;
	uint32_t taken = 0u;
	while (taken < 100u && budget.Take(1000ull)) ++taken;
	Check(taken == FaultBudget::kMaxPerWindow, "the limit per minute");
	Check(!budget.Take(1000ull + FaultBudget::kWindowMs - 1u) && budget.Take(1000ull + FaultBudget::kWindowMs), "a new minute");

	SkippedCommands skipped;
	int a = 0, b = 0;
	Check(!skipped.Active(&a, 1u) && skipped.Add(&a, 1u, 64u) && skipped.Add(&a, 1u, 64u), "one command");
	Check(skipped.Active(&a, 1u) && skipped.Has(64u) && !skipped.Has(68u), "only that command");
	Check(!skipped.Active(&a, 2u) && !skipped.Active(&b, 1u), "only that frame");
	Check(skipped.Add(&a, 2u, 8u) && !skipped.Has(64u), "a new frame starts clean");
}

int main()
{
	TestRenderFaults();
	using namespace mc::sim;
	Check(!PedTickRescueEnabled(-1, true) && PedTickRescueEnabled(-1, false), "auto: off under Wine, on in Windows");
	Check(!PedTickRescueEnabled(0, false) && PedTickRescueEnabled(1, true), "an explicit choice wins");

	const double with = WorldHz(9000, 18000, true), without = WorldHz(9000, 18000, false);
	std::printf("  27 ms tick: %.1f ticks/s with the rescue tick, %.1f without\n", with, without);
	Check(without > with * 1.2, "a CPU-bound world runs faster without the rescue tick");
	Check(WorldHz(5000, 9000, true) > 55.0 && WorldHz(5000, 9000, false) > 55.0, "a fast world stays at 60 either way");

	const uint8_t win[5] = {0x8B, 0xFF, 0x55, 0x8B, 0xEC}, wine[5] = {0x66, 0x90, 0x55, 0x89, 0xE5};
	const uint8_t stub[5] = {0xFF, 0x25, 0x00, 0x10, 0x40}, mixed[5] = {0x66, 0x90, 0x55, 0x8B, 0xEC}, hooked[5] = {0xEB, 0xF9, 0x55, 0x89, 0xE5};
	Check(HotpatchHead(win) == 0xFF8Bu, "Windows prologue");
	Check(HotpatchHead(wine) == 0x9066u, "Wine prologue");
	Check(!HotpatchHead(stub) && !HotpatchHead(mixed) && !HotpatchHead(hooked), "anything else is refused");

	using mc::gfx::ReadMayInterleaveReplay;
	Check(!ReadMayInterleaveReplay(512, 512) && !ReadMayInterleaveReplay(256, 128), "a number plate read does not wait for an extra frame");
	Check(ReadMayInterleaveReplay(1470, 956) && ReadMayInterleaveReplay(1024, 512), "a big read may show a frame meanwhile");

	using namespace mc::gfx;
	Check(SmallOffTargetFits(512, 512, 1470, 956, true) && SmallOffTargetFits(1024, 1024, 1470, 956, true), "512 and 1024 targets are kept on a small screen");
	Check(!SmallOffTargetFits(512, 512, 1470, 956, false) && SmallOffTargetFits(400, 400, 1470, 956, false), "post-processing keeps the old limit");
	Check(SmallOffTargetFits(960, 540, 1920, 1080, false) && SmallOffTargetFits(1920, 1080, 3840, 2160, false), "half of the screen is still kept");
	Check(!SmallOffTargetFits(1470, 956, 1470, 956, true) && !SmallOffTargetFits(2048, 2048, 1470, 956, true) && !SmallOffTargetFits(0, 64, 1470, 956, true),
	      "full-screen, 2048 and empty targets are not");
	ReplayRedrawLog redraw;
	Check(redraw.ShouldLog(ReplayRedraw::TargetSize, 2048, 2048, 100) && !redraw.ShouldLog(ReplayRedraw::TargetSize, 2048, 2048, 9000),
	      "the same reason is logged once");
	Check(!redraw.ShouldLog(ReplayRedraw::None, 0, 0, 1000) && redraw.ShouldLog(ReplayRedraw::None, 0, 0, 2100), "at most one line in two seconds");

	{
		// Any distinct addresses do: 0..9 targets, 10..19 their textures, 20..29 depth buffers, 30 the main texture, 31.. copies.
		int id[40] = {};
		const auto kept = [](ReplayTargetScan &scan, const void *rtv) {
			const void *out[ReplayTargetScan::kMaxTargets] = {};
			const uint32_t n = scan.SelectKept(out);
			for (uint32_t i = 0; i < n; ++i) if (out[i] == rtv) return true;
			return false;
		};
		const auto pass = [&id](ReplayTargetScan &scan, int t, int depth) { scan.Bind(&id[t], &id[10 + t], &id[20 + depth], false); };
		const auto mainPass = [&id](ReplayTargetScan &scan) { scan.Bind(&id[9], &id[30], &id[29], true); };

		ReplayTargetScan a; a.SetMain(&id[30]);
		pass(a, 0, 0); pass(a, 0, 0); pass(a, 1, 1); mainPass(a); pass(a, 2, 2); mainPass(a); pass(a, 2, 2); mainPass(a);
		Check(kept(a, &id[0]) && kept(a, &id[1]) && !kept(a, &id[2]), "shadow maps stay while a target used twice is drawn again");

		ReplayTargetScan b; b.SetMain(&id[30]);
		pass(b, 0, 0); pass(b, 1, 0); pass(b, 2, 2); pass(b, 3, 2); mainPass(b); pass(b, 1, 1); pass(b, 4, 9); mainPass(b);
		Check(!kept(b, &id[0]) && kept(b, &id[2]) && kept(b, &id[3]) && !kept(b, &id[4]), "a depth buffer shared with a redrawn target or the main view");

		ReplayTargetScan c; c.SetMain(&id[30]);
		c.Copy(&id[30], &id[31]); pass(c, 0, 0); c.Read(&id[31]); pass(c, 1, 1); c.Read(&id[10]); pass(c, 2, 2); c.Read(&id[32]); mainPass(c);
		Check(!c.OwnPicture(&id[0]) && !c.OwnPicture(&id[1]) && c.OwnPicture(&id[2]) && !c.OwnPicture(&id[5]), "pictures of their own");
		Check(!kept(c, &id[0]) && !kept(c, &id[1]) && kept(c, &id[2]), "whatever is made from the main view is drawn again");

		ReplayTargetScan d;
		pass(d, 0, 0); pass(d, 1, 1); d.ClearOutside(&id[0]); d.ClearOutside(&id[1]); pass(d, 2, 2); d.Copy(&id[33], &id[12]); pass(d, 3, 3); mainPass(d);
		Check(!d.OwnPicture(&id[2]) && d.OwnPicture(&id[3]), "a copied target is not a picture of its own");
		Check(!kept(d, &id[0]) && kept(d, &id[1]) && !kept(d, &id[2]) && kept(d, &id[3]), "outside clears and copies into a target");

		ReplayTargetScan e;
		pass(e, 0, 0); e.Bind(&id[1], &id[10], &id[21], false); mainPass(e);
		Check(!kept(e, &id[0]) && !kept(e, &id[1]), "two views of one texture");
		pass(e, 2, 2); e.ClearOutside(&id[7]);
		Check(!kept(e, &id[2]), "a clear of an unknown target keeps nothing");
	}

	TickAverage avg;
	avg.Add(0, 100, 600, 1600, 1700, 0.01, 2.0f);
	avg.Add(0, 100, 200, 300, 400, 0.01, 2.0f);
	avg.Add(500, 100, 200, 300, 400, 0.01, 0.0f);
	Check(avg.ticks == 2u && avg.GameMs() > 1.49 && avg.GameMs() < 1.51 && avg.SceneMs() > 5.49 && avg.SceneMs() < 5.51 && avg.sceneMax > 9.9f,
	      "tick averages leave the frame limit's wait and broken ticks out");
	const signed char flags[5] = {1, -128, 0, -1, 127};
	Check(CountPoolUsed(flags, 5) == 3 && CountPoolUsed(nullptr, 5) == 0, "free pool slots are not counted");

	ForcedOffEffect fx;
	int write = -1;
	Check(!fx.Step(false, 2, write), "an effect left to the client is never touched");
	Check(fx.Step(true, 2, write) && write == 0 && !fx.Step(true, 0, write), "off is written once");
	Check(fx.Step(true, 3, write) && write == 0, "off again after the client applied its settings");
	Check(fx.Step(false, 0, write) && write == 3 && !fx.Step(false, 3, write), "the client's last value comes back");
	Check(fx.Step(true, 1, write) && !fx.Step(false, 2, write), "a value changed meanwhile is kept");

	ArizonaGfxSettings gfx{1, 1, 1, 0, 1, 1, 1};
	Check(LooksLikeArizonaSettings(gfx), "the client's defaults are accepted");
	gfx.shadows = 0x100C8AE0;
	Check(!LooksLikeArizonaSettings(gfx), "another layout is refused");

	uint8_t code[80] = {};
	const uint8_t sig[26] = {0x83, 0xEC, 0x08, 0x80, 0x3D, 0xBC, 0x94, 0x0F, 0x10, 0x00, 0x0F, 0x84, 1, 2, 0, 0, 0xA1, 0x54, 0xE3, 0x2B, 0x10, 0x83, 0x38, 0x00, 0x0F, 0x85};
	Check(FindArizonaExposureFlag(code, sizeof(code)) == 0u && FindArizonaExposureFlag(sig, 25) == 0u, "no match, no address");
	memcpy(code + 5, sig, sizeof(sig));
	Check(FindArizonaExposureFlag(code, sizeof(code)) == 0x100F94BCu, "exposure flag address");
	memcpy(code + 40, sig, sizeof(sig));
	Check(FindArizonaExposureFlag(code, sizeof(code)) == 0u, "two matches are refused");

	if (g_failures) { std::printf("fork_wine_fixes: %d failure(s)\n", g_failures); return 1; }
	std::printf("fork_wine_fixes: OK\n");
	return 0;
}
