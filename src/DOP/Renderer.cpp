#ifdef DP_DOP_CPU
#include "Graphics/Renderer.h"
#include "Core/AssetManager.h"
#include "Core/BenchmarkManager.h"
#include "Core/BenchmarkConfig.h"
#include "Utilities/Profiler.h"

#include "DOP/Components.h"
#include "DOP/ECSRegistry.h"
#include "DOP/SparseSet.h"
#include "DOP/Systems.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <unordered_map>
#include <vector>

namespace DP::Graphics {
using namespace DP::Core;

namespace {
std::vector<DOP::Material> lowPolyMaterialPool;
std::vector<DOP::Material> midPolyMaterialPool;
std::vector<DOP::Material> highPolyMaterialPool;

std::vector<ECS::EntityHandle> lowPolyEntities;
std::vector<ECS::EntityHandle> midPolyEntities;
std::vector<ECS::EntityHandle> highPolyEntities;
std::vector<ECS::EntityHandle> rootEntities;

DOP::ECSRegistry ecsRegistry;
} // namespace

void Renderer::Initialize(GLFWwindow *windowHandle, const uint32_t windowWidth, const uint32_t windowHeight,
                          const ApplicationConfig &applicationConfig, AssetManager *assetManager) {
	m_assetManager = assetManager;
	m_width        = windowWidth;
	m_height       = windowHeight;
	const RHI::RHIConfig          kRhiConfig{};
	const RHI::RenderTargetConfig kRenderTargetConfig{.extent =
		VkExtent2D{.width = windowWidth, .height = windowHeight}};

	// Explicitly seed the RNG for deterministic benchmark runs
	Common::Random::Seed(g_BenchmarkConfig.rngSeed);
	m_showUI = g_BenchmarkConfig.enableUI;

#ifdef DP_TRADITIONAL_GPU
	if (g_BenchmarkConfig.initialRenderMode >= 0 && g_BenchmarkConfig.initialRenderMode <= 2) {
		m_renderMode = static_cast<RenderMode>(g_BenchmarkConfig.initialRenderMode);
	}
#endif

	m_rhiConfig = kRhiConfig;
	m_vulkanRHI.Initialize(windowHandle, kRhiConfig, kRenderTargetConfig, applicationConfig.name);
	InitializeResources(kRhiConfig);
	SetupScene(kRhiConfig);
}

void Renderer::Shutdown() { m_vulkanRHI.Shutdown(); }

void Renderer::SetupCamera() {
	const float aspectRatio = static_cast<float>(m_width) / static_cast<float>(std::max(1U, m_height));
	m_camera.SetLookAt(glm::vec3(0.0F, 70.0F, -300.0F), glm::vec3(0.0F, 35.0F, 0.0F), glm::vec3(0.0F, 1.0F, 0.0F));
	m_camera.SetPerspective(45.0F, aspectRatio, 0.1F, 5000.0F);
}

void Renderer::InitializeUBO(DynamicUniformBuffer &dynUBO, const uint32_t dynamicAlignment, const uint32_t capacity,
                             const uint32_t        frameCount) {
	const RHI::RHICapabilities *capabilities = m_vulkanRHI.GetCapabilities();
	const uint32_t              minAlignment = capabilities ? capabilities->minUniformBufferOffsetAlignment : 0;
	if (minAlignment > 0) {
		dynUBO.alignment = (dynamicAlignment + minAlignment - 1) & ~(minAlignment - 1);
	} else {
		dynUBO.alignment = dynamicAlignment;
	}
	dynUBO.capacity = capacity;
	dynUBO.bufferHandles.resize(frameCount);
	for (uint32_t i = 0; i < frameCount; i++) {
		dynUBO.bufferHandles[i] = m_vulkanRHI.CreateHostBuffer(
			dynUBO.alignment * capacity,
			VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
			nullptr);
	}
}

void Renderer::InitializeResources(const RHI::RHIConfig &rhiConfig) {
	m_litVert          = m_assetManager->LoadShader(kLitVertShaderPath);
	m_litPushVert      = m_assetManager->LoadShader(kLitPushConstantVertShaderPath);
	m_litInstancedVert = m_assetManager->LoadShader(kLitInstancedVertShaderPath);
	m_litFrag          = m_assetManager->LoadShader(kLitFragShaderPath);

	m_unlitVert          = m_assetManager->LoadShader(kUnlitVertShaderPath);
	m_unlitPushVert      = m_assetManager->LoadShader(kUnlitPushConstantVertShaderPath);
	m_unlitInstancedVert = m_assetManager->LoadShader(kUnlitInstancedVertShaderPath);
	m_unlitFrag          = m_assetManager->LoadShader(kUnlitFragShaderPath);

	m_perPassBuffers.resize(rhiConfig.maxFramesInFlight);
	for (uint32_t i = 0; i < rhiConfig.maxFramesInFlight; i++) {
		m_perPassBuffers[i] =
			m_vulkanRHI.CreateHostBuffer(sizeof(PerPassUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, nullptr);
	}
	m_vulkanRHI.CreatePerPassDescriptorSets(m_perPassBuffers);

#ifdef DP_BINDLESS_GPU
	InitializeUBO(m_perObjectDynamicUBO, sizeof(Graphics::BindlessInstanceData), rhiConfig.maxRenderableCount,
	              rhiConfig.maxFramesInFlight);
#else
	InitializeUBO(m_perObjectDynamicUBO, sizeof(PerObjectUBO), rhiConfig.maxRenderableCount,
	              rhiConfig.maxFramesInFlight);
#endif
#ifdef DP_TRADITIONAL_GPU
	m_vulkanRHI.CreatePerObjectDescriptorSets(m_perObjectDynamicUBO);

	// Instanced dynamic UBO (Capacity is number of 512-instance batches; scaled by 8x for fragmented heterogeneous batches)
	const uint32_t instancedBatchCapacity = std::max(64U, ((rhiConfig.maxRenderableCount + 511U) / 512U) * 8U);
	InitializeUBO(m_perObjectInstancedUBO, sizeof(PerObjectInstancedUBO), instancedBatchCapacity,
	              rhiConfig.maxFramesInFlight);
	m_vulkanRHI.CreatePerObjectInstancedDescriptorSets(m_perObjectInstancedUBO);
#endif

	m_assetManager->LoadBenchmarkAssets(m_vulkanRHI, 512, 256, 256);
}

void Renderer::SetupScene(const RHI::RHIConfig &rhiConfig) {
	m_vulkanRHI.WaitIdle();

	for (const auto &mat : lowPolyMaterialPool) {
		m_vulkanRHI.DestroyBuffer(mat.materialUBOHandle);
	}
	for (const auto &mat : midPolyMaterialPool) {
		m_vulkanRHI.DestroyBuffer(mat.materialUBOHandle);
	}
	for (const auto &mat : highPolyMaterialPool) {
		m_vulkanRHI.DestroyBuffer(mat.materialUBOHandle);
	}
	m_vulkanRHI.ResetMaterialDescriptorPool();

	m_rhiConfig = rhiConfig;
	SetupCamera();

	ecsRegistry.Clear();
	ecsRegistry.Initialize(rhiConfig.maxRenderableCount);

	lowPolyMaterialPool.clear();
	midPolyMaterialPool.clear();
	highPolyMaterialPool.clear();

	lowPolyEntities.clear();
	midPolyEntities.clear();
	highPolyEntities.clear();
	rootEntities.clear();

	// Helper to instantiate DOP::Material directly from TexturePair
	auto CreateDOPMaterial = [&](const TexturePair &tex, const uint32_t matIndex, const bool isLit) -> DOP::Material {
		const uint32_t        uboSize   = isLit ? sizeof(LitMaterialUBO) : sizeof(UnlitMaterialUBO);
		BufferRHIHandle       uboHandle{};
		if (isLit) {
			LitMaterialUBO ubo{
				.diffuseColor  = kColorPool[matIndex % kColorPool.size()],
				.specularColor = glm::vec4(1.0F, 1.0F, 1.0F, 32.0F),
				.tiling        = glm::vec2(1.0F, 1.0F),
				.offset        = glm::vec2(0.0F, 0.0F)
			};
			uboHandle = m_vulkanRHI.CreateHostBuffer(
				uboSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &ubo);
		} else {
			UnlitMaterialUBO ubo{
				.color  = kColorPool[matIndex % kColorPool.size()],
				.tiling = glm::vec2(1.0F, 1.0F),
				.offset = glm::vec2(0.0F, 0.0F)
			};
			uboHandle = m_vulkanRHI.CreateHostBuffer(
				uboSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &ubo);
		}

#ifdef DP_TRADITIONAL_GPU
		const MaterialRHIHandle rhiHandle = m_vulkanRHI.CreateMaterialDescriptorSet(
			uboHandle, uboSize, {tex.albedo, tex.normal});
#else
		const MaterialRHIHandle rhiHandle{};
#endif

		return DOP::Material{
			.materialIndex = matIndex,
			.materialRhiHandle = rhiHandle,
			.materialUBOHandle = uboHandle,
			.vertexShader = isLit ? m_litVert : m_unlitVert,
			.fragmentShader = isLit ? m_litFrag : m_unlitFrag,
			.albedoRHIHandle = tex.albedo,
			.normalRHIHandle = tex.normal,
			.albedoBindlessIndex = tex.albedoBindlessIndex,
			.normalBindlessIndex = tex.normalBindlessIndex,
		};
	};

	// Determine Lit vs Unlit ratio per tier based on benchmark scenario preset
	auto IsLitForTier = [](const ScenePreset preset, const int tier, const uint32_t i) -> bool {
		switch (preset) {
			case ScenePreset::kMixedAAA:
				if (tier == 0) return (i % 5 != 0);   // ~80% Lit, 20% Unlit (Low-Poly props/particles)
				if (tier == 1) return (i % 10 != 0);  // ~90% Lit, 10% Unlit (Mid-Poly structures)
				return (i % 20 != 0);                 // ~95% Lit, 5% Unlit  (High-Poly hero assets)
			case ScenePreset::kExtremeCpuStress:
			case ScenePreset::kDynamicChurnMutation:
				return (i % 2 == 0);                  // 50% Lit / 50% Unlit (State churn & fragmentation stress)
			case ScenePreset::kGpuGeometryBound:
				return true;                          // 100% Lit (Maximize shading and lighting pipeline load)
			default:
				return true;
		}
	};

	// Create material pools per tier
	const auto &lowTex  = m_assetManager->GetLowPolyTexturePairs();
	const auto &midTex  = m_assetManager->GetMidPolyTexturePairs();
	const auto &highTex = m_assetManager->GetHighPolyTexturePairs();

	for (uint32_t i = 0; i < lowTex.size(); i++) {
		lowPolyMaterialPool.push_back(CreateDOPMaterial(lowTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 0, i)));
	}
	for (uint32_t i = 0; i < midTex.size(); i++) {
		midPolyMaterialPool.push_back(CreateDOPMaterial(midTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 1, i)));
	}
	for (uint32_t i = 0; i < highTex.size(); i++) {
		highPolyMaterialPool.push_back(CreateDOPMaterial(highTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 2, i)));
	}

	// Layout objects in a grid hierarchy (each visual object has 1 Root and 1 Child)
	const int   totalInitial      = g_BenchmarkConfig.GetTotalTargetCount();
	const auto  gridSize          = static_cast<uint32_t>(std::ceil(std::sqrt(std::max(1, totalInitial))));
	float const gridOffset        = (gridSize - 1) / 2.0F;
	g_BenchmarkConfig.sceneBounds = std::max(80.0f, gridOffset * g_BenchmarkConfig.gridSpacing);

	uint32_t globalEntityIndex = 0;

	auto SpawnInitialEntity = [&](const ModelArchetype &            arch,
	                              const std::vector<DOP::Material> &matPool,
	                              std::vector<ECS::EntityHandle> &  tierList) {
		uint32_t const row = globalEntityIndex / gridSize;
		uint32_t const col = globalEntityIndex % gridSize;

		float const x = (col - gridOffset) * g_BenchmarkConfig.gridSpacing;
		float const z = (row - gridOffset) * g_BenchmarkConfig.gridSpacing;
		float const y = Common::Random::RandomFloat(arch.minY, arch.maxY);

		// 1. Root Entity: Holds hierarchy transform and wave animation (no renderable component)
		const ECS::EntityHandle rootHandle = ecsRegistry.CreateEntity();
		ecsRegistry.transforms.Emplace(rootHandle,
		                               DOP::Transform{.position = glm::vec3(x, y, z),
		                                              .rotation = glm::vec3(0.0F, 0.0F, 0.0F),
		                                              .scale = glm::vec3(1.0F, 1.0F, 1.0F),
		                                              .parentIndex = UINT32_MAX});
		ecsRegistry.waveAnims.Emplace(
			rootHandle, DOP::WaveAnim{.basePosition = glm::vec3(x, y, z),
			                          .waveIndex = globalEntityIndex,
			                          .wavePhase = (row + col) * 0.3F,
			                          .timeElapsed = 0.0F});
		rootEntities.push_back(rootHandle);

		// 2. Child Entity: Attached under root to maintain hierarchy stress test
		ECS::EntityHandle childHandle = ecsRegistry.CreateEntity();
		ecsRegistry.transforms.Emplace(childHandle,
		                               DOP::Transform{.position = glm::vec3(0.0F, 0.0F, 0.0F),
		                                              .rotation = glm::vec3(0.0F, 0.0F, 0.0F),
		                                              .scale = glm::vec3(1.0F, 1.0F, 1.0F),
		                                              .parentIndex = rootHandle.index});

		uint32_t const       matIndex    = m_assetManager->GetRandomMaterialIndex(arch);
		const DOP::Material &selectedMat = matPool[matIndex % matPool.size()];

		const bool isLit = (selectedMat.vertexShader == m_litVert);

		ecsRegistry.renderables.Emplace(childHandle, DOP::Renderable{.mesh = arch.mesh, .material = selectedMat});

		const glm::vec4 randomColor = kColorPool[Common::Random::RandomSizeT(kColorPool.size())];
		if (isLit) {
			ecsRegistry.litMaterialProperties.Emplace(
				childHandle, DOP::LitMaterialProperty{.diffuseColor = randomColor});
		} else {
			ecsRegistry.unlitMaterialProperties.Emplace(
				childHandle, DOP::UnlitMaterialProperty{.color = randomColor});
		}

		tierList.push_back(childHandle);
		globalEntityIndex++;
	};

	const auto &lowArchetypes  = m_assetManager->GetLowPolyArchetypes();
	const auto &midArchetypes  = m_assetManager->GetMidPolyArchetypes();
	const auto &highArchetypes = m_assetManager->GetHighPolyArchetypes();

	for (int i = 0; i < g_BenchmarkConfig.targetLowPolyCount && !lowArchetypes.empty(); ++i) {
		const auto &arch = lowArchetypes[i % lowArchetypes.size()];
		SpawnInitialEntity(arch, lowPolyMaterialPool, lowPolyEntities);
	}

	for (int i = 0; i < g_BenchmarkConfig.targetMidPolyCount && !midArchetypes.empty(); ++i) {
		const auto &arch = midArchetypes[i % midArchetypes.size()];
		SpawnInitialEntity(arch, midPolyMaterialPool, midPolyEntities);
	}

	for (int i = 0; i < g_BenchmarkConfig.targetHighPolyCount && !highArchetypes.empty(); ++i) {
		const auto &arch = highArchetypes[i % highArchetypes.size()];
		SpawnInitialEntity(arch, highPolyMaterialPool, highPolyEntities);
	}
}

void Renderer::OnUpdate(const float deltaTime) {
	const auto cpuStartTime = std::chrono::high_resolution_clock::now();

	m_totalTime += deltaTime;
	UpdatePopulationAndStressTests();
	UpdateSimulation(deltaTime);
	RecordUI();

	m_vulkanRHI.DrawFrame([this](VkCommandBuffer cmd) {
		PROFILE_SCOPE("Command Recording");
		RenderScene(cmd);
	});

	UpdateCpuMetrics(cpuStartTime);
}

void Renderer::UpdatePerPassUBO(const uint32_t frameIdx) {
	if (m_animateSun) {
		const float angle    = m_totalTime * m_sunSpeed;
		const glm::vec3 sunDir = glm::normalize(glm::vec3(std::cos(angle), -0.75f - 0.25f * std::sin(angle * 0.5f), std::sin(angle)));
		m_lightDirection = glm::vec4(sunDir, 0.0F);
	}

	const glm::mat4 view = m_camera.GetViewMatrix();
	const glm::mat4 proj = m_camera.GetProjectionMatrix();
	PerPassUBO      ubo{
		.viewMatrix = view,
		.projectionMatrix = proj,
		.inverseViewMatrix = glm::inverse(view),
		.inverseProjectionMatrix = glm::inverse(proj),
		.lightColor = m_lightColor * m_sunIntensity,
		.lightDirection = m_lightDirection,
		.ambientLightColor = m_ambientLightColor,
		.resolution = glm::vec2(static_cast<float>(m_width), static_cast<float>(m_height)),
		.inverseResolution = glm::vec2(1.0F / static_cast<float>(std::max(1U, m_width)), 1.0F / static_cast<float>(std::max(1U, m_height))),
	};

	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perPassBuffers[frameIdx]);
	if (mappedData) {
		std::memcpy(mappedData, &ubo, sizeof(PerPassUBO));
	}
}

void Renderer::UpdatePerObjectDynamicUBO(const uint32_t frameIdx) {
#ifdef DP_BINDLESS_GPU
	(void)frameIdx;
	return;
#else
	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perObjectDynamicUBO.bufferHandles[frameIdx]);
	if (!mappedData) return;

	const auto &   renderables = ecsRegistry.renderables;
	const auto &   transforms  = ecsRegistry.transforms;
	const uint32_t count       = std::min(static_cast<uint32_t>(renderables.Size()), m_perObjectDynamicUBO.capacity);

	for (uint32_t i = 0; i < count; i++) {
		const ECS::EntityHandle entity = renderables.GetEntity(i);
		if (transforms.Has(entity)) {
			PerObjectUBO ubo{.model = transforms.Get(entity).worldMatrix};
			uint8_t *    dest = static_cast<uint8_t *>(mappedData) + (i * m_perObjectDynamicUBO.alignment);
			std::memcpy(dest, &ubo, sizeof(PerObjectUBO));
		}
	}
#endif
}

void Renderer::SyncFrameUniforms(const uint32_t frameIdx) {
	{
		PROFILE_SCOPE("Per-Pass UBO Sync");
		UpdatePerPassUBO(frameIdx);
	}
	{
		PROFILE_SCOPE("Dynamic UBO Sync");
		UpdatePerObjectDynamicUBO(frameIdx);
	}
}

void Renderer::UpdatePopulationAndStressTests() const {
	const int   totalTarget        = g_BenchmarkConfig.GetTotalTargetCount();
	const auto  currentGridSize    = static_cast<uint32_t>(std::ceil(std::sqrt(std::max(1, totalTarget))));
	float const currentGridOffset  = (currentGridSize - 1) / 2.0F;
	g_BenchmarkConfig.sceneBounds  = std::max(80.0f, currentGridOffset * g_BenchmarkConfig.gridSpacing);

	const auto &lowArchetypes  = m_assetManager->GetLowPolyArchetypes();
	const auto &midArchetypes  = m_assetManager->GetMidPolyArchetypes();
	const auto &highArchetypes = m_assetManager->GetHighPolyArchetypes();

	auto SpawnTierEntity = [&](const std::vector<ModelArchetype> &archetypes,
	                          const std::vector<DOP::Material> &matPool,
	                          std::vector<ECS::EntityHandle> &  tierList) {
		if (archetypes.empty() || matPool.empty()) return;
		const auto &arch = archetypes[Common::Random::RandomSizeT(archetypes.size())];

		const ECS::EntityHandle handle = ecsRegistry.CreateEntity();
		const float x = Common::Random::RandomFloat(-g_BenchmarkConfig.sceneBounds, g_BenchmarkConfig.sceneBounds);
		const float z = Common::Random::RandomFloat(-g_BenchmarkConfig.sceneBounds, g_BenchmarkConfig.sceneBounds);
		const float y = Common::Random::RandomFloat(arch.minY, arch.maxY);
		ecsRegistry.transforms.Emplace(handle, DOP::Transform{.position = glm::vec3(x, y, z)});
		static uint32_t dynamicWaveIndex {10000};
		ecsRegistry.waveAnims.Emplace(
			handle, DOP::WaveAnim{.basePosition = glm::vec3(x, y, z),
			                      .waveIndex = dynamicWaveIndex++,
			                      .wavePhase = (x + z) * 0.1F,
			                      .timeElapsed = 0.0F});

		const uint32_t       matIdx      = m_assetManager->GetRandomMaterialIndex(arch);
		const DOP::Material &selectedMat = matPool[matIdx % matPool.size()];
		const bool           isLit       = (selectedMat.vertexShader == m_litVert);

		ecsRegistry.renderables.Emplace(handle, DOP::Renderable{.mesh = arch.mesh, .material = selectedMat});

		const glm::vec4 randomColor = kColorPool[Common::Random::RandomSizeT(kColorPool.size())];
		if (isLit) {
			ecsRegistry.litMaterialProperties.Emplace(
				handle, DOP::LitMaterialProperty{.diffuseColor = randomColor});
		} else {
			ecsRegistry.unlitMaterialProperties.Emplace(
				handle, DOP::UnlitMaterialProperty{.color = randomColor});
		}
		tierList.push_back(handle);
	};

	// --- Dynamic Population Control per Tier ---
	{
		PROFILE_SCOPE("Entity Population");
		auto UpdateTierPopulation = [&](std::vector<ECS::EntityHandle> &tierList, int targetCount, auto spawnFunc) {
			int spawnLimit = 50000;
			while (static_cast<int>(tierList.size()) < targetCount && spawnLimit > 0) {
				spawnFunc();
				spawnLimit--;
			}
			int destroyLimit = 50000;
			while (static_cast<int>(tierList.size()) > targetCount && destroyLimit > 0 && !tierList.empty()) {
				ecsRegistry.DestroyEntity(tierList.back());
				tierList.pop_back();
				destroyLimit--;
			}
		};

		UpdateTierPopulation(lowPolyEntities, g_BenchmarkConfig.targetLowPolyCount,
		                     [&]() { SpawnTierEntity(lowArchetypes, lowPolyMaterialPool, lowPolyEntities); });
		UpdateTierPopulation(midPolyEntities, g_BenchmarkConfig.targetMidPolyCount,
		                     [&]() { SpawnTierEntity(midArchetypes, midPolyMaterialPool, midPolyEntities); });
		UpdateTierPopulation(highPolyEntities, g_BenchmarkConfig.targetHighPolyCount,
		                     [&]() { SpawnTierEntity(highArchetypes, highPolyMaterialPool, highPolyEntities); });
	}

	// --- Dynamic Stress Testing (Entity Churn Rates per Tier) ---
	if (g_BenchmarkConfig.enableDynamicEntityChurn) {
		PROFILE_SCOPE("Dynamic Churn");
		auto ChurnTier = [&](std::vector<ECS::EntityHandle> &tierList, float churnRate, auto spawnFunc) {
			if (tierList.empty() || churnRate <= 0.0f) return;
			size_t count = BenchmarkConfig::CalculateCountFromRate(tierList.size(), churnRate);
			for (size_t i = 0; i < count && !tierList.empty(); ++i) {
				size_t idx = Common::Random::RandomSizeT(tierList.size());
				ecsRegistry.DestroyEntity(tierList[idx]);
				tierList[idx] = tierList.back();
				tierList.pop_back();
				spawnFunc();
			}
		};

		ChurnTier(lowPolyEntities, g_BenchmarkConfig.lowPolyChurnRate,
		          [&]() { SpawnTierEntity(lowArchetypes, lowPolyMaterialPool, lowPolyEntities); });
		ChurnTier(midPolyEntities, g_BenchmarkConfig.midPolyChurnRate,
		          [&]() { SpawnTierEntity(midArchetypes, midPolyMaterialPool, midPolyEntities); });
		ChurnTier(highPolyEntities, g_BenchmarkConfig.highPolyChurnRate,
		          [&]() { SpawnTierEntity(highArchetypes, highPolyMaterialPool, highPolyEntities); });
	}

	// --- Dynamic Material Mutation Rates per Tier ---
	if (g_BenchmarkConfig.enableDynamicMaterialMutation) {
		PROFILE_SCOPE("Material Mutation");
		auto MutateTier = [&](std::vector<ECS::EntityHandle> &tierList, const std::vector<DOP::Material> &matPool,
		                      float                           mutationRate) {
			if (tierList.empty() || matPool.empty() || mutationRate <= 0.0f) return;
			size_t count = BenchmarkConfig::CalculateCountFromRate(tierList.size(), mutationRate);

			for (size_t i = 0; i < count; ++i) {
				size_t            idx    = Common::Random::RandomSizeT(tierList.size());
				ECS::EntityHandle entity = tierList[idx];

				if (ecsRegistry.renderables.Has(entity)) {
					auto &      rend   = ecsRegistry.renderables.Get(entity);
					const auto &arch   = m_assetManager->GetArchetypeForMesh(rend.mesh);
					uint32_t    matIdx = m_assetManager->GetRandomMaterialIndex(arch);

					const DOP::Material &newMat = matPool[matIdx % matPool.size()];
					rend.material               = newMat;
					bool isLit                  = (newMat.vertexShader == m_litVert);

					if (isLit) {
						if (ecsRegistry.unlitMaterialProperties.Has(entity)) {
							ecsRegistry.unlitMaterialProperties.Remove(entity);
						}
						ecsRegistry.litMaterialProperties.EmplaceOrReplace(
							entity, DOP::LitMaterialProperty{
								.diffuseColor = kColorPool[Common::Random::RandomSizeT(kColorPool.size())]});
					} else {
						if (ecsRegistry.litMaterialProperties.Has(entity)) {
							ecsRegistry.litMaterialProperties.Remove(entity);
						}
						ecsRegistry.unlitMaterialProperties.EmplaceOrReplace(
							entity, DOP::UnlitMaterialProperty{
								.color = kColorPool[Common::Random::RandomSizeT(kColorPool.size())]});
					}
				}
			}
		};

		MutateTier(lowPolyEntities, lowPolyMaterialPool, g_BenchmarkConfig.lowPolyMutationRate);
		MutateTier(midPolyEntities, midPolyMaterialPool, g_BenchmarkConfig.midPolyMutationRate);
		MutateTier(highPolyEntities, highPolyMaterialPool, g_BenchmarkConfig.highPolyMutationRate);
	}
}

void Renderer::UpdateSimulation(const float deltaTime) {
	PROFILE_SCOPE("DOP Systems Update");
	DOP::Systems::UpdateWaveAnimations(ecsRegistry, deltaTime);
	DOP::Systems::UpdateTransforms(ecsRegistry);
}

void Renderer::RecordUI() {
	if (!g_BenchmarkConfig.enableUI) {
		return;
	}
	PROFILE_SCOPE("ImGui UI Record");
	m_vulkanRHI.BeginImGuiFrame();
	if (m_showUI) {
		DrawImGui();
	}
	ImGui::Render();
}

void Renderer::UpdateCpuMetrics(const std::chrono::high_resolution_clock::time_point &cpuStartTime) {
	const auto  cpuEndTime = std::chrono::high_resolution_clock::now();
	const float totalElapsedMs = std::chrono::duration<float, std::milli>(cpuEndTime - cpuStartTime).count();
	m_lastCpuTimeMs = std::max(0.0f, totalElapsedMs - static_cast<float>(m_vulkanRHI.GetLastCpuWaitTimeMs()));
}

void Renderer::RenderScene(VkCommandBuffer cmd) {
	const uint32_t frameIdx = m_vulkanRHI.GetCurrentFrameIndex();
	SyncFrameUniforms(frameIdx);

#ifdef DP_BINDLESS_GPU
	m_lastFrameDrawCalls = RenderBindless(cmd, frameIdx);
#elif defined(DP_TRADITIONAL_GPU)
	if (m_renderMode == RenderMode::kInstancedUbo) {
		m_lastFrameDrawCalls = RenderInstanced(cmd, frameIdx);
	} else {
		m_lastFrameDrawCalls = RenderTraditional(cmd, frameIdx);
	}
#endif
}

#ifdef DP_BINDLESS_GPU
uint32_t Renderer::RenderBindless(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Bindless Render Pass");
	uint32_t drawCallsThisFrame = 0;

	const VkDescriptorSet  perPassSet     = m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	const VkDescriptorSet  bindlessSet    = m_vulkanRHI.GetBindlessDescriptorSet();
	const VkPipelineLayout bindlessLayout = m_vulkanRHI.GetPipelineLayout(RHI::PipelineLayoutType::LitGraphics);

	const std::array<VkDescriptorSet, 2> globalSets = {perPassSet, bindlessSet};
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bindlessLayout, 0, 2, globalSets.data(), 0, nullptr);

	const uint64_t transformBufferAddress =
		m_vulkanRHI.GetBufferDeviceAddress(m_perObjectDynamicUBO.bufferHandles[frameIdx]);

	const auto &   renderables = ecsRegistry.renderables;
	const auto &   transforms  = ecsRegistry.transforms;
	const uint32_t totalCount  = std::min(static_cast<uint32_t>(renderables.Size()), m_perObjectDynamicUBO.capacity);

	if (totalCount == 0) return 0;

	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perObjectDynamicUBO.bufferHandles[frameIdx]);
	if (!mappedData) return 0;
	BindlessInstanceData *instanceArray = static_cast<BindlessInstanceData *>(mappedData);

	struct BindlessMeshBatch {
		Graphics::Mesh        mesh;
		bool                  isLit;
		std::vector<uint32_t> entityIndices;
	};

	static std::vector<BindlessMeshBatch>         meshBatches;
	static std::unordered_map<uint64_t, uint32_t> meshBatchLookup;

	for (auto &b : meshBatches) {
		b.entityIndices.clear();
	}

	for (uint32_t i = 0; i < totalCount; i++) {
		const auto &   rend = renderables.Data()[i];
		const uint64_t key  = (static_cast<uint64_t>(rend.mesh.indexBufferHandle.index) << 32) |
		                     rend.mesh.vertexBufferHandle.index;

		auto it = meshBatchLookup.find(key);
		if (it == meshBatchLookup.end()) {
			const uint32_t newIdx = static_cast<uint32_t>(meshBatches.size());
			meshBatchLookup[key]  = newIdx;
			const bool isLit      = (rend.material.vertexShader == m_litVert ||
			                         rend.material.vertexShader == m_litPushVert);
			meshBatches.push_back(BindlessMeshBatch{rend.mesh, isLit, {i}});
		} else {
			meshBatches[it->second].entityIndices.push_back(i);
		}
	}

	uint32_t   currentTransformOffset = 0;
	VkPipeline currentPipeline        = VK_NULL_HANDLE;
	VkBuffer   lastIndexBuffer        = VK_NULL_HANDLE;

	auto DispatchBatch = [&](const BindlessMeshBatch &batch) {
		if (batch.entityIndices.empty()) return;

		const uint32_t batchCount = static_cast<uint32_t>(batch.entityIndices.size());

		for (uint32_t k = 0; k < batchCount; k++) {
			const uint32_t          rendIdx = batch.entityIndices[k];
			const auto &            rend    = renderables.Data()[rendIdx];
			const ECS::EntityHandle entity  = renderables.GetEntity(rendIdx);

			glm::mat4 model{1.0f};
			if (transforms.Has(entity)) {
				model = transforms.Get(entity).worldMatrix;
			}

			glm::vec4 diffCol{1.0f};
			if (batch.isLit) {
				if (ecsRegistry.litMaterialProperties.Has(entity)) {
					diffCol = ecsRegistry.litMaterialProperties.Get(entity).diffuseColor;
				}
			} else {
				if (ecsRegistry.unlitMaterialProperties.Has(entity)) {
					diffCol = ecsRegistry.unlitMaterialProperties.Get(entity).color;
				}
			}

			instanceArray[currentTransformOffset + k] = BindlessInstanceData{
				.modelMatrix   = model,
				.diffuseColor  = diffCol,
				.specularColor = glm::vec4(1.0f, 1.0f, 1.0f, 32.0f),
				.tiling        = glm::vec2(1.0f, 1.0f),
				.offset        = glm::vec2(0.0f, 0.0f),
				.albedoIndex   = rend.material.albedoBindlessIndex,
				.normalIndex   = rend.material.normalBindlessIndex,
				.flags         = batch.isLit ? 1u : 0u,
				.padding       = 0u};
		}

		RHI::PipelineConfig config{.vertexShader   = batch.isLit ? m_litPushVert : m_unlitPushVert,
		                           .fragmentShader = batch.isLit ? m_litFrag : m_unlitFrag,
		                           .colorFormat    = VK_FORMAT_UNDEFINED,
		                           .depthFormat    = VK_FORMAT_UNDEFINED,
		                           .layoutType     = batch.isLit ? RHI::PipelineLayoutType::LitGraphics
		                                                         : RHI::PipelineLayoutType::UnlitGraphics};

		VkPipeline pipeline = m_vulkanRHI.GetPipeline(config);
		if (pipeline == VK_NULL_HANDLE) {
			m_vulkanRHI.CreatePipeline(config);
			pipeline = m_vulkanRHI.GetPipeline(config);
		}

		if (pipeline != currentPipeline) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			currentPipeline = pipeline;
		}

		BindlessPushConstant pc{
			.instanceBufferAddress = transformBufferAddress + (currentTransformOffset * sizeof(BindlessInstanceData)),
			.vertexBufferAddress   = m_vulkanRHI.GetBufferDeviceAddress(batch.mesh.vertexBufferHandle),
			.objectIndex           = currentTransformOffset,
			.padding               = 0u};

		vkCmdPushConstants(cmd, bindlessLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
		                   sizeof(BindlessPushConstant), &pc);

		VkBuffer indexBuffer = m_vulkanRHI.GetBuffer(batch.mesh.indexBufferHandle);
		if (indexBuffer != lastIndexBuffer) {
			vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);
			lastIndexBuffer = indexBuffer;
		}

		vkCmdDrawIndexed(cmd, batch.mesh.indexCount, batchCount, 0, 0, 0);
		drawCallsThisFrame++;

		currentTransformOffset += batchCount;
	};

	for (const auto &b : meshBatches) {
		if (b.isLit) DispatchBatch(b);
	}
	for (const auto &b : meshBatches) {
		if (!b.isLit) DispatchBatch(b);
	}

	return drawCallsThisFrame;
}
#elif defined(DP_TRADITIONAL_GPU)
uint32_t Renderer::RenderInstanced(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Instanced Render Pass");
	uint32_t drawCallsThisFrame = 0;

	const auto &   renderables = ecsRegistry.renderables;
	const auto &   transforms  = ecsRegistry.transforms;
	const uint32_t totalCount  = std::min(static_cast<uint32_t>(renderables.Size()), m_perObjectDynamicUBO.capacity);

	if (totalCount == 0) return 0;

	struct RenderNode {
		uint32_t entityIndex;
	};
	std::vector<RenderNode> renderQueue(totalCount);
	for (uint32_t i = 0; i < totalCount; i++) {
		renderQueue[i] = RenderNode{.entityIndex = i};
	}

	std::sort(renderQueue.begin(), renderQueue.end(), [&](const RenderNode &a, const RenderNode &b) {
		const auto &rendA = renderables.Data()[a.entityIndex];
		const auto &rendB = renderables.Data()[b.entityIndex];

		if (rendA.material.materialRhiHandle != rendB.material.materialRhiHandle)
			return rendA.material.materialRhiHandle < rendB.material.materialRhiHandle;

		if (rendA.mesh.vertexBufferHandle != rendB.mesh.vertexBufferHandle)
			return rendA.mesh.vertexBufferHandle < rendB.mesh.vertexBufferHandle;

		return rendA.mesh.indexBufferHandle < rendB.mesh.indexBufferHandle;
	});

	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perObjectInstancedUBO.bufferHandles[frameIdx]);
	if (!mappedData) {
		DP_LOG_ERROR("Renderer: Failed to map PerObjectInstancedUBO data in DrawFrame!");
		return 0;
	}

	VkDescriptorSet perPassSet      = m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	VkPipeline      currentPipeline = VK_NULL_HANDLE;

	uint32_t           chunkIndex = 0;
	constexpr uint32_t BATCH_SIZE = 512;

	std::vector<glm::mat4> batchTransforms;
	batchTransforms.reserve(BATCH_SIZE);

	DOP::Renderable currentRend {};
	bool            hasCurrent  = false;

	auto FlushBatch = [&]() {
		if (batchTransforms.empty()) return;

		if (chunkIndex >= m_perObjectInstancedUBO.capacity) {
			static bool loggedInstancedOverflow {false};
			if (!loggedInstancedOverflow) {
				DP_LOG_ERROR(
					"Renderer: Instanced UBO capacity reached! Scene is too fragmented. Objects will be culled.");
				loggedInstancedOverflow = true;
			}
			batchTransforms.clear();
			return;
		}

		uint8_t *ptr = static_cast<uint8_t *>(mappedData) + (chunkIndex * m_perObjectInstancedUBO.alignment);
		std::memcpy(ptr, batchTransforms.data(), batchTransforms.size() * sizeof(glm::mat4));

		bool                    isLit      = (currentRend.material.vertexShader == m_litVert);
		RHI::PipelineLayoutType layoutType = isLit
			                                     ? RHI::PipelineLayoutType::LitGraphics
			                                     : RHI::PipelineLayoutType::UnlitGraphics;
		RHI::PipelineConfig objConfig{.vertexShader = isLit ? m_litInstancedVert : m_unlitInstancedVert,
		                              .fragmentShader = isLit ? m_litFrag : m_unlitFrag,
		                              .colorFormat = VK_FORMAT_UNDEFINED,
		                              .depthFormat = VK_FORMAT_UNDEFINED,
		                              .layoutType = layoutType};

		VkPipeline objPipeline = m_vulkanRHI.GetPipeline(objConfig);
		if (objPipeline == VK_NULL_HANDLE) {
			m_vulkanRHI.CreatePipeline(objConfig);
			objPipeline = m_vulkanRHI.GetPipeline(objConfig);
		}
		VkPipelineLayout pipelineLayout = m_vulkanRHI.GetPipelineLayout(objConfig.layoutType);

		if (currentPipeline != objPipeline) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, objPipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &perPassSet, 0,
			                        nullptr);
			currentPipeline = objPipeline;
		}

		uint32_t        offset       = static_cast<uint32_t>(chunkIndex * m_perObjectInstancedUBO.alignment);
		VkDescriptorSet perObjectSet = m_vulkanRHI.GetPerObjectInstancedDescriptorSet(frameIdx);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &perObjectSet, 1, &offset);

		if (currentRend.material.materialRhiHandle.IsValid()) {
			VkDescriptorSet matSet = m_vulkanRHI.GetMaterialDescriptorSet(currentRend.material.materialRhiHandle);
			if (matSet != VK_NULL_HANDLE) {
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 2, 1, &matSet, 0,
				                        nullptr);
			}
		}

		VkBuffer     vertexBuffer = m_vulkanRHI.GetBuffer(currentRend.mesh.vertexBufferHandle);
		VkBuffer     indexBuffer  = m_vulkanRHI.GetBuffer(currentRend.mesh.indexBufferHandle);
		VkDeviceSize offsets[]    = {0};
		vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, currentRend.mesh.indexCount, static_cast<uint32_t>(batchTransforms.size()), 0, 0, 0);
		drawCallsThisFrame++;

		batchTransforms.clear();
		chunkIndex++;
	};

	for (const auto &node : renderQueue) {
		const auto &            rend   = renderables.Data()[node.entityIndex];
		const ECS::EntityHandle entity = renderables.GetEntity(node.entityIndex);

		bool isBatchFull    = (batchTransforms.size() >= BATCH_SIZE);
		bool isStateChanged =
			hasCurrent &&
			(rend.material.materialRhiHandle != currentRend.material.materialRhiHandle ||
			 rend.mesh.vertexBufferHandle != currentRend.mesh.vertexBufferHandle);

		if (isBatchFull || isStateChanged) {
			FlushBatch();
		}

		currentRend = rend;
		hasCurrent  = true;

		if (transforms.Has(entity)) {
			batchTransforms.push_back(transforms.Get(entity).worldMatrix);
		} else {
			batchTransforms.push_back(glm::mat4(1.0F));
		}
	}

	FlushBatch();
	return drawCallsThisFrame;
}

uint32_t Renderer::RenderTraditional(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Traditional Render Pass");
	uint32_t drawCallsThisFrame = 0;

	VkPipeline      currentPipeline = VK_NULL_HANDLE;
	VkDescriptorSet perPassSet      = m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	VkDescriptorSet perObjectSet    = VK_NULL_HANDLE;

	if (m_renderMode == RenderMode::kTraditionalUbo) {
		perObjectSet = m_vulkanRHI.GetPerObjectDescriptorSet(frameIdx);
	}

	const auto &   renderables = ecsRegistry.renderables;
	const auto &   transforms  = ecsRegistry.transforms;
	const uint32_t totalCount  = std::min(static_cast<uint32_t>(renderables.Size()), m_perObjectDynamicUBO.capacity);

	struct RenderNode {
		uint32_t entityIndex;
	};
	std::vector<RenderNode> renderQueue(totalCount);
	for (uint32_t i = 0; i < totalCount; i++) {
		renderQueue[i] = RenderNode{.entityIndex = i};
	}

	std::sort(renderQueue.begin(), renderQueue.end(), [&](const RenderNode &a, const RenderNode &b) {
		const auto &rendA = renderables.Data()[a.entityIndex];
		const auto &rendB = renderables.Data()[b.entityIndex];

		bool isLitA = (rendA.material.vertexShader == m_litVert);
		bool isLitB = (rendB.material.vertexShader == m_litVert);
		if (isLitA != isLitB)
			return isLitA < isLitB;

		return rendA.material.materialRhiHandle < rendB.material.materialRhiHandle;
	});

	for (const auto &node : renderQueue) {
		const auto &            rend   = renderables.Data()[node.entityIndex];
		const ECS::EntityHandle entity = renderables.GetEntity(node.entityIndex);

		bool                    isLit      = (rend.material.vertexShader == m_litVert);
		RHI::PipelineLayoutType layoutType = isLit
			                                     ? RHI::PipelineLayoutType::LitGraphics
			                                     : RHI::PipelineLayoutType::UnlitGraphics;

		RHI::PipelineConfig objConfig{
			.vertexShader =
			isLit
				? (m_renderMode == RenderMode::kTraditionalPushConstants ? m_litPushVert : m_litVert)
				: (m_renderMode == RenderMode::kTraditionalPushConstants ? m_unlitPushVert : m_unlitVert),
			.fragmentShader = isLit ? m_litFrag : m_unlitFrag,
			.colorFormat = VK_FORMAT_UNDEFINED,
			.depthFormat = VK_FORMAT_UNDEFINED,
			.layoutType = layoutType};

		VkPipeline objPipeline = m_vulkanRHI.GetPipeline(objConfig);
		if (objPipeline == VK_NULL_HANDLE) {
			m_vulkanRHI.CreatePipeline(objConfig);
			objPipeline = m_vulkanRHI.GetPipeline(objConfig);
		}

		VkPipelineLayout pipelineLayout = m_vulkanRHI.GetPipelineLayout(objConfig.layoutType);

		if (currentPipeline != objPipeline) {
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, objPipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &perPassSet, 0,
			                        nullptr);
			currentPipeline = objPipeline;
		}

		if (m_renderMode == RenderMode::kTraditionalUbo) {
			uint32_t offset = static_cast<uint32_t>(node.entityIndex * m_perObjectDynamicUBO.alignment);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &perObjectSet, 1,
			                        &offset);
		} else if (m_renderMode == RenderMode::kTraditionalPushConstants) {
			glm::mat4 modelMatrix =
				transforms.Has(entity) ? transforms.Get(entity).worldMatrix : glm::mat4(1.0F);
			vkCmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(glm::mat4), &modelMatrix);
		}

		if (rend.material.materialRhiHandle.IsValid()) {
			VkDescriptorSet matSet = m_vulkanRHI.GetMaterialDescriptorSet(rend.material.materialRhiHandle);
			if (matSet != VK_NULL_HANDLE) {
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 2, 1, &matSet, 0,
				                        nullptr);
			}
		}

		VkBuffer     vertexBuffer = m_vulkanRHI.GetBuffer(rend.mesh.vertexBufferHandle);
		VkBuffer     indexBuffer  = m_vulkanRHI.GetBuffer(rend.mesh.indexBufferHandle);
		VkDeviceSize offsets[]    = {0};
		vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, rend.mesh.indexCount, 1, 0, 0, 0);
		drawCallsThisFrame++;
	}

	return drawCallsThisFrame;
}
#endif

void Renderer::DrawImGui() {
	if (!ImGui::GetCurrentContext()) return;

	ImGui::Begin("Scene Properties");

	// --- Rendering Statistics ---
	if (ImGui::CollapsingHeader("Rendering Stats", ImGuiTreeNodeFlags_DefaultOpen)) {
		static std::vector<float> frameTimes;
		static size_t             frameTimeIdx = 0;

		float dt = ImGui::GetIO().DeltaTime;
		if (frameTimes.size() < 100)
			frameTimes.push_back(dt);
		else
			frameTimes[frameTimeIdx] = dt;
		frameTimeIdx = (frameTimeIdx + 1) % 100;

		float currentFps = ImGui::GetIO().Framerate;

		// Calculate 1% Low FPS from last 100 frames
		std::vector<float> sortedTimes = frameTimes;
		std::sort(sortedTimes.begin(), sortedTimes.end(), std::greater<float>());
		size_t low1Index      = (sortedTimes.size() >= 100) ? 1 : 0;
		float  low1PercentFps = 1.0f / (sortedTimes[low1Index] + 0.0001f);

		uint64_t totalIndices  = 0;
		uint64_t totalVertices = 0;
		for (size_t i = 0; i < ecsRegistry.renderables.Size(); i++) {
			totalIndices  += ecsRegistry.renderables.Data()[i].mesh.indexCount;
			totalVertices += ecsRegistry.renderables.Data()[i].mesh.vertexCount;
		}

		ImGui::TextColored(ImVec4(0.0F, 1.0F, 0.0F, 1.0F), "FPS: %.1f", currentFps);
		ImGui::TextColored(ImVec4(1.0F, 0.6f, 0.0F, 1.0F), "1%% Low FPS: %.1f", low1PercentFps);
		ImGui::Text("Total Frame Time : %.3f ms", dt * 1000.0F);
		ImGui::Text("CPU Active Time  : %.3f ms", m_lastCpuTimeMs);
		ImGui::Text("CPU Wait / Sync  : %.3f ms", static_cast<float>(m_vulkanRHI.GetLastCpuWaitTimeMs()));
		ImGui::Text("GPU Render Time  : %.3f ms (%.0f ns)", m_vulkanRHI.GetLastGPUTimeMs(),
		            m_vulkanRHI.GetLastGPUTimeNs());
		ImGui::Separator();

#ifdef DP_BINDLESS_GPU
		const char *renderModes[] = {"Bindless"};
		int         currentMode   = 0;
		ImGui::Combo("Render Mode", &currentMode, renderModes, IM_ARRAYSIZE(renderModes));
#elif defined(DP_TRADITIONAL_GPU)
		const char *renderModes[] = {"DOP/Trad/Draw Per Obj", "DOP/Trad/Push Constants", "DOP/Trad/Instanced"};
		int         currentMode   = static_cast<int>(m_renderMode);
		if (ImGui::Combo("Render Mode", &currentMode, renderModes, IM_ARRAYSIZE(renderModes))) {
			m_renderMode = static_cast<RenderMode>(currentMode);
		}
#endif

		ImGui::Text("Draw Calls: %u", m_lastFrameDrawCalls);
		ImGui::Text("Active Entities: %zu (Low: %zu, Mid: %zu, High: %zu)", ecsRegistry.renderables.Size(),
		            lowPolyEntities.size(), midPolyEntities.size(), highPolyEntities.size());
		if (g_BenchmarkConfig.enableDynamicEntityChurn) {
			ImGui::Text("Churn Rates: Low: %.2f%%, Mid: %.2f%%, High: %.2f%%", g_BenchmarkConfig.lowPolyChurnRate,
			            g_BenchmarkConfig.midPolyChurnRate, g_BenchmarkConfig.highPolyChurnRate);
		}
		if (g_BenchmarkConfig.enableDynamicMaterialMutation) {
			ImGui::Text("Mutation Rates: Low: %.2f%%, Mid: %.2f%%, High: %.2f%%", g_BenchmarkConfig.lowPolyMutationRate,
			            g_BenchmarkConfig.midPolyMutationRate, g_BenchmarkConfig.highPolyMutationRate);
		}
		ImGui::Text("Total Indices: %llu", static_cast<unsigned long long>(totalIndices));
		ImGui::Text("Total Vertices: %llu", static_cast<unsigned long long>(totalVertices));
		ImGui::Text("Total Triangles: %llu", static_cast<unsigned long long>(totalIndices / 3));
	}

	// --- Lighting Controls ---
	if (ImGui::CollapsingHeader("Lighting & Atmosphere", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::ColorEdit3("Sun / Light Color", &m_lightColor.x);
		ImGui::SliderFloat("Light Intensity", &m_sunIntensity, 0.0f, 5.0f, "%.2f");
		ImGui::ColorEdit3("Ambient Light Color", &m_ambientLightColor.x);
		ImGui::Checkbox("Animate Sun Orbit", &m_animateSun);
		if (m_animateSun) {
			ImGui::SliderFloat("Sun Orbit Speed", &m_sunSpeed, 0.0f, 5.0f, "%.2f rad/s");
		} else {
			glm::vec3 dir = glm::vec3(m_lightDirection);
			if (ImGui::SliderFloat3("Light Direction", &dir.x, -1.0f, 1.0f, "%.2f")) {
				if (glm::length(dir) > 0.001f) {
					m_lightDirection = glm::vec4(glm::normalize(dir), 0.0f);
				}
			}
		}
	}

	// --- CPU Profiler Breakdown ---
	if (ImGui::CollapsingHeader("CPU Profiler Breakdown", ImGuiTreeNodeFlags_DefaultOpen)) {
		bool profilingEnabled = DP::Utilities::Profiler::IsEnabled();
		if (ImGui::Checkbox("Enable CPU Profiling", &profilingEnabled)) {
			DP::Utilities::Profiler::SetEnabled(profilingEnabled);
		}

		if (profilingEnabled) {
			const auto &profStats = DP::Utilities::Profiler::GetLastFrameStats();
			ImGui::Text("Measured CPU Time: %.3f ms", profStats.totalCpuTimeMs);
			ImGui::Separator();

			for (const auto &scope : profStats.scopes) {
				char overlay[64];
				std::snprintf(overlay, sizeof(overlay), "%s: %.3f ms (%.1f%%)", scope.name.c_str(), scope.smoothedMs,
				              scope.percentage);
				float progress = std::clamp(scope.percentage / 100.0f, 0.0f, 1.0f);
				ImGui::ProgressBar(progress, ImVec2(-1.0f, 0.0f), overlay);
			}
		} else {
			ImGui::TextDisabled("CPU Profiling is disabled to minimize overhead. Check the box above to enable.");
		}
	}

	// --- Dissertation Stress Testing ---
	if (ImGui::CollapsingHeader("Dissertation Stress Tests", ImGuiTreeNodeFlags_DefaultOpen)) {
		const char *presetNames[] = {
			"Mixed AAA World (80% Low, 15% Mid, 5% High)", "Extreme CPU Stress (100% Low-Poly)",
			"GPU Geometry Bound (50% Mid, 50% High-Poly)", "Dynamic Churn & Mutation (Heavy Add/Remove)"};
		int currentPreset = static_cast<int>(g_BenchmarkConfig.preset);
		if (ImGui::Combo("Benchmark Scenario", &currentPreset, presetNames, IM_ARRAYSIZE(presetNames))) {
			g_BenchmarkConfig.ApplyPreset(static_cast<ScenePreset>(currentPreset));
			SetupScene(m_rhiConfig);
		}
		ImGui::Separator();

		ImGui::Text("Per-Tier Entity Target Counts (Max Buffer: %u):", m_perObjectDynamicUBO.capacity);
		ImGui::SliderInt("Low-Poly Target", &g_BenchmarkConfig.targetLowPolyCount, 0,
		                 static_cast<int>(m_perObjectDynamicUBO.capacity));
		ImGui::DragInt("Mid-Poly Target", &g_BenchmarkConfig.targetMidPolyCount, 20.0f, 0,
		               static_cast<int>(m_perObjectDynamicUBO.capacity));
		ImGui::DragInt("High-Poly Target", &g_BenchmarkConfig.targetHighPolyCount, 10.0f, 0,
		               static_cast<int>(m_perObjectDynamicUBO.capacity));
		ImGui::Text("Total Target Entities: %d / %u", g_BenchmarkConfig.GetTotalTargetCount(),
		            m_perObjectDynamicUBO.capacity);
		ImGui::Separator();

		ImGui::Checkbox("Enable Dynamic Entity Churn", &g_BenchmarkConfig.enableDynamicEntityChurn);
		if (g_BenchmarkConfig.enableDynamicEntityChurn) {
			ImGui::SliderFloat("Low-Poly Churn (%/frame)", &g_BenchmarkConfig.lowPolyChurnRate, 0.0f, 10.0f, "%.2f %%");
			ImGui::SliderFloat("Mid-Poly Churn (%/frame)", &g_BenchmarkConfig.midPolyChurnRate, 0.0f, 10.0f, "%.2f %%");
			ImGui::SliderFloat("High-Poly Churn (%/frame)", &g_BenchmarkConfig.highPolyChurnRate, 0.0f, 10.0f,
			                   "%.2f %%");
		}
		ImGui::Separator();

		ImGui::Checkbox("Enable Dynamic Material Mutation", &g_BenchmarkConfig.enableDynamicMaterialMutation);
		if (g_BenchmarkConfig.enableDynamicMaterialMutation) {
			ImGui::SliderFloat("Low-Poly Mutation (%/frame)", &g_BenchmarkConfig.lowPolyMutationRate, 0.0f, 25.0f,
			                   "%.2f %%");
			ImGui::SliderFloat("Mid-Poly Mutation (%/frame)", &g_BenchmarkConfig.midPolyMutationRate, 0.0f, 25.0f,
			                   "%.2f %%");
			ImGui::SliderFloat("High-Poly Mutation (%/frame)", &g_BenchmarkConfig.highPolyMutationRate, 0.0f, 25.0f,
			                   "%.2f %%");
		}
	}

	ImGui::End();
}

FrameRenderStats Renderer::GetLastRenderStats() const {
	uint32_t activeRenderables = static_cast<uint32_t>(ecsRegistry.renderables.Size());
	uint64_t totalIndices      = 0;
	for (size_t i = 0; i < ecsRegistry.renderables.Size(); i++) {
		totalIndices += ecsRegistry.renderables.Data()[i].mesh.indexCount;
	}

	return FrameRenderStats{
		.drawCalls = m_lastFrameDrawCalls,
		.activeEntities = activeRenderables,
		.lowPolyCount = static_cast<uint32_t>(lowPolyEntities.size()),
		.midPolyCount = static_cast<uint32_t>(midPolyEntities.size()),
		.highPolyCount = static_cast<uint32_t>(highPolyEntities.size()),
		.totalIndices = totalIndices,
		.totalTriangles = totalIndices / 3};
}
} // namespace DP::Graphics
#endif
