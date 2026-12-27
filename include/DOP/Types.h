#pragma once

#ifdef DP_DOP_CPU

#include "Graphics/Types.h"
#include "RHI/Types.h"
#include <cstdint>

namespace DP::DOP {
/**
 * @struct Material
 * @brief Plain-Old-Data representation of a material resource in the Data-Oriented model.
 */
struct Material {
	uint32_t					materialIndex {0};
	Graphics::MaterialRHIHandle materialRhiHandle {};
	Graphics::BufferRHIHandle	materialUBOHandle {};

	Graphics::ShaderRHIHandle vertexShader {};
	Graphics::ShaderRHIHandle fragmentShader {};

	Graphics::TextureRHIHandle albedoRHIHandle {};
	Graphics::TextureRHIHandle normalRHIHandle {};

	uint32_t albedoBindlessIndex {0};
	uint32_t normalBindlessIndex {0};
};
} // namespace DP::DOP
#endif