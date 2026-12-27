#pragma once

#ifdef DP_OOP_CPU
#include "Graphics/Types.h"
#include "RHI/VulkanRHI.h"

#include <cstring>
#include <glm/glm.hpp>

namespace DP::OOP {
/**
 * @class Material
 * @brief Abstract base class representing a render material in the OOP scene model.
 */
class Material {
protected:
	Graphics::MaterialRHIHandle m_materialRHIHandle {};
	bool                        m_isDirty {true};

public:
	Graphics::ShaderRHIHandle vertexShader {};
	Graphics::ShaderRHIHandle fragmentShader {};

	Graphics::TextureRHIHandle albedoRHIHandle {};
	Graphics::TextureRHIHandle normalRHIHandle {};

	uint32_t albedoBindlessIndex {0};
	uint32_t normalBindlessIndex {0};

	Graphics::BufferRHIHandle materialUBOHandle {};

	Material()          = default;
	virtual ~Material() = default;

	// Non-copyable to prevent object slicing in polymorphic material hierarchy
	Material(const Material &)            = delete;
	Material &operator=(const Material &) = delete;
	Material(Material &&) noexcept        = default;
	Material &operator=(Material &&) noexcept = default;

	void                                      SetHandle(Graphics::MaterialRHIHandle handle) { m_materialRHIHandle = handle; }
	[[nodiscard]] Graphics::MaterialRHIHandle GetHandle() const { return m_materialRHIHandle; }

	[[nodiscard]] virtual RHI::PipelineLayoutType GetPipelineLayoutType() const       = 0;
	virtual void                                  SyncToGPU(DP::RHI::VulkanRHI &rhi) = 0;
};

/**
 * @class LitMaterial
 * @brief Concrete material supporting Blinn-Phong diffuse, specular, and texture tiling properties.
 */
class LitMaterial : public Material {
private:
	glm::vec4 m_diffuseColor {1.0F};
	glm::vec4 m_specularColor {1.0F, 1.0F, 1.0F, 32.0F};
	glm::vec2 m_tiling {1.0F, 1.0F};
	glm::vec2 m_offset {0.0F, 0.0F};

public:
	void SetDiffuseColor(const glm::vec4 &color) {
		m_diffuseColor = color;
		m_isDirty      = true;
	}
	void SetSpecularColor(const glm::vec4 &color) {
		m_specularColor = color;
		m_isDirty       = true;
	}
	void SetTiling(const glm::vec2 &tiling) {
		m_tiling  = tiling;
		m_isDirty = true;
	}
	void SetOffset(const glm::vec2 &offset) {
		m_offset  = offset;
		m_isDirty = true;
	}

	[[nodiscard]] const glm::vec4 &GetDiffuseColor() const { return m_diffuseColor; }
	[[nodiscard]] const glm::vec4 &GetSpecularColor() const { return m_specularColor; }
	[[nodiscard]] const glm::vec2 &GetTiling() const { return m_tiling; }
	[[nodiscard]] const glm::vec2 &GetOffset() const { return m_offset; }

	[[nodiscard]] RHI::PipelineLayoutType GetPipelineLayoutType() const override { return RHI::PipelineLayoutType::LitGraphics; }

	void SyncToGPU(RHI::VulkanRHI &rhi) override {
		if (!m_isDirty) return;

		if (void *mappedData = rhi.GetBufferMappedData(materialUBOHandle)) {
			Graphics::LitMaterialUBO ubo {
				.diffuseColor  = m_diffuseColor,
				.specularColor = m_specularColor,
				.tiling        = m_tiling,
				.offset        = m_offset,
			};

			std::memcpy(mappedData, &ubo, sizeof(Graphics::LitMaterialUBO));
			m_isDirty = false;
		}
	}
};

/**
 * @class UnlitMaterial
 * @brief Concrete material supporting flat unlit color and UV transform properties.
 */
class UnlitMaterial : public Material {
private:
	glm::vec4 m_color {1.0F};
	glm::vec2 m_tiling {1.0F, 1.0F};
	glm::vec2 m_offset {0.0F, 0.0F};

public:
	void SetColor(const glm::vec4 &color) {
		m_color   = color;
		m_isDirty = true;
	}
	void SetTiling(const glm::vec2 &tiling) {
		m_tiling  = tiling;
		m_isDirty = true;
	}
	void SetOffset(const glm::vec2 &offset) {
		m_offset  = offset;
		m_isDirty = true;
	}

	[[nodiscard]] const glm::vec4 &GetColor() const { return m_color; }
	[[nodiscard]] const glm::vec2 &GetTiling() const { return m_tiling; }
	[[nodiscard]] const glm::vec2 &GetOffset() const { return m_offset; }

	[[nodiscard]] RHI::PipelineLayoutType GetPipelineLayoutType() const override { return RHI::PipelineLayoutType::UnlitGraphics; }

	void SyncToGPU(RHI::VulkanRHI &rhi) override {
		if (!m_isDirty) return;

		if (void *mappedData = rhi.GetBufferMappedData(materialUBOHandle)) {
			Graphics::UnlitMaterialUBO ubo {
				.color  = m_color,
				.tiling = m_tiling,
				.offset = m_offset,
			};

			std::memcpy(mappedData, &ubo, sizeof(Graphics::UnlitMaterialUBO));
			m_isDirty = false;
		}
	}
};
} // namespace DP::OOP

#endif
