// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::gfx {

// A server draws the words of a sign on a picture of their own, and what does not fit there is cut off. The size is chosen for a
// font of Windows. Where that font is missing (Wine, macOS) the system takes another one, usually a wider one: a word that
// had room loses its first and last letter. Such a text is drawn narrower, all of its lines alike.

// The sizes a server can choose for the picture of a text.
inline bool IsSignSide(long side) noexcept { return side >= 32 && side <= 512 && (side & (side - 1)) == 0; }

inline bool IsSignPicture(long left, long top, long right, long bottom) noexcept
{
	return left == 0 && top == 0 && IsSignSide(right) && IsSignSide(bottom);
}

// Letters that differ from the one before: a row of equal ones is a pattern made to go over the edge, not a word.
inline constexpr int   kSignMinLetters = 3;
inline constexpr float kSignMinScale   = 0.65f; // Anything wider was hardly meant to fit.

// How much narrower the text has to be, 1 when it stays as it is. It keeps its place at `anchor`: the middle of a centred text,
// the edge of any other.
inline float SignTextScale(int width, int anchor, int inkLeft, int inkRight, int letters) noexcept
{
	if (letters < kSignMinLetters) return 1.0f;
	float scale = 1.0f;
	// One pixel stays free: it is stretched over the rest of the sign.
	if (inkLeft < 1 && anchor > 1)
		scale = static_cast<float>(anchor - 1) / static_cast<float>(anchor - inkLeft);
	if (inkRight > width - 1 && anchor < width - 1) {
		const float right = static_cast<float>(width - 1 - anchor) / static_cast<float>(inkRight - anchor);
		if (right < scale) scale = right;
	}
	return scale < kSignMinScale ? 1.0f : scale;
}

} // namespace mc::gfx
