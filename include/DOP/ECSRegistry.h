#pragma once
#ifdef DP_DOP_CPU

#include "DOP/Components.h"
#include "DOP/SparseSet.h"

#include <cstdint>
#include <vector>

namespace DP::DOP {
/**
 * @class ECSRegistry
 * @brief Central entity-component coordinator managing generational entity lifecycles and sparse-set pools.
 */
class ECSRegistry {
private:
	uint32_t					   m_nextEntityIndex {0};
	std::vector<ECS::EntityHandle> m_freeEntities {};

public:
	ECSRegistry() = default;

	ECSRegistry(const ECSRegistry &)				= delete;
	ECSRegistry &operator=(const ECSRegistry &)		= delete;
	ECSRegistry(ECSRegistry &&) noexcept			= default;
	ECSRegistry &operator=(ECSRegistry &&) noexcept = default;

	void							Initialize(uint32_t maxEntities);
	[[nodiscard]] ECS::EntityHandle CreateEntity();
	void							DestroyEntity(ECS::EntityHandle entity);
	void							Clear();

	ECS::SparseSet<Transform>			  transforms;
	ECS::SparseSet<Renderable>			  renderables;
	ECS::SparseSet<WaveAnim>			  waveAnims;
	ECS::SparseSet<LitMaterialProperty>	  litMaterialProperties;
	ECS::SparseSet<UnlitMaterialProperty> unlitMaterialProperties;
};
} // namespace DP::DOP
#endif // DP_DOP_CPU