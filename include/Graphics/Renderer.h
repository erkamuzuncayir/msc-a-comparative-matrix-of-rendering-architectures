#pragma once

#include "Graphics/Camera.h"
#include "Core/AssetManager.h"
#include "Core/Types.h"
#include "Graphics/Types.h"
#include "RHI/VulkanRHI.h"

#include <chrono>

namespace DP::Graphics {

/**
 * @class Renderer
 * @brief Base rendering subsystem coordinating frame life-cycle, camera projections, dynamic UBO updates,
 *        and draw dispatch under traditional or bindless GPU architectures.
 */
class Renderer {
public:
	Renderer()                            = default;
	Renderer(const Renderer &)            = delete;
	Renderer &operator=(const Renderer &) = delete;
	Renderer(Renderer &&)                 = delete;
	Renderer &operator=(Renderer &&)      = delete;
	~Renderer()                           = default;

	void Initialize(GLFWwindow *windowHandle, uint32_t windowWidth, uint32_t windowHeight,
	                const Core::ApplicationConfig &applicationConfig, Core::AssetManager *assetManager);
	void Shutdown();
	void SetupCamera();

	void InitializeResources(const RHI::RHIConfig &rhiConfig);
	void SetupScene(const RHI::RHIConfig &rhiConfig);
	void OnUpdate(float deltaTime);
	void DrawImGui();

	[[nodiscard]] Camera &      GetCamera() { return m_camera; }
	[[nodiscard]] const Camera &GetCamera() const { return m_camera; }
	void                        ToggleUI() { m_showUI = !m_showUI; }
	void                        SetShowUI(const bool show) { m_showUI = show; }
	[[nodiscard]] bool          IsUIShown() const { return m_showUI; }

	[[nodiscard]] RHI::VulkanRHI &      GetRHI() { return m_vulkanRHI; }
	[[nodiscard]] const RHI::VulkanRHI &GetRHI() const { return m_vulkanRHI; }
	[[nodiscard]] float                 GetLastCpuTimeMs() const { return m_lastCpuTimeMs; }
	[[nodiscard]] float GetLastCpuWaitTimeMs() const {
		return static_cast<float>(m_vulkanRHI.GetLastCpuWaitTimeMs());
	}
	[[nodiscard]] double           GetLastGpuTimeMs() const { return m_vulkanRHI.GetLastGPUTimeMs(); }
	[[nodiscard]] double           GetLastGpuTimeNs() const { return m_vulkanRHI.GetLastGPUTimeNs(); }
	[[nodiscard]] uint32_t         GetLastDrawCalls() const { return m_lastFrameDrawCalls; }
	[[nodiscard]] RenderMode       GetRenderMode() const { return m_renderMode; }
	[[nodiscard]] FrameRenderStats GetLastRenderStats() const;

private:
	void InitializeUBO(DynamicUniformBuffer &dynUBO, uint32_t dynamicAlignment, uint32_t capacity,
	                   uint32_t frameCount);
	void UpdatePerPassUBO(uint32_t frameIdx);
	void UpdatePerObjectDynamicUBO(uint32_t frameIdx);
	void SyncFrameUniforms(uint32_t frameIdx);

	void UpdatePopulationAndStressTests() const;
	void UpdateSimulation(float deltaTime);
	void RecordUI();
	void UpdateCpuMetrics(const std::chrono::high_resolution_clock::time_point &cpuStartTime);

	void RenderScene(VkCommandBuffer cmd);
#ifdef DP_BINDLESS_GPU
	uint32_t RenderBindless(VkCommandBuffer cmd, uint32_t frameIdx);
#elif defined(DP_TRADITIONAL_GPU)
	uint32_t RenderInstanced(VkCommandBuffer cmd, uint32_t frameIdx);
	uint32_t RenderTraditional(VkCommandBuffer cmd, uint32_t frameIdx);
#endif

	RHI::VulkanRHI      m_vulkanRHI;
	uint32_t            m_width {0};
	uint32_t            m_height {0};
	Camera              m_camera;
	Core::AssetManager *m_assetManager {nullptr};
	RHI::RHIConfig      m_rhiConfig {};

	float m_lastCpuTimeMs {0.0f};
	bool  m_showUI {true};

	std::vector<BufferRHIHandle> m_perPassBuffers;
	DynamicUniformBuffer         m_perObjectDynamicUBO;
#ifdef DP_TRADITIONAL_GPU
	DynamicUniformBuffer         m_perObjectInstancedUBO;
#endif

	// --- Shaders ---
	ShaderRHIHandle m_litVert;
	ShaderRHIHandle m_litPushVert;
	ShaderRHIHandle m_litInstancedVert;
	ShaderRHIHandle m_litFrag;

	ShaderRHIHandle m_unlitVert;
	ShaderRHIHandle m_unlitPushVert;
	ShaderRHIHandle m_unlitInstancedVert;
	ShaderRHIHandle m_unlitFrag;

	// --- Light Settings ---
	glm::vec4 m_lightColor {1.0F, 1.0F, 1.0F, 1.0F};
	glm::vec4 m_lightDirection {0.5f, -1.0F, -0.5f, 0.0F};
	glm::vec4 m_ambientLightColor {0.20F, 0.20F, 0.25F, 1.0F};
	bool      m_animateSun {true};
	float     m_sunSpeed {0.8f};
	float     m_sunIntensity {1.0f};
#ifdef DP_BINDLESS_GPU
	RenderMode m_renderMode = RenderMode::kTraditionalUbo; // Safe default fallback
#elif defined(DP_TRADITIONAL_GPU)
	RenderMode m_renderMode = RenderMode::kInstancedUbo;
#endif
	float m_totalTime {0.0f};
	uint32_t m_lastFrameDrawCalls {0};
};

} // namespace DP::Graphics
