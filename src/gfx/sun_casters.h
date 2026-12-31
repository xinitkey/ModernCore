// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mc::gfx {

// The three axes of a picture taken from the sun. `away` is the way the light travels.
struct SunAxes {
	float right[3]{}, up[3]{}, away[3]{};
};

inline float SunDot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline bool MakeSunAxes(const float travel[3], SunAxes &out)
{
	const float len2 = SunDot(travel, travel);
	if (!(len2 > 1e-6f) || !std::isfinite(len2)) return false;
	const float inv = 1.0f / std::sqrt(len2);
	for (int i = 0; i < 3; ++i) out.away[i] = travel[i] * inv;
	// A sun right overhead has no "up" of its own: take the north for it.
	const float flat = std::sqrt(out.away[0] * out.away[0] + out.away[1] * out.away[1]);
	if (flat > 1e-3f) { out.right[0] = out.away[1] / flat; out.right[1] = -out.away[0] / flat; }
	else { out.right[0] = 1.0f; out.right[1] = 0.0f; }
	out.right[2] = 0.0f;
	out.up[0] = out.right[1] * out.away[2] - out.right[2] * out.away[1];
	out.up[1] = out.right[2] * out.away[0] - out.right[0] * out.away[2];
	out.up[2] = out.right[0] * out.away[1] - out.right[1] * out.away[0];
	return true;
}

// Moves the centre of a map by whole texels only. Otherwise the edges of every shadow crawl while the camera moves.
inline void SnapSunCentre(const SunAxes &axes, const float want[3], float texel, float out[3])
{
	double along[3] = {};
	const float *axis[3] = { axes.right, axes.up, axes.away };
	for (int a = 0; a < 3; ++a) {
		for (int i = 0; i < 3; ++i) along[a] += static_cast<double>(want[i]) * axis[a][i];
		along[a] = std::floor(along[a] / texel + 0.5) * texel;
	}
	for (int i = 0; i < 3; ++i)
		out[i] = static_cast<float>(along[0] * axis[0][i] + along[1] * axis[1][i] + along[2] * axis[2][i]);
}

// How much of the sun is left for its shadows: nothing at night, nothing from a sun lying on the horizon.
inline float SunShadowPower(const float travel[3], const float colour[3], float night)
{
	const float len2 = SunDot(travel, travel);
	if (!(len2 > 1e-6f) || !std::isfinite(len2) || !(colour[0] + colour[1] + colour[2] > 0.03f)) return 0.0f;
	const float height = -travel[2] / std::sqrt(len2);
	float low = (height - 0.07f) / 0.13f;
	low = !(low > 0.0f) ? 0.0f : (low > 1.0f ? 1.0f : low);
	float day = 1.0f - night;
	day = !(day > 0.0f) ? 0.0f : (day > 1.0f ? 1.0f : day);
	return low * low * (3.0f - 2.0f * low) * day;
}

// By night the moon takes the place of the sun: it stands in the south, where the game draws it, but higher. The way its light travels:
inline constexpr float kMoonWay[3] = { -0.25f, 0.62f, -0.74f };
inline constexpr float kMoonFrom   = 0.5f; // of the night

inline float MoonShadowPower(float night)
{
	float x = (night - 0.55f) / 0.35f;
	x = !(x > 0.0f) ? 0.0f : (x > 1.0f ? 1.0f : x);
	return x * x * (3.0f - 2.0f * x);
}

// One drawing of the world as a thing that throws a shadow.
struct SunDraw {
	float    row[3][4]{};
	float    sphere[4]{};
	uint32_t indexStart = 0, indexCount = 0, baseVertex = 0;
	uint64_t texKey = 0; // 0 = solid, otherwise the picture whose holes let the light through
};

inline bool SamePlace(const SunDraw &a, const SunDraw &b) { return std::memcmp(a.row, b.row, sizeof(a.row)) == 0; }

// The parts of a model follow each other in the index buffer. Two solid ones in the same place are one drawing for the sun.
inline bool JoinSunDraw(SunDraw &into, const SunDraw &next)
{
	if (into.texKey || next.texKey || into.baseVertex != next.baseVertex || into.indexStart + into.indexCount != next.indexStart ||
	    !SamePlace(into, next)) return false;
	const float dx = next.sphere[0] - into.sphere[0], dy = next.sphere[1] - into.sphere[1], dz = next.sphere[2] - into.sphere[2];
	const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (d + next.sphere[3] > into.sphere[3]) {
		if (d + into.sphere[3] <= next.sphere[3]) std::memcpy(into.sphere, next.sphere, sizeof(into.sphere));
		else {
			const float r = 0.5f * (d + into.sphere[3] + next.sphere[3]), t = d > 1e-6f ? (r - into.sphere[3]) / d : 0.0f;
			into.sphere[0] += dx * t; into.sphere[1] += dy * t; into.sphere[2] += dz * t; into.sphere[3] = r;
		}
	}
	into.indexCount += next.indexCount;
	return true;
}

// Puts the solid drawings first and the same model side by side. Two models may share a key, a run of drawings then ends early.
inline uint64_t SunSortKey(uint16_t bucket, const SunDraw &d)
{
	const uint32_t rest = (d.baseVertex * 0x9E3779B1u) ^ (d.indexCount * 0x85EBCA6Bu);
	return (static_cast<uint64_t>(0xFFFFu - bucket) << 48) | (static_cast<uint64_t>(d.indexStart) << 16) | (rest >> 16);
}

// The square a map covers, seen from the sun.
struct SunArea {
	SunAxes axes{};
	float   centre[3]{};
	float   half  = 0.0f; // half of its width
	float   depth = 0.0f; // half of what it covers along the light
	bool Touches(const float sphere[4]) const
	{
		const float d[3] = { sphere[0] - centre[0], sphere[1] - centre[1], sphere[2] - centre[2] };
		// Nothing is too close to the sun: what stands before the map is pressed on its front side.
		return std::fabs(SunDot(d, axes.right)) < half + sphere[3] && std::fabs(SunDot(d, axes.up)) < half + sphere[3] &&
		       SunDot(d, axes.away) < depth + sphere[3];
	}
};

// [RenderThread] The still world around the camera. The game draws only what the camera sees, but a house behind the player
// throws its shadow on the road in front of them, so a drawing stays here until something shows that it is gone.
class SunCasterSet {
public:
	static constexpr uint32_t kMax      = 12000u;
	static constexpr uint8_t  kGoneAfter = 3u; // looks at the city without a drawing that ought to be in the picture
	struct Caster {
		SunDraw draw;
		uint8_t missed = 0;
		bool    seen   = false;
	};
	struct Range { uint32_t start, count; };

	const std::vector<Caster> &All() const { return m_all; }
	void Clear() { m_all.clear(); m_table.clear(); }

	// The memory of these indices or vertices now belongs to another model.
	void Overwrite(const std::vector<Range> &indices, const std::vector<uint32_t> &bases)
	{
		if (indices.empty() && bases.empty()) return;
		Remove([&](const Caster &c) {
			for (const Range &r : indices)
				if (c.draw.indexStart < r.start + r.count && r.start < c.draw.indexStart + c.draw.indexCount) return true;
			for (uint32_t b : bases) if (c.draw.baseVertex == b) return true;
			return false;
		});
	}

	// `changed` is told about every place where the set became different.
	template <class Fn> void See(const SunDraw &d, Fn &&changed)
	{
		if (m_table.empty()) m_table.assign(kTable, kNone);
		uint32_t at = Hash(d) & (kTable - 1u);
		while (m_table[at] != kNone) {
			Caster &c = m_all[m_table[at]];
			if (c.draw.indexStart == d.indexStart && c.draw.baseVertex == d.baseVertex && SamePlace(c.draw, d)) {
				c.seen = true; c.missed = 0;
				if (c.draw.indexCount != d.indexCount || (c.draw.texKey != 0) != (d.texKey != 0)) { c.draw = d; changed(d.sphere); }
				else c.draw.texKey = d.texKey;
				return;
			}
			at = (at + 1u) & (kTable - 1u);
		}
		if (m_all.size() >= kMax) return;
		m_table[at] = static_cast<uint32_t>(m_all.size());
		m_all.push_back({ d, 0, true });
		changed(d.sphere);
	}

	// The end of a tick. `inPicture(sphere)` says whether the middle of a drawing is inside the camera's picture.
	template <class InPicture, class Fn> void EndTick(const float camera[3], float keep, InPicture &&inPicture, Fn &&changed)
	{
		Remove([&](Caster &c) {
			if (c.seen) { c.seen = false; return false; }
			const float dx = c.draw.sphere[0] - camera[0], dy = c.draw.sphere[1] - camera[1], dz = c.draw.sphere[2] - camera[2];
			const float far_ = keep + c.draw.sphere[3];
			if (dx * dx + dy * dy + dz * dz > far_ * far_) return true;
			if (!inPicture(c.draw.sphere)) { c.missed = 0; return false; }
			if (++c.missed < kGoneAfter) return false;
			changed(c.draw.sphere);
			return true;
		});
	}

private:
	static constexpr uint32_t kTable = 32768u, kNone = 0xFFFFFFFFu;
	static uint32_t Hash(const SunDraw &d)
	{
		uint32_t h = d.indexStart * 0x9E3779B1u ^ d.baseVertex;
		for (int i = 0; i < 3; ++i) {
			uint32_t v; std::memcpy(&v, &d.row[i][3], 4);
			h = (h ^ v) * 0x85EBCA6Bu; h ^= h >> 15;
		}
		return h;
	}
	template <class Fn> void Remove(Fn &&gone)
	{
		size_t to = 0;
		for (size_t i = 0; i < m_all.size(); ++i) {
			if (gone(m_all[i])) continue;
			if (to != i) m_all[to] = m_all[i];
			++to;
		}
		if (to == m_all.size()) return;
		m_all.resize(to);
		m_table.assign(kTable, kNone);
		for (uint32_t i = 0; i < to; ++i) {
			uint32_t at = Hash(m_all[i].draw) & (kTable - 1u);
			while (m_table[at] != kNone) at = (at + 1u) & (kTable - 1u);
			m_table[at] = i;
		}
	}

	std::vector<Caster>   m_all;
	std::vector<uint32_t> m_table;
};

// [RenderThread] Which vertices belong to which model. A new model may take the place of one whose drawings are still kept.
class SunVertexMap {
public:
	// Adds the bases of the models that lost their vertices.
	void Upload(uint32_t base, uint32_t count, std::vector<uint32_t> &lost)
	{
		if (!count) return;
		size_t lo = 0, hi = m_used.size();
		while (lo < hi) {
			const size_t mid = (lo + hi) / 2;
			if (m_used[mid].base + m_used[mid].count <= base) lo = mid + 1; else hi = mid;
		}
		size_t end = lo;
		while (end < m_used.size() && m_used[end].base < base + count) {
			// The same model with new colours keeps its place.
			if (m_used[end].base != base || m_used[end].count != count) lost.push_back(m_used[end].base);
			++end;
		}
		const size_t old = m_used.size();
		if (end == lo) {
			m_used.resize(old + 1);
			std::memmove(m_used.data() + lo + 1, m_used.data() + lo, (old - lo) * sizeof(Used));
		} else if (end > lo + 1) {
			std::memmove(m_used.data() + lo + 1, m_used.data() + end, (old - end) * sizeof(Used));
			m_used.resize(old - (end - lo - 1));
		}
		m_used[lo] = { base, count };
	}
	void Clear() { m_used.clear(); }
	size_t Size() const { return m_used.size(); }

private:
	struct Used { uint32_t base, count; };
	std::vector<Used> m_used; // sorted, never overlapping
};

} // namespace mc::gfx
