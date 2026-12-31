// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace mc::retained {

struct ParticleRec {
	float   pos[3]     = {};
	float   predPos[3] = {};
	float   vel[3]     = {};
	float   sizeSq     = 0.0f;
	int32_t nextPred   = -1;
	int32_t nextPos    = -1;
};

// The particles of the previous tick. For one of this tick it finds the one whose predicted place is the nearest, at
// most 60 cm away, and of about the same size. The found one is taken out.
// The game draws its particles in the same order every tick, so the one after the last match is nearly always the right
// one. How far away it is tells how far to look for a nearer one, and in a cloud of smoke that spares comparing every
// particle with all others: 5 % of the game's thread before.
class ParticleGrid {
public:
	static constexpr float kPredictionRadius = 0.6f;
	static constexpr float kStaticRadius     = 0.01f;

	struct Match {
		int32_t index     = -1;
		bool    wasStatic = false; // one of the size was within 1 cm of here
	};

	uint32_t compared = 0u; // for the test

	ParticleGrid() { Clear(); }

	void Clear()
	{
		memset(m_pred, 0xFF, sizeof(m_pred));
		memset(m_pos, 0xFF, sizeof(m_pos));
		m_recs  = nullptr;
		m_count = m_guess = 0u;
	}

	void Build(ParticleRec *recs, uint32_t count)
	{
		Clear();
		m_recs  = recs;
		m_count = count;
		for (uint32_t i = 0u; i < count; ++i) {
			ParticleRec &p = recs[i];
			for (int k = 0; k < 3; ++k) p.predPos[k] = p.pos[k] + p.vel[k];
			int32_t &pred = m_pred[Bucket(Cell(p.predPos[0], kPredScale), Cell(p.predPos[1], kPredScale), Cell(p.predPos[2], kPredScale))];
			int32_t &pos  = m_pos[Bucket(Cell(p.pos[0], kPosScale), Cell(p.pos[1], kPosScale), Cell(p.pos[2], kPosScale))];
			p.nextPred = pred;
			p.nextPos  = pos;
			pred = pos = static_cast<int32_t>(i);
		}
	}

	Match Take(const float c[3], float sizeSq)
	{
		Match match;
		if (m_count == 0u) return match;
		match.wasStatic = WasStatic(c, sizeSq);

		float bestD2 = kPredictionRadius * kPredictionRadius;
		for (uint32_t i = m_guess; i < m_guess + 4u && i < m_count; ++i) {
			if (!SameSize(m_recs[i], sizeSq)) continue;
			const float d2 = DistanceSq(c, m_recs[i].predPos);
			++compared;
			if (d2 < bestD2) bestD2 = nextafterf(d2, 1.0f); // it is still to be found itself, so that equal ones keep their order
		}

		int32_t *bestLink = nullptr;
		int32_t  lo[3], hi[3];
		Around(c, sqrtf(bestD2), kPredScale, lo, hi);
		for (int32_t gz = lo[2]; gz <= hi[2]; ++gz) {
			for (int32_t gy = lo[1]; gy <= hi[1]; ++gy) {
				for (int32_t gx = lo[0]; gx <= hi[0]; ++gx) {
					for (int32_t *link = &m_pred[Bucket(gx, gy, gz)]; *link >= 0; link = &m_recs[*link].nextPred) {
						++compared;
						if (!SameSize(m_recs[*link], sizeSq)) continue;
						const float d2 = DistanceSq(c, m_recs[*link].predPos);
						if (d2 < bestD2) { bestD2 = d2; bestLink = link; }
					}
				}
			}
		}
		if (!bestLink) return match;
		match.index = *bestLink;
		ParticleRec &taken = m_recs[match.index];
		*bestLink    = taken.nextPred;
		taken.sizeSq = kTaken;
		m_guess      = static_cast<uint32_t>(match.index) + 1u;
		return match;
	}

	bool Empty() const
	{
		for (const int32_t head : m_pred)
			if (head >= 0) return false;
		return true;
	}

private:
	static constexpr uint32_t kBuckets   = 512u;
	static constexpr float    kPredScale = 1.6f; // cells of 62.5 cm, at most three of them in a row
	static constexpr float    kPosScale  = 4.0f;
	static constexpr float    kTaken     = -1.0f;

	static int32_t  Cell(float v, float scale) { return static_cast<int32_t>(floorf(v * scale)); }
	static uint32_t Bucket(int32_t gx, int32_t gy, int32_t gz)
	{
		return (static_cast<uint32_t>(gx) * 73856093u ^ static_cast<uint32_t>(gy) * 19349663u ^
		        static_cast<uint32_t>(gz) * 83492791u) & (kBuckets - 1u);
	}
	static bool  SameSize(const ParticleRec &p, float sizeSq) { return sizeSq >= p.sizeSq * 0.5f && sizeSq <= p.sizeSq * 2.0f; }
	static float DistanceSq(const float a[3], const float b[3])
	{
		const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
		return x * x + y * y + z * z;
	}

	// The cells a ball touches. Far from the middle of the map a float has steps of a millimeter.
	static void Around(const float c[3], float radius, float scale, int32_t lo[3], int32_t hi[3])
	{
		for (int k = 0; k < 3; ++k) {
			const float reach = radius * 1.001f + 1e-4f + fabsf(c[k]) * 2.5e-7f;
			lo[k] = Cell(c[k] - reach, scale);
			hi[k] = Cell(c[k] + reach, scale);
		}
	}

	bool WasStatic(const float c[3], float sizeSq)
	{
		int32_t lo[3], hi[3];
		Around(c, kStaticRadius, kPosScale, lo, hi);
		for (int32_t gz = lo[2]; gz <= hi[2]; ++gz) {
			for (int32_t gy = lo[1]; gy <= hi[1]; ++gy) {
				for (int32_t gx = lo[0]; gx <= hi[0]; ++gx) {
					for (int32_t *link = &m_pos[Bucket(gx, gy, gz)]; *link >= 0;) {
						ParticleRec &p = m_recs[*link];
						++compared;
						if (p.sizeSq == kTaken) { // taken by its prediction, leaves this chain now
							*link = p.nextPos;
							continue;
						}
						if (SameSize(p, sizeSq) && DistanceSq(c, p.pos) <= kStaticRadius * kStaticRadius) return true;
						link = &p.nextPos;
					}
				}
			}
		}
		return false;
	}

	int32_t      m_pred[kBuckets];
	int32_t      m_pos[kBuckets];
	ParticleRec *m_recs  = nullptr;
	uint32_t     m_count = 0u;
	uint32_t     m_guess = 0u;
};

} // namespace mc::retained
