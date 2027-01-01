// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/directory_search.h"
#include "sim/road_search.h"
#include "sim/shadow_triangles.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace mc::sim;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

static uint32_t seed = 20270101u;
static uint32_t Next(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8u) % n; }
static float    Between(float a, float b) { return a + (b - a) * static_cast<float>(Next(1u << 20u)) / static_cast<float>(1u << 20u); }
static double   Now() { return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// 0x44FCE0 step by step, with the precision of the processor of 2004.
struct OldRoads {
	long double best = 10000.0L;
	RoadNodeId  found;
	void Look(const RoadNode *nodes, int32_t count, uint16_t area, const float place[3], float dirX, float dirY)
	{
		const long double length = sqrtl(static_cast<long double>(dirX) * dirX + static_cast<long double>(dirY) * dirY);
		const long double aheadX = length != 0.0L ? dirX / length : 1.0L, aheadY = length != 0.0L ? dirY / length : 0.0L;
		for (int32_t i = 0; i < count; ++i) {
			long double       dx = nodes[i].x / 8.0L - place[0], dy = nodes[i].y / 8.0L - place[1];
			const long double d  = fabsl(nodes[i].z / 8.0L - place[2]) * 3.0L + fabsl(dy) + fabsl(dx);
			if (!(d < best)) continue;
			const long double away = sqrtl(dx * dx + dy * dy);
			if (away != 0.0L) { dx /= away; dy /= away; }
			else dx = 1.0L;
			const long double score = d - (dx * aheadX + dy * aheadY - 1.0L) * 20.0L;
			if (!(score < best)) continue;
			best  = score;
			found = { area, static_cast<uint16_t>(i) };
		}
	}
};

static void Roads()
{
	std::vector<std::vector<RoadNode>> areas(72);
	size_t total = 0u;
	for (size_t a = 0u; a < areas.size(); ++a) {
		areas[a].resize(a % 9u == 0u ? a % 4u : 300u + Next(400u));
		for (RoadNode &n : areas[a]) {
			n   = {};
			n.x = static_cast<int16_t>(Between(-3000.0f, 3000.0f) * 8.0f);
			n.y = static_cast<int16_t>(Between(-3000.0f, 3000.0f) * 8.0f);
			n.z = static_cast<int16_t>(Between(-5.0f, 120.0f) * 8.0f);
		}
		total += areas[a].size();
	}
	int    other = 0;
	double theirs = 0.0, ours = 0.0;
	for (int round = 0; round < 400; ++round) {
		float place[3] = { Between(-3000.0f, 3000.0f), Between(-3000.0f, 3000.0f), Between(-5.0f, 120.0f) };
		float dirX = Between(-1.0f, 1.0f), dirY = Between(-1.0f, 1.0f);
		if (round % 50 == 0) dirX = dirY = 0.0f;
		if (round % 50 == 1) { // a car right on a node
			const RoadNode &n = areas[1][Next(300u)];
			place[0] = static_cast<float>(n.x) / 8.0f; place[1] = static_cast<float>(n.y) / 8.0f; place[2] = static_cast<float>(n.z) / 8.0f;
		}
		OldRoads     old;
		const double t0 = Now();
		for (size_t a = 0u; a < areas.size(); ++a) old.Look(areas[a].data(), static_cast<int32_t>(areas[a].size()), static_cast<uint16_t>(a), place, dirX, dirY);
		const double t1 = Now();
		RoadSearch   fast(place[0], place[1], place[2], dirX, dirY);
		for (size_t a = 0u; a < areas.size(); ++a) fast.Look(areas[a].data(), 0, static_cast<int32_t>(areas[a].size()), static_cast<uint16_t>(a));
		ours   += Now() - t1;
		theirs += t1 - t0;
		const RoadNodeId f = fast.Found();
		if ((f.area != old.found.area || f.node != old.found.node) && fabsl(old.best - static_cast<long double>(fast.Best())) > 0.01L) ++other;
	}
	Check(other == 0, "the same road node as the game's search");
	RoadSearch none(0.0f, 0.0f, 0.0f, 1.0f, 0.0f);
	none.Look(nullptr, 0, 0, 0u);
	Check(none.Found().area == 0xFFFFu, "nothing loaded: no road");
	RoadSearch later(0.0f, 0.0f, 0.0f, 1.0f, 0.0f);
	const RoadNode spots[3] = { { {}, 8, 0, 0, {} }, { {}, 800, 0, 0, {} }, { {}, 160, 0, 0, {} } };
	later.Look(spots, 1, 3, 5u);
	Check(later.Found().area == 5u && later.Found().node == 2u, "nodes in front of the first are left out, the numbers stay");
	std::printf("roads: %zu nodes, %.1f us before, %.1f us now\n", total, theirs / 400.0, ours / 400.0);
}

static int  asked;
static char Small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
static bool Same(const char *a, const char *b)
{
	++asked;
	for (;; ++a, ++b) {
		if (Small(*a) != Small(*b)) return false;
		if (*a == '\0') return true;
	}
}

static void Names()
{
	std::vector<DirectoryEntry> entries(20000);
	static const char kLetters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. @`{[";
	for (size_t i = 0u; i < entries.size(); ++i) {
		DirectoryEntry &e = entries[i];
		e                 = { static_cast<uint32_t>(i), 1u, 0u, {} };
		if (i % 3u == 0u) { std::snprintf(e.name, sizeof(e.name), "arz_Object_%05u.dff", static_cast<unsigned>(i / 2u)); continue; }
		const uint32_t letters = 1u + Next(23u);
		for (uint32_t k = 0u; k < letters; ++k) e.name[k] = kLetters[Next(sizeof(kLetters) - 1u)];
	}
	const auto count  = static_cast<int32_t>(entries.size());
	const auto search = [&](const char *name) {
		const DirectoryEntry *old = nullptr;
		for (const DirectoryEntry &e : entries)
			if (Same(e.name, name)) { old = &e; break; }
		asked = 0;
		return FindDirectoryEntry(entries.data(), count, name, Same) == old;
	};
	bool same = true;
	int  most = 0;
	for (int round = 0; round < 1500; ++round) {
		char name[32] = {};
		std::memcpy(name, entries[Next(static_cast<uint32_t>(count))].name, 24u);
		if (round % 2) for (char &c : name) c = Next(2u) ? Small(c) : (c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c);
		if (round % 5 == 0) name[Next(12u)] = '#';
		same &= search(name);
		most = asked > most ? asked : most;
	}
	Check(same, "the same entry as the game's search");
	Check(search("") && search("a") && search("arz_Object_") && search("a_name_longer_than_any_entry_may_be.dff"), "short, cut and long names");
	Check(FindDirectoryEntry(entries.data(), 0, "a", Same) == nullptr, "an empty list");
	Check(IsPlainName("lae2_roads.txd") && !IsPlainName("\xE0.txd"), "letters outside ASCII are left to the game");
	std::printf("names: %d entries, compared in full at most %d\n", count, most);
}

// The loop of 0x7086B0 up to the place where a triangle is cut.
static int32_t OldTriangle(const std::vector<ShadowTriangle> &t, const std::vector<ShadowPlane> &p, const std::vector<ShadowCorner> &v, int32_t i, const ShadowBox &box)
{
	for (; i < static_cast<int32_t>(t.size()); ++i) {
		const auto at = static_cast<size_t>(i);
		if (!(fabsf(static_cast<float>(p[at].normal[2]) * 0.000244140625f) > 0.1f)) continue;
		float place[3][3];
		for (size_t k = 0u; k < 3u; ++k)
			for (size_t axis = 0u; axis < 3u; ++axis) place[k][axis] = static_cast<float>(v[t[at].corner[k]].place[axis]) * 0.0078125f;
		const float from[3] = { box.fromX, box.fromY, box.fromZ }, to[3] = { box.toX, box.toY, box.toZ };
		bool pass = true;
		for (size_t axis = 0u; axis < 3u; ++axis) {
			pass &= place[0][axis] > from[axis] || place[1][axis] > from[axis] || place[2][axis] > from[axis];
			pass &= place[0][axis] < to[axis] || place[1][axis] < to[axis] || place[2][axis] < to[axis];
		}
		if (pass) return i;
	}
	return static_cast<int32_t>(t.size());
}

static void Shadows()
{
	std::vector<ShadowCorner>   corners(9000);
	std::vector<ShadowTriangle> triangles(15001);
	std::vector<ShadowPlane>    planes(triangles.size());
	for (size_t i = 0u; i < corners.size(); ++i)
		for (int16_t &place : corners[i].place) place = static_cast<int16_t>(i % 50u == 0u ? static_cast<int32_t>(Next(65536u)) - 32768 : static_cast<int32_t>(Next(12800u)) - 6400);
	for (size_t i = 0u; i < triangles.size(); ++i) {
		for (uint16_t &corner : triangles[i].corner) corner = static_cast<uint16_t>(Next(static_cast<uint32_t>(corners.size())));
		planes[i] = {};
		planes[i].normal[2] = static_cast<int16_t>(i % 7u == 0u ? (i % 2u ? 409 : 410) : static_cast<int32_t>(Next(8193u)) - 4096);
	}
	bool   same = true;
	double theirs = 0.0, ours = 0.0;
	size_t passed = 0u;
	for (int round = 0; round < 200; ++round) {
		ShadowBox box{};
		box.fromX = Between(-60.0f, 60.0f); box.toX = box.fromX + Between(0.0f, 8.0f);
		box.fromY = Between(-60.0f, 60.0f); box.toY = box.fromY + Between(0.0f, 8.0f);
		box.toZ   = Between(-40.0f, 60.0f); box.fromZ = box.toZ - Between(0.0f, 15.0f);
		if (round % 4 == 0) { box.fromX = static_cast<float>(corners[Next(9000u)].place[0]) / 128.0f; box.toY = static_cast<float>(corners[Next(9000u)].place[1]) / 128.0f; } // right on a corner
		if (round == 11) box = { -1e9f, 1e9f, -1e9f, 1e9f, -1e9f, 1e9f };
		if (round == 12) box = { 400.0f, 1e9f, -1e9f, 1e9f, -1e9f, 1e9f };
		if (round == 13) box.toX = nanf("");
		std::vector<int32_t> a, b;
		const double t0 = Now();
		for (int32_t i = OldTriangle(triangles, planes, corners, 0, box); i < 15001; i = OldTriangle(triangles, planes, corners, i + 1, box)) a.push_back(i);
		const double t1 = Now();
		for (int32_t i = NextShadowTriangle(triangles.data(), planes.data(), corners.data(), 0, 15001, box); i < 15001; i = NextShadowTriangle(triangles.data(), planes.data(), corners.data(), i + 1, 15001, box)) b.push_back(i);
		ours   += Now() - t1;
		theirs += t1 - t0;
		same   &= a == b;
		passed += a.size();
	}
	Check(same, "the same triangles as the game cuts");
	Check(passed > 1000u, "some do pass");
	std::printf("shadows: 15001 triangles, %.1f us before, %.1f us now\n", theirs / 200.0, ours / 200.0);
}

int main()
{
	Roads();
	Names();
	Shadows();
	std::printf("game searches: %s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
