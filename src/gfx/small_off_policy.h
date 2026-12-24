// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// An off-screen target that the game draws more than once per frame has to be copied at each use, otherwise every
// in-between frame draws all off-screen passes again. Half of the main target alone refuses 512x512 on a 956-line
// screen, so targets up to 1024x1024 (4 MB, less than half of a 4K screen) are worth the copy too. That holds only for
// a picture of its own: one filled by a copy or from the main view is post-processing and has to follow the live frame.
inline bool SmallOffTargetFits(uint32_t w, uint32_t h, uint32_t mainW, uint32_t mainH, bool ownPicture)
{
	constexpr uint32_t kOwnPictureOk = 1024u;
	if (w == 0u || h == 0u) return false;
	return (w <= mainW / 2u && h <= mainH / 2u) || (ownPicture && w <= kOwnPictureOk && h <= kOwnPictureOk);
}

// Why in-between frames draw the off-screen passes again.
enum class ReplayRedraw : uint8_t { None, TargetSize, TargetFormat, TooManyTargets, MainAsSource, CopyList, FilteredCopy, CopyFailed };

inline const char *ReplayRedrawName(ReplayRedraw r)
{
	switch (r) {
	case ReplayRedraw::None:           return "none";
	case ReplayRedraw::TargetSize:     return "target-size";
	case ReplayRedraw::TargetFormat:   return "target-format";
	case ReplayRedraw::TooManyTargets: return "too-many-targets";
	case ReplayRedraw::MainAsSource:   return "main-as-source";
	case ReplayRedraw::CopyList:       return "copy-list";
	case ReplayRedraw::FilteredCopy:   return "filtered-copy";
	case ReplayRedraw::CopyFailed:     return "copy-failed";
	}
	return "?";
}

// One log line per change, at most one in two seconds.
struct ReplayRedrawLog {
	bool         first = true;
	ReplayRedraw last  = ReplayRedraw::None;
	uint32_t     lastW = 0u, lastH = 0u;
	uint64_t     lastMs = 0u;

	bool ShouldLog(ReplayRedraw r, uint32_t w, uint32_t h, uint64_t nowMs)
	{
		if (!first && ((r == last && w == lastW && h == lastH) || nowMs - lastMs < 2000u)) return false;
		first = false;
		last = r; lastW = w; lastH = h; lastMs = nowMs;
		return true;
	}
};

} // namespace mc::gfx
