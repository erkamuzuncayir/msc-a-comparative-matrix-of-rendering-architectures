#pragma once

#include "Common/SlotMap.h"
#include <glm/glm.hpp>
#include <vector>
#include <array>
#include <cstdint>

namespace DP::Graphics {

/// Handle referencing an allocated shader module in the RHI.
using ShaderRHIHandle   = Common::SlotHandle;
/// Handle referencing an allocated GPU texture in the RHI.
using TextureRHIHandle  = Common::SlotHandle;
/// Handle referencing an allocated material descriptor set in the RHI.
using MaterialRHIHandle = Common::SlotHandle;
/// Handle referencing an allocated GPU buffer in the RHI.
using BufferRHIHandle   = Common::SlotHandle;

/// Base alignment width (in bytes) conforming to Vulkan std140 uniform buffer layout rules.
inline constexpr uint8_t SHADER_DATA_ALIGN_WIDTH = 16U;

// --- Shader File Paths ---
#ifdef DP_BINDLESS_GPU
/// Vertex shader path for standard lit geometry in bindless GPU mode.
constexpr const char *kLitVertShaderPath             = "assets/shaders/bindless/lit_vert.spv";
/// Fragment shader path for standard lit geometry in bindless GPU mode.
constexpr const char *kLitFragShaderPath             = "assets/shaders/bindless/lit_frag.spv";
/// Vertex shader path for instanced lit geometry in bindless GPU mode.
constexpr const char *kLitInstancedVertShaderPath    = "assets/shaders/bindless/lit_instanced_vert.spv";
/// Vertex shader path for push-constant-driven lit geometry in bindless GPU mode.
constexpr const char *kLitPushConstantVertShaderPath = "assets/shaders/bindless/lit_push_vert.spv";

/// Vertex shader path for unlit geometry in bindless GPU mode.
constexpr const char *kUnlitVertShaderPath             = "assets/shaders/bindless/unlit_vert.spv";
/// Fragment shader path for unlit geometry in bindless GPU mode.
constexpr const char *kUnlitFragShaderPath             = "assets/shaders/bindless/unlit_frag.spv";
/// Vertex shader path for instanced unlit geometry in bindless GPU mode.
constexpr const char *kUnlitInstancedVertShaderPath    = "assets/shaders/bindless/unlit_instanced_vert.spv";
/// Vertex shader path for push-constant-driven unlit geometry in bindless GPU mode.
constexpr const char *kUnlitPushConstantVertShaderPath = "assets/shaders/bindless/unlit_push_vert.spv";
#elif defined(DP_TRADITIONAL_GPU)
/// Vertex shader path for standard lit geometry in traditional descriptor set mode.
constexpr const char *kLitVertShaderPath             = "assets/shaders/traditional/lit_vert.spv";
/// Fragment shader path for standard lit geometry in traditional descriptor set mode.
constexpr const char *kLitFragShaderPath             = "assets/shaders/traditional/lit_frag.spv";
/// Vertex shader path for instanced lit geometry in traditional descriptor set mode.
constexpr const char *kLitInstancedVertShaderPath    = "assets/shaders/traditional/lit_instanced_vert.spv";
/// Vertex shader path for push-constant-driven lit geometry in traditional descriptor set mode.
constexpr const char *kLitPushConstantVertShaderPath = "assets/shaders/traditional/lit_push_vert.spv";

/// Vertex shader path for unlit geometry in traditional descriptor set mode.
constexpr const char *kUnlitVertShaderPath             = "assets/shaders/traditional/unlit_vert.spv";
/// Fragment shader path for unlit geometry in traditional descriptor set mode.
constexpr const char *kUnlitFragShaderPath             = "assets/shaders/traditional/unlit_frag.spv";
/// Vertex shader path for instanced unlit geometry in traditional descriptor set mode.
constexpr const char *kUnlitInstancedVertShaderPath    = "assets/shaders/traditional/unlit_instanced_vert.spv";
/// Vertex shader path for push-constant-driven unlit geometry in traditional descriptor set mode.
constexpr const char *kUnlitPushConstantVertShaderPath = "assets/shaders/traditional/unlit_push_vert.spv";
#else
#error "No GPU Architecture defined! Please define either DP_BINDLESS_GPU or DP_TRADITIONAL_GPU."
#endif

/// Predefined RGBA color palette for entity tinting and visual distinction during benchmarking.
inline const std::array<glm::vec4, 8> kColorPool = {{
	{1.0F, 0.2F, 0.2F, 1.0F}, // Red
	{0.2F, 1.0F, 0.2F, 1.0F}, // Green
	{0.2F, 0.4F, 1.0F, 1.0F}, // Blue
	{1.0F, 1.0F, 0.2F, 1.0F}, // Yellow
	{1.0F, 0.5F, 0.0F, 1.0F}, // Orange
	{0.8F, 0.2F, 1.0F, 1.0F}, // Purple
	{0.2F, 1.0F, 0.8F, 1.0F}, // Cyan
	{1.0F, 0.4F, 0.7F, 1.0F}  // Pink
}};

/**
 * @enum RenderMode
 * @brief High-level rendering strategy and descriptor management pipeline mode.
 */
enum class RenderMode : uint8_t {
	/// Individual draw calls per entity with dynamic uniform buffer offsets.
	kTraditionalUbo = 0,
	/// Individual draw calls per entity passing model matrices via push constants.
	kTraditionalPushConstants,
	/// Batched instanced draw calls reading an array of model matrices from a uniform buffer.
	kInstancedUbo,
	/// GPU-driven bindless rendering using Buffer Device Addresses and texture arrays.
	kBindlessGpuDriven
};

/**
 * @struct PerPassUBO
 * @brief Uniform buffer payload containing camera transforms, viewport properties, and directional lighting.
 */
struct PerPassUBO {
	alignas(16) glm::mat4 viewMatrix {1.0F};
	alignas(16) glm::mat4 projectionMatrix {1.0F};
	alignas(16) glm::mat4 inverseViewMatrix {1.0F};
	alignas(16) glm::mat4 inverseProjectionMatrix {1.0F};
	alignas(16) glm::vec4 lightColor {1.0F, 1.0F, 1.0F, 1.0F};
	alignas(16) glm::vec4 lightDirection {0.5F, -1.0F, 0.5F, 0.0F};
	alignas(16) glm::vec4 ambientLightColor {0.2F, 0.2F, 0.25F, 1.0F};
	alignas(8)  glm::vec2 resolution {1920.0F, 1080.0F};
	alignas(8)  glm::vec2 inverseResolution {1.0F / 1920.0F, 1.0F / 1080.0F};
};

/**
 * @struct PerObjectUBO
 * @brief Uniform buffer payload containing a single entity's world transform matrix.
 */
struct PerObjectUBO {
	alignas(16) glm::mat4 model {1.0F};
};

/**
 * @struct PerObjectInstancedUBO
 * @brief Uniform buffer payload storing up to 512 instanced entity transform matrices per batch.
 */
struct PerObjectInstancedUBO {
	alignas(16) glm::mat4 model[512] {};
};

/**
 * @struct LitMaterialUBO
 * @brief Material parameters for Blinn-Phong shaded geometry.
 */
struct LitMaterialUBO {
	alignas(16) glm::vec4 diffuseColor {1.0F, 1.0F, 1.0F, 1.0F};
	alignas(16) glm::vec4 specularColor {1.0F, 1.0F, 1.0F, 32.0F};
	alignas(8)  glm::vec2 tiling {1.0F, 1.0F};
	alignas(8)  glm::vec2 offset {0.0F, 0.0F};
};

/**
 * @struct UnlitMaterialUBO
 * @brief Material parameters for unlit / solid-color geometry.
 */
struct UnlitMaterialUBO {
	alignas(16) glm::vec4 color {1.0F, 1.0F, 1.0F, 1.0F};
	alignas(8)  glm::vec2 tiling {1.0F, 1.0F};
	alignas(8)  glm::vec2 offset {0.0F, 0.0F};
};

/**
 * @struct DynamicUniformBuffer
 * @brief Dynamic uniform buffer tracking capacity, alignment step, and per-frame buffer handles.
 */
struct DynamicUniformBuffer {
	uint32_t                     capacity {0};
	uint32_t                     alignment {0};
	std::vector<BufferRHIHandle> bufferHandles;
};

/**
 * @enum TextureType
 * @brief Semantic role of a texture in material bindings.
 */
enum class TextureType : uint8_t {
	kAlbedo = 0,
	kNormal,
	kCount
};

/**
 * @struct BindlessInstanceData
 * @brief Per-instance GPU payload stored in a device-local buffer accessed via Buffer Device Address.
 */
struct BindlessInstanceData {
	alignas(16) glm::mat4 modelMatrix {1.0F};
	alignas(16) glm::vec4 diffuseColor {1.0F, 1.0F, 1.0F, 1.0F};
	alignas(16) glm::vec4 specularColor {1.0F, 1.0F, 1.0F, 32.0F};
	alignas(8)  glm::vec2 tiling {1.0F, 1.0F};
	alignas(8)  glm::vec2 offset {0.0F, 0.0F};
	uint32_t              albedoIndex {0};
	uint32_t              normalIndex {0};
	uint32_t              flags {0};
	uint32_t              padding {0};
};

/**
 * @struct BindlessPushConstant
 * @brief Push constant block passing 64-bit buffer addresses and active object indices to bindless shaders.
 */
struct BindlessPushConstant {
	uint64_t instanceBufferAddress {0};
	uint64_t vertexBufferAddress {0};
	uint32_t objectIndex {0};
	uint32_t padding {0};
};

/**
 * @struct Mesh
 * @brief Renderable geometry representation referencing vertex/index GPU buffers and counts.
 */
struct Mesh {
	BufferRHIHandle vertexBufferHandle;
	BufferRHIHandle indexBufferHandle;
	uint32_t        vertexCount {0};
	uint32_t        indexCount {0};
};

/**
 * @struct FrameRenderStats
 * @brief Per-frame rendering metrics tracked for benchmark reporting and UI overlays.
 */
struct FrameRenderStats {
	uint32_t drawCalls {0};
	uint32_t activeEntities {0};
	uint32_t lowPolyCount {0};
	uint32_t midPolyCount {0};
	uint32_t highPolyCount {0};
	uint64_t totalIndices {0};
	uint64_t totalTriangles {0};
};

} // namespace DP::Graphics
