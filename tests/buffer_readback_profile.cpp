// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/core/readback_profile.h"
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL %d: %s\n", __LINE__, #expr); return 1; } } while (0)

int main()
{
	using namespace mc;
	FrameReadbacks frame;
	frame.Record(7, 0, 80, {}, ReadbackKind::Surface, true, SurfaceReadPath::Submit, 640, 480);
	frame.RecordBuffer(7, 90, 100, {}, ReadbackKind::Index, true, 8192, true);
	frame.RecordBuffer(7, 100, 130, {}, ReadbackKind::Vertex, true, 512, false);
	frame.RecordBuffer(7, 130, 136, {}, ReadbackKind::Vertex, false, 4096, true);
	auto p = frame.Sample(7, .5);
	CHECK(p.count == 4 && p.failed == 1 && p.vertex == 2 && p.index == 1);
	CHECK(p.surfaces.submit == 1 && p.peakSurfaceMs == 40 && p.worstMs == 40);
	CHECK(p.buffers.submits == 2 && p.buffers.peakBytes == 512 && p.peakBufferMs == 15);
	CHECK(!p.buffers.peakSubmitted && p.buffers.peakKind == ReadbackKind::Vertex);

	// The first slowest operation wins ties, even across kinds and paths.
	frame.RecordBuffer(7, 150, 180, {}, ReadbackKind::Index, true, 1024, true);
	frame.RecordBuffer(8, 220, 210, {}, ReadbackKind::Index, false, 256, false);
	p = frame.Sample(7, .5);
	CHECK(p.buffers.peakBytes == 512 && p.buffers.submits == 3 && p.count == 5);
	CHECK(frame.Sample(8, .5).buffers.peakBytes == 0);

	frame.RecordBuffer(8, 200, 200, {}, ReadbackKind::Index, true, 96, true);
	p = frame.Sample(8, .5);
	CHECK(p.buffers.peakKind == ReadbackKind::Index && p.buffers.peakSubmitted);
	CHECK(p.buffers.peakBytes == 96 && p.buffers.submits == 1 && p.peakBufferMs == 0);
	CHECK(!p.vertex && !p.surfaces.count && !p.failed);
	frame.Record(9, 1, 3, {});
	p = frame.Sample(9, .5);
	CHECK(p.buffers.submits == 0 && p.buffers.peakBytes == 0 && p.peakBufferMs == 0);
	std::puts("PASS: buffer readback peaks, path, ties and frame isolation");
}
