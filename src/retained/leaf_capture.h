// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx { class ProxyD3D11Device9; }

namespace mc::retained {

// Installs RenderWare leaf hooks (0x5D6480, 0x5D77D0, 0x74CCC0) for Retained Static World capture.
bool InstallLeafCapture(mc::gfx::ProxyD3D11Device9 *dev);
void DetachLeafCaptureDevice();
void ShutdownLeafCapture();

namespace capture {
inline gfx::ProxyD3D11Device9 *g_dev = nullptr; // [SimThread] Shared by leaf, Im3D and attachment hooks.
}
void FlushLeafCaptureBatch();
void FlushLeafCaptureRigidAndSkinned();
void OnRetainedDeviceReset();
// True when LeafCapture actively owns vanilla CCustomBuildingDNPipeline::CustomPipeRenderCB (0x5D6480).
bool IsBuildingDnRetainedActive();
// [SimThread] Buildings that reached the stock callback since the last call, and how many of them were captured.
void TakeBuildingCaptureCounts(uint32_t &reached, uint32_t &captured);

} // namespace mc::retained
