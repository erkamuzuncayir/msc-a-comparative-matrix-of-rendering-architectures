#pragma once
#ifdef DP_DOP_CPU
#include "Graphics/Types.h"
#include "DOP/Types.h"

#include <cstdint>
#include <glm/glm.hpp>

namespace DP::DOP {
/**
 * @struct Transform
 * @brief Spatial transform component storing position, rotation, scale, and flat hierarchy parent index.
 */
struct Transform {
	glm::vec3 position {0.0F};
	glm::vec3 rotation {0.0F};
	glm::vec3 scale {1.0F};
	glm::mat4 localMatrix {1.0F};
	glm::mat4 worldMatrix {1.0F};
	uint32_t  parentIndex {UINT32_MAX}; // Index to parent transform in hierarchy
};

/**
 * @struct WaveAnim
 * @brief Procedural oscillation animation state component.
 */
struct WaveAnim {
	glm::vec3 basePosition {0.0F};
	uint32_t  waveIndex {0};
	float	  wavePhase {0.0F};
	float	  timeElapsed {0.0F};
};

/**
 * @struct Renderable
 * @brief Component binding mesh geometry and material metadata for GPU drawing.
 */
struct Renderable {
	Graphics::Mesh mesh {};
	Material	   material {};
};

/**
 * @struct LitMaterialProperty
 * @brief Diffuse and specular lighting properties for lit shading in the DOP pipeline.
 */
struct LitMaterialProperty {
	glm::vec4 diffuseColor {1.0F};
	glm::vec4 specularColor {1.0F};
	glm::vec2 tiling {1.0F, 1.0F};
	glm::vec2 offset {0.0F, 0.0F};
};

/**
 * @struct UnlitMaterialProperty
 * @brief Flat color and UV transform properties for unlit shading in the DOP pipeline.
 */
struct UnlitMaterialProperty {
	glm::vec4 color {1.0F};
	glm::vec2 tiling {1.0F, 1.0F};
	glm::vec2 offset {0.0F, 0.0F};
};
} // namespace DP::DOP
#endif // DP_DOP_CPU
