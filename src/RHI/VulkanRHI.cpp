#include "Core/BenchmarkConfig.h"
#include "RHI/VulkanRHI.h"

#include "RHI/Vertex.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>

#ifdef _WIN32
#define VK_USE_PLATFORM_WIN32_KHR
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <map>
#include <set>

#include "Utilities/Logger.h"

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>

namespace {
namespace VulkanConstants {
const std::vector<const char *> ValidationLayers		 = {"VK_LAYER_KHRONOS_validation"};
const std::vector<const char *> RequiredDeviceExtensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
} // namespace VulkanConstants

using namespace DP;
VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(const VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
											 const VkDebugUtilsMessageTypeFlagsEXT			  messageType,
											 const VkDebugUtilsMessengerCallbackDataEXT	 *pCallbackData,
											 void										 *pUserData) {
	if (messageSeverity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
		DP_LOG_ERROR(std::format("[VULKAN VALIDATION] {}", pCallbackData->pMessage));
	} else if (messageSeverity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
		DP_LOG_WARN(std::format("[VULKAN VALIDATION] {}", pCallbackData->pMessage));
	}
	return VK_FALSE;
}

void PopulateDebugMessengerCreateInfo(VkDebugUtilsMessengerCreateInfoEXT &createInfo) {
	createInfo = {.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
				  .messageSeverity =
					  VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
				  .messageType	   = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
									 VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
									 VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
				  .pfnUserCallback = DebugCallback};
}

VkResult CreateDebugUtilsMessengerEXT(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT *pCreateInfo,
									  const VkAllocationCallbacks *pAllocator,
									  VkDebugUtilsMessengerEXT	  *pDebugMessenger) {
	const auto func = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
		vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
	if (func != nullptr) {
		return func(instance, pCreateInfo, pAllocator, pDebugMessenger);
	} else {
		return VK_ERROR_EXTENSION_NOT_PRESENT;
	}
}

void DestroyDebugUtilsMessengerEXT(VkInstance instance, VkDebugUtilsMessengerEXT debugMessenger,
								   const VkAllocationCallbacks *pAllocator) {
	const auto func = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
		vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
	if (func != nullptr) func(instance, debugMessenger, pAllocator);
}

bool CheckValidationLayerSupport(const std::vector<const char *> &validationLayers) {
	uint32_t layerCount{0};
	vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
	std::vector<VkLayerProperties> availableLayers(layerCount);
	vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data());

	for (const char *layerName : validationLayers) {
		bool layerFound = false;
		for (const auto &layerProperties : availableLayers) {
			if (std::string_view(layerName) == layerProperties.layerName) {
				layerFound = true;
				break;
			}
		}
		if (!layerFound) {
			return false;
		}
	}
	return true;
}

std::vector<const char *> GetRequiredExtensionNames(const bool isValidationLayersEnabled) {
	uint32_t	 glfwExtensionCount = 0;
	const char **glfwExtensions		= glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

	std::vector<const char *> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);
	if (isValidationLayersEnabled) {
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	}
	return extensions;
}

void CheckInstanceSupportsRequiredExtensions(const std::vector<const char *> &requiredExtensions) {
	uint32_t extensionCount = 0;
	if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan can't get extension count");
	}

	std::vector<VkExtensionProperties> availableExtensions(extensionCount);
	if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, availableExtensions.data()) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan can't get extension properties");
	}

	for (const char *requiredExtension : requiredExtensions) {
		bool found = false;

		for (const auto &extension : availableExtensions) {
			if (std::strcmp(requiredExtension, extension.extensionName) == 0) {
				found = true;
				break;
			}
		}

		if (!found) {
			DP_LOG_FATAL(std::format("Vulkan instance required extension not supported: {}", requiredExtension));
		}
	}
}

void LogEverySupportedExtensions() {
	uint32_t extensionCount = 0;
	vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
	std::vector<VkExtensionProperties> extensions(extensionCount);
	vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, extensions.data());

	DP_LOG_DEBUG("available extensions:\n");
	for (const auto &[extensionName, specVersion] : extensions) {
		DP_LOG_DEBUG(std::string(extensionName) + "\t" + std::to_string(specVersion));
	}
}

// Physical Device Helpers
bool AreRequiredExtensionsSupported(VkPhysicalDevice			 physicalDevice,
									const std::vector<const char *> &requestedExtensions) {
	uint32_t extensionCount{0};
	vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &extensionCount, nullptr);
	std::vector<VkExtensionProperties> availableExtensions(extensionCount);
	vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &extensionCount, availableExtensions.data());

	std::set<std::string> requiredExtensions(requestedExtensions.begin(), requestedExtensions.end());
	for (const auto &extension : availableExtensions) {
		requiredExtensions.erase(extension.extensionName);
	}
	return requiredExtensions.empty();
}

bool AreRequiredFeaturesSupported(VkPhysicalDevice physicalDevice, RHI::RHIFeatures &requestedFeatures) {
	VkPhysicalDeviceExtendedDynamicStateFeaturesEXT extendedDynamicStateFeaturesEXT{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT,
	};

	VkPhysicalDeviceVulkan12Features vulkan12Features{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
		.pNext = &extendedDynamicStateFeaturesEXT,
	};

	VkPhysicalDeviceVulkan13Features vulkan13Features{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.pNext = &vulkan12Features,
	};

	VkPhysicalDeviceVulkan11Features vulkan11Features{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
		.pNext = &vulkan13Features,
	};

	VkPhysicalDeviceFeatures2 features2{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
		.pNext = &vulkan11Features
	};

	vkGetPhysicalDeviceFeatures2(physicalDevice, &features2);

	requestedFeatures.shaderDrawParameters	  = vulkan11Features.shaderDrawParameters != VK_FALSE;
	requestedFeatures.dynamicRendering		  = vulkan13Features.dynamicRendering != VK_FALSE;
	requestedFeatures.synchronization2		  = vulkan13Features.synchronization2 != VK_FALSE;
	requestedFeatures.samplerAnisotropy		  = features2.features.samplerAnisotropy != VK_FALSE;
	requestedFeatures.sampleRateShading		  = features2.features.sampleRateShading != VK_FALSE;
	requestedFeatures.extendedDynamicStateEXT = extendedDynamicStateFeaturesEXT.extendedDynamicState != VK_FALSE;

	// Vulkan 1.2 Bindless Features
	requestedFeatures.descriptorIndexing                        = vulkan12Features.descriptorIndexing != VK_FALSE;
	requestedFeatures.shaderSampledImageArrayNonUniformIndexing = vulkan12Features.shaderSampledImageArrayNonUniformIndexing != VK_FALSE;
	requestedFeatures.descriptorBindingPartiallyBound           = vulkan12Features.descriptorBindingPartiallyBound != VK_FALSE;
	requestedFeatures.descriptorBindingVariableDescriptorCount  = vulkan12Features.descriptorBindingVariableDescriptorCount != VK_FALSE;
	requestedFeatures.runtimeDescriptorArray                    = vulkan12Features.runtimeDescriptorArray != VK_FALSE;
	requestedFeatures.bufferDeviceAddress                       = vulkan12Features.bufferDeviceAddress != VK_FALSE;

	return requestedFeatures.IsAllFeaturesSupported();
}

uint32_t
RatePhysicalDeviceSuitability(VkPhysicalDevice			 physicalDevice,
							  const VkPhysicalDeviceType requestedDeviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
	VkPhysicalDeviceProperties properties{};
	vkGetPhysicalDeviceProperties(physicalDevice, &properties);

	uint32_t score = 0;
	if (properties.deviceType == requestedDeviceType) {
		score += 1000;
	}
	score += properties.limits.maxImageDimension2D;

	return score;
}

// Logical Device Helpers
bool IsAnyQueueFamilyCapableGraphicsAndPresent(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface,
											   uint32_t &queueIndex) {
	uint32_t queueFamilyCount = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);

	std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
	vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());

	for (int i = 0; i < queueFamilies.size(); i++) {
		VkBool32				presentSupport{VK_FALSE};
		VkQueueFamilyProperties queueFamily = queueFamilies[i];
		if ((0U != (queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT)) &&
			(VK_SUCCESS == vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, i, surface, &presentSupport))) {
			queueIndex = i;
			return true;
		}
	}
	DP_LOG_FATAL("Vulkan can't find any queue families supports graphics and present!");
	return false;
}

// Swapchain Helpers
bool IsRequestedSurfaceFormatSupported(const std::vector<VkSurfaceFormatKHR> &supportedFormats,
									   const VkFormat formatToChoose, const VkColorSpaceKHR colorSpaceToChoose) {
	for (const auto &available : supportedFormats) {
		if (available.format == formatToChoose && available.colorSpace == colorSpaceToChoose) {
			return true;
		}
	}
	return false;
}

VkPresentModeKHR ChooseSwapPresentMode(const std::vector<VkPresentModeKHR> &supportedPresentModes,
									   const bool							isVSyncEnabled) {
	if (isVSyncEnabled) {
		for (const auto &available : supportedPresentModes) {
			if (available == VK_PRESENT_MODE_MAILBOX_KHR) {
				return available;
			}
		}
	} else {
		for (const auto &available : supportedPresentModes) {
			if (available == VK_PRESENT_MODE_IMMEDIATE_KHR) {
				return available;
			}
		}
		return VK_PRESENT_MODE_MAILBOX_KHR;
	}
	return VK_PRESENT_MODE_FIFO_KHR;
}

void SetDPIAwareSwapchainExtent(const VkSurfaceCapabilitiesKHR &capabilities, VkExtent2D &extent) {
	if (capabilities.currentExtent.width != UINT32_MAX) {
		return;
	} else {
		extent.width = std::clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
		extent.height =
			std::clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
	}
}

// Memory Helpers
uint32_t FindMemoryType(VkPhysicalDevice physicalDevice, const uint32_t typeFilter,
						const VkMemoryPropertyFlags properties) {
	VkPhysicalDeviceMemoryProperties memProperties;
	vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memProperties);

	for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
		const uint32_t typeBit = uint32_t{1} << i;
		if (((typeFilter & typeBit) != 0U) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
			return i;
		}
	}
	for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
		const uint32_t typeBit = uint32_t{1} << i;
		if ((typeFilter & typeBit) != 0U) {
			return i;
		}
	}
	DP_LOG_FATAL("Vulkan failed to find suitable memory type!");
	return 0;
}

// Command Helpers
VkCommandBuffer BeginSingleTimeCommands(VkDevice device, VkCommandPool commandPool) {
	const VkCommandBufferAllocateInfo allocInfo{
		.sType				= VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
		.commandPool		= commandPool,
		.level				= VK_COMMAND_BUFFER_LEVEL_PRIMARY,
		.commandBufferCount = 1,
	};

	VkCommandBuffer commandBuffer{nullptr};
	vkAllocateCommandBuffers(device, &allocInfo, &commandBuffer);

	constexpr VkCommandBufferBeginInfo beginInfo{
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};

	vkBeginCommandBuffer(commandBuffer, &beginInfo);
	return commandBuffer;
}

void EndSingleTimeCommands(VkDevice device, VkQueue queue, VkCommandPool commandPool, VkCommandBuffer commandBuffer) {
	vkEndCommandBuffer(commandBuffer);

	const VkSubmitInfo submitInfo{
		.sType				= VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.commandBufferCount = 1,
		.pCommandBuffers	= &commandBuffer,
	};

	vkQueueSubmit(queue, 1, &submitInfo, VK_NULL_HANDLE);
	vkQueueWaitIdle(queue);

	vkFreeCommandBuffers(device, commandPool, 1, &commandBuffer);
}

// Format Helpers
VkFormat FindSupportedFormat(VkPhysicalDevice device, const std::vector<VkFormat> &candidates,
							 const VkImageTiling tiling, const VkFormatFeatureFlags features) {
	for (const VkFormat format : candidates) {
		VkFormatProperties props;
		vkGetPhysicalDeviceFormatProperties(device, format, &props);

		if (tiling == VK_IMAGE_TILING_LINEAR && (props.linearTilingFeatures & features) == features) return format;
		if (tiling == VK_IMAGE_TILING_OPTIMAL && (props.optimalTilingFeatures & features) == features) return format;
	}

	DP_LOG_FATAL("Vulkan failed to find supported format for request!");
	return {};
}

// Image Transition Helpers
void TransitionImageLayout(VkCommandBuffer commandBuffer, VkImage image, const VkImageLayout oldLayout,
						   const VkImageLayout newLayout, VkAccessFlags2 srcAccessMask, VkAccessFlags2 dstAccessMask,
						   VkPipelineStageFlags2 srcStageMask, VkPipelineStageFlags2 dstStageMask,
						   const VkImageAspectFlags imageAspectFlags, const uint32_t mipLevels) {
	VkImageMemoryBarrier2 const barrier2{
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.srcStageMask = srcStageMask,
		.srcAccessMask = srcAccessMask,
		.dstStageMask = dstStageMask,
		.dstAccessMask = dstAccessMask,
		.oldLayout = oldLayout,
		.newLayout = newLayout,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = image,
		.subresourceRange{
			.aspectMask = imageAspectFlags,
			.baseMipLevel = 0,
			.levelCount = mipLevels,
			.baseArrayLayer = 0,
			.layerCount = 1,
		},
	};

	const VkDependencyInfo dependencyInfo{
		.sType					 = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.dependencyFlags		 = {},
		.imageMemoryBarrierCount = 1,
		.pImageMemoryBarriers	 = &barrier2,
	};

	vkCmdPipelineBarrier2(commandBuffer, &dependencyInfo);
}

// Mipmap Generation
void GenerateMipmaps(VkCommandBuffer commandBuffer, VkImage image, const int32_t width, const int32_t height,
					 const uint32_t mipLevels) {
	VkImageMemoryBarrier2 barrier {
		.sType				 = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image				 = image,
		.subresourceRange{
			.aspectMask		= VK_IMAGE_ASPECT_COLOR_BIT,
			.baseMipLevel	= 0,
			.levelCount		= 1,
			.baseArrayLayer = 0,
			.layerCount		= 1,
		},
	};

	const VkDependencyInfo dependencyInfo{
		.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.dependencyFlags = 0,
		.memoryBarrierCount = 0,
		.pMemoryBarriers = nullptr,
		.bufferMemoryBarrierCount = 0,
		.pBufferMemoryBarriers = nullptr,
		.imageMemoryBarrierCount = 1,
		.pImageMemoryBarriers = &barrier
	};

	int32_t mipWidth  = width;
	int32_t mipHeight = height;

	for (uint32_t i = 1; i < mipLevels; i++) {
		barrier.subresourceRange.baseMipLevel = i - 1;
		barrier.oldLayout					  = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.newLayout					  = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

		barrier.srcStageMask  = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;

		barrier.dstStageMask  = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;

		vkCmdPipelineBarrier2(commandBuffer, &dependencyInfo);

		VkImageBlit const blit{
			.srcSubresource{
				.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
				.mipLevel = i - 1,
				.baseArrayLayer = 0,
				.layerCount = 1,
			},
			.srcOffsets{{.x = 0, .y = 0, .z = 0}, {.x = mipWidth, .y = mipHeight, .z = 1}},
			.dstSubresource{
				.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
				.mipLevel = i,
				.baseArrayLayer = 0,
				.layerCount = 1,
			},
			.dstOffsets{
				{.x = 0, .y = 0, .z = 0},
				{
					.x = mipWidth > 1 ? mipWidth / 2 : 1,
					.y = mipHeight > 1 ? mipHeight / 2 : 1,
					.z = 1
				},
			}
		};

		vkCmdBlitImage(commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
					   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

		barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

		barrier.srcStageMask  = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;

		barrier.dstStageMask  = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;

		vkCmdPipelineBarrier2(commandBuffer, &dependencyInfo);

		if (mipWidth > 1) {
			mipWidth /= 2;
		}
		if (mipHeight > 1) {
			mipHeight /= 2;
		}
	}

	barrier.subresourceRange.baseMipLevel = mipLevels - 1;
	barrier.oldLayout					  = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	barrier.newLayout					  = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	barrier.srcStageMask  = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;

	barrier.dstStageMask  = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;

	vkCmdPipelineBarrier2(commandBuffer, &dependencyInfo);
}

// Multisampling Helpers
VkSampleCountFlagBits GetMaxUsableSampleCount(const VkPhysicalDeviceProperties &properties) {
	const VkSampleCountFlags counts =
		properties.limits.framebufferColorSampleCounts & properties.limits.framebufferDepthSampleCounts;
	if (0U != (counts & VK_SAMPLE_COUNT_64_BIT)) {
		return VK_SAMPLE_COUNT_64_BIT;
	}
	if (0U != (counts & VK_SAMPLE_COUNT_32_BIT)) {
		return VK_SAMPLE_COUNT_32_BIT;
	}
	if (0U != (counts & VK_SAMPLE_COUNT_16_BIT)) {
		return VK_SAMPLE_COUNT_16_BIT;
	}
	if (0U != (counts & VK_SAMPLE_COUNT_8_BIT)) {
		return VK_SAMPLE_COUNT_8_BIT;
	}
	if (0U != (counts & VK_SAMPLE_COUNT_4_BIT)) {
		return VK_SAMPLE_COUNT_4_BIT;
	}
	if (0U != (counts & VK_SAMPLE_COUNT_2_BIT)) {
		return VK_SAMPLE_COUNT_2_BIT;
	}
	return VK_SAMPLE_COUNT_1_BIT;
}
} // anonymous namespace

namespace DP::RHI {
void VulkanRHI::Initialize(GLFWwindow *windowHandle, const RHIConfig &rhiConfig,
						   const RenderTargetConfig &renderTargetConfig, const std::string_view applicationName) {
	ref_window			 = windowHandle;
	ref_config			 = rhiConfig;
	m_renderTargetConfig = renderTargetConfig;
	m_frames.resize(ref_config.maxFramesInFlight);

	CreateInstance(applicationName);
	if (ref_config.enableValidationLayers) {
		SetupDebugMessenger();
	}

	CreateSurface();
	PickPhysicalDevice();
	SetPhysicalDeviceCapabilities();
	CreateLogicalDevice();
	CreateSwapchain();
	CreateImageViews();
	CreateDescriptorSetLayout();
	CreatePipelineLayouts();
	CreateCommandPool();
	CreateColorResources();
	CreateDepthResources();

	// Recreate semaphores matching the updated swapchain image count
	for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
		if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(m_ctx.device, semaphore, nullptr);
	}
	m_renderFinishedSemaphores.resize(m_swapchainCtx.images.size());
	constexpr VkSemaphoreCreateInfo semaphoreInfo{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (size_t i = 0; i < m_renderFinishedSemaphores.size(); i++) {
		if (vkCreateSemaphore(m_ctx.device, &semaphoreInfo, nullptr, &m_renderFinishedSemaphores[i]) != VK_SUCCESS) {
			DP_LOG_FATAL("Vulkan failed to recreate render finished semaphore!");
		}
	}
	CreateDescriptorPool();
	CreateCommandBuffer();
	CreateSyncObjects();
	CreateQueryPool();

	InitializeImGui();

	DP_LOG_INFO("Vulkan Device Initialized.");
}

void VulkanRHI::Shutdown() {
	// Wait for GPU to finish pending work before cleanup
	vkDeviceWaitIdle(m_ctx.device);

	ShutdownImGui();

	// 1. Sync Objects & Query Pool
	if (m_timestampQueryPool != VK_NULL_HANDLE) {
		vkDestroyQueryPool(m_ctx.device, m_timestampQueryPool, nullptr);
		m_timestampQueryPool = VK_NULL_HANDLE;
	}
	for (auto &frame : m_frames) {
		if (frame.imageAvailableSemaphore != VK_NULL_HANDLE)
			vkDestroySemaphore(m_ctx.device, frame.imageAvailableSemaphore, nullptr);
		if (frame.inFlightFence != VK_NULL_HANDLE) vkDestroyFence(m_ctx.device, frame.inFlightFence, nullptr);
	}
	for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
		if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(m_ctx.device, semaphore, nullptr);
	}
	m_renderFinishedSemaphores.clear();

	// 2. Command Pool (implicitly frees allocated command buffers)
	if (m_commandPool != VK_NULL_HANDLE) vkDestroyCommandPool(m_ctx.device, m_commandPool, nullptr);

	// 3. Pipelines and Layouts
	for (auto &[config, pipeline] : m_pipelineCache.pipelines) {
		vkDestroyPipeline(m_ctx.device, pipeline, nullptr);
	}
	for (auto layout : m_pipelineCache.layouts) {
		if (layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(m_ctx.device, layout, nullptr);
	}

	// 4. Descriptor Pools & Layouts
	if (m_descriptorCtx.globalPool != VK_NULL_HANDLE)
		vkDestroyDescriptorPool(m_ctx.device, m_descriptorCtx.globalPool, nullptr);
	if (m_materialDescriptorPool != VK_NULL_HANDLE) {
		vkDestroyDescriptorPool(m_ctx.device, m_materialDescriptorPool, nullptr);
		m_materialDescriptorPool = VK_NULL_HANDLE;
	}
	if (m_descriptorCtx.perPassLayout != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(m_ctx.device, m_descriptorCtx.perPassLayout, nullptr);
	if (m_descriptorCtx.perMaterialLayout != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(m_ctx.device, m_descriptorCtx.perMaterialLayout, nullptr);
	if (m_descriptorCtx.perObjectLayout != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(m_ctx.device, m_descriptorCtx.perObjectLayout, nullptr);
	if (m_bindlessDescriptorLayout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout(m_ctx.device, m_bindlessDescriptorLayout, nullptr);
		m_bindlessDescriptorLayout = VK_NULL_HANDLE;
	}

	// 5. Samplers
	for (auto &[config, sampler] : m_samplers) {
		vkDestroySampler(m_ctx.device, sampler, nullptr);
	}

	// 6. SlotMap Resources (Buffers, Textures, Shaders)
	m_buffers.ForEach([this](RHIBuffer &buffer) {
		if (buffer.buffer != VK_NULL_HANDLE) vkDestroyBuffer(m_ctx.device, buffer.buffer, nullptr);
		if (buffer.memory != VK_NULL_HANDLE) vkFreeMemory(m_ctx.device, buffer.memory, nullptr);
	});
	m_buffers.Clear();

	m_textures.ForEach([this](RHITexture &texture) {
		if (texture.imageView != VK_NULL_HANDLE) vkDestroyImageView(m_ctx.device, texture.imageView, nullptr);
		if (texture.image != VK_NULL_HANDLE) vkDestroyImage(m_ctx.device, texture.image, nullptr);
		if (texture.imageMemory != VK_NULL_HANDLE) vkFreeMemory(m_ctx.device, texture.imageMemory, nullptr);
	});
	m_textures.Clear();

	m_shaderModules.ForEach([this](VkShaderModule &shaderModule) {
		if (shaderModule != VK_NULL_HANDLE) vkDestroyShaderModule(m_ctx.device, shaderModule, nullptr);
	});
	m_shaderModules.Clear();

	CleanupSwapchain(true);
	vkDestroyDevice(m_ctx.device, nullptr);

	if (ref_config.enableValidationLayers) {
		DestroyDebugUtilsMessengerEXT(m_ctx.instance, m_ctx.debugMessenger, nullptr);
	}

	vkDestroySurfaceKHR(m_ctx.instance, m_ctx.surface, nullptr);
	vkDestroyInstance(m_ctx.instance, nullptr);

	DP_LOG_INFO("Vulkan Device Shutdown.");
}

void VulkanRHI::DrawFrame(const std::function<void(VkCommandBuffer)> &drawCommands) {
	RHIFrameData &frame = m_frames[m_currentFrameIndex];

	const auto waitStart = std::chrono::high_resolution_clock::now();

	VkResult vkResult = vkWaitForFences(m_ctx.device, 1, &frame.inFlightFence, VK_TRUE, UINT64_MAX);
	if (vkResult != VK_SUCCESS) {
		DP_LOG_FATAL(std::format("Vulkan failed to wait for fence! VkResult: {}", static_cast<int>(vkResult)));
		if (ref_window) glfwSetWindowShouldClose(ref_window, GLFW_TRUE);
		return;
	}

	uint32_t imageIndex{0};
	vkResult = vkAcquireNextImageKHR(m_ctx.device, m_swapchainCtx.swapchain, UINT64_MAX, frame.imageAvailableSemaphore,
									 VK_NULL_HANDLE, &imageIndex);

	const auto waitEnd = std::chrono::high_resolution_clock::now();
	m_lastCpuWaitTimeMs = std::chrono::duration<double, std::milli>(waitEnd - waitStart).count();

	if (VK_ERROR_OUT_OF_DATE_KHR == vkResult) {
		RecreateSwapchain();
		return;
	} else if (VK_SUCCESS != vkResult && VK_SUBOPTIMAL_KHR != vkResult) {
		DP_LOG_FATAL(std::format("Vulkan failed to get next image from swapchain after semaphore! VkResult: {}", static_cast<int>(vkResult)));
		if (ref_window) glfwSetWindowShouldClose(ref_window, GLFW_TRUE);
		return;
	}

	// Read previous GPU execution timestamps for this frame slot (nanosecond precision)
	if (m_timestampQueryPool != VK_NULL_HANDLE && m_queryPoolInitialized[m_currentFrameIndex]) {
		uint64_t timestamps[2] = {0, 0};
		const VkResult queryResult = vkGetQueryPoolResults(
			m_ctx.device,
			m_timestampQueryPool,
			m_currentFrameIndex * 2,
			2,
			sizeof(timestamps),
			timestamps,
			sizeof(uint64_t),
			VK_QUERY_RESULT_64_BIT
		);
		if (queryResult == VK_SUCCESS && timestamps[1] >= timestamps[0]) {
			const uint64_t deltaTicks = timestamps[1] - timestamps[0];
			m_lastGpuTimeNs = static_cast<double>(deltaTicks) * static_cast<double>(m_timestampPeriod);
			m_lastGpuTimeMs = m_lastGpuTimeNs / 1000000.0;
		}
	}

	UpdateUniformBuffers(m_currentFrameIndex);

	vkResetFences(m_ctx.device, 1, &frame.inFlightFence);

	RecordCommandBuffer(imageIndex, drawCommands);

	VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
	VkSubmitInfo const	 submitInfo{
		.sType				  = VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.waitSemaphoreCount	  = 1,
		.pWaitSemaphores	  = &frame.imageAvailableSemaphore,
		.pWaitDstStageMask	  = waitStages,
		.commandBufferCount	  = 1,
		.pCommandBuffers	  = &frame.commandBuffer,
		.signalSemaphoreCount = 1,
		.pSignalSemaphores	  = &m_renderFinishedSemaphores[imageIndex],
	};
	const VkResult submitResult = vkQueueSubmit(m_ctx.graphicsQueue.queue, 1, &submitInfo, frame.inFlightFence);
	if (submitResult != VK_SUCCESS) {
		DP_LOG_FATAL(std::format("Vulkan failed submitting queue! VkResult: {}", static_cast<int>(submitResult)));
		if (ref_window) glfwSetWindowShouldClose(ref_window, GLFW_TRUE);
		return;
	}

	const VkPresentInfoKHR presentInfoKHR{
		.sType				= VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores	= &m_renderFinishedSemaphores[imageIndex],
		.swapchainCount		= 1,
		.pSwapchains		= &m_swapchainCtx.swapchain,
		.pImageIndices		= &imageIndex,
	};
	vkResult = vkQueuePresentKHR(m_ctx.pPresentQueue->queue, &presentInfoKHR);

	if (VK_SUBOPTIMAL_KHR == vkResult || VK_ERROR_OUT_OF_DATE_KHR == vkResult) {
		RecreateSwapchain();
	} else if (VK_SUCCESS != vkResult) {
		DP_LOG_FATAL(std::format("vkQueuePresentKHR returned an unexpected result! VkResult: {}", static_cast<int>(vkResult)));
		if (ref_window) glfwSetWindowShouldClose(ref_window, GLFW_TRUE);
	}

	m_currentFrameIndex = (m_currentFrameIndex + 1) % ref_config.maxFramesInFlight;
}

void VulkanRHI::UpdateUniformBuffers(const uint32_t currentImageIndex) {
	// Dynamic uniform buffer updates are handled in Renderer::UpdatePerObjectDynamicUBO
}

ErrorCode VulkanRHI::OnResize(const uint32_t width, const uint32_t height) {
	m_renderTargetConfig.extent.width  = width;
	m_renderTargetConfig.extent.height = height;
	RecreateSwapchain();
	return ErrorCode::kOk;
}

void *VulkanRHI::GetBufferMappedData(const Graphics::BufferRHIHandle bufferHandle) {
	return m_buffers.Get(bufferHandle).mappedData;
}

VkBuffer VulkanRHI::GetBuffer(const Graphics::BufferRHIHandle bufferHandle) const {
	return m_buffers.Get(bufferHandle).buffer;
}

VkDeviceAddress VulkanRHI::GetBufferDeviceAddress(const Graphics::BufferRHIHandle bufferHandle) const {
	if (!bufferHandle.IsValid()) return 0;

	VkBufferDeviceAddressInfo addressInfo{
		.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
		.buffer = m_buffers.Get(bufferHandle).buffer
	};

	return vkGetBufferDeviceAddress(m_ctx.device, &addressInfo);
}

VkPipelineLayout VulkanRHI::GetPipelineLayout(PipelineLayoutType type) const {
	return m_pipelineCache.layouts[static_cast<uint32_t>(type)];
}

VkPipeline VulkanRHI::GetPipeline(const PipelineConfig &config) const {
	auto it = m_pipelineCache.pipelines.find(config);
	return it != m_pipelineCache.pipelines.end() ? it->second : VK_NULL_HANDLE;
}

Graphics::ShaderRHIHandle VulkanRHI::CreateShader(const std::vector<char> &code) {
	VkShaderModule				   shaderModule;
	VkShaderModuleCreateInfo const createInfo{
		.sType	  = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
		.codeSize = code.size(),
		.pCode	  = reinterpret_cast<const uint32_t *>(code.data()),
	};
	if (vkCreateShaderModule(m_ctx.device, &createInfo, nullptr, &shaderModule) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan shader module can't create!");
	}

	return m_shaderModules.Add(shaderModule);
}

void VulkanRHI::CleanupSwapchain(const bool destroySwapchain) {
	if (m_attachments.colorImageView != VK_NULL_HANDLE)
		vkDestroyImageView(m_ctx.device, m_attachments.colorImageView, nullptr);
	if (m_attachments.colorImage != VK_NULL_HANDLE) vkDestroyImage(m_ctx.device, m_attachments.colorImage, nullptr);
	if (m_attachments.colorImageMemory != VK_NULL_HANDLE)
		vkFreeMemory(m_ctx.device, m_attachments.colorImageMemory, nullptr);

	if (m_attachments.depthImageView != VK_NULL_HANDLE)
		vkDestroyImageView(m_ctx.device, m_attachments.depthImageView, nullptr);
	if (m_attachments.depthImage != VK_NULL_HANDLE) vkDestroyImage(m_ctx.device, m_attachments.depthImage, nullptr);
	if (m_attachments.depthImageMemory != VK_NULL_HANDLE)
		vkFreeMemory(m_ctx.device, m_attachments.depthImageMemory, nullptr);

	m_attachments = {};

	for (VkImageView imageView : m_swapchainCtx.imageViews) {
		vkDestroyImageView(m_ctx.device, imageView, nullptr);
	}
	m_swapchainCtx.imageViews.clear();
	m_swapchainCtx.images.clear();
	if (destroySwapchain && VK_NULL_HANDLE != m_swapchainCtx.swapchain) {
		vkDestroySwapchainKHR(m_ctx.device, m_swapchainCtx.swapchain, nullptr);
	}
	m_swapchainCtx.swapchain = VK_NULL_HANDLE;

	if (destroySwapchain) {
		for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
			if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(m_ctx.device, semaphore, nullptr);
		}
		m_renderFinishedSemaphores.clear();
	}
}

void VulkanRHI::RecreateSwapchain() {
	vkDeviceWaitIdle(m_ctx.device);

	VkSwapchainKHR oldSwapchain = m_swapchainCtx.swapchain;
	CleanupSwapchain(false);

	CreateSwapchain(oldSwapchain);
	CreateImageViews();
	CreateColorResources();
	CreateDepthResources();

	// Recreate semaphores matching the updated swapchain image count
	for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
		if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(m_ctx.device, semaphore, nullptr);
	}
	m_renderFinishedSemaphores.resize(m_swapchainCtx.images.size());
	constexpr VkSemaphoreCreateInfo semaphoreInfo{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (size_t i = 0; i < m_renderFinishedSemaphores.size(); i++) {
		if (vkCreateSemaphore(m_ctx.device, &semaphoreInfo, nullptr, &m_renderFinishedSemaphores[i]) != VK_SUCCESS) {
			DP_LOG_FATAL("Vulkan failed to recreate render finished semaphore!");
		}
	}


}

void VulkanRHI::CreateInstance(std::string_view applicationName) {
#if !NDEBUG
	LogEverySupportedExtensions();
#endif

	if (ref_config.enableValidationLayers && !CheckValidationLayerSupport(VulkanConstants::ValidationLayers)) {
		DP_LOG_FATAL("Vulkan validation layers requested, but not available!");
	}

	const VkApplicationInfo appInfo{
		.sType				= VK_STRUCTURE_TYPE_APPLICATION_INFO,
		.pApplicationName	= applicationName.data(),
		.applicationVersion = VK_MAKE_VERSION(1, 0, 0),
		.pEngineName		= "No Engine",
		.engineVersion		= VK_MAKE_VERSION(1, 0, 0),
		.apiVersion			= VK_MAKE_VERSION(ref_config.vulkanApiVersionMajor, ref_config.vulkanApiVersionMinor, 0),
	};

	const auto requiredExtensionNames = GetRequiredExtensionNames(ref_config.enableValidationLayers);
	CheckInstanceSupportsRequiredExtensions(requiredExtensionNames);

	VkInstanceCreateInfo createInfo{
		.sType					 = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
		.pApplicationInfo		 = &appInfo,
		.enabledExtensionCount	 = static_cast<uint32_t>(requiredExtensionNames.size()),
		.ppEnabledExtensionNames = requiredExtensionNames.data(),
	};

	VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
	if (ref_config.enableValidationLayers) {
		createInfo.enabledLayerCount   = static_cast<uint32_t>(VulkanConstants::ValidationLayers.size());
		createInfo.ppEnabledLayerNames = VulkanConstants::ValidationLayers.data();

		PopulateDebugMessengerCreateInfo(debugCreateInfo);
		createInfo.pNext = &debugCreateInfo;
	} else {
		createInfo.enabledLayerCount = 0;
		createInfo.pNext			 = nullptr;
	}

	if (vkCreateInstance(&createInfo, nullptr, &m_ctx.instance) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create instance!");
	}
}

void VulkanRHI::SetupDebugMessenger() {
	VkDebugUtilsMessengerCreateInfoEXT createInfo;
	PopulateDebugMessengerCreateInfo(createInfo);

	if (CreateDebugUtilsMessengerEXT(m_ctx.instance, &createInfo, nullptr, &m_ctx.debugMessenger) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to set up debug messenger!");
	}
}

void VulkanRHI::CreateSurface() {
	if (glfwCreateWindowSurface(m_ctx.instance, ref_window, nullptr, &m_ctx.surface) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create window surface!");
	}
}

void VulkanRHI::PickPhysicalDevice() {
	uint32_t deviceCount = 0;
	vkEnumeratePhysicalDevices(m_ctx.instance, &deviceCount, nullptr);
	if (deviceCount == 0) {
		DP_LOG_FATAL("Vulkan failed to find GPUs with Vulkan support!");
	}

	std::vector<VkPhysicalDevice> devices(deviceCount);
	vkEnumeratePhysicalDevices(m_ctx.instance, &deviceCount, devices.data());

	if (deviceCount < 2) {
		if (IsPhysicalDeviceSuitable(devices[0])) {
			m_ctx.physicalDevice = devices[0];
		}
	} else {
		std::multimap<uint32_t, VkPhysicalDevice> candidates;
		for (VkPhysicalDevice device : devices) {
			if (IsPhysicalDeviceSuitable(device)) {
				uint32_t score = RatePhysicalDeviceSuitability(device, ref_config.requestedDeviceType);
				candidates.insert(std::make_pair(score, device));
			}
		}

		if (!candidates.empty() && candidates.rbegin()->first > 0) {
			m_ctx.physicalDevice = candidates.rbegin()->second;
		}
	}

	if (m_ctx.physicalDevice == VK_NULL_HANDLE) {
		DP_LOG_FATAL("Vulkan failed to find a suitable GPU!");
	}
}

bool VulkanRHI::IsPhysicalDeviceSuitable(VkPhysicalDevice physicalDevice) {
	VkPhysicalDeviceProperties properties{};
	vkGetPhysicalDeviceProperties(physicalDevice, &properties);

	const bool isSupportsVulkan13 =
		properties.apiVersion >= VK_MAKE_VERSION(ref_config.vulkanApiVersionMajor, ref_config.vulkanApiVersionMinor, 0);
	const bool isAnyQueueSupportsBothGraphicsAndPresent =
		IsAnyQueueFamilyCapableGraphicsAndPresent(physicalDevice, m_ctx.surface, m_ctx.graphicsQueue.familyIndex);
	const bool isHasRequiredExtensions =
		AreRequiredExtensionsSupported(physicalDevice, VulkanConstants::RequiredDeviceExtensions);
	const bool isHasRequiredFeatures = AreRequiredFeaturesSupported(physicalDevice, m_capabilities.features);

	return isSupportsVulkan13 && isAnyQueueSupportsBothGraphicsAndPresent && isHasRequiredExtensions &&
		   isHasRequiredFeatures;
}

void VulkanRHI::SetPhysicalDeviceCapabilities() {
	VkPhysicalDeviceProperties properties;
	vkGetPhysicalDeviceProperties(m_ctx.physicalDevice, &properties);

	m_capabilities.maxSupportedMSAA		 = GetMaxUsableSampleCount(properties);
	m_capabilities.maxTextureDimension2D = properties.limits.maxImageDimension2D;
	m_capabilities.maxSamplerAnisotropy	 = properties.limits.maxSamplerAnisotropy;

	VkFormatProperties formatProperties;
	vkGetPhysicalDeviceFormatProperties(m_ctx.physicalDevice, VK_FORMAT_R8G8B8A8_SRGB, &formatProperties);

	if (0U != (formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) {
		m_capabilities.supportsSRGBLinearBlit = true;
	} else {
		m_capabilities.supportsSRGBLinearBlit = false;
		DP_LOG_ERROR("Vulkan device texture image format does not support linear blitting");
	}

	m_capabilities.supportedDepthFormat = FindSupportedFormat(
		m_ctx.physicalDevice, {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT},
		VK_IMAGE_TILING_OPTIMAL, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
	m_capabilities.minUniformBufferOffsetAlignment = properties.limits.minUniformBufferOffsetAlignment;
	m_capabilities.timestampPeriod = properties.limits.timestampPeriod;
	m_timestampPeriod = properties.limits.timestampPeriod;
}

void VulkanRHI::CreateLogicalDevice() {
	IsAnyQueueFamilyCapableGraphicsAndPresent(m_ctx.physicalDevice, m_ctx.surface, m_ctx.graphicsQueue.familyIndex);
	constexpr float				  queuePriority = 1.0F;
	VkDeviceQueueCreateInfo const deviceQueueCreateInfo{
		.sType			  = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
		.queueFamilyIndex = m_ctx.graphicsQueue.familyIndex,
		.queueCount		  = 1,
		.pQueuePriorities = &queuePriority,
	};

	// Enable Vulkan 1.3, 1.2, and extended dynamic state features
	VkPhysicalDeviceExtendedDynamicStateFeaturesEXT extendedDynamicStateFeaturesEXT{
		.sType				  = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT,
		.extendedDynamicState = VK_TRUE,
	};

	VkPhysicalDeviceVulkan13Features vulkan13Features{
		.sType			  = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.pNext			  = &extendedDynamicStateFeaturesEXT,
		.synchronization2 = VK_TRUE,
		.dynamicRendering = VK_TRUE,
	};

	VkPhysicalDeviceVulkan12Features vulkan12Features{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
		.pNext = &vulkan13Features,
		.hostQueryReset = VK_TRUE,
	};

#ifdef DP_BINDLESS_GPU
	vulkan12Features.descriptorIndexing = VK_TRUE;
	vulkan12Features.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
	vulkan12Features.descriptorBindingPartiallyBound = VK_TRUE;
	vulkan12Features.descriptorBindingVariableDescriptorCount = VK_TRUE;
	vulkan12Features.runtimeDescriptorArray = VK_TRUE;
	vulkan12Features.bufferDeviceAddress = VK_TRUE;
#endif

	VkPhysicalDeviceVulkan11Features vulkan11Features{
		.sType				  = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
		.pNext				  = &vulkan12Features,
		.shaderDrawParameters = VK_TRUE,
	};

	VkPhysicalDeviceFeatures2 features2{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
										.pNext = &vulkan11Features,
										.features{
											.sampleRateShading = VK_TRUE,
											.samplerAnisotropy = VK_TRUE,
										}};

	VkDeviceCreateInfo createInfo{
		.sType					 = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
		.pNext					 = &features2,
		.queueCreateInfoCount	 = 1,
		.pQueueCreateInfos		 = &deviceQueueCreateInfo,
		.enabledExtensionCount	 = static_cast<uint32_t>(VulkanConstants::RequiredDeviceExtensions.size()),
		.ppEnabledExtensionNames = VulkanConstants::RequiredDeviceExtensions.data(),
		.pEnabledFeatures		 = nullptr,
	};

	if (ref_config.enableValidationLayers) {
		createInfo.enabledLayerCount   = static_cast<uint32_t>(VulkanConstants::ValidationLayers.size());
		createInfo.ppEnabledLayerNames = VulkanConstants::ValidationLayers.data();
	} else {
		createInfo.enabledLayerCount = 0;
	}

	if (vkCreateDevice(m_ctx.physicalDevice, &createInfo, nullptr, &m_ctx.device) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create logical device!");
	}

	m_ctx.pPresentQueue = &m_ctx.graphicsQueue;
	vkGetDeviceQueue(m_ctx.device, m_ctx.graphicsQueue.familyIndex, 0, &m_ctx.graphicsQueue.queue);
	vkGetDeviceQueue(m_ctx.device, m_ctx.pPresentQueue->familyIndex, 0, &m_ctx.pPresentQueue->queue);
}

void VulkanRHI::CreateSwapchain(VkSwapchainKHR oldSwapchain) {
	const SwapChainSupport supportDetails = QuerySwapChainSupport(m_ctx.physicalDevice);

	if (!IsRequestedSurfaceFormatSupported(supportDetails.formats, m_renderTargetConfig.surfaceFormat.format,
										   m_renderTargetConfig.surfaceFormat.colorSpace)) {
		DP_LOG_FATAL("Vulkan requested surface format not supported!");
	}
	const VkPresentModeKHR presentMode =
		ChooseSwapPresentMode(supportDetails.presentModes, m_renderTargetConfig.isVSyncEnabled);
	SetDPIAwareSwapchainExtent(supportDetails.capabilities, m_renderTargetConfig.extent);

	uint32_t minImageCount = supportDetails.capabilities.minImageCount + 1;
	if (supportDetails.capabilities.maxImageCount > 0 && minImageCount > supportDetails.capabilities.maxImageCount) {
		minImageCount = supportDetails.capabilities.maxImageCount;
	}

	const VkSwapchainCreateInfoKHR createInfo{
		.sType			  = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
		.surface		  = m_ctx.surface,
		.minImageCount	  = minImageCount,
		.imageFormat	  = m_renderTargetConfig.surfaceFormat.format,
		.imageColorSpace  = m_renderTargetConfig.surfaceFormat.colorSpace,
		.imageExtent	  = VkExtent2D{m_renderTargetConfig.extent.width, m_renderTargetConfig.extent.height},
		.imageArrayLayers = 1,
		.imageUsage		  = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
		.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
		.preTransform	  = supportDetails.capabilities.currentTransform,
		.compositeAlpha	  = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
		.presentMode	  = presentMode,
		.clipped		  = VK_TRUE,
		.oldSwapchain	  = oldSwapchain,
	};

	if (vkCreateSwapchainKHR(m_ctx.device, &createInfo, nullptr, &m_swapchainCtx.swapchain) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create swapchain!");
	}

	if (VK_NULL_HANDLE != oldSwapchain) {
		vkDestroySwapchainKHR(m_ctx.device, oldSwapchain, nullptr);
	}

	vkGetSwapchainImagesKHR(m_ctx.device, m_swapchainCtx.swapchain, &minImageCount, nullptr);
	m_swapchainCtx.images.resize(minImageCount);
	vkGetSwapchainImagesKHR(m_ctx.device, m_swapchainCtx.swapchain, &minImageCount, m_swapchainCtx.images.data());
}

SwapChainSupport VulkanRHI::QuerySwapChainSupport(VkPhysicalDevice physicalDevice) const {
	SwapChainSupport details;
	vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, m_ctx.surface, &details.capabilities);

	uint32_t formatCount{0};
	vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, m_ctx.surface, &formatCount, nullptr);

	if (0 != formatCount) {
		details.formats.resize(formatCount);
		vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, m_ctx.surface, &formatCount, details.formats.data());
	}

	uint32_t presentModeCount{0};
	vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, m_ctx.surface, &presentModeCount, nullptr);

	if (0 != presentModeCount) {
		details.presentModes.resize(presentModeCount);
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, m_ctx.surface, &presentModeCount,
												  details.presentModes.data());
	}

	return details;
}

void VulkanRHI::CreateImageViews() {
	m_swapchainCtx.imageViews.resize(m_swapchainCtx.images.size());
	for (size_t i = 0; i < m_swapchainCtx.images.size(); i++) {
		m_swapchainCtx.imageViews[i] = CreateImageView(
			m_swapchainCtx.images[i], m_renderTargetConfig.surfaceFormat.format, VK_IMAGE_ASPECT_COLOR_BIT, 1);
	}
}

VkImageView VulkanRHI::CreateImageView(VkImage image, const VkFormat format, const VkImageAspectFlags aspectFlags,
									   const uint32_t mipLevels) const {
	if (image == VK_NULL_HANDLE) {
		return VK_NULL_HANDLE;
	}
	VkImageViewCreateInfo const imageViewCreateInfo{.sType	  = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
													.image	  = image,
													.viewType = VK_IMAGE_VIEW_TYPE_2D,
													.format	  = format,
													.components{
														.r = VK_COMPONENT_SWIZZLE_IDENTITY,
														.g = VK_COMPONENT_SWIZZLE_IDENTITY,
														.b = VK_COMPONENT_SWIZZLE_IDENTITY,
														.a = VK_COMPONENT_SWIZZLE_IDENTITY,
													},
													.subresourceRange{
														.aspectMask		= aspectFlags,
														.baseMipLevel	= 0,
														.levelCount		= mipLevels,
														.baseArrayLayer = 0,
														.layerCount		= 1,
													}};

	VkImageView imageView{VK_NULL_HANDLE};
	if (vkCreateImageView(m_ctx.device, &imageViewCreateInfo, nullptr, &imageView) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create image view!");
	}
	return imageView;
}

void VulkanRHI::CreatePipeline(const PipelineConfig &config) {
	if (m_pipelineCache.pipelines.contains(config)) {
		return;
	}

	VkShaderModule vertModule = m_shaderModules.Get(config.vertexShader);
	VkShaderModule fragModule = m_shaderModules.Get(config.fragmentShader);

	VkPipelineShaderStageCreateInfo const vertShaderStageInfo{
		.sType	= VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		.stage	= VK_SHADER_STAGE_VERTEX_BIT,
		.module = vertModule,
		.pName	= "main",
	};

	const VkPipelineShaderStageCreateInfo fragShaderStageInfo{
		.sType	= VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		.stage	= VK_SHADER_STAGE_FRAGMENT_BIT,
		.module = fragModule,
		.pName	= "main",
	};

	VkPipelineShaderStageCreateInfo const shaderStages[] = {vertShaderStageInfo, fragShaderStageInfo};

#ifdef DP_BINDLESS_GPU
	VkPipelineVertexInputStateCreateInfo vertexInputCreateInfo{
		.sType							 = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount	 = 0,
		.pVertexBindingDescriptions		 = nullptr,
		.vertexAttributeDescriptionCount = 0,
		.pVertexAttributeDescriptions	 = nullptr,
	};
#else
	auto								 bindingDescription	   = Vertex::GetBindingDescription();
	auto								 attributeDescriptions = Vertex::GetAttributeDescriptions();
	VkPipelineVertexInputStateCreateInfo vertexInputCreateInfo{
		.sType							 = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount	 = 1,
		.pVertexBindingDescriptions		 = &bindingDescription,
		.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributeDescriptions.size()),
		.pVertexAttributeDescriptions	 = attributeDescriptions.data(),
	};
#endif

	VkPipelineInputAssemblyStateCreateInfo inputAssemblyCreateInfo{
		.sType					= VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		.topology				= VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		.primitiveRestartEnable = VK_FALSE,
	};

	VkPipelineViewportStateCreateInfo viewportCreateInfo{
		.sType		   = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		.viewportCount = 1,
		.scissorCount  = 1,
	};

	VkPipelineRasterizationStateCreateInfo rasterizerCreateInfo{
		.sType					 = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.depthClampEnable		 = VK_FALSE,
		.rasterizerDiscardEnable = VK_FALSE,
		.polygonMode			 = config.wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL,
		.cullMode				 = static_cast<VkCullModeFlags>(config.cullMode),
		.frontFace				 = VK_FRONT_FACE_CLOCKWISE,
		.depthBiasEnable		 = config.enableDepthBias,
		.lineWidth				 = 1.0F,
	};

	const VkPipelineMultisampleStateCreateInfo multisampling{
		.sType				  = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = m_renderTargetConfig.sampleCount,
		.sampleShadingEnable  = (m_renderTargetConfig.sampleCount > VK_SAMPLE_COUNT_1_BIT) ? VK_TRUE : VK_FALSE,
		.minSampleShading     = 0.2f,
	};

	const VkPipelineDepthStencilStateCreateInfo depthStencil{
		.sType				   = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable	   = config.enableDepthTest,
		.depthWriteEnable	   = config.enableDepthWrite,
		.depthCompareOp		   = static_cast<VkCompareOp>(config.compareOp),
		.depthBoundsTestEnable = VK_FALSE,
		.stencilTestEnable	   = VK_FALSE,
	};

	constexpr VkPipelineColorBlendAttachmentState colorBlendAttachment{
		.blendEnable = VK_FALSE,
		.colorWriteMask =
			VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
	};

	VkPipelineColorBlendStateCreateInfo colorBlending{
		.sType			 = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 1,
		.pAttachments	 = &colorBlendAttachment,
	};

	std::vector<VkDynamicState> dynamicStates = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
	if (config.enableDepthBias) {
		dynamicStates.push_back(VK_DYNAMIC_STATE_DEPTH_BIAS);
	}
	const VkPipelineDynamicStateCreateInfo dynamicStateCreateInfo{
		.sType			   = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
		.pDynamicStates	   = dynamicStates.data(),
	};

	VkPipelineLayout layout = m_pipelineCache.layouts[static_cast<uint32_t>(config.layoutType)];

	VkPipelineRenderingCreateInfo pipelineRenderingInfo{
		.sType					 = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
		.colorAttachmentCount	 = 1,
		.pColorAttachmentFormats = &m_renderTargetConfig.surfaceFormat.format,
		.depthAttachmentFormat   = m_capabilities.supportedDepthFormat,
	};

	VkGraphicsPipelineCreateInfo const pipelineInfo{
		.sType				 = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		.pNext				 = &pipelineRenderingInfo,
		.stageCount			 = 2,
		.pStages			 = shaderStages,
		.pVertexInputState	 = &vertexInputCreateInfo,
		.pInputAssemblyState = &inputAssemblyCreateInfo,
		.pViewportState		 = &viewportCreateInfo,
		.pRasterizationState = &rasterizerCreateInfo,
		.pMultisampleState	 = &multisampling,
		.pDepthStencilState	 = &depthStencil,
		.pColorBlendState	 = &colorBlending,
		.pDynamicState		 = &dynamicStateCreateInfo,
		.layout				 = layout,
		.renderPass			 = VK_NULL_HANDLE,
	};

	VkPipeline pipeline;
	if (vkCreateGraphicsPipelines(m_ctx.device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create custom graphics pipeline!");
	}
	m_pipelineCache.pipelines[config] = pipeline;
}

void VulkanRHI::CreateCommandPool() {
	const VkCommandPoolCreateInfo poolInfo{
		.sType			  = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.flags			  = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT | VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
		.queueFamilyIndex = m_ctx.graphicsQueue.familyIndex,
	};

	if (vkCreateCommandPool(m_ctx.device, &poolInfo, nullptr, &m_commandPool) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create graphics command pool!");
	}
}

void VulkanRHI::CreateCommandBuffer() {
	for (size_t i = 0; i < m_frames.size(); i++) {
		const VkCommandBufferAllocateInfo allocInfo{
			.sType				= VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.commandPool		= m_commandPool,
			.level				= VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};

		if (vkAllocateCommandBuffers(m_ctx.device, &allocInfo, &m_frames[i].commandBuffer) != VK_SUCCESS) {
			DP_LOG_FATAL("Vulkan failed to allocate command buffer for frame!");
		}
	}
}

Graphics::BufferRHIHandle VulkanRHI::CreateDeviceBuffer(const VkDeviceSize size, const VkBufferUsageFlags usage,
														const void *data) {
	RHIBuffer newBuffer{
		.buffer     = VK_NULL_HANDLE,
		.memory     = VK_NULL_HANDLE,
		.size       = size,
		.mappedData = nullptr,
	};

	CreateRawBuffer(newBuffer.buffer, newBuffer.memory, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
					VK_SHARING_MODE_EXCLUSIVE, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

	if (data != nullptr) {
		VkBuffer	   stagingBuffer{VK_NULL_HANDLE};
		VkDeviceMemory stagingMemory{VK_NULL_HANDLE};

		CreateRawBuffer(stagingBuffer, stagingMemory, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE,
						VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

		void *mappedData = nullptr;
		vkMapMemory(m_ctx.device, stagingMemory, 0, size, 0, &mappedData);
		memcpy(mappedData, data, size);
		vkUnmapMemory(m_ctx.device, stagingMemory);

		CopyBuffer(stagingBuffer, newBuffer.buffer, size);

		vkDestroyBuffer(m_ctx.device, stagingBuffer, nullptr);
		vkFreeMemory(m_ctx.device, stagingMemory, nullptr);
	}

	return m_buffers.Add(newBuffer);
}

Graphics::BufferRHIHandle VulkanRHI::CreateHostBuffer(const VkDeviceSize size, const VkBufferUsageFlags usage,
													  const void *data) {
	RHIBuffer newBuffer{.size = size};
	CreateRawBuffer(newBuffer.buffer, newBuffer.memory, size, usage, VK_SHARING_MODE_EXCLUSIVE,
					VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

	vkMapMemory(m_ctx.device, newBuffer.memory, 0, size, 0, &newBuffer.mappedData);

	if (data != nullptr) {
		memcpy(newBuffer.mappedData, data, size);
	}

	return m_buffers.Add(newBuffer);
}

void VulkanRHI::DestroyBuffer(const Graphics::BufferRHIHandle bufferHandle) {
	if (!bufferHandle.IsValid() || !m_buffers.Has(bufferHandle)) {
		return;
	}
	RHIBuffer &buffer = m_buffers.Get(bufferHandle);
	if (buffer.mappedData != nullptr) {
		vkUnmapMemory(m_ctx.device, buffer.memory);
		buffer.mappedData = nullptr;
	}
	if (buffer.buffer != VK_NULL_HANDLE) {
		vkDestroyBuffer(m_ctx.device, buffer.buffer, nullptr);
		buffer.buffer = VK_NULL_HANDLE;
	}
	if (buffer.memory != VK_NULL_HANDLE) {
		vkFreeMemory(m_ctx.device, buffer.memory, nullptr);
		buffer.memory = VK_NULL_HANDLE;
	}
	m_buffers.Remove(bufferHandle);
}

void VulkanRHI::WaitIdle() const {
	if (m_ctx.device != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(m_ctx.device);
	}
}

void VulkanRHI::CreateRawBuffer(VkBuffer &buffer, VkDeviceMemory &bufferMemory, const VkDeviceSize size,
								const VkBufferUsageFlags usage, const VkSharingMode sharingMode,
								const VkMemoryPropertyFlags properties) const {
	buffer = VK_NULL_HANDLE;
	bufferMemory = VK_NULL_HANDLE;

	VkBufferUsageFlags finalUsage = usage;
#ifdef DP_BINDLESS_GPU
	finalUsage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
#endif

	const VkBufferCreateInfo bufferInfo{
		.sType		 = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
		.size		 = size,
		.usage		 = finalUsage,
		.sharingMode = sharingMode,
	};

	if (vkCreateBuffer(m_ctx.device, &bufferInfo, nullptr, &buffer) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create buffer!");
		return;
	}

	VkMemoryRequirements memRequirements;
	vkGetBufferMemoryRequirements(m_ctx.device, buffer, &memRequirements);

	VkMemoryAllocateFlagsInfo allocFlagsInfo{
		.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
		.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT,
	};
	
	VkMemoryAllocateInfo allocInfo{
		.sType			 = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
		.pNext           = (finalUsage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) ? &allocFlagsInfo : nullptr,
		.allocationSize	 = memRequirements.size,
		.memoryTypeIndex = FindMemoryType(m_ctx.physicalDevice, memRequirements.memoryTypeBits, properties),
	};

	VkResult allocRes = vkAllocateMemory(m_ctx.device, &allocInfo, nullptr, &bufferMemory);
	if (allocRes != VK_SUCCESS && (properties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
		allocInfo.memoryTypeIndex = FindMemoryType(m_ctx.physicalDevice, memRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
		allocRes = vkAllocateMemory(m_ctx.device, &allocInfo, nullptr, &bufferMemory);
	}
	if (allocRes != VK_SUCCESS) {
		DP_LOG_FATAL(std::format("Vulkan failed to allocate buffer memory! VkResult: {}, size: {}",
		                         static_cast<int>(allocRes), memRequirements.size));
		vkDestroyBuffer(m_ctx.device, buffer, nullptr);
		buffer = VK_NULL_HANDLE;
		return;
	}

	if (vkBindBufferMemory(m_ctx.device, buffer, bufferMemory, 0) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to bind buffer memory!");
		vkFreeMemory(m_ctx.device, bufferMemory, nullptr);
		bufferMemory = VK_NULL_HANDLE;
		vkDestroyBuffer(m_ctx.device, buffer, nullptr);
		buffer = VK_NULL_HANDLE;
		return;
	}
}

void VulkanRHI::CopyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, const VkDeviceSize size,
						   const VkDeviceSize dstOffset) const {
	const VkCommandBuffer commandBuffer = BeginSingleTimeCommands(m_ctx.device, m_commandPool);
	const VkBufferCopy	  copyRegion{
		.srcOffset = 0,
		.dstOffset = dstOffset,
		.size	   = size,
	};
	vkCmdCopyBuffer(commandBuffer, srcBuffer, dstBuffer, 1, &copyRegion);
	EndSingleTimeCommands(m_ctx.device, m_ctx.graphicsQueue.queue, m_commandPool, commandBuffer);
}

void VulkanRHI::CreateColorResources() {
	CreateImage(m_attachments.colorImage, m_attachments.colorImageMemory, m_renderTargetConfig.extent.width,
				m_renderTargetConfig.extent.height, 1, m_renderTargetConfig.sampleCount,
				m_renderTargetConfig.surfaceFormat.format, VK_IMAGE_TILING_OPTIMAL,
				VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	m_attachments.colorImageView = CreateImageView(m_attachments.colorImage, m_renderTargetConfig.surfaceFormat.format,
												   VK_IMAGE_ASPECT_COLOR_BIT, 1);
}

void VulkanRHI::CreateDepthResources() {
	const VkFormat depthFormat = m_capabilities.supportedDepthFormat;
	CreateImage(m_attachments.depthImage, m_attachments.depthImageMemory, m_renderTargetConfig.extent.width,
				m_renderTargetConfig.extent.height, 1, m_renderTargetConfig.sampleCount, depthFormat,
				VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	m_attachments.depthImageView = CreateImageView(m_attachments.depthImage, depthFormat, VK_IMAGE_ASPECT_DEPTH_BIT, 1);
}

Graphics::TextureRHIHandle VulkanRHI::CreateTexture(const void *pixels, const uint32_t width, const uint32_t height,
													const uint32_t mipLevels, const VkFormat format,
													const VulkanSamplerConfig &samplerConfig) {
	VkDeviceMemory	  imageMemory{VK_NULL_HANDLE};
	const VkImage	  image		= CreateTextureImage(imageMemory, pixels, width, height, mipLevels, format);
	if (image == VK_NULL_HANDLE) {
		return {};
	}
	const VkImageView imageView = CreateImageView(image, format, VK_IMAGE_ASPECT_COLOR_BIT, mipLevels);
	const VkSampler	  sampler	= GetOrCreateTextureSampler(samplerConfig);

	return m_textures.Add(RHITexture{.image		  = image,
									 .imageMemory = imageMemory,
									 .imageView	  = imageView,
									 .sampler	  = sampler,
									 .width		  = width,
									 .height	  = height,
									 .mipLevels	  = mipLevels,
									 .format	  = format});
}

VkImage VulkanRHI::CreateTextureImage(VkDeviceMemory &imageMemory, const void *pixels, const uint32_t width,
									  const uint32_t height, const uint32_t mipLevels, const VkFormat format) {
	VkImage image{VK_NULL_HANDLE};
	imageMemory = VK_NULL_HANDLE;

	const VkDeviceSize imageSize = width * height * 4;
	VkBuffer		   stagingBuffer{VK_NULL_HANDLE};
	VkDeviceMemory	   stagingBufferMemory{VK_NULL_HANDLE};
	CreateRawBuffer(stagingBuffer, stagingBufferMemory, imageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
					VK_SHARING_MODE_EXCLUSIVE,
					VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

	if (stagingBuffer == VK_NULL_HANDLE || stagingBufferMemory == VK_NULL_HANDLE) {
		DP_LOG_FATAL("Failed to allocate staging buffer for texture image!");
		return VK_NULL_HANDLE;
	}

	void *data{nullptr};
	vkMapMemory(m_ctx.device, stagingBufferMemory, 0, imageSize, 0, &data);
	memcpy(data, pixels, imageSize);
	vkUnmapMemory(m_ctx.device, stagingBufferMemory);

	CreateImage(image, imageMemory, width, height, mipLevels, VK_SAMPLE_COUNT_1_BIT, format, VK_IMAGE_TILING_OPTIMAL,
				VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

	if (image == VK_NULL_HANDLE || imageMemory == VK_NULL_HANDLE) {
		vkDestroyBuffer(m_ctx.device, stagingBuffer, nullptr);
		vkFreeMemory(m_ctx.device, stagingBufferMemory, nullptr);
		return VK_NULL_HANDLE;
	}

	VkCommandBuffer commandBuffer = BeginSingleTimeCommands(m_ctx.device, m_commandPool);
	TransitionImageLayout(commandBuffer, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
						  VK_ACCESS_2_NONE, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
						  VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_IMAGE_ASPECT_COLOR_BIT, mipLevels);
	CopyBufferToImage(commandBuffer, stagingBuffer, image, width, height);

	if (mipLevels > 1) {
		if (m_capabilities.supportsSRGBLinearBlit) {
			GenerateMipmaps(commandBuffer, image, width, height, mipLevels);
		} else {
			DP_LOG_WARN("Vulkan device texture image format does not support linear blitting!");
			
			TransitionImageLayout(commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
								  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_TRANSFER_WRITE_BIT,
								  VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
								  VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_IMAGE_ASPECT_COLOR_BIT, mipLevels);
		}
	} else {
		TransitionImageLayout(commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
							  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_2_TRANSFER_WRITE_BIT,
							  VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
							  VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1);
	}
	EndSingleTimeCommands(m_ctx.device, m_ctx.graphicsQueue.queue, m_commandPool, commandBuffer);

	vkDestroyBuffer(m_ctx.device, stagingBuffer, nullptr);
	vkFreeMemory(m_ctx.device, stagingBufferMemory, nullptr);
	return image;
}

VkSampler VulkanRHI::GetOrCreateTextureSampler(const VulkanSamplerConfig &config) {
	if (const auto it = m_samplers.find(config); it != m_samplers.end()) {
		return it->second;
	}
	const VkSamplerCreateInfo samplerInfo{
		.sType					 = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter				 = config.magFilter,
		.minFilter				 = config.minFilter,
		.mipmapMode				 = config.mipmapMode,
		.addressModeU			 = config.addressModeU,
		.addressModeV			 = config.addressModeV,
		.addressModeW			 = config.addressModeW,
		.mipLodBias				 = 0.0F,
		.anisotropyEnable		 = config.useAnisotropy ? VK_TRUE : VK_FALSE,
		.maxAnisotropy			 = config.useAnisotropy ? m_capabilities.maxSamplerAnisotropy : 1.0F,
		.compareEnable			 = VK_FALSE,
		.compareOp				 = VK_COMPARE_OP_ALWAYS,
		.minLod					 = 0.0F,
		.maxLod					 = static_cast<float>(config.mipLevels),
		.borderColor			 = VK_BORDER_COLOR_INT_OPAQUE_BLACK,
		.unnormalizedCoordinates = VK_FALSE,
	};

	VkSampler sampler{VK_NULL_HANDLE};
	if (vkCreateSampler(m_ctx.device, &samplerInfo, nullptr, &sampler) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create LinearRepeat Sampler!");
	}

	m_samplers[config] = sampler;
	return sampler;
}

void VulkanRHI::CreateImage(VkImage &image, VkDeviceMemory &memory, const uint32_t width, const uint32_t height,
							const uint32_t mipLevels, const VkSampleCountFlagBits numSamples, const VkFormat format,
							const VkImageTiling tiling, const VkImageUsageFlags usage,
							const VkMemoryPropertyFlags memoryProperties) const {
	image = VK_NULL_HANDLE;
	memory = VK_NULL_HANDLE;

	const VkImageCreateInfo imageCreateInfo{
		.sType	   = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format	   = format,
		.extent{
			.width	= width,
			.height = height,
			.depth	= 1,
		},
		.mipLevels	 = mipLevels,
		.arrayLayers = 1,
		.samples	 = numSamples,
		.tiling		 = tiling,
		.usage		 = usage,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
	};

	if (vkCreateImage(m_ctx.device, &imageCreateInfo, nullptr, &image) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create image!");
		return;
	}

	VkMemoryRequirements memRequirements;
	vkGetImageMemoryRequirements(m_ctx.device, image, &memRequirements);

	VkMemoryAllocateInfo allocInfo{
		.sType			 = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
		.allocationSize	 = memRequirements.size,
		.memoryTypeIndex = FindMemoryType(m_ctx.physicalDevice, memRequirements.memoryTypeBits, memoryProperties),
	};

	VkResult allocResult = vkAllocateMemory(m_ctx.device, &allocInfo, nullptr, &memory);
	if (allocResult != VK_SUCCESS && (memoryProperties & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
		allocInfo.memoryTypeIndex = FindMemoryType(m_ctx.physicalDevice, memRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
		allocResult = vkAllocateMemory(m_ctx.device, &allocInfo, nullptr, &memory);
	}
	if (allocResult != VK_SUCCESS) {
		DP_LOG_FATAL(std::format("Vulkan failed to allocate image memory! VkResult: {}, size: {}",
		                         static_cast<int>(allocResult), memRequirements.size));
		vkDestroyImage(m_ctx.device, image, nullptr);
		image = VK_NULL_HANDLE;
		return;
	}

	if (vkBindImageMemory(m_ctx.device, image, memory, 0) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to bind image memory!");
		vkFreeMemory(m_ctx.device, memory, nullptr);
		memory = VK_NULL_HANDLE;
		vkDestroyImage(m_ctx.device, image, nullptr);
		image = VK_NULL_HANDLE;
		return;
	}
}

void VulkanRHI::CopyBufferToImage(VkCommandBuffer commandBuffer, VkBuffer buffer, VkImage image, const uint32_t width,
								  const uint32_t height) {
	const VkBufferImageCopy region{
		.bufferOffset	   = 0,
		.bufferRowLength   = 0,
		.bufferImageHeight = 0,
		.imageSubresource{
			.aspectMask		= VK_IMAGE_ASPECT_COLOR_BIT,
			.mipLevel		= 0,
			.baseArrayLayer = 0,
			.layerCount		= 1,
		},
		.imageOffset = {0, 0, 0},
		.imageExtent = {width, height, 1},
	};

	vkCmdCopyBufferToImage(commandBuffer, buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
}

void VulkanRHI::CreateDescriptorSetLayout() {
	constexpr VkDescriptorSetLayoutBinding perPassBinding{
		.binding			= 0,
		.descriptorType		= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.descriptorCount	= 1,
		.stageFlags			= VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
		.pImmutableSamplers = nullptr,
	};

	const VkDescriptorSetLayoutCreateInfo perPassCreateInfo{
		.sType		  = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = 1,
		.pBindings	  = &perPassBinding,
	};

	if (vkCreateDescriptorSetLayout(m_ctx.device, &perPassCreateInfo, nullptr, &m_descriptorCtx.perPassLayout) !=
		VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create per-pass descriptor set layout!");
	}

#ifdef DP_BINDLESS_GPU
	// Bindless layout: Single descriptor array holding all scene textures
	const VkDescriptorSetLayoutBinding bindlessTextureBinding{
		.binding = 0,
		.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
		.descriptorCount = ref_config.maxMaterialCount * static_cast<uint32_t>(Graphics::TextureType::kCount),
		.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
	};

	const VkDescriptorBindingFlags bindlessFlags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
	const VkDescriptorSetLayoutBindingFlagsCreateInfo layoutFlagsInfo{
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
		.bindingCount = 1,
		.pBindingFlags = &bindlessFlags
	};

	const VkDescriptorSetLayoutCreateInfo bindlessLayoutInfo{
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.pNext = &layoutFlagsInfo,
		.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
		.bindingCount = 1,
		.pBindings = &bindlessTextureBinding
	};

	if (vkCreateDescriptorSetLayout(m_ctx.device, &bindlessLayoutInfo, nullptr, &m_bindlessDescriptorLayout) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create bindless descriptor set layout!");
	}

#elif defined(DP_TRADITIONAL_GPU)
	// Traditional Layouts: Set 1 (Per-Object) and Set 2 (Per-Material)
	std::array<VkDescriptorSetLayoutBinding, 3> materialBindings{};

	materialBindings[0] = {
		.binding			= 0,
		.descriptorType		= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.descriptorCount	= 1,
		.stageFlags			= VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
		.pImmutableSamplers = nullptr,
	};

	materialBindings[1] = {
		.binding			= 1,
		.descriptorType		= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
		.descriptorCount	= 1,
		.stageFlags			= VK_SHADER_STAGE_FRAGMENT_BIT,
		.pImmutableSamplers = nullptr,
	};

	materialBindings[2] = {
		.binding			= 2,
		.descriptorType		= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
		.descriptorCount	= 1,
		.stageFlags			= VK_SHADER_STAGE_FRAGMENT_BIT,
		.pImmutableSamplers = nullptr,
	};

	const VkDescriptorSetLayoutCreateInfo perMaterialBindingCreateInfo{
		.sType		  = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = static_cast<uint32_t>(materialBindings.size()),
		.pBindings	  = materialBindings.data(),
	};

	if (vkCreateDescriptorSetLayout(m_ctx.device, &perMaterialBindingCreateInfo, nullptr,
									&m_descriptorCtx.perMaterialLayout) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create traditional material descriptor set layout!");
	}

	constexpr VkDescriptorSetLayoutBinding perObjectBinding{.binding		= 0,
															.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
															.descriptorCount	= 1,
															.stageFlags			= VK_SHADER_STAGE_VERTEX_BIT,
															.pImmutableSamplers = nullptr};

	const VkDescriptorSetLayoutCreateInfo perObjectLayoutBindingCreateInfo{
		.sType		  = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = 1,
		.pBindings	  = &perObjectBinding,
	};

	if (vkCreateDescriptorSetLayout(m_ctx.device, &perObjectLayoutBindingCreateInfo, nullptr,
									&m_descriptorCtx.perObjectLayout) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create per-object descriptor set layout!");
	}
#endif
}

void VulkanRHI::CreatePipelineLayouts() {
#ifdef DP_BINDLESS_GPU
	// Bindless layout: Set 0 (PerPass uniform data) and Set 1 (Global texture array). Per-object data is passed via Push Constants.
	std::array<VkDescriptorSetLayout, 2> setLayouts = {m_descriptorCtx.perPassLayout, m_bindlessDescriptorLayout};
	constexpr uint32_t pushConstantSize = 128; // Standard maximum push constant size for device addresses and indices
#elif defined(DP_TRADITIONAL_GPU)
	// Bind the 3 traditional sets: Set 0 (Global/Pass), Set 1 (Objects), Set 2 (Materials)
	std::array<VkDescriptorSetLayout, 3> setLayouts = {m_descriptorCtx.perPassLayout, m_descriptorCtx.perObjectLayout,
													   m_descriptorCtx.perMaterialLayout};
	constexpr uint32_t pushConstantSize = sizeof(glm::mat4);
#endif
	VkPushConstantRange pushConstantRange{
#ifdef DP_BINDLESS_GPU
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
#elif defined(DP_TRADITIONAL_GPU)
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
#endif
		.offset     = 0,
		.size       = pushConstantSize
	};

	VkPipelineLayoutCreateInfo pipelineLayoutInfo{
		.sType					= VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount			= static_cast<uint32_t>(setLayouts.size()),
		.pSetLayouts			= setLayouts.data(),
		.pushConstantRangeCount = 1,
		.pPushConstantRanges    = &pushConstantRange,
	};

	if (vkCreatePipelineLayout(m_ctx.device, &pipelineLayoutInfo, nullptr,
							   &m_pipelineCache.layouts[static_cast<uint32_t>(PipelineLayoutType::LitGraphics)]) !=
		VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create traditional lit pipeline layout!");
	}

	if (vkCreatePipelineLayout(m_ctx.device, &pipelineLayoutInfo, nullptr,
							   &m_pipelineCache.layouts[static_cast<uint32_t>(PipelineLayoutType::UnlitGraphics)]) !=
		VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create traditional unlit pipeline layout!");
	}
}

void VulkanRHI::CreateDescriptorPool() {
	const uint32_t maxFrames	= ref_config.maxFramesInFlight;
	const uint32_t maxMaterials = ref_config.maxMaterialCount;

#ifdef DP_BINDLESS_GPU
	// Bindless descriptor pool
	const VkDescriptorPoolSize uniformBufferSz{.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = maxFrames};
	const VkDescriptorPoolSize samplerSz{.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = maxMaterials * 2};
	std::array<VkDescriptorPoolSize, 2> descriptorPoolSizes{uniformBufferSz, samplerSz};

	const VkDescriptorPoolCreateInfo poolInfo{
		.sType		   = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags		   = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT | VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
		.maxSets	   = maxFrames + 1, // Global bindless descriptor set + per-pass sets
		.poolSizeCount = static_cast<uint32_t>(descriptorPoolSizes.size()),
		.pPoolSizes	   = descriptorPoolSizes.data(),
	};
#elif defined(DP_TRADITIONAL_GPU)
	// Traditional persistent descriptor pool (Per-Pass and Per-Object)
	const VkDescriptorPoolSize uniformBufferSz{.type			= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
											   .descriptorCount = maxFrames};

	const VkDescriptorPoolSize dynamicUboSz{.type			 = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
											.descriptorCount = maxFrames * 2}; // Expanded for OOP and Instancing

	std::array<VkDescriptorPoolSize, 2> descriptorPoolSizes{uniformBufferSz, dynamicUboSz};

	const uint32_t totalMaxSets = maxFrames + (maxFrames * 2);

	const VkDescriptorPoolCreateInfo poolInfo{
		.sType		   = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags		   = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
		.maxSets	   = totalMaxSets,
		.poolSizeCount = static_cast<uint32_t>(descriptorPoolSizes.size()),
		.pPoolSizes	   = descriptorPoolSizes.data(),
	};
#endif
	if (vkCreateDescriptorPool(m_ctx.device, &poolInfo, nullptr, &m_descriptorCtx.globalPool) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create descriptor pool!");
	}
#ifdef DP_TRADITIONAL_GPU
	// Traditional material descriptor pool (Dedicated for scene materials, resettable on preset switch)
	constexpr uint32_t		   texturesPerMaterial = static_cast<uint32_t>(Graphics::TextureType::kCount);
	const VkDescriptorPoolSize matUniformBufferSz{.type			   = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
												  .descriptorCount = maxMaterials};
	const VkDescriptorPoolSize matSamplerSz{.type			 = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
											.descriptorCount = maxMaterials * texturesPerMaterial};
	std::array<VkDescriptorPoolSize, 2> matPoolSizes{matUniformBufferSz, matSamplerSz};

	const VkDescriptorPoolCreateInfo matPoolInfo{
		.sType		   = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags		   = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
		.maxSets	   = maxMaterials,
		.poolSizeCount = static_cast<uint32_t>(matPoolSizes.size()),
		.pPoolSizes	   = matPoolSizes.data(),
	};
	if (vkCreateDescriptorPool(m_ctx.device, &matPoolInfo, nullptr, &m_materialDescriptorPool) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create traditional material descriptor pool!");
	}
#endif
#ifdef DP_BINDLESS_GPU
	// Allocate the persistent global bindless descriptor set
	VkDescriptorSetAllocateInfo allocInfo{
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = m_descriptorCtx.globalPool,
		.descriptorSetCount = 1,
		.pSetLayouts = &m_bindlessDescriptorLayout
	};
	if (vkAllocateDescriptorSets(m_ctx.device, &allocInfo, &m_bindlessDescriptorSet) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to allocate bindless descriptor set!");
	}
#endif
}

void VulkanRHI::CreatePerPassDescriptorSets(const std::vector<Graphics::BufferRHIHandle> &buffers) {
	m_perPassDescriptorSets.resize(buffers.size());
	std::vector<VkDescriptorSetLayout> layouts(buffers.size(), m_descriptorCtx.perPassLayout);

	const VkDescriptorSetAllocateInfo allocInfo{
		.sType				= VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool		= m_descriptorCtx.globalPool,
		.descriptorSetCount = static_cast<uint32_t>(layouts.size()),
		.pSetLayouts		= layouts.data(),
	};

	if (vkAllocateDescriptorSets(m_ctx.device, &allocInfo, m_perPassDescriptorSets.data()) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to allocate per-pass descriptor sets!");
	}

	for (size_t i = 0; i < buffers.size(); i++) {
		const RHIBuffer               &bufferInfoRHI = m_buffers.Get(buffers[i]);
		const VkDescriptorBufferInfo  bufferInfo{ .buffer = bufferInfoRHI.buffer, .offset = 0, .range = sizeof(Graphics::PerPassUBO) };

		const VkWriteDescriptorSet    writer{
			.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet          = m_perPassDescriptorSets[i],
			.dstBinding      = 0,
			.dstArrayElement = 0,
			.descriptorCount = 1,
			.descriptorType  = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.pBufferInfo     = &bufferInfo,
		};
		vkUpdateDescriptorSets(m_ctx.device, 1, &writer, 0, nullptr);
	}
}

void VulkanRHI::CreatePerObjectDescriptorSets(const Graphics::DynamicUniformBuffer &perObjectDynamicUBO) {
#ifdef DP_TRADITIONAL_GPU
	const uint32_t maxFrames = ref_config.maxFramesInFlight;

	m_descriptorCtx.activeSets.resize(maxFrames);

	std::vector<VkDescriptorSetLayout> layouts(maxFrames, m_descriptorCtx.perObjectLayout);

	const VkDescriptorSetAllocateInfo perObjectAllocInfo{
		.sType				= VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool		= m_descriptorCtx.globalPool,
		.descriptorSetCount = static_cast<uint32_t>(layouts.size()),
		.pSetLayouts		= layouts.data(),
	};

	if (vkAllocateDescriptorSets(m_ctx.device, &perObjectAllocInfo, m_descriptorCtx.activeSets.data()) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to allocate per-object dynamic ubo descriptor sets!");
	}

	for (size_t i = 0; i < maxFrames; i++) {
		const RHIBuffer				&perObjectRHIBuffer = m_buffers.Get(perObjectDynamicUBO.bufferHandles[i]);
		VkDescriptorBufferInfo const perObjectUBOBufferInfo{
			.buffer = perObjectRHIBuffer.buffer,
			.offset = 0,
			.range	= sizeof(Graphics::PerObjectUBO),
		};

		VkWriteDescriptorSet const perObjectUBOWriter{
			.sType			 = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet			 = m_descriptorCtx.activeSets[i],
			.dstBinding		 = 0,
			.dstArrayElement = 0,
			.descriptorCount = 1,
			.descriptorType	 = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.pBufferInfo	 = &perObjectUBOBufferInfo,
		};

		vkUpdateDescriptorSets(m_ctx.device, 1, &perObjectUBOWriter, 0, nullptr);
	}
#endif
}

void VulkanRHI::CreatePerObjectInstancedDescriptorSets(const Graphics::DynamicUniformBuffer &perObjectInstancedUBO) {
#ifdef DP_TRADITIONAL_GPU
	const uint32_t maxFrames = ref_config.maxFramesInFlight;

	m_perObjectInstancedSets.resize(maxFrames);

	std::vector<VkDescriptorSetLayout> layouts(maxFrames, m_descriptorCtx.perObjectLayout);

	const VkDescriptorSetAllocateInfo allocInfo{
		.sType				= VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool		= m_descriptorCtx.globalPool,
		.descriptorSetCount = static_cast<uint32_t>(layouts.size()),
		.pSetLayouts		= layouts.data(),
	};

	if (vkAllocateDescriptorSets(m_ctx.device, &allocInfo, m_perObjectInstancedSets.data()) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to allocate per-object instanced descriptor sets!");
	}

	for (size_t i = 0; i < maxFrames; i++) {
		const RHIBuffer				&rhiBuffer = m_buffers.Get(perObjectInstancedUBO.bufferHandles[i]);
		VkDescriptorBufferInfo const bufferInfo{
			.buffer = rhiBuffer.buffer,
			.offset = 0,
			.range	= sizeof(Graphics::PerObjectInstancedUBO),
		};

		VkWriteDescriptorSet const writer{
			.sType			 = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet			 = m_perObjectInstancedSets[i],
			.dstBinding		 = 0,
			.dstArrayElement = 0,
			.descriptorCount = 1,
			.descriptorType	 = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.pBufferInfo	 = &bufferInfo,
		};

		vkUpdateDescriptorSets(m_ctx.device, 1, &writer, 0, nullptr);
	}
#endif
}

void VulkanRHI::UpdateBindlessTexture(uint32_t arrayIndex, Graphics::TextureRHIHandle textureHandle) {
#ifdef DP_BINDLESS_GPU
	if(!textureHandle.IsValid() || m_bindlessDescriptorSet == VK_NULL_HANDLE) return;

	const RHITexture &tex = m_textures.Get(textureHandle);
	VkDescriptorImageInfo imageInfo{
		.sampler = tex.sampler,
		.imageView = tex.imageView,
		.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
	};

	VkWriteDescriptorSet writer{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
								.dstSet = m_bindlessDescriptorSet,
								.dstBinding = 0,
								.dstArrayElement = arrayIndex,
								.descriptorCount = 1,
								.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
								.pImageInfo = &imageInfo};
	vkUpdateDescriptorSets(m_ctx.device, 1, &writer, 0, nullptr);
#endif
}

Graphics::MaterialRHIHandle VulkanRHI::CreateMaterialDescriptorSet(
	Graphics::BufferRHIHandle										 materialUBOHandle, const uint32_t sizeOfMaterialUBO,
	const std::array<Graphics::TextureRHIHandle, static_cast<size_t>(Graphics::TextureType::kCount)> &textureHandles) {
#ifdef DP_BINDLESS_GPU
	// In bindless mode, material descriptor sets are bypassed in favor of Buffer Device Addresses
	return Graphics::MaterialRHIHandle{};
#elif defined(DP_TRADITIONAL_GPU)
	// 1. Allocate descriptor set via Per-Material Layout
	VkDescriptorSetAllocateInfo allocInfo{.sType			  = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
										  .descriptorPool	  = m_materialDescriptorPool,
										  .descriptorSetCount = 1,
										  .pSetLayouts		  = &m_descriptorCtx.perMaterialLayout};

	VkDescriptorSet materialSet{VK_NULL_HANDLE};
	VkResult allocRes = vkAllocateDescriptorSets(m_ctx.device, &allocInfo, &materialSet);
	if (allocRes != VK_SUCCESS || materialSet == VK_NULL_HANDLE) {
		DP_LOG_FATAL(std::format("Vulkan failed to allocate traditional material descriptor set! VkResult: {}", static_cast<int>(allocRes)));
		return Graphics::MaterialRHIHandle{};
	}

	// 2. Buffer Information (Binding 0: Material UBO)
	const RHIBuffer		  &matBuffer = m_buffers.Get(materialUBOHandle);
	VkDescriptorBufferInfo bufferInfo{
		.buffer = matBuffer.buffer, .offset = 0, .range = sizeOfMaterialUBO};

	// 3. Texture Information (Binding 1 & 2: Combined Image Samplers)
	std::vector<VkDescriptorImageInfo> imageInfos(static_cast<size_t>(Graphics::TextureType::kCount));
	for (size_t i = 0; i < static_cast<size_t>(Graphics::TextureType::kCount); i++) {
		const RHITexture &tex = m_textures.Get(textureHandles[i]);
		imageInfos[i]		  = {.sampler	  = tex.sampler,
								 .imageView	  = tex.imageView,
								 .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	}

	// 4. Descriptor Writes
	VkWriteDescriptorSet uboWriter{.sType			= VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
								   .dstSet			= materialSet,
								   .dstBinding		= 0,
								   .descriptorCount = 1,
								   .descriptorType	= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
								   .pBufferInfo		= &bufferInfo};

	VkWriteDescriptorSet albedoWriter{.sType			= VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
									  .dstSet			= materialSet,
									  .dstBinding		= 1,
									  .descriptorCount	= 1,
									  .descriptorType	= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
									  .pImageInfo		= &imageInfos[0]};

	VkWriteDescriptorSet normalWriter{.sType			= VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
									  .dstSet			= materialSet,
									  .dstBinding		= 2,
									  .descriptorCount	= 1,
									  .descriptorType	= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
									  .pImageInfo		= &imageInfos[1]};

	std::array<VkWriteDescriptorSet, 3> writes{uboWriter, albedoWriter, normalWriter};
	vkUpdateDescriptorSets(m_ctx.device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);

	return m_materialDescriptorSets.Add(materialSet);
#endif
}

void VulkanRHI::ResetMaterialDescriptorPool() {
#ifdef DP_TRADITIONAL_GPU
	if (m_ctx.device != VK_NULL_HANDLE && m_materialDescriptorPool != VK_NULL_HANDLE) {
		vkDeviceWaitIdle(m_ctx.device);
		vkResetDescriptorPool(m_ctx.device, m_materialDescriptorPool, 0);
	}
#endif
	m_materialDescriptorSets.Clear();
}

void VulkanRHI::DestroyMaterialDescriptorSet(const Graphics::MaterialRHIHandle handle) {
#ifdef DP_TRADITIONAL_GPU
	if (!handle.IsValid() || !m_materialDescriptorSets.Has(handle)) {
		return;
	}
	VkDescriptorSet set = m_materialDescriptorSets.Get(handle);
	if (set != VK_NULL_HANDLE && m_materialDescriptorPool != VK_NULL_HANDLE) {
		vkFreeDescriptorSets(m_ctx.device, m_materialDescriptorPool, 1, &set);
	}
	m_materialDescriptorSets.Remove(handle);
#endif
}

void VulkanRHI::RecordCommandBuffer(const uint32_t									imageIndex,
									const std::function<void(VkCommandBuffer)> &drawCommands) {
	constexpr VkCommandBufferBeginInfo beginInfo{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
	const auto						  &commandBuffer = m_frames[m_currentFrameIndex].commandBuffer;
	if (vkBeginCommandBuffer(commandBuffer, &beginInfo) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan can't begin command buffer!");
	}

	if (m_timestampQueryPool != VK_NULL_HANDLE) {
		vkCmdResetQueryPool(commandBuffer, m_timestampQueryPool, m_currentFrameIndex * 2, 2);
	}

	// Transition the swapchain and multisampled color images to COLOR_ATTACHMENT_OPTIMAL
	constexpr uint32_t mipLevel = 1;
	TransitionImageLayout(commandBuffer, m_swapchainCtx.images[imageIndex], VK_IMAGE_LAYOUT_UNDEFINED,
						  VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_NONE,
						  VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
						  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, mipLevel);

	TransitionImageLayout(commandBuffer, m_attachments.colorImage, VK_IMAGE_LAYOUT_UNDEFINED,
						  VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ACCESS_2_NONE,
						  VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
						  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, mipLevel);

	// Transition depth image to DEPTH_ATTACHMENT_OPTIMAL
	TransitionImageLayout(commandBuffer, m_attachments.depthImage, VK_IMAGE_LAYOUT_UNDEFINED,
						  VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
						  VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
						  VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
						  VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
						  VK_IMAGE_ASPECT_DEPTH_BIT, mipLevel);

	constexpr VkClearValue clearColor = {{{0.1f, 0.1f, 0.1f, 1.0F}}};
	constexpr VkClearValue clearDepth = {{{1.0F, 0}}};

	const VkRenderingAttachmentInfo attachmentInfo = {
		.sType				= VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
		.pNext				= VK_NULL_HANDLE,
		.imageView			= m_attachments.colorImageView,
		.imageLayout		= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		.resolveMode		= VK_RESOLVE_MODE_AVERAGE_BIT,
		.resolveImageView	= m_swapchainCtx.imageViews[imageIndex],
		.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		.loadOp				= VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp			= VK_ATTACHMENT_STORE_OP_STORE,
		.clearValue			= clearColor,
	};

	const VkRenderingAttachmentInfo depthAttachmentInfo = {
		.sType		 = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
		.pNext		 = VK_NULL_HANDLE,
		.imageView	 = m_attachments.depthImageView,
		.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
		.loadOp		 = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp	 = VK_ATTACHMENT_STORE_OP_DONT_CARE,
		.clearValue	 = clearDepth,
	};

	const VkRenderingInfo renderingInfo = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
		.pNext = VK_NULL_HANDLE,
		.renderArea{
			.offset{
				.x = 0,
				.y = 0,
			},
			.extent = VkExtent2D{m_renderTargetConfig.extent.width, m_renderTargetConfig.extent.height},
		},
		.layerCount			  = 1,
		.colorAttachmentCount = 1,
		.pColorAttachments	  = &attachmentInfo,
		.pDepthAttachment	  = &depthAttachmentInfo,
	};

	if (m_timestampQueryPool != VK_NULL_HANDLE) {
		vkCmdWriteTimestamp(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, m_timestampQueryPool,
		                     m_currentFrameIndex * 2);
	}

	vkCmdBeginRendering(commandBuffer, &renderingInfo);

	const VkViewport viewport = {
		.x		  = 0.0F,
		.y		  = 0.0F,
		.width	  = static_cast<float>(m_renderTargetConfig.extent.width),
		.height	  = static_cast<float>(m_renderTargetConfig.extent.height),
		.minDepth = 0.0F,
		.maxDepth = 1.0F,
	};
	vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

	const VkRect2D scissor = {.offset{
								  .x = 0,
								  .y = 0,
							  },
							  .extent =
								  VkExtent2D{m_renderTargetConfig.extent.width, m_renderTargetConfig.extent.height}};
	vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

	if (drawCommands) {
		drawCommands(commandBuffer);
	}

	vkCmdEndRendering(commandBuffer);

	if (m_timestampQueryPool != VK_NULL_HANDLE) {
		vkCmdWriteTimestamp(commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m_timestampQueryPool,
		                     m_currentFrameIndex * 2 + 1);
		m_queryPoolInitialized[m_currentFrameIndex] = true;
	}

	// --- ImGui UI Rendering Pass ---
	if (DP::Core::g_BenchmarkConfig.enableUI) {
		if (ImDrawData* draw_data = ImGui::GetDrawData()) {
			if (draw_data->CmdListsCount > 0) {
				const VkRenderingAttachmentInfo imguiAttachmentInfo = {
					.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
					.imageView = m_swapchainCtx.imageViews[imageIndex],
					.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
					.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, // Load existing render target to draw UI over the 3D scene
					.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
				};

				const VkRenderingInfo imguiRenderingInfo = {
					.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
					.renderArea = { .offset = {0, 0}, .extent = VkExtent2D{m_renderTargetConfig.extent.width, m_renderTargetConfig.extent.height} },
					.layerCount = 1,
					.colorAttachmentCount = 1,
					.pColorAttachments = &imguiAttachmentInfo,
				};

		vkCmdBeginRendering(commandBuffer, &imguiRenderingInfo);
		ImGui_ImplVulkan_RenderDrawData(draw_data, commandBuffer);
		vkCmdEndRendering(commandBuffer);
			}
		}
	}

	TransitionImageLayout(commandBuffer, m_swapchainCtx.images[imageIndex], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
						  VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_NONE,
						  VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
						  VK_IMAGE_ASPECT_COLOR_BIT, mipLevel);

	vkEndCommandBuffer(commandBuffer);
}

void VulkanRHI::CreateSyncObjects() {
	if (!m_frames.empty() && m_frames[0].imageAvailableSemaphore != VK_NULL_HANDLE) {
		DP_LOG_FATAL("Vulkan try to recreate already frame sync objects!");
	}

	constexpr VkSemaphoreCreateInfo semaphoreInfo{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	constexpr VkFenceCreateInfo		fenceInfo{
		.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
		.flags = VK_FENCE_CREATE_SIGNALED_BIT,
	};

	for (size_t i = 0; i < m_frames.size(); i++) {
		RHIFrameData &frame = m_frames[i];
		if (vkCreateSemaphore(m_ctx.device, &semaphoreInfo, nullptr, &frame.imageAvailableSemaphore) != VK_SUCCESS ||
			vkCreateFence(m_ctx.device, &fenceInfo, nullptr, &frame.inFlightFence) != VK_SUCCESS) {
			DP_LOG_FATAL("Vulkan failed to create sync object!");
		}
	}

	m_renderFinishedSemaphores.resize(m_swapchainCtx.images.size());
	for (size_t i = 0; i < m_renderFinishedSemaphores.size(); i++) {
		if (vkCreateSemaphore(m_ctx.device, &semaphoreInfo, nullptr, &m_renderFinishedSemaphores[i]) != VK_SUCCESS) {
			DP_LOG_FATAL("Vulkan failed to create render finished semaphore!");
		}
	}
}

void VulkanRHI::CreateQueryPool() {
	m_queryPoolInitialized.assign(ref_config.maxFramesInFlight, false);

	const VkQueryPoolCreateInfo queryPoolInfo{
		.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
		.pNext      = nullptr,
		.flags      = 0,
		.queryType  = VK_QUERY_TYPE_TIMESTAMP,
		.queryCount = static_cast<uint32_t>(ref_config.maxFramesInFlight * 2),
	};

	if (vkCreateQueryPool(m_ctx.device, &queryPoolInfo, nullptr, &m_timestampQueryPool) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create timestamp query pool!");
	}
	vkResetQueryPool(m_ctx.device, m_timestampQueryPool, 0, ref_config.maxFramesInFlight * 2);
}

void VulkanRHI::InitializeImGui() {
	VkDescriptorPoolSize pool_sizes[] = {
		{VK_DESCRIPTOR_TYPE_SAMPLER, 1000},
		{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000},
		{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000},
		{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1000},
		{VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1000},
		{VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1000},
		{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1000},
		{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1000},
		{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1000},
		{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1000},
		{VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1000}};

	const VkDescriptorPoolCreateInfo pool_info{
		.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags         = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
		.maxSets       = 1000 * IM_ARRAYSIZE(pool_sizes),
		.poolSizeCount = static_cast<uint32_t>(IM_ARRAYSIZE(pool_sizes)),
		.pPoolSizes    = pool_sizes,
	};

	if (vkCreateDescriptorPool(m_ctx.device, &pool_info, nullptr, &m_imguiDescriptorPool) != VK_SUCCESS) {
		DP_LOG_FATAL("Vulkan failed to create ImGui descriptor pool!");
	}

	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO(); (void)io;
	ImGui::StyleColorsDark();

	ImGui_ImplGlfw_InitForVulkan(ref_window, true);

	ImGui_ImplVulkan_InitInfo init_info = {};
	init_info.Instance			= m_ctx.instance;
	init_info.PhysicalDevice	= m_ctx.physicalDevice;
	init_info.Device			= m_ctx.device;
	init_info.QueueFamily		= m_ctx.graphicsQueue.familyIndex;
	init_info.Queue				= m_ctx.graphicsQueue.queue;
	init_info.PipelineCache		= VK_NULL_HANDLE;
	init_info.DescriptorPool	= m_imguiDescriptorPool;
	init_info.MinImageCount		= ref_config.maxFramesInFlight;
	init_info.ImageCount		= static_cast<uint32_t>(m_frames.size());
	init_info.UseDynamicRendering = true;

	init_info.PipelineInfoMain.Subpass	   = 0;
	init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

	const VkPipelineRenderingCreateInfo imguiPipelineInfo{
		.sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
		.colorAttachmentCount    = 1,
		.pColorAttachmentFormats = &m_renderTargetConfig.surfaceFormat.format,
	};
	init_info.PipelineInfoMain.PipelineRenderingCreateInfo = imguiPipelineInfo;

	ImGui_ImplVulkan_Init(&init_info);
}

void VulkanRHI::ShutdownImGui() {
	ImGui_ImplVulkan_Shutdown();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	vkDestroyDescriptorPool(m_ctx.device, m_imguiDescriptorPool, nullptr);
}

void VulkanRHI::BeginImGuiFrame() {
	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplGlfw_NewFrame();
	ImGui::NewFrame();
}
} // namespace DP::RHI
