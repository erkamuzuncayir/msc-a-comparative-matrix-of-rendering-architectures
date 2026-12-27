#pragma once
#include "Common/Common.h"
#include "Common/SlotMap.h"
#include "Graphics/Types.h"
#include "RHI/Types.h"

#include <GLFW/glfw3.h>
#include <functional>
#include <string_view>
#include <vector>

namespace DP::RHI {

/**
 * @brief Low-level Vulkan 1.3 Rendering Hardware Interface.
 *
 * Manages physical/logical device lifecycle, swapchain presentation, dynamic rendering,
 * pipeline caching, bindless descriptor indexing, and nanosecond GPU timestamp queries.
 */
class VulkanRHI {
public:
	VulkanRHI()								= default;
	VulkanRHI(const VulkanRHI &)			= delete;
	VulkanRHI &operator=(const VulkanRHI &) = delete;
	VulkanRHI(VulkanRHI &&)					= delete;
	VulkanRHI &operator=(VulkanRHI &&)		= delete;
	~VulkanRHI()							= default;

	/**
	 * @brief Initializes Vulkan instance, device, swapchain, queues, and descriptor pools.
	 */
	void Initialize(
		GLFWwindow *windowHandle, const RHIConfig &rhiConfig, const RenderTargetConfig &renderTargetConfig,
		std::string_view applicationName
	);

	/**
	 * @brief Flushes GPU queues and destroys all Vulkan resources, pipelines, and contexts.
	 */
	void Shutdown();

	/**
	 * @brief Acquires next swapchain image, executes draw command callback, and presents.
	 * @param drawCommands Callback taking the active VkCommandBuffer to record draw calls.
	 */
	void DrawFrame(const std::function<void(VkCommandBuffer)> &drawCommands = nullptr);

	void InitializeImGui();
	void ShutdownImGui();
	void BeginImGuiFrame();

	void	  UpdateUniformBuffers(uint32_t currentImageIndex);

	/**
	 * @brief Recreates the swapchain and render targets upon window dimension changes.
	 */
	ErrorCode OnResize(uint32_t width, uint32_t height);

	[[nodiscard]] void	  *GetBufferMappedData(const Graphics::BufferRHIHandle bufferHandle);
	[[nodiscard]] VkBuffer GetBuffer(const Graphics::BufferRHIHandle bufferHandle) const;
	// Queries 64-bit Buffer Device Address (BDA) for bindless GPU buffer references
	[[nodiscard]] VkDeviceAddress GetBufferDeviceAddress(const Graphics::BufferRHIHandle bufferHandle) const;

	[[nodiscard]] uint32_t				 GetCurrentFrameIndex() const { return m_currentFrameIndex; }
	[[nodiscard]] const RHICapabilities *GetCapabilities() const { return &m_capabilities; }
	[[nodiscard]] VkPipelineLayout		 GetPipelineLayout(PipelineLayoutType type) const;
	[[nodiscard]] VkPipeline			 GetPipeline(const PipelineConfig &config) const;

	// GPU Timestamp Profiling Getters (Nanosecond precision)
	[[nodiscard]] double GetLastGPUTimeMs() const { return m_lastGpuTimeMs; }
	[[nodiscard]] double GetLastGPUTimeNs() const { return m_lastGpuTimeNs; }
	[[nodiscard]] float	 GetTimestampPeriod() const { return m_timestampPeriod; }
	[[nodiscard]] double GetLastCpuWaitTimeMs() const { return m_lastCpuWaitTimeMs; }

	[[nodiscard]] VkDescriptorSet GetPerPassDescriptorSet(uint32_t frameIndex) const {
		return m_perPassDescriptorSets[frameIndex];
	}

	[[nodiscard]] VkDescriptorSet GetPerObjectDescriptorSet(uint32_t frameIndex) const {
		return m_descriptorCtx.activeSets[frameIndex];
	}

	[[nodiscard]] VkDescriptorSet GetPerObjectInstancedDescriptorSet(uint32_t frameIndex) const {
		return m_perObjectInstancedSets[frameIndex];
	}

	[[nodiscard]] VkDescriptorSet GetBindlessDescriptorSet() const { return m_bindlessDescriptorSet; }

	[[nodiscard]] VkDescriptorSet GetMaterialDescriptorSet(Graphics::MaterialRHIHandle handle) const {
		return m_materialDescriptorSets.Get(handle);
	}

	Graphics::BufferRHIHandle  CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void *data);
	Graphics::ShaderRHIHandle  CreateShader(const std::vector<char> &code);
	Graphics::TextureRHIHandle CreateTexture(
		const void *pixels, uint32_t width, uint32_t height, uint32_t mipLevels, VkFormat format,
		const VulkanSamplerConfig &samplerConfig
	);
	void CreatePipeline(const PipelineConfig &config);

	void WaitIdle() const;
	void DestroyBuffer(Graphics::BufferRHIHandle bufferHandle);
	void ResetMaterialDescriptorPool();
	void DestroyMaterialDescriptorSet(Graphics::MaterialRHIHandle handle);

	void CreatePerPassDescriptorSets(const std::vector<Graphics::BufferRHIHandle> &buffers);
	void CreatePerObjectDescriptorSets(const Graphics::DynamicUniformBuffer &perObjectDynamicUBO);
	void CreatePerObjectInstancedDescriptorSets(const Graphics::DynamicUniformBuffer &perObjectInstancedUBO);
	Graphics::MaterialRHIHandle CreateMaterialDescriptorSet(
		Graphics::BufferRHIHandle materialUBOHandle, uint32_t sizeOfMaterialUBO,
		const std::array<Common::SlotHandle, 2> &textureHandles
	);

	void UpdateBindlessTexture(uint32_t arrayIndex, Graphics::TextureRHIHandle textureHandle);

private:
	void CleanupSwapchain(bool destroySwapchain = true);
	void RecreateSwapchain();

	void CreateInstance(std::string_view applicationName);
	void SetupDebugMessenger();

	void CreateSurface();

	void			   PickPhysicalDevice();
	[[nodiscard]] bool IsPhysicalDeviceSuitable(VkPhysicalDevice physicalDevice);
	void			   SetPhysicalDeviceCapabilities();

	void CreateLogicalDevice();

	void					  CreateSwapchain(VkSwapchainKHR oldSwapchain = VK_NULL_HANDLE);
	DP::RHI::SwapChainSupport QuerySwapChainSupport(VkPhysicalDevice physicalDevice) const;

	void CreateImageViews();
	VkImageView
	CreateImageView(VkImage image, VkFormat format, VkImageAspectFlags aspectFlags, uint32_t mipLevels) const;

	void CreatePipelineLayouts();

	void CreateCommandPool();
	void CreateCommandBuffer();

	void CreateQueryPool();

	Graphics::BufferRHIHandle CreateDeviceBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void *data);
	void					  CreateRawBuffer(
		VkBuffer &buffer, VkDeviceMemory &bufferMemory, VkDeviceSize size, VkBufferUsageFlags usage,
		VkSharingMode sharingMode, VkMemoryPropertyFlags properties
	) const;
	void CopyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size, VkDeviceSize dstOffset = 0) const;

	void CreateColorResources();
	void CreateDepthResources();

	VkImage CreateTextureImage(
		VkDeviceMemory &imageMemory, const void *pixels, uint32_t width, uint32_t height, uint32_t mipLevels,
		VkFormat format
	);
	VkSampler GetOrCreateTextureSampler(const VulkanSamplerConfig &config);

	void CreateImage(
		VkImage &image, VkDeviceMemory &memory, uint32_t width, uint32_t height, uint32_t mipLevels,
		VkSampleCountFlagBits numSamples, VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage,
		VkMemoryPropertyFlags memoryProperties
	) const;
	void
	CopyBufferToImage(VkCommandBuffer commandBuffer, VkBuffer buffer, VkImage image, uint32_t width, uint32_t height);

	void CreateDescriptorSetLayout();
	void CreateDescriptorPool();

	void RecordCommandBuffer(uint32_t imageIndex, const std::function<void(VkCommandBuffer)> &drawCommands);

	void CreateSyncObjects();

	GLFWwindow	   *ref_window {nullptr};
	RHIConfig		ref_config;
	RHICapabilities m_capabilities;
	RHIContext		m_ctx;

	RHISwapchain	   m_swapchainCtx;
	RenderTargetConfig m_renderTargetConfig;
	RHIAttachments	   m_attachments;

	RHIPipelineCache m_pipelineCache;

	std::vector<RHIFrameData> m_frames;
	uint32_t				  m_currentFrameIndex {0};
	std::vector<VkSemaphore>  m_renderFinishedSemaphores;

	VkCommandPool m_commandPool {VK_NULL_HANDLE};

	// Hardware timestamp query pool (nanosecond GPU profiling)
	VkQueryPool		  m_timestampQueryPool {VK_NULL_HANDLE};
	float			  m_timestampPeriod {1.0F};
	double			  m_lastGpuTimeNs {0.0};
	double			  m_lastGpuTimeMs {0.0};
	double			  m_lastCpuWaitTimeMs {0.0};
	std::vector<bool> m_queryPoolInitialized;

	RHIDescriptor m_descriptorCtx;

	VkDescriptorPool m_materialDescriptorPool {VK_NULL_HANDLE};
	VkDescriptorPool m_imguiDescriptorPool {VK_NULL_HANDLE};

	Common::SlotMap<VkShaderModule>	 m_shaderModules;
	Common::SlotMap<RHITexture>		 m_textures;
	Common::SlotMap<RHIBuffer>		 m_buffers;
	std::vector<VkDescriptorSet>	 m_perPassDescriptorSets;
	std::vector<VkDescriptorSet>	 m_perObjectInstancedSets;
	Common::SlotMap<VkDescriptorSet> m_materialDescriptorSets;

	VkDescriptorSetLayout m_bindlessDescriptorLayout {VK_NULL_HANDLE};
	VkDescriptorSet		  m_bindlessDescriptorSet {VK_NULL_HANDLE};

	std::unordered_map<VulkanSamplerConfig, VkSampler, SamplerConfigHasher> m_samplers;
};
} // namespace DP::RHI
