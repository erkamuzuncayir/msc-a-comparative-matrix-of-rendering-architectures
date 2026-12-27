#pragma once
#ifdef DP_DOP_CPU
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "Common/Common.h"
#include "DOP/ISparseSet.h"
#include "Utilities/Logger.h"

namespace DP::ECS {
/**
 * @class SparseSet
 * @brief Contiguous component pool with O(1) sparse-to-dense entity lookup.
 * @tparam T Component payload type stored contiguously in memory.
 */
template <typename T> class SparseSet : public ISparseSet {
public:
	SparseSet() = default;
	~SparseSet() override;

	SparseSet(const SparseSet &)				  = delete;
	SparseSet &operator=(const SparseSet &)		  = delete;
	SparseSet(SparseSet &&) noexcept			  = default;
	SparseSet &operator=(SparseSet &&) noexcept   = default;

	ErrorCode Initialize(uint32_t maxCount) override;
	ErrorCode Shutdown() override;

	EntityHandle Add(EntityHandle entity, const void *componentData) override;
	EntityHandle Add(EntityHandle entity, const T &componentData);
	void		 Emplace(const EntityHandle entity, const T &componentData) { Add(entity, componentData); }
	void		 EmplaceOrReplace(const EntityHandle entity, const T &componentData) {
		if (Has(entity)) {
			Get(entity) = componentData;
		} else {
			Add(entity, componentData);
		}
	}
	void Remove(EntityHandle entity) override;

	[[nodiscard]] bool Has(EntityHandle entity) const override;

	[[nodiscard]] T		  &Get(EntityHandle entity);
	[[nodiscard]] const T &Get(EntityHandle entity) const;
	void				   EnsureCapacity(uint32_t entityIndex);

	[[nodiscard]] std::vector<T>				  &Data() { return m_data; }
	[[nodiscard]] const std::vector<T>			  &Data() const { return m_data; }
	[[nodiscard]] std::vector<EntityHandle>		  &PackedToEntity() { return m_packedToEntity; }
	[[nodiscard]] std::vector<uint32_t>			  &EntityToPacked() { return m_entityToPacked; }
	[[nodiscard]] const std::vector<EntityHandle> &PackedToEntity() const { return m_packedToEntity; }
	[[nodiscard]] uint32_t						   GetCount() const override { return static_cast<uint32_t>(m_data.size()); }
	[[nodiscard]] size_t						   Size() const { return m_data.size(); }
	[[nodiscard]] EntityHandle					   GetEntity(size_t index) const { return m_packedToEntity[index]; }
	void										   Clear() override;

private:
	std::vector<T>			  m_data {};
	std::vector<EntityHandle> m_packedToEntity {};
	std::vector<uint32_t>	  m_entityToPacked {};
};

template <typename T> SparseSet<T>::~SparseSet() { SparseSet::Shutdown(); }

template <typename T> ErrorCode SparseSet<T>::Initialize(uint32_t maxCount) {
	m_data.reserve(maxCount);
	m_packedToEntity.reserve(maxCount);
	m_entityToPacked.assign(maxCount, UINT32_MAX);

	return ErrorCode::kOk;
}

template <typename T> ErrorCode SparseSet<T>::Shutdown() {
	m_data.clear();
	m_packedToEntity.clear();
	m_entityToPacked.clear();

	return ErrorCode::kOk;
}

template <typename T> void SparseSet<T>::EnsureCapacity(const uint32_t entityIndex) {
	if (entityIndex >= m_entityToPacked.size()) {
		m_entityToPacked.resize(
			std::max(static_cast<size_t>(entityIndex + 1), m_entityToPacked.size() * 2), UINT32_MAX
		);
	}
}

template <typename T> EntityHandle SparseSet<T>::Add(const EntityHandle entity, const void *componentData) {
	EnsureCapacity(entity.index);
	if (m_entityToPacked[entity.index] != UINT32_MAX) DP_LOG_FATAL("Entity already has this component.");

	const uint32_t packedIndex = static_cast<uint32_t>(m_data.size());
	m_data.push_back(*static_cast<const T *>(componentData));
	m_packedToEntity.push_back(entity);
	m_entityToPacked[entity.index] = packedIndex;
	return entity;
}

template <typename T> EntityHandle SparseSet<T>::Add(const EntityHandle entity, const T &componentData) {
	return Add(entity, static_cast<const void *>(&componentData));
}

template <typename T> void SparseSet<T>::Remove(const EntityHandle entity) {
	if (!Has(entity)) DP_LOG_FATAL("Entity does not exist or generation mismatch.");

	uint32_t		   packed	  = m_entityToPacked[entity.index];
	uint32_t		   lastPacked = static_cast<uint32_t>(m_data.size() - 1);
	const EntityHandle lastEntity = m_packedToEntity[lastPacked];

	if (packed != lastPacked) {
		m_data[packed]					   = std::move(m_data[lastPacked]);
		m_packedToEntity[packed]		   = lastEntity;
		m_entityToPacked[lastEntity.index] = packed;
	}

	m_data.pop_back();
	m_packedToEntity.pop_back();

	m_entityToPacked[entity.index] = UINT32_MAX;
}

template <typename T> bool SparseSet<T>::Has(const EntityHandle entity) const {
	if (entity.index >= m_entityToPacked.size()) return false;

	const uint32_t packed = m_entityToPacked[entity.index];
	if (packed == UINT32_MAX) return false;

	return m_packedToEntity[packed] == entity;
}

template <typename T> T &SparseSet<T>::Get(EntityHandle entity) {
	if (!Has(entity)) DP_LOG_FATAL("Component does not exist or stale handle detected!");

	uint32_t packed = m_entityToPacked[entity.index];
	return m_data[packed];
}

template <typename T> const T &SparseSet<T>::Get(const EntityHandle entity) const {
	if (!Has(entity)) DP_LOG_FATAL("Component does not exist or stale handle detected!");

	uint32_t packed = m_entityToPacked[entity.index];
	return m_data[packed];
}

template <typename T> void SparseSet<T>::Clear() {
	m_data.clear();
	m_packedToEntity.clear();
	std::fill(m_entityToPacked.begin(), m_entityToPacked.end(), UINT32_MAX);
}
} // namespace DP::ECS
#endif
