// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/sign_text_fit.h"
#include <cstdio>

using namespace mc::gfx;

int main()
{
	unsigned failures = 0;
	const auto check = [&](bool ok, const char *label) {
		if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
	};
	check(IsSignPicture(0, 0, 256, 128) && IsSignPicture(0, 0, 512, 32), "pictures of signs");
	check(!IsSignPicture(10, 0, 256, 128) && !IsSignPicture(0, 0, 1470, 956) && !IsSignPicture(0, 0, 16, 16) && !IsSignPicture(0, 0, 0, 0),
	      "text on the screen is left alone");

	// A road sign with two lines on 256 pixels: the word below was 288 wide.
	const float scale = SignTextScale(256, 128, -16, 272, 13);
	check(scale > 0.87f && scale < 0.89f, "a word a bit too wide gets narrower");
	check(128.0f + (-16 - 128) * scale >= 0.99f && 128.0f + (272 - 128) * scale <= 255.01f, "and is all on the picture");
	check(SignTextScale(256, 128, 5, 251, 13) == 1.0f && SignTextScale(256, 128, 1, 255, 13) == 1.0f, "a word that fits stays");
	check(SignTextScale(256, 128, -200, 456, 13) == 1.0f, "a text far too wide stays: it was made like that");
	check(SignTextScale(256, 128, -16, 272, 1) == 1.0f, "a pattern stays");

	const float fromLeft = SignTextScale(256, 0, 2, 300, 9);
	check(fromLeft > 0.84f && fromLeft < 0.86f && 300.0f * fromLeft <= 255.01f, "a text at the left edge");
	check(SignTextScale(256, 0, -2, 200, 9) == 1.0f, "the edge it stands at does not count");
	const float fromRight = SignTextScale(256, 256, -30, 255, 9);
	check(fromRight > 0.88f && fromRight < 0.90f && 256.0f - 286.0f * fromRight >= 0.99f, "a text at the right edge");
	return failures != 0;
}
