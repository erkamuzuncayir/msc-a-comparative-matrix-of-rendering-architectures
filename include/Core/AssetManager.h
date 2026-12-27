#pragma once

#include "Graphics/Types.h"
#include "RHI/Vertex.h"
#include "RHI/VulkanRHI.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace DP::Core {

/// @brief Material definition containing diffuse color and associated texture handles.
struct LoadedMaterial {
	glm::vec4				   diffuseColor {1.0F, 1.0F, 1.0F, 1.0F};
	Graphics::TextureRHIHandle albedoRHIHandle {};
	Graphics::TextureRHIHandle normalRHIHandle {};
};

/// @brief Geometry chunk associated with a specific loaded material.
struct LoadedSubMesh {
	Graphics::Mesh mesh {};
	LoadedMaterial material {};
};

/// @brief Paired albedo and normal textures with their bindless descriptor indices.
struct TexturePair {
	Graphics::TextureRHIHandle albedo {};
	Graphics::TextureRHIHandle normal {};
	uint32_t				   albedoBindlessIndex {0};
	uint32_t				   normalBindlessIndex {0};
};

/// @brief Reusable model prototype containing geometry, vertical bounds, and valid material pool indices.
struct ModelArchetype {
	Graphics::Mesh		  mesh {};
	float				  baseY {0.0f};
	float				  minY {0.0f};
	float				  maxY {0.0f};
	std::vector<uint32_t> materialIndices {}; // Valid material indices in its tier pool
};

/// @brief Central asset manager responsible for loading, caching, and managing GPU resources and model archetypes.
class AssetManager {
public:
	/// @brief Initializes asset manager with a pointer to the active Vulkan RHI.
	/// @param vulkanRHI Active Vulkan RHI instance.
	ErrorCode Initialize(RHI::VulkanRHI *vulkanRHI);

	/// @brief Releases cached resources and resets archetype lists.
	void	  Shutdown();

	/// @brief Loads a 2D texture from disk with automatic fallback on failure.
	/// @param path Filesystem path to image file.
	/// @param fallbackColor Solid RGBA color to use if loading fails.
	/// @return GPU texture handle.
	Graphics::TextureRHIHandle
	LoadTexture(const std::filesystem::path &path, const std::array<uint8_t, 4> &fallbackColor = {255, 255, 255, 255});

	/// @brief Loads a compiled SPIR-V shader binary into a Vulkan shader module.
	/// @param path Filesystem path to .spv binary.
	/// @return GPU shader handle.
	Graphics::ShaderRHIHandle LoadShader(const std::filesystem::path &path) const;

	/// @brief Computes tangent vectors and creates host-visible vertex/index GPU buffers.
	/// @param vertices Vertex array to upload.
	/// @param indices Index array to upload.
	/// @return Created Mesh struct.
	Graphics::Mesh CreateMesh(std::vector<RHI::Vertex> vertices, const std::vector<uint32_t> &indices) const;

	/// @brief Loads an OBJ file geometry without material definitions.
	/// @param path Path to .obj file.
	/// @return Created Mesh struct.
	Graphics::Mesh LoadMesh(const std::filesystem::path &path) const;

	/// @brief Loads an OBJ model and partitions geometry into distinct submeshes by material.
	/// @param path Path to .obj file.
	/// @return Vector of loaded submeshes with their material properties.
	std::vector<LoadedSubMesh> LoadModelWithMaterials(const std::filesystem::path &path);

	/// @brief Preloads all model archetypes and generated material pools for benchmark execution.
	void LoadBenchmarkAssets(
		RHI::VulkanRHI &rhi, uint32_t lowMatCount = 512, uint32_t midMatCount = 256, uint32_t highMatCount = 256
	);

	[[nodiscard]] const std::vector<ModelArchetype> &GetLowPolyArchetypes() const { return m_lowPolyArchetypes; }
	[[nodiscard]] const std::vector<ModelArchetype> &GetMidPolyArchetypes() const { return m_midPolyArchetypes; }
	[[nodiscard]] const std::vector<ModelArchetype> &GetHighPolyArchetypes() const { return m_highPolyArchetypes; }
	[[nodiscard]] const std::vector<ModelArchetype> &GetAllArchetypes() const { return m_allArchetypes; }

	[[nodiscard]] const std::vector<TexturePair> &GetLowPolyTexturePairs() const { return m_lowPolyTexturePairs; }
	[[nodiscard]] const std::vector<TexturePair> &GetMidPolyTexturePairs() const { return m_midPolyTexturePairs; }
	[[nodiscard]] const std::vector<TexturePair> &GetHighPolyTexturePairs() const { return m_highPolyTexturePairs; }

	[[nodiscard]] const ModelArchetype &GetArchetypeForMesh(const Graphics::Mesh &mesh) const;
	[[nodiscard]] uint32_t				GetRandomMaterialIndex(const ModelArchetype &arch) const;
	[[nodiscard]] uint32_t				GetAlbedoBindlessIndex(Graphics::TextureRHIHandle handle) const;
	[[nodiscard]] uint32_t				GetNormalBindlessIndex(Graphics::TextureRHIHandle handle) const;

private:
	RHI::VulkanRHI															   *ref_vulkanRHI {nullptr};
	std::unordered_map<std::string, Graphics::TextureRHIHandle> m_textureCache;

	std::vector<ModelArchetype> m_lowPolyArchetypes;
	std::vector<ModelArchetype> m_midPolyArchetypes;
	std::vector<ModelArchetype> m_highPolyArchetypes;
	std::vector<ModelArchetype> m_allArchetypes;

	std::vector<TexturePair> m_lowPolyTexturePairs;
	std::vector<TexturePair> m_midPolyTexturePairs;
	std::vector<TexturePair> m_highPolyTexturePairs;

	std::vector<Graphics::TextureRHIHandle> m_albedoPool;
	std::vector<Graphics::TextureRHIHandle> m_normalPool;
};
} // namespace DP::Core
