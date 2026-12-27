#pragma once

#ifdef DP_DOP_CPU
#include <cstdint>

namespace DP::ECS {
/**
 * @struct EntityHandle
 * @brief 32-bit generational index handle (24-bit index, 8-bit generation) for ECS entities.
 */
struct EntityHandle {
	union {
		struct {
			uint32_t index : 24;
			uint32_t generation : 8;
		};
		uint32_t id;
	};

	[[nodiscard]] bool operator==(const EntityHandle &other) const { return id == other.id; }
	[[nodiscard]] bool operator!=(const EntityHandle &other) const { return id != other.id; }
};
} // namespace DP::ECS
#endif
