// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/drawn_letters.h"
#include <cstdio>
#include <cstring>

int main()
{
	unsigned failures = 0;
	const auto check = [&](bool ok, const char *label) {
		if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
	};
	mc::gfx::DrawnLetters drawn;
	check(drawn.Find(L'A') == nullptr && drawn.Bytes() == 0u, "nothing is known at first");
	const uint8_t a[6] = { 1, 2, 3, 4, 5, 6 }, b[4] = { 9, 8, 7, 6 };
	drawn.Keep(L'A', { -1, 2, 3, 2, 11, false }, a);
	drawn.Keep(L'B', { 0, 1, 2, 2, 12, false }, b);
	drawn.Keep(L' ', { 0, 0, 0, 0, 5, false }, nullptr);
	drawn.Keep(L'?', { 0, 0, 0, 0, 0, true }, nullptr);
	const auto *la = drawn.Find(L'A'), *lb = drawn.Find(L'B'), *space = drawn.Find(L' '), *none = drawn.Find(L'?');
	check(la && la->bearingX == -1 && la->bearingY == 2 && la->w == 3 && la->h == 2 && la->advance == 11 &&
	      std::memcmp(drawn.Pixels(*la), a, sizeof(a)) == 0, "the first letter is as it was drawn");
	check(lb && lb->advance == 12 && std::memcmp(drawn.Pixels(*lb), b, sizeof(b)) == 0, "the second one does not touch the first");
	check(space && space->w == 0 && space->advance == 5 && !space->missing, "a space has a width and no pixels");
	check(none && none->missing, "a letter no font has is not looked for again");
	drawn.Keep(L'A', { 0, 0, 2, 2, 99, false }, b);
	check(drawn.Find(L'A')->advance == 11, "a letter is kept once");
	check(drawn.Bytes() >= sizeof(a) + sizeof(b), "its size is counted");
	return failures != 0;
}
