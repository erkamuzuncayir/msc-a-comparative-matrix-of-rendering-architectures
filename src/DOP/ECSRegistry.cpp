#ifdef DP_DOP_CPU
#include "DOP/ECSRegistry.h"

namespace DP::DOP {
void ECSRegistry::Initialize(const uint32_t maxEntities) {
	transforms.Initialize(maxEntities);
	waveAnims.Initialize(maxEntities);
	renderables.Initialize(maxEntities);
	litMaterialProperties.Initialize(maxEntities);
	unlitMaterialProperties.Initialize(maxEntities);
}

ECS::EntityHandle ECSRegistry::CreateEntity() {
	// Recycle entity index from free list if available
	if (!m_freeEntities.empty()) {
		const ECS::EntityHandle handle = m_freeEntities.back();
		m_freeEntities.pop_back();
		return handle;
	}
	return ECS::EntityHandle {.index = m_nextEntityIndex++, .generation = 0};
}

void ECSRegistry::DestroyEntity(const ECS::EntityHandle entity) {
	// Remove all attached components
	if (transforms.Has(entity)) transforms.Remove(entity);
	if (waveAnims.Has(entity)) waveAnims.Remove(entity);
	if (renderables.Has(entity)) renderables.Remove(entity);
	if (litMaterialProperties.Has(entity)) litMaterialProperties.Remove(entity);
	if (unlitMaterialProperties.Has(entity)) unlitMaterialProperties.Remove(entity);

	// Recycle entity index with incremented generational counter
	ECS::EntityHandle recycledHandle = entity;
	recycledHandle.generation++;
	m_freeEntities.push_back(recycledHandle);
}

void ECSRegistry::Clear() {
	transforms.Clear();
	waveAnims.Clear();
	renderables.Clear();
	litMaterialProperties.Clear();
	unlitMaterialProperties.Clear();
	m_nextEntityIndex = 0;
	m_freeEntities.clear();
}
} // namespace DP::DOP
#endif
