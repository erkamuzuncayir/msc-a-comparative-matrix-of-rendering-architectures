#pragma once
#ifdef DP_DOP_CPU

#include "DOP/ECSRegistry.h"

#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

namespace DP::DOP::Systems {
/**
 * @brief Updates procedural sine/cosine wave positions for entities with WaveAnim components in dense memory order.
 */
inline void UpdateWaveAnimations(ECSRegistry &reg, const float dt) {
	std::vector<WaveAnim>				 &animData	   = reg.waveAnims.Data();
	const std::vector<ECS::EntityHandle> &animEntities = reg.waveAnims.PackedToEntity();

	for (size_t i = 0; i < animData.size(); i++) {
		WaveAnim			   &anim   = animData[i];
		const ECS::EntityHandle entity = animEntities[i];

		anim.timeElapsed += dt;
		const float moveX = std::sin(anim.timeElapsed * 2.0F + static_cast<float>(anim.waveIndex) * 0.1F) * 0.5F;
		const float moveY = std::cos(anim.timeElapsed * 3.0F + anim.wavePhase) * 1.5f;

		if (reg.transforms.Has(entity)) {
			auto &transform	   = reg.transforms.Get(entity);
			transform.position = anim.basePosition + glm::vec3(moveX, moveY, 0.0F);
		}
	}
}

/**
 * @brief Recomputes local and world transformation matrices in contiguous memory with flat parent index lookup.
 */
inline void UpdateTransforms(ECSRegistry &reg) {
	std::vector<Transform>		&transformData	= reg.transforms.Data();
	const std::vector<uint32_t> &entityToPacked = reg.transforms.EntityToPacked();

	for (size_t i = 0; i < transformData.size(); i++) {
		Transform &t = transformData[i];

		glm::mat4 local {1.0F};
		local		  = glm::translate(local, t.position);
		t.localMatrix = glm::scale(local, t.scale);

		// Flat hierarchy update via index lookup
		if (t.parentIndex != UINT32_MAX && t.parentIndex < entityToPacked.size()) {
			if (const uint32_t parentPacked = entityToPacked[t.parentIndex]; parentPacked != UINT32_MAX) {
				t.worldMatrix = transformData[parentPacked].worldMatrix * t.localMatrix;
				continue;
			}
		}
		t.worldMatrix = t.localMatrix;
	}
}
} // namespace DP::DOP::Systems
#endif // DP_DOP_CPU