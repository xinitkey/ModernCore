// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace mc::gfx {

// The caller has checked the frame arena bounds. Upload consumes each source
// synchronously, so only a sorted prefix or a combined upload needs scratch.
template<class Batch, class Item, class Upload>
void UploadRigidPasses(Batch &batch, const std::vector<Item> (&passes)[3], std::vector<Item> &scratch,
                       uint32_t base, bool combine, bool directOpaque, Upload upload)
{
	uint32_t total = 0;
	unsigned active = 0;
	for (unsigned p = 0; p < 3; ++p) {
		batch.drawBase[p] = base + total;
		batch.drawCount[p] = static_cast<uint32_t>(passes[p].size());
		total += batch.drawCount[p];
		if (!passes[p].empty()) ++active;
	}
	if (!active) return;

	auto &refs = batch.directRefs[0];
	const bool reorder = directOpaque && !refs.empty() && refs.size() == passes[0].size();
	const bool pack = combine && active > 1;
	// Only the written prefix is uploaded. Keep the high-water size so
	// alternating large and small batches do not zero-initialize it again.
	const uint32_t needed = pack ? total : (reorder ? batch.drawCount[0] : 0u);
	if (scratch.size() < needed) scratch.resize(needed);
	if (reorder) {
		// Gather straight into the upload buffer, without copying it back
		// into passes[0] and then copying it again for the combined path.
		for (uint32_t i = 0; i < batch.drawCount[0]; ++i) {
			scratch[i] = passes[0][refs[i].sortOrder];
			refs[i].sortOrder = i;
		}
	}
	if (pack) {
		static_assert(std::is_trivially_copyable_v<Item>);
		for (unsigned p = reorder ? 1u : 0u; p < 3; ++p) {
			if (passes[p].empty()) continue;
			const uint32_t offset = batch.drawBase[p] - base;
			std::memcpy(scratch.data() + offset, passes[p].data(), passes[p].size() * sizeof(Item));
		}
		upload(base, scratch.data(), total);
		return;
	}
	for (unsigned p = 0; p < 3; ++p) {
		if (passes[p].empty()) continue;
		const auto &source = (p == 0 && reorder) ? scratch : passes[p];
		upload(batch.drawBase[p], source.data(), batch.drawCount[p]);
	}
}

} // namespace mc::gfx
