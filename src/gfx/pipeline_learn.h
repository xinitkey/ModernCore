// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "pipeline_key.h"

#include <d3d11.h>
#include <vector>

namespace mc::gfx {

struct TranspiledShader;

// Compiled shaders get a name that stays the same when a new version of the mod compiles them differently.
void NoteBuiltInShader(const char *entry, const char *profile, const std::vector<uint8_t> &dxbc);
void NoteGameShader(const TranspiledShader &shader);

// Watches the shaders and input layouts this device makes from now on. Call before any is made.
bool WatchPipelineObjects(ID3D11Device *dev);
void DisablePipelineLearning(); // nothing is remembered any more, and what was is given back

// [RenderThread] Between the two calls every new combination drawn or dispatched with is remembered.
void BeginPipelineLearning(ID3D11DeviceContext *ctx, bool deferred);
void EndPipelineLearning(ID3D11DeviceContext *ctx, bool deferred);

// The table of methods the graphics library itself gave the context, also while a copy of it is in place.
const void *LibraryMethodsOf(ID3D11DeviceContext *ctx);

// [RenderThread] The same from time to time: after each Present, and around each recording of a command list.
void LearnPipelinesOfNextFrame(ID3D11DeviceContext *ctx);
void BeginRecordingForLearning(ID3D11DeviceContext *deferred);

// The list itself, for the thread that keeps it on disk and prepares what is in it.
void     SetKnownPipelines(const uint8_t *data, size_t size, uint64_t brokenKey);
bool     TakePipelinesToWrite(std::vector<uint8_t> &out); // false: nothing changed since the last time
uint32_t KnownPipelines();
struct PipelineJob { PipelineKey key; std::vector<uint8_t> vertexOrCompute, pixel; };
bool     TakePipelineJob(PipelineJob &out);  // the next one whose shaders are known
uint32_t PipelineJobsLeft();
void     MarkPipelineBroken(uint64_t keyHash);

} // namespace mc::gfx
