// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "pipeline_key.h"

#include <d3d11.h>
#include <vector>

namespace mc::gfx {

// Watches the shaders and input layouts this device makes from now on, and sets g_pipelineHooks. Call before any is made.
// Compiled shaders get a name that stays the same when a new version of the mod compiles them differently.
bool WatchPipelineObjects(ID3D11Device *dev);
void DisablePipelineLearning(); // nothing is remembered any more, and what was is given back

// [RenderThread] Between the two calls every new combination drawn or dispatched with is remembered.
void BeginPipelineLearning(ID3D11DeviceContext *ctx, bool deferred);
void EndPipelineLearning(ID3D11DeviceContext *ctx, bool deferred);

// The list itself, for the thread that keeps it on disk and prepares what is in it.
void     SetKnownPipelines(const uint8_t *data, size_t size, uint64_t brokenKey);
bool     TakePipelinesToWrite(std::vector<uint8_t> &out); // false: nothing changed since the last time
uint32_t KnownPipelines();
struct PipelineJob { PipelineKey key; std::vector<uint8_t> vertexOrCompute, pixel; };
bool     TakePipelineJob(PipelineJob &out);  // the next one whose shaders are known
uint32_t PipelineJobsLeft();
void     MarkPipelineBroken(uint64_t keyHash);

} // namespace mc::gfx
