#pragma once
// test branch only: command lists Windows makes up without driver support read a partial update
// from the wrong place, as if the source already had the offset of the box in it.
#include <d3d11.h>
#include <stdint.h>

namespace mc::gfx {

inline bool g_emulatedLists = false; // set where the lists are created

inline void UpdBox(ID3D11DeviceContext *ctx, ID3D11Resource *res, UINT sub, const D3D11_BOX *box, const void *src, UINT rowPitch, UINT depthPitch)
{
	if (g_emulatedLists && box && ctx->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED) {
		size_t back = 0u;
		D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
		res->GetType(&dim);
		if (dim == D3D11_RESOURCE_DIMENSION_BUFFER) back = box->left;
		else if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
			D3D11_TEXTURE2D_DESC d{};
			static_cast<ID3D11Texture2D *>(res)->GetDesc(&d);
			const bool bc1 = d.Format >= DXGI_FORMAT_BC1_TYPELESS && d.Format <= DXGI_FORMAT_BC1_UNORM_SRGB;
			const bool bc  = d.Format >= DXGI_FORMAT_BC1_TYPELESS && d.Format <= DXGI_FORMAT_BC3_UNORM_SRGB;
			const bool one = d.Format == DXGI_FORMAT_R8_UNORM || d.Format == DXGI_FORMAT_A8_UNORM;
			const bool two = d.Format == DXGI_FORMAT_B5G6R5_UNORM || d.Format == DXGI_FORMAT_B5G5R5A1_UNORM || d.Format == DXGI_FORMAT_B4G4R4A4_UNORM || d.Format == DXGI_FORMAT_R8G8_UNORM;
			const size_t bytes = bc1 ? 8u : (bc ? 16u : (one ? 1u : (two ? 2u : 4u)));
			const size_t div   = bc ? 4u : 1u;
			back = (box->top / div) * rowPitch + (box->left / div) * bytes;
		}
		src = reinterpret_cast<const void *>(reinterpret_cast<uintptr_t>(src) - back);
	}
	ctx->UpdateSubresource(res, sub, box, src, rowPitch, depthPitch);
}

} // namespace mc::gfx
