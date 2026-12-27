#include "Core/AssetManager.h"

#include "Common/Random.h"
#include "Utilities/IOUtilities.h"
#include "Utilities/Logger.h"
#include "stb_image.h"
#include "tiny_obj_loader.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace {
// Fallback textures & colors
constexpr const char			*kFallbackAlbedoTexturePath = "assets/textures/dummy_fallback_albedo.png";
constexpr std::array<uint8_t, 4> kFallbackAlbedoColor		= {255, 255, 255, 255};
constexpr const char			*kFallbackNormalTexturePath = "assets/textures/dummy_fallback_normal.png";
constexpr std::array<uint8_t, 4> kFallbackNormalColor		= {128, 128, 255, 255};

// Model paths
constexpr std::array kHighPolyModelPaths = {"assets/models/high-poly/dragon.obj", "assets/models/high-poly/buddha.obj"};
constexpr const char *kMidPolyModelPath	 = "assets/models/mid-poly/monkey.obj";

constexpr std::array kLowPolyModelPaths {
	"assets/models/low-poly/character-a.obj", "assets/models/low-poly/character-b.obj",
	"assets/models/low-poly/character-c.obj", "assets/models/low-poly/character-d.obj",
	"assets/models/low-poly/character-e.obj", "assets/models/low-poly/character-f.obj",
	"assets/models/low-poly/character-g.obj", "assets/models/low-poly/character-h.obj",
	"assets/models/low-poly/character-i.obj", "assets/models/low-poly/character-j.obj",
	"assets/models/low-poly/character-k.obj", "assets/models/low-poly/character-l.obj",
	"assets/models/low-poly/character-m.obj", "assets/models/low-poly/character-n.obj",
	"assets/models/low-poly/character-o.obj", "assets/models/low-poly/character-p.obj",
	"assets/models/low-poly/character-q.obj", "assets/models/low-poly/character-r.obj",
};

// Texture sets for mid-poly & high-poly
constexpr std::array kHighPolyTexturePairs = {
	std::pair {
		"assets/models/high-poly/textures/dragon-scales_albedo.png",
		"assets/models/high-poly/textures/dragon-scales_normal-ogl.png"
	},
	std::pair {
		"assets/models/high-poly/textures/ornate-brass_albedo.png",
		"assets/models/high-poly/textures/ornate-brass_normal-ogl.png"
	}
};

constexpr std::array kMidPolyTexturePairs = {
	std::pair {
		"assets/models/mid-poly/textures/clay_plaster_diff_1k.jpg",
		"assets/models/mid-poly/textures/clay_plaster_nor_gl_1k.png"
	},
	std::pair {
		"assets/models/mid-poly/textures/cobblestone_04_diff_1k.jpg",
		"assets/models/mid-poly/textures/cobblestone_04_nor_gl_1k.png"
	},
	std::pair {
		"assets/models/mid-poly/textures/corrugated_iron_diff_1k.jpg",
		"assets/models/mid-poly/textures/corrugated_iron_nor_gl_1k.png"
	},
	std::pair {
		"assets/models/mid-poly/textures/old_wooden_floor_03_diff_1k.jpg",
		"assets/models/mid-poly/textures/old_wooden_floor_03_nor_gl_1k.png"
	}
};

// Computes mipmap pyramid level count for given dimensions.
uint32_t CalculateMipLevels(const uint32_t width, const uint32_t height) {
	return static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
}

// Computes per-vertex tangent vectors using UV deltas and Gram-Schmidt orthogonalization.
void CalculateTangents(std::vector<DP::RHI::Vertex> &vertices, const std::vector<uint32_t> &indices) {
	for (auto &v : vertices) {
		v.tangent = glm::vec3(0.0f);
	}

	for (size_t i = 0; i + 2 < indices.size(); i += 3) {
		uint32_t const i0 = indices[i + 0];
		uint32_t const i1 = indices[i + 1];
		uint32_t const i2 = indices[i + 2];

		if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size()) {
			continue;
		}

		DP::RHI::Vertex &v0 = vertices[i0];
		DP::RHI::Vertex &v1 = vertices[i1];
		DP::RHI::Vertex &v2 = vertices[i2];

		glm::vec3 const edge1	 = v1.position - v0.position;
		glm::vec3 const edge2	 = v2.position - v0.position;
		glm::vec2 const deltaUV1 = v1.texCoord - v0.texCoord;
		glm::vec2 const deltaUV2 = v2.texCoord - v0.texCoord;

		float const det = deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y;
		glm::vec3	tangent;
		if (std::abs(det) > 1e-6f) {
			float const invDet = 1.0f / det;
			tangent			   = (edge1 * deltaUV2.y - edge2 * deltaUV1.y) * invDet;
		} else {
			tangent = glm::vec3(1.0f, 0.0f, 0.0f);
		}

		v0.tangent += tangent;
		v1.tangent += tangent;
		v2.tangent += tangent;
	}

	for (auto &v : vertices) {
		if (glm::length(v.tangent) > 1e-5f) {
			if (glm::length(v.normal) > 1e-5f) {
				v.normal = glm::normalize(v.normal);
				// Gram-Schmidt orthogonalization
				v.tangent = glm::normalize(v.tangent - v.normal * glm::dot(v.normal, v.tangent));
			} else {
				v.tangent = glm::normalize(v.tangent);
			}
		} else {
			glm::vec3 const n =
				(glm::length(v.normal) > 1e-5f) ? glm::normalize(v.normal) : glm::vec3(0.0f, 1.0f, 0.0f);
			glm::vec3 const up = (std::abs(n.y) < 0.999f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
			v.tangent		   = glm::normalize(glm::cross(up, n));
		}
	}
}
} // namespace

namespace DP::Core {
// Stores active Vulkan RHI reference.
ErrorCode AssetManager::Initialize(RHI::VulkanRHI *vulkanRHI) {
	ref_vulkanRHI = vulkanRHI;
	return ErrorCode::kOk;
}

// Clears all cached GPU textures, archetypes, and texture pools.
void AssetManager::Shutdown() {
	m_textureCache.clear();
	m_lowPolyArchetypes.clear();
	m_midPolyArchetypes.clear();
	m_highPolyArchetypes.clear();
	m_allArchetypes.clear();
	m_lowPolyTexturePairs.clear();
	m_midPolyTexturePairs.clear();
	m_highPolyTexturePairs.clear();
	m_albedoPool.clear();
	m_normalPool.clear();
}

// Loads a 2D texture from disk with caching, mipmap generation, and 1x1 color fallback.
Graphics::TextureRHIHandle
AssetManager::LoadTexture(const std::filesystem::path &path, const std::array<uint8_t, 4> &fallbackColor) {
	const std::string normalizedKey = path.lexically_normal().string();
	if (const auto it = m_textureCache.find(normalizedKey); it != m_textureCache.end() && it->second.IsValid()) {
		return it->second;
	}

	int		 width, height, channels;
	stbi_uc *pixels = stbi_load(normalizedKey.c_str(), &width, &height, &channels, STBI_rgb_alpha);
	if (nullptr == pixels) {
		const std::string fallbackKey = std::format(
			"__fallback_{}_{}_{}_{}__", fallbackColor[0], fallbackColor[1], fallbackColor[2], fallbackColor[3]
		);

		if (const auto fallbackIt = m_textureCache.find(fallbackKey);
			fallbackIt != m_textureCache.end() && fallbackIt->second.IsValid()) {
			m_textureCache[normalizedKey] = fallbackIt->second;
			return fallbackIt->second;
		}

		const Graphics::TextureRHIHandle fallbackHandle =
			ref_vulkanRHI->CreateTexture(fallbackColor.data(), 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, {});
		if (fallbackHandle.IsValid()) {
			m_textureCache[fallbackKey]	  = fallbackHandle;
			m_textureCache[normalizedKey] = fallbackHandle;
		}
		return fallbackHandle;
	}

	const uint32_t					 mipLevels = CalculateMipLevels(width, height);
	const Graphics::TextureRHIHandle gpuHandle =
		ref_vulkanRHI->CreateTexture(pixels, width, height, mipLevels, VK_FORMAT_R8G8B8A8_SRGB, {});
	stbi_image_free(pixels);

	if (gpuHandle.IsValid()) {
		m_textureCache[normalizedKey] = gpuHandle;
	}

	return gpuHandle;
}

// Loads and compiles a binary SPIR-V shader from disk.
Graphics::ShaderRHIHandle AssetManager::LoadShader(const std::filesystem::path &path) const {
	std::vector<char> shaderCode;
	if (Utilities::IOUtilities::ReadBinaryFile(path, shaderCode) < ErrorCode::kWarnStart) {
		return {};
	}

	return ref_vulkanRHI->CreateShader(shaderCode);
}

// Creates GPU vertex and index buffers from raw vertex data and computes tangent vectors.
Graphics::Mesh AssetManager::CreateMesh(std::vector<RHI::Vertex> vertices, const std::vector<uint32_t> &indices) const {
	CalculateTangents(vertices, indices);

	const VkDeviceSize vertexBufferSize = sizeof(vertices[0]) * vertices.size();
	const VkDeviceSize indexBufferSize	= sizeof(indices[0]) * indices.size();

	const Graphics::BufferRHIHandle vbo =
		ref_vulkanRHI->CreateHostBuffer(vertexBufferSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices.data());
	const Graphics::BufferRHIHandle ibo =
		ref_vulkanRHI->CreateHostBuffer(indexBufferSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices.data());

	return Graphics::Mesh {
		.vertexBufferHandle = vbo,
		.indexBufferHandle	= ibo,
		.vertexCount		= static_cast<uint32_t>(vertices.size()),
		.indexCount			= static_cast<uint32_t>(indices.size())
	};
}

// Loads a Wavefront OBJ mesh using tinyobjloader and builds GPU buffers.
Graphics::Mesh AssetManager::LoadMesh(const std::filesystem::path &path) const {
	tinyobj::attrib_t				 attrib;
	std::vector<tinyobj::shape_t>	 shapes;
	std::vector<tinyobj::material_t> materials;
	std::string						 warn, err;

	if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err, path.string().c_str())) {
		DP_LOG_FATAL("Failed to load obj: " + warn + err);
		return {};
	}

	std::vector<RHI::Vertex> vertices;
	std::vector<uint32_t>	 indices;

	for (const auto &shape : shapes) {
		for (const auto &index : shape.mesh.indices) {
			RHI::Vertex const vertex{
				.position = {attrib.vertices[3 * index.vertex_index + 0], attrib.vertices[3 * index.vertex_index + 1],
							 attrib.vertices[3 * index.vertex_index + 2]},
				.normal	  = (index.normal_index >= 0) ? glm::vec3{attrib.normals[3 * index.normal_index + 0],
																  attrib.normals[3 * index.normal_index + 1],
																  attrib.normals[3 * index.normal_index + 2]}
													  : glm::vec3{0.0f},
				.tangent  = glm::vec3{0.0f},
				.texCoord = (index.texcoord_index >= 0)
								? glm::vec2{attrib.texcoords[2 * index.texcoord_index + 0],
											1.0F - attrib.texcoords[2 * index.texcoord_index + 1]}
								: glm::vec2{0.0f},
				._padding = 0.0F};

			vertices.push_back(vertex);
			indices.push_back(static_cast<uint32_t>(indices.size()));
		}
	}

	return CreateMesh(vertices, indices);
}

// Loads an OBJ model with associated materials and textures, computing normals and tangents as needed.
std::vector<LoadedSubMesh> AssetManager::LoadModelWithMaterials(const std::filesystem::path &path) {
	tinyobj::attrib_t				 attrib;
	std::vector<tinyobj::shape_t>	 shapes;
	std::vector<tinyobj::material_t> materials;
	std::string						 warn, err;

	std::string const baseDir = path.parent_path().string() + "/";

	if (!tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err, path.string().c_str(), baseDir.c_str())) {
		DP_LOG_FATAL("Failed to load obj with materials: " + warn + err);
		return {};
	}

	std::vector<LoadedMaterial> loadedMaterials(materials.size());
	for (size_t i = 0; i < materials.size(); ++i) {
		const auto &mat = materials[i];

		loadedMaterials[i].diffuseColor = glm::vec4(mat.diffuse[0], mat.diffuse[1], mat.diffuse[2], 1.0F);

		if (!mat.diffuse_texname.empty()) {
			std::string texPath = baseDir + mat.diffuse_texname;
			std::replace(texPath.begin(), texPath.end(), '\\', '/');
			loadedMaterials[i].albedoRHIHandle = LoadTexture(texPath, {255, 255, 255, 255});
		}

		if (std::string normalTexName = mat.bump_texname.empty() ? mat.normal_texname : mat.bump_texname;
			!normalTexName.empty()) {
			std::string texPath = baseDir + normalTexName;
			std::replace(texPath.begin(), texPath.end(), '\\', '/');
			loadedMaterials[i].normalRHIHandle = LoadTexture(texPath, {128, 128, 255, 255});
		}
	}

	std::unordered_map<int, std::pair<std::vector<RHI::Vertex>, std::vector<uint32_t>>> meshGroups;

	for (const auto &shape : shapes) {
		size_t indexOffset = 0;
		for (size_t f = 0; f < shape.mesh.num_face_vertices.size(); f++) {
			int fv	  = shape.mesh.num_face_vertices[f];
			int matId = shape.mesh.material_ids[f];

			for (size_t v = 0; v < static_cast<size_t>(fv); v++) {
				tinyobj::index_t const idx = shape.mesh.indices[indexOffset + v];
				RHI::Vertex const	   vertex{
					.position = {attrib.vertices[3 * idx.vertex_index + 0], attrib.vertices[3 * idx.vertex_index + 1],
								 attrib.vertices[3 * idx.vertex_index + 2]},
					.normal	  = (idx.normal_index >= 0) ? glm::vec3{attrib.normals[3 * idx.normal_index + 0],
																	attrib.normals[3 * idx.normal_index + 1],
																	attrib.normals[3 * idx.normal_index + 2]}
														: glm::vec3{0.0f},
					.tangent  = glm::vec3{0.0f},
					.texCoord = (idx.texcoord_index >= 0)
									? glm::vec2{attrib.texcoords[2 * idx.texcoord_index + 0],
												1.0F - attrib.texcoords[2 * idx.texcoord_index + 1]}
									: glm::vec2{0.0f},
					._padding = 0.0F};

				meshGroups[matId].first.push_back(vertex);
				meshGroups[matId].second.push_back(static_cast<uint32_t>(meshGroups[matId].first.size() - 1));
			}
			indexOffset += fv;
		}
	}

	std::vector<LoadedSubMesh> result;
	for (auto &[matId, data] : meshGroups) {
		auto &verts = data.first;
		auto &inds	= data.second;

		bool hasZeroNormals = true;
		for (const auto &vert : verts) {
			if (glm::length(vert.normal) > 0.001f) {
				hasZeroNormals = false;
				break;
			}
		}
		if (hasZeroNormals && !inds.empty()) {
			for (size_t i = 0; i + 2 < inds.size(); i += 3) {
				uint32_t		i0 = inds[i];
				uint32_t		i1 = inds[i + 1];
				uint32_t		i2 = inds[i + 2];
				glm::vec3 const v0 = verts[i0].position;
				glm::vec3 const v1 = verts[i1].position;
				glm::vec3 const v2 = verts[i2].position;
				if (glm::vec3 const n = glm::cross(v1 - v0, v2 - v0); glm::length(n) > 0.0001f) {
					verts[i0].normal += n;
					verts[i1].normal += n;
					verts[i2].normal += n;
				}
			}
			for (auto &vert : verts) {
				if (glm::length(vert.normal) > 0.001f) {
					vert.normal = glm::normalize(vert.normal);
				} else {
					vert.normal = glm::vec3(0.0f, 1.0f, 0.0f);
				}
			}
		}

		// Tangent calculation
		if (!inds.empty()) {
			for (size_t i = 0; i + 2 < inds.size(); i += 3) {
				uint32_t i0 = inds[i];
				uint32_t i1 = inds[i + 1];
				uint32_t i2 = inds[i + 2];

				const glm::vec3 &v0 = verts[i0].position;
				const glm::vec3 &v1 = verts[i1].position;
				const glm::vec3 &v2 = verts[i2].position;

				const glm::vec2 &uv0 = verts[i0].texCoord;
				const glm::vec2 &uv1 = verts[i1].texCoord;
				const glm::vec2 &uv2 = verts[i2].texCoord;

				glm::vec3 edge1	   = v1 - v0;
				glm::vec3 edge2	   = v2 - v0;
				glm::vec2 deltaUV1 = uv1 - uv0;
				glm::vec2 deltaUV2 = uv2 - uv0;

				float det = deltaUV1.x * deltaUV2.y - deltaUV2.x * deltaUV1.y;
				float f	  = std::abs(det) > 1e-6f ? 1.0f / det : 1.0f;

				glm::vec3 tangent {};
				tangent.x = f * (deltaUV2.y * edge1.x - deltaUV1.y * edge2.x);
				tangent.y = f * (deltaUV2.y * edge1.y - deltaUV1.y * edge2.y);
				tangent.z = f * (deltaUV2.y * edge1.z - deltaUV1.y * edge2.z);

				if (glm::length(tangent) > 0.0001f) {
					tangent = glm::normalize(tangent);
					verts[i0].tangent += tangent;
					verts[i1].tangent += tangent;
					verts[i2].tangent += tangent;
				}
			}
			for (auto &vert : verts) {
				if (glm::length(vert.tangent) > 0.0001f) {
					vert.tangent = glm::normalize(vert.tangent - vert.normal * glm::dot(vert.normal, vert.tangent));
				}
			}
		}

		LoadedSubMesh subMesh {
			.mesh	  = CreateMesh(verts, inds),
			.material = (matId >= 0 && matId < static_cast<int>(loadedMaterials.size())) ? loadedMaterials[matId]
																						 : LoadedMaterial {}
		};
		result.push_back(subMesh);
	}
	return result;
}

// Preloads all benchmark mesh archetypes, material textures, and configures bindless descriptor tables.
void AssetManager::LoadBenchmarkAssets(
	RHI::VulkanRHI &rhi, uint32_t lowMatCount, uint32_t midMatCount, uint32_t highMatCount
) {
	m_lowPolyArchetypes.clear();
	m_midPolyArchetypes.clear();
	m_highPolyArchetypes.clear();
	m_allArchetypes.clear();

	m_lowPolyTexturePairs.clear();
	m_midPolyTexturePairs.clear();
	m_highPolyTexturePairs.clear();

	m_albedoPool.clear();
	m_normalPool.clear();

	const Graphics::TextureRHIHandle defaultAlbedoHandle =
		LoadTexture(kFallbackAlbedoTexturePath, kFallbackAlbedoColor);
	const Graphics::TextureRHIHandle defaultNormalHandle =
		LoadTexture(kFallbackNormalTexturePath, kFallbackNormalColor);

	// Index 0 is always default fallback
	m_albedoPool.push_back(defaultAlbedoHandle);
	m_normalPool.push_back(defaultNormalHandle);

	// 1. Load Mid-Poly Textures
	std::vector<TexturePair> rawMidTextures;
	for (const auto &[alb, nor] : kMidPolyTexturePairs) {
		auto aH = LoadTexture(alb);
		auto nH = LoadTexture(nor);
		if (aH.IsValid()) m_albedoPool.push_back(aH);
		if (nH.IsValid()) m_normalPool.push_back(nH);
		if (aH.IsValid() && nH.IsValid()) {
			rawMidTextures.push_back(TexturePair {.albedo = aH, .normal = nH});
		}
	}

	// 2. Load High-Poly Textures
	std::vector<TexturePair> rawHighTextures;
	for (const auto &[alb, nor] : kHighPolyTexturePairs) {
		auto aH = LoadTexture(alb);
		auto nH = LoadTexture(nor);
		if (aH.IsValid()) m_albedoPool.push_back(aH);
		if (nH.IsValid()) m_normalPool.push_back(nH);
		if (aH.IsValid() && nH.IsValid()) {
			rawHighTextures.push_back(TexturePair {.albedo = aH, .normal = nH});
		}
	}

	// 3. Load Low-Poly Models & Textures
	std::vector<TexturePair> rawLowTextures;
	for (const auto *path : kLowPolyModelPaths) {
		auto lowSubs = LoadModelWithMaterials(path);
		for (const auto &sub : lowSubs) {
			ModelArchetype arch {.mesh = sub.mesh, .baseY = 20.0f, .minY = 0.0f, .maxY = 40.0f, .materialIndices = {}};
			m_lowPolyArchetypes.push_back(arch);
			m_allArchetypes.push_back(arch);

			if (sub.material.albedoRHIHandle.IsValid()) {
				rawLowTextures.push_back(
					TexturePair {.albedo = sub.material.albedoRHIHandle, .normal = defaultNormalHandle}
				);
				m_albedoPool.push_back(sub.material.albedoRHIHandle);
				m_normalPool.push_back(defaultNormalHandle);
			}
		}
	}

	// 4. Load Mid-Poly Models
	auto midSubs = LoadModelWithMaterials(kMidPolyModelPath);
	for (const auto &sub : midSubs) {
		ModelArchetype arch {.mesh = sub.mesh, .baseY = 50.0f, .minY = 40.0f, .maxY = 60.0f, .materialIndices = {}};
		m_midPolyArchetypes.push_back(arch);
		m_allArchetypes.push_back(arch);
	}

	// 5. Load High-Poly Models
	for (const auto *path : kHighPolyModelPaths) {
		auto highSubs = LoadModelWithMaterials(path);
		for (const auto &sub : highSubs) {
			ModelArchetype arch {.mesh = sub.mesh, .baseY = 65.0f, .minY = 60.0f, .maxY = 70.0f, .materialIndices = {}};
			m_highPolyArchetypes.push_back(arch);
			m_allArchetypes.push_back(arch);
		}
	}

	if (rawLowTextures.empty())
		rawLowTextures.push_back(TexturePair {.albedo = defaultAlbedoHandle, .normal = defaultNormalHandle});
	if (rawMidTextures.empty())
		rawMidTextures.push_back(TexturePair {.albedo = defaultAlbedoHandle, .normal = defaultNormalHandle});
	if (rawHighTextures.empty())
		rawHighTextures.push_back(TexturePair {.albedo = defaultAlbedoHandle, .normal = defaultNormalHandle});

#ifdef DP_BINDLESS_GPU
	uint32_t bindlessTexIdx = 0;
	for (const auto &handle : m_albedoPool) {
		rhi.UpdateBindlessTexture(bindlessTexIdx++, handle);
	}
	for (const auto &handle : m_normalPool) {
		rhi.UpdateBindlessTexture(bindlessTexIdx++, handle);
	}
#endif

	// Populate tier texture pairs with computed bindless indices
	m_lowPolyTexturePairs.resize(lowMatCount);
	for (uint32_t i = 0; i < lowMatCount; ++i) {
		const auto &raw			 = rawLowTextures[i % rawLowTextures.size()];
		m_lowPolyTexturePairs[i] = TexturePair {
			.albedo				 = raw.albedo,
			.normal				 = raw.normal,
			.albedoBindlessIndex = GetAlbedoBindlessIndex(raw.albedo),
			.normalBindlessIndex = GetNormalBindlessIndex(raw.normal)
		};
	}

	m_midPolyTexturePairs.resize(midMatCount);
	for (uint32_t i = 0; i < midMatCount; ++i) {
		const auto &raw			 = rawMidTextures[i % rawMidTextures.size()];
		m_midPolyTexturePairs[i] = TexturePair {
			.albedo				 = raw.albedo,
			.normal				 = raw.normal,
			.albedoBindlessIndex = GetAlbedoBindlessIndex(raw.albedo),
			.normalBindlessIndex = GetNormalBindlessIndex(raw.normal)
		};
	}

	m_highPolyTexturePairs.resize(highMatCount);
	for (uint32_t i = 0; i < highMatCount; ++i) {
		const auto &raw			  = rawHighTextures[i % rawHighTextures.size()];
		m_highPolyTexturePairs[i] = TexturePair {
			.albedo				 = raw.albedo,
			.normal				 = raw.normal,
			.albedoBindlessIndex = GetAlbedoBindlessIndex(raw.albedo),
			.normalBindlessIndex = GetNormalBindlessIndex(raw.normal)
		};
	}

	// Assign archetype material indices
	for (size_t aIdx = 0; aIdx < m_lowPolyArchetypes.size(); ++aIdx) {
		std::vector<uint32_t> matIndices;
		for (uint32_t mIdx = 0; mIdx < lowMatCount; ++mIdx) {
			if (mIdx % rawLowTextures.size() == aIdx % rawLowTextures.size()) {
				matIndices.push_back(mIdx);
			}
		}
		if (matIndices.empty()) {
			for (uint32_t mIdx = 0; mIdx < lowMatCount; ++mIdx) matIndices.push_back(mIdx);
		}
		m_lowPolyArchetypes[aIdx].materialIndices = std::move(matIndices);
	}

	std::vector<uint32_t> midMatIndices(midMatCount);
	for (uint32_t i = 0; i < midMatCount; ++i) midMatIndices[i] = i;
	for (auto &arch : m_midPolyArchetypes) arch.materialIndices = midMatIndices;

	std::vector<uint32_t> highMatIndices(highMatCount);
	for (uint32_t i = 0; i < highMatCount; ++i) highMatIndices[i] = i;
	for (auto &arch : m_highPolyArchetypes) arch.materialIndices = highMatIndices;

	for (auto &arch : m_allArchetypes) {
		if (arch.materialIndices.empty()) {
			arch.materialIndices = m_lowPolyArchetypes.empty() ? midMatIndices : m_lowPolyArchetypes[0].materialIndices;
		}
	}
}

// Resolves the model archetype associated with a mesh by matching vertex buffer handles.
const ModelArchetype &AssetManager::GetArchetypeForMesh(const Graphics::Mesh &mesh) const {
	for (const ModelArchetype &arch : m_allArchetypes) {
		if (arch.mesh.vertexBufferHandle == mesh.vertexBufferHandle) {
			return arch;
		}
	}
	return m_allArchetypes.front();
}

// Selects a random material index valid for the specified model archetype.
uint32_t AssetManager::GetRandomMaterialIndex(const ModelArchetype &arch) const {
	if (arch.materialIndices.empty()) return 0;
	return arch.materialIndices[Common::Random::RandomSizeT(arch.materialIndices.size())];
}

// Returns the 0-based bindless descriptor index for an albedo texture handle.
uint32_t AssetManager::GetAlbedoBindlessIndex(const Graphics::TextureRHIHandle handle) const {
	for (size_t i = 0; i < m_albedoPool.size(); ++i) {
		if (m_albedoPool[i] == handle) {
			return static_cast<uint32_t>(i);
		}
	}
	return 0;
}

// Returns the bindless descriptor index offset for a normal map texture handle.
uint32_t AssetManager::GetNormalBindlessIndex(const Graphics::TextureRHIHandle handle) const {
	for (size_t i = 0; i < m_normalPool.size(); ++i) {
		if (m_normalPool[i] == handle) {
			return static_cast<uint32_t>(m_albedoPool.size() + i);
		}
	}
	return 0;
}
} // namespace DP::Core
