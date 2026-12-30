// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#include <string.h>
#include <windows.h>

namespace mc::gfx {

// A copy of one object's method table in which some methods are replaced. Only the object it is placed on is
// affected; the library's own table, shared by all objects of the class, stays as it is.
class MethodTable {
public:
	static constexpr uint32_t kBefore = 4u; // type information stands before the first method
	static constexpr uint32_t kAfter  = 512u;

	// False if the table is shorter than `needed` methods. Does nothing when this class was copied before.
	bool CopyFrom(void *object, uint32_t needed)
	{
		void **const table = *static_cast<void ***>(object);
		if (table == Methods() || table == m_original) return m_original != nullptr;
		MEMORY_BASIC_INFORMATION info{};
		if (!VirtualQuery(table, &info, sizeof(info))) return false;
		const uintptr_t from = reinterpret_cast<uintptr_t>(info.BaseAddress), at = reinterpret_cast<uintptr_t>(table);
		const size_t before = (at - from) / sizeof(void *), after = (from + info.RegionSize - at) / sizeof(void *);
		if (after < needed) return false;
		const size_t head = before < kBefore ? before : kBefore, tail = after < kAfter ? after : kAfter;
		memset(m_slots, 0, sizeof(m_slots));
		memcpy(Methods() - head, table - head, (head + tail) * sizeof(void *));
		m_original = table;
		return true;
	}

	void Replace(uint32_t index, void *method) { Methods()[index] = method; }
	void *Original(uint32_t index) const { return m_original[index]; }
	void *const *TableOf(void *object) // the library's own one, also while the copy is in place
	{
		void **const table = *static_cast<void ***>(object);
		return table == Methods() ? m_original : table;
	}

	void PlaceOn(void *object) { InterlockedExchangePointer(static_cast<void **>(object), Methods()); }
	void RemoveFrom(void *object)
	{
		if (*static_cast<void ***>(object) == Methods()) InterlockedExchangePointer(static_cast<void **>(object), m_original);
	}

private:
	void **Methods() { return m_slots + kBefore; }

	void  *m_slots[kBefore + kAfter]{};
	void **m_original = nullptr;
};

} // namespace mc::gfx
