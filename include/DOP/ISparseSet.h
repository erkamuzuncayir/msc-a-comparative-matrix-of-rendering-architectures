#pragma once

#ifdef DP_DOP_CPU

#include "Common/Common.h"
#include "DOP/EntityHandle.h"
#include <cstdint>

namespace DP::ECS {
/**
 * @struct ISparseSet
 * @brief Type-erased interface for ECS sparse set component storage containers.
 */
struct ISparseSet {
	ISparseSet()																   = default;
	virtual ~ISparseSet()														   = default;

	ISparseSet(const ISparseSet &)				  = delete;
	ISparseSet &operator=(const ISparseSet &)	  = delete;
	ISparseSet(ISparseSet &&) noexcept			  = default;
	ISparseSet &operator=(ISparseSet &&) noexcept = default;

	virtual ErrorCode			   Initialize(uint32_t maxCount)					   = 0;
	virtual ErrorCode			   Shutdown()										   = 0;
	virtual EntityHandle		   Add(EntityHandle entity, const void *componentData) = 0;
	virtual void				   Remove(EntityHandle entity)						   = 0;
	[[nodiscard]] virtual bool	   Has(EntityHandle entity) const					   = 0;
	[[nodiscard]] virtual uint32_t GetCount() const									   = 0;
	virtual void				   Clear()											   = 0;
};
} // namespace DP::ECS
#endif