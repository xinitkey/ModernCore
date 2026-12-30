// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <vector>

namespace mc::gfx {

// One vertex element of an input layout, as given to CreateInputLayout.
struct PipelineElement {
	char     semantic[16];
	uint16_t format;
	uint16_t offset; // 0xFFFF = after the previous one
	uint8_t  index;
	uint8_t  slot;
	uint8_t  perInstance;
	uint8_t  stepRate;
};
static_assert(sizeof(PipelineElement) == 24u);

struct PipelineBlendTarget {
	uint8_t enable, src, dst, op, srcAlpha, dstAlpha, opAlpha, writeMask;
};
static_assert(sizeof(PipelineBlendTarget) == 8u);

enum class PipelineKind : uint8_t { Draw = 0, Compute = 1 };

// Everything a graphics card's program depends on besides the shaders' own bytes. The shaders are named, not
// hashed by content: a new version of the mod gives the same name to a changed shader, so what was learned
// with the old version is still of use.
struct PipelineKey {
	static constexpr uint32_t kMaxElements = 16u, kMaxColors = 8u;

	uint64_t            vertexShader; // the compute shader for PipelineKind::Compute
	uint64_t            pixelShader;  // 0 = none
	uint32_t            sampleMask;
	uint16_t            depthFormat;  // 0 = none
	uint16_t            colorFormat[kMaxColors];
	uint8_t             kind;
	uint8_t             topology;     // 1 points, 2 lines, 3 triangles
	uint8_t             samples;
	uint8_t             colors;
	uint8_t             elements;
	uint8_t             alphaToCoverage;
	uint8_t             independentBlend;
	uint8_t             reserved[11]; // no padding anywhere: keys are compared and hashed as bytes
	PipelineBlendTarget blend[kMaxColors];
	PipelineElement     element[kMaxElements];

	bool operator==(const PipelineKey &o) const { return memcmp(this, &o, sizeof(*this)) == 0; }
};
static_assert(sizeof(PipelineKey) == 504u, "written to disk as it is");

inline uint64_t PipelineHash(const void *data, size_t size, uint64_t seed = 14695981039346656037ull)
{
	const auto *p = static_cast<const uint8_t *>(data);
	uint64_t h = seed;
	for (size_t i = 0u; i < size; ++i) h = (h ^ p[i]) * 1099511628211ull;
	return h;
}

// Names never are 0: that means "no shader".
inline uint64_t BuiltInShaderName(const char *entry, const char *profile)
{
	const uint64_t h = PipelineHash(profile, strlen(profile) + 1u, PipelineHash(entry, strlen(entry) + 1u));
	return h ? h : 1u;
}

inline uint64_t GameShaderName(uint64_t bytecodeHash, bool pixel, bool alphaTest)
{
	const uint64_t parts[2] = { bytecodeHash, (pixel ? 2u : 1u) | (alphaTest ? 4u : 0u) };
	const uint64_t h = PipelineHash(parts, sizeof(parts));
	return h ? h : 1u;
}

// 0 = a kind of primitive that is not remembered (patches).
inline uint8_t PipelineTopologyClass(uint32_t d3dTopology)
{
	switch (d3dTopology) {
	case 1u: return 1u;
	case 2u: case 3u: case 10u: case 11u: return 2u;
	case 4u: case 5u: case 12u: case 13u: return 3u;
	default: return 0u;
	}
}

inline bool IsPlausiblePipelineKey(const PipelineKey &k)
{
	if (k.vertexShader == 0u) return false;
	if (k.kind == static_cast<uint8_t>(PipelineKind::Compute)) return true;
	if (k.kind != static_cast<uint8_t>(PipelineKind::Draw)) return false;
	if (k.topology < 1u || k.topology > 3u || k.colors > PipelineKey::kMaxColors || k.elements > PipelineKey::kMaxElements) return false;
	if (k.samples != 1u && k.samples != 2u && k.samples != 4u && k.samples != 8u) return false;
	if (k.colors == 0u && k.depthFormat == 0u) return false;
	for (uint32_t i = 0u; i < k.elements; ++i)
		if (k.element[i].semantic[0] == '\0' || k.element[i].semantic[sizeof(k.element[i].semantic) - 1u] != '\0') return false;
	return true;
}

// The combinations of shaders and states met in the game, kept from one start to the next.
class PipelineList {
public:
	static constexpr uint32_t kMagic = 0x4C50434Du, kVersion = 1u, kMaxKeys = 1024u, kForgetAfter = 30u;

	struct Entry {
		PipelineKey key;
		uint32_t    lastSeen; // number of the start in which the game last used it
		uint32_t    flags;    // kBroken: the game went down while it was being prepared
	};
	static_assert(sizeof(Entry) == 512u);
	static constexpr uint32_t kBroken = 1u;

	uint32_t Session() const { return m_session; }
	const std::vector<Entry> &Entries() const { return m_entries; }

	// True when the list changed and is worth writing.
	bool Seen(const PipelineKey &key)
	{
		if (!IsPlausiblePipelineKey(key)) return false;
		for (auto &e : m_entries) {
			if (!(e.key == key)) continue;
			const bool first = e.lastSeen != m_session;
			e.lastSeen = m_session;
			return first;
		}
		if (m_entries.size() >= kMaxKeys && !DropOldest()) return false;
		m_entries.push_back(Entry{ key, m_session, 0u });
		return true;
	}

	bool MarkBroken(uint64_t keyHash)
	{
		for (auto &e : m_entries) {
			if (PipelineHash(&e.key, sizeof(e.key)) != keyHash) continue;
			e.flags |= kBroken;
			return true;
		}
		return false;
	}

	std::vector<uint8_t> Write() const
	{
		uint32_t kept = 0u;
		for (const auto &e : m_entries) kept += Keeps(e) ? 1u : 0u;
		std::vector<uint8_t> out(sizeof(Header) + kept * sizeof(Entry));
		size_t at = sizeof(Header);
		for (const auto &e : m_entries) {
			if (!Keeps(e)) continue;
			memcpy(out.data() + at, &e, sizeof(e));
			at += sizeof(e);
		}
		const Header h{ kMagic, kVersion, m_session, kept, PipelineHash(out.data() + sizeof(Header), at - sizeof(Header)) };
		memcpy(out.data(), &h, sizeof(h));
		return out;
	}

	// Begins the next session, with an empty list if the file is not whole.
	void Read(const uint8_t *data, size_t size)
	{
		m_entries.clear();
		m_session = 1u;
		Header h{};
		if (!data || size < sizeof(h)) return;
		memcpy(&h, data, sizeof(h));
		if (h.magic != kMagic || h.version != kVersion || h.count > kMaxKeys || size != sizeof(h) + h.count * sizeof(Entry) ||
		    PipelineHash(data + sizeof(h), size - sizeof(h)) != h.check)
			return;
		m_session = h.session + 1u;
		m_entries.reserve(h.count);
		for (uint32_t i = 0u; i < h.count; ++i) {
			Entry e{};
			memcpy(&e, data + sizeof(h) + i * sizeof(e), sizeof(e));
			if (IsPlausiblePipelineKey(e.key)) m_entries.push_back(e);
		}
	}

private:
	struct Header {
		uint32_t magic, version, session, count;
		uint64_t check;
	};
	static_assert(sizeof(Header) == 24u);

	bool Keeps(const Entry &e) const { return m_session - e.lastSeen <= kForgetAfter; }

	bool DropOldest()
	{
		size_t oldest = m_entries.size();
		for (size_t i = 0u; i < m_entries.size(); ++i)
			if (m_entries[i].lastSeen != m_session && (oldest == m_entries.size() || m_entries[i].lastSeen < m_entries[oldest].lastSeen)) oldest = i;
		if (oldest == m_entries.size()) return false;
		m_entries.erase(m_entries.begin() + static_cast<ptrdiff_t>(oldest));
		return true;
	}

	std::vector<Entry> m_entries;
	uint32_t           m_session = 1u;
};

} // namespace mc::gfx
