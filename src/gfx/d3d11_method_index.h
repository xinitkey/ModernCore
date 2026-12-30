// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// Places of the methods in the tables of ID3D11Device and ID3D11DeviceContext (tests/d3d11_method_index.cpp checks them).
enum class DeviceMethod : uint32_t {
	CreateInputLayout = 11, CreateVertexShader = 12, CreatePixelShader = 15, CreateComputeShader = 18,
};

enum class ContextMethod : uint32_t {
	PSSetShader = 9, VSSetShader = 11, DrawIndexed = 12, Draw = 13, IASetInputLayout = 17, DrawIndexedInstanced = 20,
	DrawInstanced = 21, GSSetShader = 23, IASetPrimitiveTopology = 24, OMSetRenderTargets = 33,
	OMSetRenderTargetsAndUnorderedAccessViews = 34, OMSetBlendState = 35, DrawIndexedInstancedIndirect = 39,
	DrawInstancedIndirect = 40, Dispatch = 41, DispatchIndirect = 42, ExecuteCommandList = 58, CSSetShader = 69,
	ClearState = 110,
};

} // namespace mc::gfx
