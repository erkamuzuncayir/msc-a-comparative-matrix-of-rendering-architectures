#pragma once
#include "Common/Common.h"
#include "Graphics/Types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>
#include <vulkan/vulkan.h>

namespace DP::RHI {

/**
 * @brief Surface capabilities, supported pixel formats, and presentation modes.
 */
struct SwapChainSupport {
	VkSurfaceCapabilitiesKHR        capabilities;
	std::vector<VkSurfaceFormatKHR> formats;
	std::vector<VkPresentModeKHR>   presentModes;
};

/**
 * @brief Encapsulates a Vulkan command queue and its associated family index.
 */
struct RHIQueue {
	VkQueue  queue{VK_NULL_HANDLE};
	uint32_t familyIndex{0};
};

/**
 * @brief Holds primary Vulkan runtime instances, logical/physical devices, and queue handles.
 */
struct RHIContext {
	VkInstance               instance{VK_NULL_HANDLE};
	VkDebugUtilsMessengerEXT debugMessenger{VK_NULL_HANDLE};
	VkPhysicalDevice         physicalDevice{VK_NULL_HANDLE};
	VkDevice                 device{VK_NULL_HANDLE};
	VkSurfaceKHR             surface{VK_NULL_HANDLE};

	// Graphics and present queue will be the same.
	RHIQueue  graphicsQueue;
	RHIQueue *pPresentQueue{nullptr};
	RHIQueue  m_fallbackPresentQueue;
};

/**
 * @brief Manages swapchain handle, presentable images, and their image views.
 */
struct RHISwapchain {
	VkSwapchainKHR           swapchain{VK_NULL_HANDLE};
	std::vector<VkImage>     images;
	std::vector<VkImageView> imageViews;
};

/**
 * @brief Render attachments for color and depth buffers.
 */
struct RHIAttachments {
	VkImage        depthImage{VK_NULL_HANDLE};
	VkDeviceMemory depthImageMemory{VK_NULL_HANDLE};
	VkImageView    depthImageView{VK_NULL_HANDLE};

	VkImage        colorImage{VK_NULL_HANDLE};
	VkDeviceMemory colorImageMemory{VK_NULL_HANDLE};
	VkImageView    colorImageView{VK_NULL_HANDLE};
};

/**
 * @brief Vulkan descriptor pool and layout definitions across pipeline scopes.
 */
struct RHIDescriptor {
	VkDescriptorPool             globalPool{VK_NULL_HANDLE};
	VkDescriptorSetLayout        perPassLayout{VK_NULL_HANDLE};
	VkDescriptorSetLayout        perMaterialLayout{VK_NULL_HANDLE};
	VkDescriptorSetLayout        perObjectLayout{VK_NULL_HANDLE};
	std::vector<VkDescriptorSet> activeSets;
};

/**
 * @brief Configuration parameters for RHI initialization and resource capacity limits.
 */
struct RHIConfig {
	uint8_t vulkanApiVersionMajor{1};
	uint8_t vulkanApiVersionMinor{3};
#ifdef NDEBUG
	bool enableValidationLayers{false};
#else
	bool enableValidationLayers{true};
#endif
	VkPhysicalDeviceType requestedDeviceType{VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU};

	uint8_t  maxFramesInFlight{2};
	uint32_t maxMaterialCount{1024};
	uint32_t maxRenderableCount{1048576};
};

/**
 * @brief Hardware and driver feature toggles queried during logical device creation.
 */
struct RHIFeatures {
	bool shaderDrawParameters    = false;
	bool dynamicRendering        = false;
	bool synchronization2        = false;
	bool sampleRateShading        = false;
	bool samplerAnisotropy        = false;
	bool extendedDynamicStateEXT = false;

	// Vulkan 1.2 Bindless Features
	bool descriptorIndexing                        = false;
	bool shaderSampledImageArrayNonUniformIndexing = false;
	bool descriptorBindingPartiallyBound           = false;
	bool descriptorBindingVariableDescriptorCount  = false;
	bool runtimeDescriptorArray                    = false;
	bool bufferDeviceAddress                       = false;

	[[nodiscard]] bool IsAllFeaturesSupported() const {
		const bool baseSupported = shaderDrawParameters && dynamicRendering && synchronization2 &&
		                           sampleRateShading && samplerAnisotropy && extendedDynamicStateEXT;
#ifdef DP_BINDLESS_GPU
		const bool bindlessSupported = descriptorIndexing && shaderSampledImageArrayNonUniformIndexing &&
		                               descriptorBindingPartiallyBound && descriptorBindingVariableDescriptorCount &&
		                               runtimeDescriptorArray && bufferDeviceAddress;
		return baseSupported && bindlessSupported;
#elif defined(DP_TRADITIONAL_GPU)
		return baseSupported;
#else
		return baseSupported;
#endif
	}
};

/**
 * @brief Device hardware limits, MSAA support, and supported formats.
 */
struct RHICapabilities {
	VkFormat              supportedDepthFormat{VK_FORMAT_UNDEFINED};
	VkSampleCountFlagBits maxSupportedMSAA{VK_SAMPLE_COUNT_1_BIT};
	float                 maxSamplerAnisotropy{1.0F};
	float                 timestampPeriod{1.0F};
	uint32_t              maxTextureDimension2D{0};
	uint32_t              minUniformBufferOffsetAlignment{0};
	bool                  supportsSRGBLinearBlit = false;
	RHIFeatures           features;
};

/**
 * @brief Synchronization primitives and command buffer for a single frame in flight.
 */
struct RHIFrameData {
	VkCommandBuffer commandBuffer{VK_NULL_HANDLE};
	VkSemaphore     imageAvailableSemaphore{VK_NULL_HANDLE};
	VkSemaphore     renderFinishedSemaphore{VK_NULL_HANDLE};
	VkFence         inFlightFence{VK_NULL_HANDLE};
};

/**
 * @brief Describes render target dimensions, surface format, depth format, and MSAA.
 */
struct RenderTargetConfig {
	VkExtent2D         extent{};
	VkSurfaceFormatKHR surfaceFormat{
		.format     = VK_FORMAT_B8G8R8A8_SRGB,
		.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
	};
	VkFormat              depthFormat    = VK_FORMAT_UNDEFINED;
	VkSampleCountFlagBits sampleCount    = VK_SAMPLE_COUNT_4_BIT;
	bool                  isVSyncEnabled = false;

	bool operator==(const RenderTargetConfig &other) const {
		return extent.width == other.extent.width && extent.height == other.extent.height &&
		       surfaceFormat.format == other.surfaceFormat.format &&
		       surfaceFormat.colorSpace == other.surfaceFormat.colorSpace && depthFormat == other.depthFormat &&
		       sampleCount == other.sampleCount && isVSyncEnabled == other.isVSyncEnabled;
	}

	bool operator!=(const RenderTargetConfig &other) const { return !(*this == other); }
};

/**
 * @brief Pipeline layout architecture types supported by the renderer.
 */
enum class PipelineLayoutType : uint8_t { UnlitGraphics = 0, LitGraphics, Count };

/**
 * @brief Hashable pipeline state object configuration key.
 */
struct PipelineConfig {
	Graphics::ShaderRHIHandle vertexShader{};
	Graphics::ShaderRHIHandle fragmentShader{};
	VkFormat                  colorFormat{VK_FORMAT_UNDEFINED};
	VkFormat                  depthFormat{VK_FORMAT_UNDEFINED};

	PipelineLayoutType layoutType : 2{PipelineLayoutType::LitGraphics};
	uint32_t           wireframe : 1{0};
	uint32_t           enableDepthTest : 1{1};
	uint32_t           enableDepthWrite : 1{1};
	uint32_t           enableDepthBias : 1{0};
	uint32_t           enableBlend : 1{1};
	uint32_t           cullMode : 3{VK_CULL_MODE_NONE};
	uint32_t           compareOp : 4{VK_COMPARE_OP_LESS};

	[[nodiscard]] uint32_t GetPackedState() const {
		return (static_cast<uint32_t>(layoutType) & 0x3) |
		       ((wireframe & 0x1) << 2) |
		       ((enableDepthTest & 0x1) << 3) |
		       ((enableDepthWrite & 0x1) << 4) |
		       ((enableDepthBias & 0x1) << 5) |
		       ((enableBlend & 0x1) << 6) |
		       ((cullMode & 0x7) << 7) |
		       ((compareOp & 0xF) << 10);
	}

	bool operator==(const PipelineConfig &other) const {
		return vertexShader == other.vertexShader && fragmentShader == other.fragmentShader &&
		       colorFormat == other.colorFormat && depthFormat == other.depthFormat &&
		       GetPackedState() == other.GetPackedState();
	}

	struct Hash {
		std::size_t operator()(const PipelineConfig &desc) const {
			std::size_t seed = 0;
			Utilities::HashCombine(seed, std::hash<Graphics::ShaderRHIHandle>{}(desc.vertexShader));
			Utilities::HashCombine(seed, std::hash<Graphics::ShaderRHIHandle>{}(desc.fragmentShader));
			Utilities::HashCombine(seed, std::hash<uint32_t>{}(static_cast<uint32_t>(desc.colorFormat)));
			Utilities::HashCombine(seed, std::hash<uint32_t>{}(static_cast<uint32_t>(desc.depthFormat)));
			Utilities::HashCombine(seed, std::hash<uint32_t>{}(desc.GetPackedState()));

			return seed;
		}
	};
};

/**
 * @brief Storage for pipeline layouts and compiled graphics pipelines.
 */
struct RHIPipelineCache {
	std::array<VkPipelineLayout, static_cast<uint32_t>(PipelineLayoutType::Count)> layouts{};
	std::unordered_map<PipelineConfig, VkPipeline, PipelineConfig::Hash>          pipelines;
};

/**
 * @brief Encapsulates a Vulkan buffer, device memory allocation, and mapped host pointer.
 */
struct RHIBuffer {
	VkBuffer       buffer{VK_NULL_HANDLE};
	VkDeviceMemory memory{VK_NULL_HANDLE};
	VkDeviceSize   size{0};
	void          *mappedData{nullptr};
};

/**
 * @brief Encapsulates a Vulkan image, device memory, image view, and sampler.
 */
struct RHITexture {
	VkImage        image{VK_NULL_HANDLE};
	VkDeviceMemory imageMemory{VK_NULL_HANDLE};
	VkImageView    imageView{VK_NULL_HANDLE};
	VkSampler      sampler{VK_NULL_HANDLE};

	uint32_t width{0};
	uint32_t height{0};
	uint32_t mipLevels{0};
	VkFormat format{VK_FORMAT_UNDEFINED};
};

/**
 * @brief Configuration parameters for creating a Vulkan texture sampler.
 */
struct VulkanSamplerConfig {
	VkFilter             magFilter{VK_FILTER_LINEAR};
	VkFilter             minFilter{VK_FILTER_LINEAR};
	VkSamplerMipmapMode  mipmapMode{VK_SAMPLER_MIPMAP_MODE_LINEAR};
	VkSamplerAddressMode addressModeU{VK_SAMPLER_ADDRESS_MODE_REPEAT};
	VkSamplerAddressMode addressModeV{VK_SAMPLER_ADDRESS_MODE_REPEAT};
	VkSamplerAddressMode addressModeW{VK_SAMPLER_ADDRESS_MODE_REPEAT};
	uint32_t             mipLevels{1};
	bool                 useAnisotropy{true};

	bool operator==(const VulkanSamplerConfig &other) const {
		return magFilter == other.magFilter && minFilter == other.minFilter && addressModeU == other.addressModeU &&
		       addressModeV == other.addressModeV && addressModeW == other.addressModeW &&
		       mipLevels == other.mipLevels && useAnisotropy == other.useAnisotropy;
	}
};

/**
 * @brief Hash functor for VulkanSamplerConfig.
 */
struct SamplerConfigHasher {
	std::size_t operator()(const VulkanSamplerConfig &k) const {
		std::size_t seed = 0;
		Utilities::HashCombine(seed, k.magFilter);
		Utilities::HashCombine(seed, k.minFilter);
		Utilities::HashCombine(seed, k.addressModeU);
		Utilities::HashCombine(seed, k.addressModeV);
		Utilities::HashCombine(seed, k.addressModeW);
		Utilities::HashCombine(seed, k.mipLevels);
		Utilities::HashCombine(seed, k.useAnisotropy);
		return seed;
	}
};
} // namespace DP::RHI
