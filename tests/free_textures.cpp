// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/free_textures_policy.h"
#include <cstdio>
#include <vector>

using namespace mc::sim;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

struct Texture { uint32_t format, width, height, levels; };
static uint32_t asked;
static uint64_t Ask(void *item)
{
	++asked;
	const auto *t = static_cast<const Texture *>(item);
	return FreeTextureKey(t->format, t->width, t->height, t->levels == 1u);
}

// The loop of the game, 0x72FF60.
static void *Original(std::vector<void *> &list, uint64_t want)
{
	for (size_t i = list.size(); i-- > 0u;) {
		if (Ask(list[i]) != want) continue;
		void *found = list[i];
		list[i]     = list.back();
		list.pop_back();
		return found;
	}
	return nullptr;
}

int main()
{
	constexpr uint32_t kDxt1 = 0x31545844u, kDxt5 = 0x35545844u;
	Check(FreeTextureKey(kDxt1, 256u, 128u, false) != FreeTextureKey(kDxt1, 128u, 256u, false), "sides are not swapped");
	Check(FreeTextureKey(kDxt1, 64u, 128u, true) != FreeTextureKey(kDxt1, 64u, 128u, false), "levels are part of the key");
	Check(FreeTextureKey(kDxt1, 64u, 128u, true) != FreeTextureKey(kDxt5, 64u, 128u, true), "so is the format");

	// A long play: textures come and go, some are deleted and their memory is given to others.
	std::vector<Texture> all(3000);
	uint32_t             seed = 12345u;
	const auto           next = [&seed](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8u) % n; };
	const auto           make = [&](Texture &t) { t = { next(2u) ? kDxt1 : kDxt5, 16u << next(5u), 16u << next(5u), next(2u) ? 1u : 6u }; };
	std::vector<void *>  theirs, ours(all.size());
	int32_t              count = 0;
	std::vector<const void *> items(all.size());
	std::vector<uint64_t>     keys(all.size());
	const KnownTextures       known{ items.data(), keys.data(), static_cast<int32_t>(all.size()) };
	for (Texture &t : all) {
		make(t);
		theirs.push_back(&t);
		ours[static_cast<size_t>(count++)] = &t;
	}
	bool     same = true;
	uint32_t found = 0u, theirAsks = 0u, ourAsks = 0u;
	for (int round = 0; round < 4000; ++round) {
		Texture        w;
		make(w);
		const uint64_t want = Ask(&w);
		asked               = 0u;
		void *a             = Original(theirs, want);
		theirAsks += asked;
		asked   = 0u;
		void *b = TakeFreeTexture(ours.data(), count, want, known, Ask);
		ourAsks += asked;
		same = same && a == b && theirs.size() == static_cast<size_t>(count);
		if (!a) continue;
		++found;
		if (next(3u)) { // it comes back later
			theirs.push_back(a);
			ours[static_cast<size_t>(count++)] = a;
		}
	}
	for (int32_t i = 0; i < count; ++i) same = same && theirs[static_cast<size_t>(i)] == ours[static_cast<size_t>(i)];
	Check(same && found > 1000u, "the same textures in the same order as the game takes them");
	Check(ourAsks * 20u < theirAsks, "and hardly any of them is asked");
	std::printf("asked %u instead of %u\n", ourAsks, theirAsks);

	// The address of a remembered texture belongs to another one now.
	Texture one{ kDxt1, 64u, 32u, 1u }, two{ kDxt5, 32u, 16u, 6u };
	void   *list[2] = { &one, &two };
	const void *few[2]{};
	uint64_t    fewKeys[2]{};
	const KnownTextures small{ few, fewKeys, 2 };
	int32_t n = 2;
	Check(!TakeFreeTexture(list, n, FreeTextureKey(kDxt1, 8u, 8u, true), small, Ask) && n == 2, "nothing fits");
	const uint64_t oldKey = Ask(&two);
	two = { kDxt1, 128u, 16u, 1u };
	Check(!TakeFreeTexture(list, n, oldKey, small, Ask) && n == 2, "one that changed is not handed out for what it was");
	Check(TakeFreeTexture(list, n, Ask(&two), small, Ask) == &two && n == 1, "but for what it is now");
	Check(TakeFreeTexture(list, n, Ask(&one), small, Ask) == &one && n == 0, "the last one leaves an empty list");
	n = 3;
	Check(!TakeFreeTexture(list, n, oldKey, small, Ask) && n == 3, "a list longer than what can be remembered is left alone");

	if (!failures) std::puts("Free textures: PASS");
	return failures ? 1 : 0;
}
