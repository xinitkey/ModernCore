// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <d3d11.h>
#include <stdint.h>
#include <vector>

namespace mc::gfx {

struct TranspiledShader;

// Set by pipeline_learn.cpp where combinations of shaders are learned, that is on a Mac. Everywhere else they stay
// empty: the renderer does nothing more than before and does not need that file.
struct PipelineHooks {
	void (*builtInShader)(const char *entry, const char *profile, const std::vector<uint8_t> &dxbc) = nullptr;
	void (*gameShader)(const TranspiledShader &shader) = nullptr;
	void (*frameShown)(ID3D11DeviceContext *ctx) = nullptr;           // [RenderThread]
	void (*recordingBegins)(ID3D11DeviceContext *deferred) = nullptr; // [RenderThread]
	void (*recordingEnds)(ID3D11DeviceContext *deferred) = nullptr;   // [RenderThread]
	const void *(*libraryMethods)(ID3D11DeviceContext *ctx) = nullptr;
};
inline PipelineHooks g_pipelineHooks;

// The table of methods the graphics library itself gave the context.
inline const void *LibraryMethodsOf(ID3D11DeviceContext *ctx)
{
	return g_pipelineHooks.libraryMethods ? g_pipelineHooks.libraryMethods(ctx) : *reinterpret_cast<void *const *>(ctx);
}

} // namespace mc::gfx
