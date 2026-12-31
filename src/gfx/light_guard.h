// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::gfx {

// [RenderThread] A fault inside the light leaves its functions half way. The thread then goes on with a new device, builds the
// light again and meets the same fault, or never comes back from it: a black picture instead of the game. So what was begun and
// not ended is remembered here, past the life of the device, and the game keeps its own light.
class LightGuard {
public:
	static constexpr unsigned kDrawFaults = 3u; // a driver may stumble once; shaders that cannot be built are not tried twice

	// Before the light. False = it has failed for good.
	bool Enter()
	{
		if (m_inside) m_faults += m_building ? kDrawFaults : 1u;
		m_inside = m_building = false;
		if (Broken()) return false;
		m_inside = true;
		return true;
	}
	void Building() { m_building = true; } // from here to Leave() shaders are built and drawn for the first time
	void Leave() { m_inside = m_building = false; }
	bool Broken() const { return m_faults >= kDrawFaults; }

private:
	unsigned m_faults = 0;
	bool m_inside = false, m_building = false;
};

} // namespace mc::gfx
