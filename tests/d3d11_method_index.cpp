// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The C form of the interfaces has the tables as structures, so the compiler itself can check the numbers.
#define CINTERFACE
#define D3D11_NO_HELPERS
#include <d3d11.h>
#include "gfx/d3d11_method_index.h"

#include <cstddef>
#include <cstdio>

using namespace mc::gfx;

#define DEVICE_METHOD(name) static_assert(offsetof(ID3D11DeviceVtbl, name) == static_cast<size_t>(DeviceMethod::name) * sizeof(void *), #name)
#define CONTEXT_METHOD(name) static_assert(offsetof(ID3D11DeviceContextVtbl, name) == static_cast<size_t>(ContextMethod::name) * sizeof(void *), #name)

DEVICE_METHOD(CreateInputLayout);
DEVICE_METHOD(CreateVertexShader);
DEVICE_METHOD(CreatePixelShader);
DEVICE_METHOD(CreateComputeShader);
CONTEXT_METHOD(PSSetShader);
CONTEXT_METHOD(VSSetShader);
CONTEXT_METHOD(DrawIndexed);
CONTEXT_METHOD(Draw);
CONTEXT_METHOD(IASetInputLayout);
CONTEXT_METHOD(DrawIndexedInstanced);
CONTEXT_METHOD(DrawInstanced);
CONTEXT_METHOD(GSSetShader);
CONTEXT_METHOD(IASetPrimitiveTopology);
CONTEXT_METHOD(OMSetRenderTargets);
CONTEXT_METHOD(OMSetRenderTargetsAndUnorderedAccessViews);
CONTEXT_METHOD(OMSetBlendState);
CONTEXT_METHOD(DrawIndexedInstancedIndirect);
CONTEXT_METHOD(DrawInstancedIndirect);
CONTEXT_METHOD(Dispatch);
CONTEXT_METHOD(DispatchIndirect);
CONTEXT_METHOD(ExecuteCommandList);
CONTEXT_METHOD(CSSetShader);
CONTEXT_METHOD(ClearState);

int main()
{
	std::printf("d3d11_method_index: every number matches the header\n");
	return 0;
}
