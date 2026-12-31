// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/sun_casters.h"
#include <cstdio>

using namespace mc::gfx;

namespace {

unsigned g_failures = 0;
void Check(bool ok, const char *label)
{
	if (!ok) { ++g_failures; std::printf("FAIL %s\n", label); }
}

SunDraw Draw(uint32_t start, uint32_t count, uint32_t base, float x, float y = 0.0f, float r = 5.0f)
{
	SunDraw d;
	d.row[0][0] = d.row[1][1] = d.row[2][2] = 1.0f;
	d.row[0][3] = x; d.row[1][3] = y;
	d.sphere[0] = x; d.sphere[1] = y; d.sphere[3] = r;
	d.indexStart = start; d.indexCount = count; d.baseVertex = base;
	return d;
}

bool Near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) < e; }

void Axes()
{
	const float sun[3] = { 0.3f, 0.5f, -0.8f };
	SunAxes a;
	Check(MakeSunAxes(sun, a), "axes of a sun");
	Check(Near(SunDot(a.right, a.up), 0) && Near(SunDot(a.right, a.away), 0) && Near(SunDot(a.up, a.away), 0), "axes stand square");
	Check(Near(SunDot(a.right, a.right), 1) && Near(SunDot(a.up, a.up), 1) && Near(SunDot(a.away, a.away), 1), "axes have length one");
	Check(a.up[2] > 0.0f && a.away[2] < 0.0f, "up is up, the light goes down");
	const float overhead[3] = { 0.0f, 0.0f, -1.0f }, none[3] = {};
	Check(MakeSunAxes(overhead, a) && Near(SunDot(a.up, a.up), 1) && Near(SunDot(a.right, a.away), 0), "a sun right overhead");
	Check(!MakeSunAxes(none, a), "no sun, no axes");

	MakeSunAxes(sun, a);
	const float texel = 0.05f;
	float first[3], second[3];
	const float p[3] = { 2310.4f, -1711.9f, 13.5f }, q[3] = { 2310.7f, -1711.2f, 13.6f };
	SnapSunCentre(a, p, texel, first); SnapSunCentre(a, q, texel, second);
	const float d[3] = { second[0] - first[0], second[1] - first[1], second[2] - first[2] };
	const float tx = SunDot(d, a.right) / texel, ty = SunDot(d, a.up) / texel;
	Check(Near(tx, std::round(tx), 0.02f) && Near(ty, std::round(ty), 0.02f), "a map moves by whole texels");
	const float off[3] = { first[0] - p[0], first[1] - p[1], first[2] - p[2] };
	Check(SunDot(off, off) < texel * texel, "and stays where it was asked to be");

	const float white[3] = { 1, 1, 1 }, black[3] = {}, low[3] = { 1.0f, 0.0f, -0.05f };
	Check(MoonShadowPower(0.5f) == 0.0f && MoonShadowPower(1.0f) == 1.0f && MoonShadowPower(NAN) == 0.0f, "shadows of the moon belong to the night");
	Check(std::fabs(SunDot(kMoonWay, kMoonWay) - 1.0f) < 0.02f && kMoonWay[2] < -0.5f, "the moon stands high");
	Check(SunShadowPower(sun, white, 0.0f) == 1.0f && SunShadowPower(sun, white, 1.0f) == 0.0f, "shadows of the sun belong to the day");
	Check(SunShadowPower(sun, black, 0.0f) == 0.0f && SunShadowPower(low, white, 0.0f) == 0.0f && SunShadowPower(none, white, 0.0f) == 0.0f,
	      "no light, no shadows");
}

void Join()
{
	SunDraw a = Draw(30, 60, 100, 10.0f, 0, 2.0f), b = Draw(90, 30, 100, 10.0f, 0, 2.0f);
	b.sphere[0] = 16.0f;
	Check(JoinSunDraw(a, b) && a.indexStart == 30 && a.indexCount == 90, "parts of one model are joined");
	Check(Near(a.sphere[0], 13.0f) && Near(a.sphere[3], 5.0f), "and the ball holds both");
	SunDraw leaf = Draw(120, 30, 100, 10.0f); leaf.texKey = 7;
	Check(!JoinSunDraw(a, leaf), "leaves are not joined");
	Check(!JoinSunDraw(a, Draw(150, 30, 100, 10.0f)) && !JoinSunDraw(a, Draw(120, 30, 100, 11.0f)) && !JoinSunDraw(a, Draw(120, 30, 200, 10.0f)),
	      "nor a gap, another place, another model");
}

void Order()
{
	const uint16_t solid = 0xFFFFu;
	const SunDraw house = Draw(0, 30, 0, 20.0f), sameElsewhere = Draw(0, 30, 0, -50.0f), lamp = Draw(30, 60, 500, -20.0f), twin = Draw(30, 60, 900, 3.0f);
	Check(SunSortKey(solid, house) == SunSortKey(solid, sameElsewhere), "the same model anywhere has the same place in the order");
	Check(SunSortKey(solid, lamp) < SunSortKey(0, house) && SunSortKey(7, lamp) < SunSortKey(6, house), "solid drawings come first, then one page of pictures after the other");
	Check(SunSortKey(solid, house) < SunSortKey(solid, lamp), "models follow their indices");
	Check(SunSortKey(solid, lamp) != SunSortKey(solid, twin), "other vertices are another model");
	Check(SunSortKey(solid, Draw(0xFFFFFFFFu, 3, 7, 0.0f)) < SunSortKey(0xFFFEu, house), "a high index does not spill into the page");
}

void Set()
{
	SunCasterSet set;
	unsigned changes = 0;
	const auto changed = [&](const float *) { ++changes; };
	const float cam[3] = {};
	const auto all = [](const float *) { return true; };
	const auto none = [](const float *) { return false; };
	const SunDraw house = Draw(0, 30, 0, 20.0f), lamp = Draw(30, 60, 500, -20.0f);

	set.See(house, changed); set.See(lamp, changed); set.See(house, changed);
	Check(set.All().size() == 2 && changes == 2, "a drawing is kept once");
	set.EndTick(cam, 260.0f, all, changed);
	for (int i = 0; i < 50; ++i) { set.See(lamp, changed); set.EndTick(cam, 260.0f, none, changed); }
	Check(set.All().size() == 2 && changes == 2, "a house behind the camera stays");
	for (unsigned i = 0; i + 1 < SunCasterSet::kGoneAfter; ++i) { set.See(lamp, changed); set.EndTick(cam, 260.0f, all, changed); }
	Check(set.All().size() == 2, "a drawing may be missing for a moment");
	set.See(house, changed); set.See(lamp, changed); set.EndTick(cam, 260.0f, all, changed);
	for (unsigned i = 0; i < SunCasterSet::kGoneAfter; ++i) { set.See(lamp, changed); set.EndTick(cam, 260.0f, all, changed); }
	Check(set.All().size() == 1 && set.All()[0].draw.baseVertex == 500 && changes == 3, "a house that ought to be seen and is not is gone");
	set.See(house, changed);
	Check(set.All().size() == 2 && changes == 4, "it may come back");
	const float away[3] = { 400.0f, 0, 0 };
	set.EndTick(away, 260.0f, none, changed); set.EndTick(away, 260.0f, none, changed);
	Check(set.All().empty() && changes == 4, "what is far behind is forgotten without a word");

	set.See(house, changed); set.See(lamp, changed);
	set.Overwrite({ { 25, 10 } }, {});
	Check(set.All().empty(), "both lost some of their indices");
	set.See(house, changed); set.See(lamp, changed);
	set.Overwrite({ { 90, 10 } }, { 500 });
	Check(set.All().size() == 1 && set.All()[0].draw.baseVertex == 0, "a model that lost its vertices is forgotten");

	set.Clear();
	for (uint32_t i = 0; i < SunCasterSet::kMax + 500; ++i) set.See(Draw(i * 3, 3, 0, static_cast<float>(i % 97), static_cast<float>(i % 89)), changed);
	Check(set.All().size() == SunCasterSet::kMax, "the set has an end");
	unsigned found = 0; changes = 0;
	for (uint32_t i = 0; i < SunCasterSet::kMax; ++i) set.See(Draw(i * 3, 3, 0, static_cast<float>(i % 97), static_cast<float>(i % 89)), changed);
	for (const auto &c : set.All()) found += c.seen;
	Check(found == SunCasterSet::kMax && changes == 0, "and finds every drawing again");
	SunDraw more = Draw(0, 6, 0, 0.0f, 0.0f);
	set.See(more, changed);
	Check(changes == 1 && set.All()[0].draw.indexCount == 6, "a drawing that grew is a change");
}

void Vertices()
{
	SunVertexMap map;
	std::vector<uint32_t> lost;
	map.Upload(100, 50, lost); map.Upload(0, 100, lost); map.Upload(150, 25, lost);
	Check(lost.empty() && map.Size() == 3, "models side by side");
	map.Upload(100, 50, lost);
	Check(lost.empty() && map.Size() == 3, "the same model again");
	map.Upload(90, 20, lost);
	Check(lost.size() == 2 && lost[0] == 0 && lost[1] == 100 && map.Size() == 2, "a new one over two old ones");
	lost.clear(); map.Upload(0, 1000, lost);
	Check(lost.size() == 2 && lost[0] == 90 && lost[1] == 150 && map.Size() == 1, "one over everything");
	lost.clear(); map.Upload(2000, 10, lost); map.Upload(1000, 1000, lost);
	Check(lost.empty() && map.Size() == 3, "and between two");
	map.Upload(5, 0, lost);
	Check(map.Size() == 3, "nothing is nothing");
}

void Area()
{
	SunArea area;
	const float down[3] = { 0, 0, -1 };
	MakeSunAxes(down, area.axes);
	area.half = 50; area.depth = 200;
	const float in[4] = { 52, 0, 0, 5 }, out[4] = { 58, 0, 0, 5 }, high[4] = { 0, 0, 900, 5 }, deep[4] = { 0, 0, -300, 5 };
	Check(area.Touches(in) && !area.Touches(out), "a map takes what reaches into it");
	Check(area.Touches(high) && !area.Touches(deep), "a high roof counts, a deep cellar does not");
}

} // namespace

int main()
{
	Axes(); Join(); Order(); Set(); Vertices(); Area();
	std::printf("sun_casters: %u failures\n", g_failures);
	return g_failures ? 1 : 0;
}
