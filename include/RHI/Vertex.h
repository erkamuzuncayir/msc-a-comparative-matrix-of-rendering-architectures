#pragma once
#include <array>
#include <cstddef>
#include <glm/glm.hpp>
#include <vulkan/vulkan.h>

namespace DP::RHI {

/**
 * @brief Represents a standard 3D mesh vertex with 16-byte memory alignment.
 */
struct alignas(16) Vertex {
	glm::vec3 position {0.0F};
	glm::vec3 normal {0.0F};
	glm::vec3 tangent {0.0F};
	glm::vec2 texCoord {0.0F};
	float	  _padding {0.0F};

	/**
	 * @brief Returns the Vulkan vertex input binding description for Vertex.
	 */
	static VkVertexInputBindingDescription GetBindingDescription() {
		constexpr VkVertexInputBindingDescription bindingDescription {
			.binding   = 0,
			.stride	   = sizeof(Vertex),
			.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
		};
		return bindingDescription;
	}

	/**
	 * @brief Returns the Vulkan vertex attribute descriptions (position, normal, tangent, UV).
	 */
	static std::array<VkVertexInputAttributeDescription, 4> GetAttributeDescriptions() {
		constexpr VkVertexInputAttributeDescription positionDesc {
			.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, position)
		};

		constexpr VkVertexInputAttributeDescription normalDesc {
			.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, normal)
		};

		constexpr VkVertexInputAttributeDescription tangentDesc {
			.location = 2, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, tangent)
		};

		constexpr VkVertexInputAttributeDescription texCoordDesc {
			.location = 3, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(Vertex, texCoord)
		};

		constexpr std::array<VkVertexInputAttributeDescription, 4> attributeDescriptions {
			positionDesc, normalDesc, tangentDesc, texCoordDesc
		};
		return attributeDescriptions;
	}
};

static_assert(sizeof(Vertex) == 48, "Vertex struct size must be exactly 48 bytes (16-byte aligned)");
static_assert(alignof(Vertex) == 16, "Vertex struct alignment must be 16 bytes");
} // namespace DP::RHI
