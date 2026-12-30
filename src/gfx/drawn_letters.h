// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unordered_map>
#include <vector>

namespace mc::gfx {

struct DrawnLetter {
	int    bearingX = 0, bearingY = 0;
	int    w = 0, h = 0; // 0: nothing to draw, like a space
	int    advance = 0;
	bool   missing = false; // no font on this computer has it
	size_t pixels  = 0;
};

// The letters GDI has drawn for one font, a byte for each pixel. A sign needs about ten of them, some KB, while the texture they
// are put on takes 1-4 MB. So the texture can go when there are too many, and the letters are copied to a new one, not drawn again.
class DrawnLetters {
public:
	const DrawnLetter *Find(wchar_t ch) const noexcept
	{
		const auto it = m_letters.find(ch);
		return it == m_letters.end() ? nullptr : &it->second;
	}

	// Valid until the next Keep.
	const uint8_t *Pixels(const DrawnLetter &letter) const noexcept { return m_pixels.data() + letter.pixels; }

	void Keep(wchar_t ch, DrawnLetter letter, const uint8_t *alpha)
	{
		if (m_letters.find(ch) != m_letters.end()) return;
		letter.pixels = m_pixels.size();
		if (alpha && letter.w > 0 && letter.h > 0) {
			// Not insert(): the build has no exceptions, and MSVC warns about the handler in it.
			const size_t size = static_cast<size_t>(letter.w) * static_cast<size_t>(letter.h);
			m_pixels.resize(letter.pixels + size);
			memcpy(m_pixels.data() + letter.pixels, alpha, size);
		} else {
			letter.w = letter.h = 0;
		}
		m_letters.emplace(ch, letter);
	}

	size_t Bytes() const noexcept { return m_pixels.capacity() + m_letters.size() * (sizeof(DrawnLetter) + 4u * sizeof(void *)); }

private:
	std::unordered_map<wchar_t, DrawnLetter> m_letters;
	std::vector<uint8_t>                     m_pixels;
};

} // namespace mc::gfx
