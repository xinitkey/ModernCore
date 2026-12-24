// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "tick_average.h"

#include <windows.h>

namespace mc::sim {

namespace {

struct GtaPool {
	void        *objects;
	signed char *flags;
	int          size;
};

int ReadPool(uintptr_t pointerAddr)
{
	__try {
		const auto *pool = *reinterpret_cast<const GtaPool *const *>(pointerAddr);
		if (!pool || !pool->flags || pool->size <= 0 || pool->size > 1000000) return -1;
		return CountPoolUsed(pool->flags, pool->size);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

} // namespace

PoolUsage ReadPoolUsage()
{
	PoolUsage u;
	u.peds      = ReadPool(0x00B74490u); // CPools::ms_pPedPool
	u.vehicles  = ReadPool(0x00B74494u); // CPools::ms_pVehiclePool
	u.buildings = ReadPool(0x00B74498u); // CPools::ms_pBuildingPool
	u.objects   = ReadPool(0x00B7449Cu); // CPools::ms_pObjectPool
	return u;
}

} // namespace mc::sim
