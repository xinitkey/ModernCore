// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "pipeline_key.h"

#include <d3d11.h>
#include <vector>

namespace mc::gfx {

// Has the driver prepare everything for drawing with this combination, without drawing anything, and waits for it.
// False if some object of it cannot be made on this device.
bool BuildPipeline(ID3D11Device *dev, ID3D11DeviceContext *ctx, const PipelineKey &key,
                   const std::vector<uint8_t> &vertexOrCompute, const std::vector<uint8_t> &pixel);

} // namespace mc::gfx
