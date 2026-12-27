#ifdef DP_OOP_CPU
#include "Graphics/Renderer.h"
#include "Core/BenchmarkManager.h"
#include "Core/BenchmarkConfig.h"
#include "Utilities/Profiler.h"

#include "OOP/Components/Renderable.h"
#include "OOP/GameObject.h"
#include "OOP/Material.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace DP::Graphics {
using namespace DP::Core;

namespace {
std::vector<std::unique_ptr<OOP::Material>> pLowPolyMaterialPool;
std::vector<std::unique_ptr<OOP::Material>> pMidPolyMaterialPool;
std::vector<std::unique_ptr<OOP::Material>> pHighPolyMaterialPool;

std::vector<std::unique_ptr<OOP::GameObject>> lowPolyGameObjects;
std::vector<std::unique_ptr<OOP::GameObject>> midPolyGameObjects;
std::vector<std::unique_ptr<OOP::GameObject>> highPolyGameObjects;
std::vector<std::unique_ptr<OOP::GameObject>> rootGameObjects;
} // namespace

void Renderer::Initialize(GLFWwindow *windowHandle, const uint32_t windowWidth, const uint32_t windowHeight,
						  const Core::ApplicationConfig &applicationConfig, Core::AssetManager *assetManager) {
	m_assetManager = assetManager;
	m_width		   = windowWidth;
	m_height	   = windowHeight;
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

void Renderer::InitializeUBO(DynamicUniformBuffer &dynUBO, uint32_t dynamicAlignment, uint32_t capacity, uint32_t frameCount) {
#ifdef DP_TRADITIONAL_GPU
	const auto *caps = m_vulkanRHI.GetCapabilities();
	uint32_t minAlignment = caps ? caps->minUniformBufferOffsetAlignment : 0;
	if (minAlignment > 0) {
		dynUBO.alignment = (dynamicAlignment + minAlignment - 1) & ~(minAlignment - 1);
	} else {
		dynUBO.alignment = dynamicAlignment;
	}
#else
	dynUBO.alignment = dynamicAlignment;
#endif
	dynUBO.capacity  = capacity;
	dynUBO.bufferHandles.resize(frameCount);
	for (uint32_t i = 0; i < frameCount; i++) {
		dynUBO.bufferHandles[i] = m_vulkanRHI.CreateHostBuffer(
			dynUBO.alignment * capacity,
			VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
			nullptr);
	}
}

void Renderer::InitializeResources(const RHI::RHIConfig &rhiConfig) {
	m_litVert		   = m_assetManager->LoadShader(kLitVertShaderPath);
	m_litPushVert	   = m_assetManager->LoadShader(kLitPushConstantVertShaderPath);
	m_litInstancedVert = m_assetManager->LoadShader(kLitInstancedVertShaderPath);
	m_litFrag		   = m_assetManager->LoadShader(kLitFragShaderPath);

	m_unlitVert			 = m_assetManager->LoadShader(kUnlitVertShaderPath);
	m_unlitPushVert		 = m_assetManager->LoadShader(kUnlitPushConstantVertShaderPath);
	m_unlitInstancedVert = m_assetManager->LoadShader(kUnlitInstancedVertShaderPath);
	m_unlitFrag			 = m_assetManager->LoadShader(kUnlitFragShaderPath);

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
	InitializeUBO(m_perObjectInstancedUBO, sizeof(PerObjectInstancedUBO), instancedBatchCapacity, rhiConfig.maxFramesInFlight);
	m_vulkanRHI.CreatePerObjectInstancedDescriptorSets(m_perObjectInstancedUBO);
#endif

	m_assetManager->LoadBenchmarkAssets(m_vulkanRHI, 512, 256, 256);
}

void Renderer::SetupScene(const RHI::RHIConfig &rhiConfig) {
	m_vulkanRHI.WaitIdle();

	for (const auto &mat : pLowPolyMaterialPool) {
		if (mat) m_vulkanRHI.DestroyBuffer(mat->materialUBOHandle);
	}
	for (const auto &mat : pMidPolyMaterialPool) {
		if (mat) m_vulkanRHI.DestroyBuffer(mat->materialUBOHandle);
	}
	for (const auto &mat : pHighPolyMaterialPool) {
		if (mat) m_vulkanRHI.DestroyBuffer(mat->materialUBOHandle);
	}
	m_vulkanRHI.ResetMaterialDescriptorPool();

	m_rhiConfig = rhiConfig;
	SetupCamera();

	pLowPolyMaterialPool.clear();
	pMidPolyMaterialPool.clear();
	pHighPolyMaterialPool.clear();

	lowPolyGameObjects.clear();
	midPolyGameObjects.clear();
	highPolyGameObjects.clear();
	rootGameObjects.clear();

	// Helper to instantiate OOP::Material directly from TexturePair
	auto CreateOOPMaterial = [&](const Core::TexturePair &tex, uint32_t matIndex, bool isLit) -> std::unique_ptr<OOP::Material> {
		std::unique_ptr<OOP::Material> mat;
		if (isLit) {
			auto litMat			   = std::make_unique<OOP::LitMaterial>();
			litMat->vertexShader   = m_litVert;
			litMat->fragmentShader = m_litFrag;
			litMat->SetDiffuseColor(kColorPool[matIndex % kColorPool.size()]);
			mat = std::move(litMat);
		} else {
			auto unlitMat			 = std::make_unique<OOP::UnlitMaterial>();
			unlitMat->vertexShader	 = m_unlitVert;
			unlitMat->fragmentShader = m_unlitFrag;
			unlitMat->SetColor(kColorPool[matIndex % kColorPool.size()]);
			mat = std::move(unlitMat);
		}

		mat->albedoRHIHandle     = tex.albedo;
		mat->normalRHIHandle     = tex.normal;
		mat->albedoBindlessIndex = tex.albedoBindlessIndex;
		mat->normalBindlessIndex = tex.normalBindlessIndex;

		uint32_t uboSize	   = isLit ? sizeof(LitMaterialUBO) : sizeof(UnlitMaterialUBO);
		mat->materialUBOHandle = m_vulkanRHI.CreateHostBuffer(
			uboSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, nullptr);

#ifdef DP_TRADITIONAL_GPU
		mat->SetHandle(m_vulkanRHI.CreateMaterialDescriptorSet(mat->materialUBOHandle, uboSize,
															   {mat->albedoRHIHandle, mat->normalRHIHandle}));
#endif
		mat->SyncToGPU(m_vulkanRHI);
		return mat;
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
		pLowPolyMaterialPool.push_back(CreateOOPMaterial(lowTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 0, i)));
	}
	for (uint32_t i = 0; i < midTex.size(); i++) {
		pMidPolyMaterialPool.push_back(CreateOOPMaterial(midTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 1, i)));
	}
	for (uint32_t i = 0; i < highTex.size(); i++) {
		pHighPolyMaterialPool.push_back(CreateOOPMaterial(highTex[i], i, IsLitForTier(g_BenchmarkConfig.preset, 2, i)));
	}

	// Layout objects in a grid hierarchy (each visual object has 1 Root and 1 Child)
	const int	totalInitial	  = g_BenchmarkConfig.GetTotalTargetCount();
	const auto	gridSize		  = static_cast<uint32_t>(std::ceil(std::sqrt(std::max(1, totalInitial))));
	float const gridOffset		  = (gridSize - 1) / 2.0F;
	g_BenchmarkConfig.sceneBounds = std::max(80.0f, gridOffset * g_BenchmarkConfig.gridSpacing);

	uint32_t globalEntityIndex = 0;

	auto SpawnInitialGameObject = [&](const Core::ModelArchetype						&arch,
									  const std::vector<std::unique_ptr<OOP::Material>> &matPool,
									  std::vector<std::unique_ptr<OOP::GameObject>>		&tierList) {
		uint32_t const row = globalEntityIndex / gridSize;
		uint32_t const col = globalEntityIndex % gridSize;

		float const x = (col - gridOffset) * g_BenchmarkConfig.gridSpacing;
		float const z = (row - gridOffset) * g_BenchmarkConfig.gridSpacing;
		float const y = Common::Random::RandomFloat(arch.minY, arch.maxY);

		// 1. Root Object: Holds hierarchy transform and wave animation (no renderable component)
		auto rootGo = std::make_unique<OOP::GameObject>("Root_" + std::to_string(globalEntityIndex));
		rootGo->SetBasePosition(glm::vec3(x, y, z));
		rootGo->SetWaveParams(globalEntityIndex, (row + col) * 0.3f);

		auto *pRoot = rootGo.get();
		rootGameObjects.push_back(std::move(rootGo));

		// 2. Child Object: Attached under root to maintain hierarchy stress test
		auto gameObject = std::make_unique<OOP::GameObject>("Mesh_" + std::to_string(globalEntityIndex));
		gameObject->GetTransform().SetParent(&pRoot->GetTransform());

		uint32_t const matIndex	   = m_assetManager->GetRandomMaterialIndex(arch);
		OOP::Material *selectedMat = matPool[matIndex % matPool.size()].get();

		const glm::vec4 randomColor = kColorPool[Common::Random::RandomSizeT(kColorPool.size())];
		if (selectedMat->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics) {
			static_cast<OOP::LitMaterial *>(selectedMat)->SetDiffuseColor(randomColor);
		} else {
			static_cast<OOP::UnlitMaterial *>(selectedMat)->SetColor(randomColor);
		}

		gameObject->SetRenderable(std::make_unique<OOP::Components::Renderable>(arch.mesh, selectedMat));
		tierList.push_back(std::move(gameObject));
		globalEntityIndex++;
	};

	const auto &lowArchetypes  = m_assetManager->GetLowPolyArchetypes();
	const auto &midArchetypes  = m_assetManager->GetMidPolyArchetypes();
	const auto &highArchetypes = m_assetManager->GetHighPolyArchetypes();

	for (int i = 0; i < g_BenchmarkConfig.targetLowPolyCount && !lowArchetypes.empty(); ++i) {
		const auto &arch = lowArchetypes[i % lowArchetypes.size()];
		SpawnInitialGameObject(arch, pLowPolyMaterialPool, lowPolyGameObjects);
	}

	for (int i = 0; i < g_BenchmarkConfig.targetMidPolyCount && !midArchetypes.empty(); ++i) {
		const auto &arch = midArchetypes[i % midArchetypes.size()];
		SpawnInitialGameObject(arch, pMidPolyMaterialPool, midPolyGameObjects);
	}

	for (int i = 0; i < g_BenchmarkConfig.targetHighPolyCount && !highArchetypes.empty(); ++i) {
		const auto &arch = highArchetypes[i % highArchetypes.size()];
		SpawnInitialGameObject(arch, pHighPolyMaterialPool, highPolyGameObjects);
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

void Renderer::UpdatePopulationAndStressTests() const {
	const int	totalTarget		  = g_BenchmarkConfig.GetTotalTargetCount();
	const auto	currentGridSize	  = static_cast<uint32_t>(std::ceil(std::sqrt(std::max(1, totalTarget))));
	float const currentGridOffset = (currentGridSize - 1) / 2.0F;
	g_BenchmarkConfig.sceneBounds = std::max(80.0f, currentGridOffset * g_BenchmarkConfig.gridSpacing);

	const auto &lowArchetypes  = m_assetManager->GetLowPolyArchetypes();
	const auto &midArchetypes  = m_assetManager->GetMidPolyArchetypes();
	const auto &highArchetypes = m_assetManager->GetHighPolyArchetypes();

	// Unified generic lambda for dynamically spawning a GameObject of any tier
	auto SpawnTierGameObject = [&](const std::vector<ModelArchetype> &archetypes,
								   const std::vector<std::unique_ptr<OOP::Material>> &matPool,
								   std::vector<std::unique_ptr<OOP::GameObject>> &tierList,
								   const std::string &namePrefix) {
		if (archetypes.empty() || matPool.empty()) return;
		const auto &arch =
			archetypes[Common::Random::RandomSizeT(archetypes.size())];

		auto  gameObject = std::make_unique<OOP::GameObject>(namePrefix);
		float x			 = Common::Random::RandomFloat(-g_BenchmarkConfig.sceneBounds, g_BenchmarkConfig.sceneBounds);
		float z			 = Common::Random::RandomFloat(-g_BenchmarkConfig.sceneBounds, g_BenchmarkConfig.sceneBounds);
		float y			 = Common::Random::RandomFloat(arch.minY, arch.maxY);
		gameObject->SetBasePosition(glm::vec3(x, y, z));
		static uint32_t dynamicOopWaveIndex {10000};
		gameObject->SetWaveParams(dynamicOopWaveIndex++, (x + z) * 0.1F);

		uint32_t	   matIdx		= m_assetManager->GetRandomMaterialIndex(arch);
		OOP::Material *pSelectedMat = matPool[matIdx % matPool.size()].get();

		const glm::vec4 randomColor = kColorPool[Common::Random::RandomSizeT(kColorPool.size())];
		if (pSelectedMat->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics) {
			static_cast<OOP::LitMaterial *>(pSelectedMat)->SetDiffuseColor(randomColor);
		} else {
			static_cast<OOP::UnlitMaterial *>(pSelectedMat)->SetColor(randomColor);
		}

		gameObject->SetRenderable(std::make_unique<OOP::Components::Renderable>(arch.mesh, pSelectedMat));
		tierList.push_back(std::move(gameObject));
	};

	// --- Dynamic Population Control per Tier ---
	{
		PROFILE_SCOPE("Entity Population");
		auto UpdateTierPopulation = [&](std::vector<std::unique_ptr<OOP::GameObject>> &tierList, int targetCount,
										auto spawnFunc) {
			int spawnLimit = 50000;
			while (static_cast<int>(tierList.size()) < targetCount && spawnLimit > 0) {
				spawnFunc();
				spawnLimit--;
			}
			int destroyLimit = 50000;
			while (static_cast<int>(tierList.size()) > targetCount && destroyLimit > 0 && !tierList.empty()) {
				tierList.pop_back();
				destroyLimit--;
			}
		};

		UpdateTierPopulation(lowPolyGameObjects, g_BenchmarkConfig.targetLowPolyCount,
							 [&]() { SpawnTierGameObject(lowArchetypes, pLowPolyMaterialPool, lowPolyGameObjects, "Spawned_LowPoly"); });
		UpdateTierPopulation(midPolyGameObjects, g_BenchmarkConfig.targetMidPolyCount,
							 [&]() { SpawnTierGameObject(midArchetypes, pMidPolyMaterialPool, midPolyGameObjects, "Spawned_MidPoly"); });
		UpdateTierPopulation(highPolyGameObjects, g_BenchmarkConfig.targetHighPolyCount,
							 [&]() { SpawnTierGameObject(highArchetypes, pHighPolyMaterialPool, highPolyGameObjects, "Spawned_HighPoly"); });
	}

	// --- Dynamic Stress Testing (Entity Churn Rates per Tier) ---
	if (g_BenchmarkConfig.enableDynamicEntityChurn) {
		PROFILE_SCOPE("Dynamic Churn");
		auto ChurnTier = [&](std::vector<std::unique_ptr<OOP::GameObject>> &tierList, float churnRate, auto spawnFunc) {
			if (tierList.empty() || churnRate <= 0.0f) return;
			size_t count = BenchmarkConfig::CalculateCountFromRate(tierList.size(), churnRate);
			for (size_t i = 0; i < count && !tierList.empty(); ++i) {
				size_t idx = Common::Random::RandomSizeT(tierList.size());
				tierList.erase(tierList.begin() + idx);
				spawnFunc();
			}
		};

		ChurnTier(lowPolyGameObjects, g_BenchmarkConfig.lowPolyChurnRate,
				  [&]() { SpawnTierGameObject(lowArchetypes, pLowPolyMaterialPool, lowPolyGameObjects, "Spawned_LowPoly"); });
		ChurnTier(midPolyGameObjects, g_BenchmarkConfig.midPolyChurnRate,
				  [&]() { SpawnTierGameObject(midArchetypes, pMidPolyMaterialPool, midPolyGameObjects, "Spawned_MidPoly"); });
		ChurnTier(highPolyGameObjects, g_BenchmarkConfig.highPolyChurnRate,
				  [&]() { SpawnTierGameObject(highArchetypes, pHighPolyMaterialPool, highPolyGameObjects, "Spawned_HighPoly"); });
	}

	// --- Dynamic Material Mutation Rates per Tier ---
	if (g_BenchmarkConfig.enableDynamicMaterialMutation) {
		PROFILE_SCOPE("Material Mutation");
		auto MutateTier = [&](std::vector<std::unique_ptr<OOP::GameObject>>		&tierList,
							  const std::vector<std::unique_ptr<OOP::Material>> &matPool, float mutationRate) {
			if (tierList.empty() || matPool.empty() || mutationRate <= 0.0f) return;
			size_t count = BenchmarkConfig::CalculateCountFromRate(tierList.size(), mutationRate);

			for (size_t i = 0; i < count; ++i) {
				size_t idx = Common::Random::RandomSizeT(tierList.size());
				auto  *obj = tierList[idx].get();
				if (obj->GetRenderable()) {
					const auto	  &arch	  = m_assetManager->GetArchetypeForMesh(obj->GetRenderable()->GetMesh());
					uint32_t	   matIdx = m_assetManager->GetRandomMaterialIndex(arch);
					OOP::Material *newMat = matPool[matIdx % matPool.size()].get();

					if (newMat->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics) {
						static_cast<OOP::LitMaterial *>(newMat)->SetDiffuseColor(
							kColorPool[Common::Random::RandomSizeT(kColorPool.size())]);
					} else {
						static_cast<OOP::UnlitMaterial *>(newMat)->SetColor(
							kColorPool[Common::Random::RandomSizeT(kColorPool.size())]);
					}

					auto *oldRenderable = obj->GetRenderable();
					obj->SetRenderable(
						std::make_unique<OOP::Components::Renderable>(oldRenderable->GetMesh(), newMat));
				}
			}
		};

		MutateTier(lowPolyGameObjects, pLowPolyMaterialPool, g_BenchmarkConfig.lowPolyMutationRate);
		MutateTier(midPolyGameObjects, pMidPolyMaterialPool, g_BenchmarkConfig.midPolyMutationRate);
		MutateTier(highPolyGameObjects, pHighPolyMaterialPool, g_BenchmarkConfig.highPolyMutationRate);
	}
}

void Renderer::UpdateSimulation(const float deltaTime) {
	PROFILE_SCOPE("OOP Hierarchy Updates");
	for (const auto &obj : rootGameObjects) {
		if (obj->IsActiveInHierarchy()) obj->Update(deltaTime);
	}
	for (const auto &obj : lowPolyGameObjects) {
		if (obj->IsActiveInHierarchy()) obj->Update(deltaTime);
	}
	for (const auto &obj : midPolyGameObjects) {
		if (obj->IsActiveInHierarchy()) obj->Update(deltaTime);
	}
	for (const auto &obj : highPolyGameObjects) {
		if (obj->IsActiveInHierarchy()) obj->Update(deltaTime);
	}
}

void Renderer::RecordUI() {
	if (!DP::Core::g_BenchmarkConfig.enableUI) {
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
	const auto	cpuEndTime	   = std::chrono::high_resolution_clock::now();
	const float totalElapsedMs = std::chrono::duration<float, std::milli>(cpuEndTime - cpuStartTime).count();
	m_lastCpuTimeMs = std::max(0.0f, totalElapsedMs - static_cast<float>(m_vulkanRHI.GetLastCpuWaitTimeMs()));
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

void Renderer::UpdatePerPassUBO(const uint32_t frameIdx) {
	if (m_animateSun) {
		const float angle    = m_totalTime * m_sunSpeed;
		const glm::vec3 sunDir = glm::normalize(glm::vec3(std::cos(angle), -0.75f - 0.25f * std::sin(angle * 0.5f), std::sin(angle)));
		m_lightDirection = glm::vec4(sunDir, 0.0F);
	}

	const glm::mat4 view = m_camera.GetViewMatrix();
	const glm::mat4 proj = m_camera.GetProjectionMatrix();
	PerPassUBO ubo{
		.viewMatrix				 = view,
		.projectionMatrix		 = proj,
		.inverseViewMatrix		 = glm::inverse(view),
		.inverseProjectionMatrix = glm::inverse(proj),
		.lightColor				 = m_lightColor * m_sunIntensity,
		.lightDirection			 = m_lightDirection,
		.ambientLightColor		 = m_ambientLightColor,
		.resolution				 = glm::vec2(static_cast<float>(m_width), static_cast<float>(m_height)),
		.inverseResolution		 = glm::vec2(1.0F / static_cast<float>(std::max(1U, m_width)), 1.0F / static_cast<float>(std::max(1U, m_height))),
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

	uint32_t currentUboIndex = 0;

	auto UpdateGameObjectTransform = [&](const std::unique_ptr<OOP::GameObject> &go) {
		if (currentUboIndex >= m_perObjectDynamicUBO.capacity) return;
		if (go->IsActiveInHierarchy() && go->GetRenderable()) {
			PerObjectUBO ubo{.model = go->GetTransform().GetWorldMatrix()};
			uint8_t		*dest =
				static_cast<uint8_t *>(mappedData) + (currentUboIndex * m_perObjectDynamicUBO.alignment);
			std::memcpy(dest, &ubo, sizeof(PerObjectUBO));
			currentUboIndex++;
		}
	};

	for (const auto &go : lowPolyGameObjects) UpdateGameObjectTransform(go);
	for (const auto &go : midPolyGameObjects) UpdateGameObjectTransform(go);
	for (const auto &go : highPolyGameObjects) UpdateGameObjectTransform(go);
#endif
}

#ifdef DP_BINDLESS_GPU
uint32_t Renderer::RenderBindless(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Bindless Render Pass");
	uint32_t drawCallsDynamic = 0;

	const VkDescriptorSet  perPassSet     = m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	const VkDescriptorSet  bindlessSet    = m_vulkanRHI.GetBindlessDescriptorSet();
	const VkPipelineLayout bindlessLayout = m_vulkanRHI.GetPipelineLayout(RHI::PipelineLayoutType::LitGraphics);

	const std::array<VkDescriptorSet, 2> globalSets = {perPassSet, bindlessSet};
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bindlessLayout, 0, 2, globalSets.data(), 0, nullptr);

	const uint64_t transformBufferAddress =
		m_vulkanRHI.GetBufferDeviceAddress(m_perObjectDynamicUBO.bufferHandles[frameIdx]);

	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perObjectDynamicUBO.bufferHandles[frameIdx]);
	if (!mappedData) return 0;
	Graphics::BindlessInstanceData *instanceArray = static_cast<Graphics::BindlessInstanceData *>(mappedData);

	struct BindlessMeshBatch {
		Graphics::Mesh                 mesh;
		bool                           isLit{true};
		std::vector<OOP::GameObject *> gameObjects;
	};

	static std::vector<BindlessMeshBatch>         batches;
	static std::unordered_map<uint64_t, uint32_t> batchLookup;

	for (auto &b : batches) {
		b.gameObjects.clear();
	}

	uint32_t totalActive = 0;

	auto CollectTier = [&](const std::vector<std::unique_ptr<OOP::GameObject>> &tierList) {
		for (const auto &go : tierList) {
			if (totalActive >= m_perObjectDynamicUBO.capacity) break;
			if (!go->IsActiveInHierarchy() || !go->GetRenderable()) continue;

			const auto &   mesh  = go->GetRenderable()->GetMesh();
			OOP::Material *mat   = go->GetRenderable()->GetMaterial();
			const uint64_t key   = (static_cast<uint64_t>(mesh.indexBufferHandle.index) << 32) |
			                      mesh.vertexBufferHandle.index;

			auto it = batchLookup.find(key);
			if (it == batchLookup.end()) {
				const uint32_t newIdx = static_cast<uint32_t>(batches.size());
				batchLookup[key]      = newIdx;
				const bool isLit      = (mat->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics);
				batches.push_back(BindlessMeshBatch{mesh, isLit, {go.get()}});
			} else {
				batches[it->second].gameObjects.push_back(go.get());
			}
			totalActive++;
		}
	};

	CollectTier(lowPolyGameObjects);
	CollectTier(midPolyGameObjects);
	CollectTier(highPolyGameObjects);

	uint32_t   currentTransformOffset = 0;
	VkPipeline currentPipeline        = VK_NULL_HANDLE;
	VkBuffer   lastIndexBuffer        = VK_NULL_HANDLE;

	auto DispatchBatch = [&](const BindlessMeshBatch &batch) {
		if (batch.gameObjects.empty()) return;

		const uint32_t batchCount = static_cast<uint32_t>(batch.gameObjects.size());

		for (uint32_t k = 0; k < batchCount; k++) {
			OOP::GameObject *go  = batch.gameObjects[k];
			OOP::Material *  mat = go->GetRenderable()->GetMaterial();

			glm::mat4 model = go->GetTransform().GetWorldMatrix();
			glm::vec4 diffCol{1.0f};
			glm::vec4 specCol{1.0f, 1.0f, 1.0f, 32.0f};
			glm::vec2 tiling{1.0f, 1.0f};
			glm::vec2 offset{0.0f, 0.0f};

			if (auto *litMat = dynamic_cast<OOP::LitMaterial *>(mat)) {
				diffCol = litMat->GetDiffuseColor();
				specCol = litMat->GetSpecularColor();
				tiling  = litMat->GetTiling();
				offset  = litMat->GetOffset();
			} else if (auto *unlitMat = dynamic_cast<OOP::UnlitMaterial *>(mat)) {
				diffCol = unlitMat->GetColor();
				tiling  = unlitMat->GetTiling();
				offset  = unlitMat->GetOffset();
			}

			instanceArray[currentTransformOffset + k] = Graphics::BindlessInstanceData{
				.modelMatrix   = model,
				.diffuseColor  = diffCol,
				.specularColor = specCol,
				.tiling        = tiling,
				.offset        = offset,
				.albedoIndex   = mat->albedoBindlessIndex,
				.normalIndex   = mat->normalBindlessIndex,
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

		Graphics::BindlessPushConstant pc{
			.instanceBufferAddress = transformBufferAddress + (currentTransformOffset * sizeof(Graphics::BindlessInstanceData)),
			.vertexBufferAddress   = m_vulkanRHI.GetBufferDeviceAddress(batch.mesh.vertexBufferHandle),
			.objectIndex           = currentTransformOffset,
			.padding               = 0u};

		vkCmdPushConstants(cmd, bindlessLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
		                   sizeof(Graphics::BindlessPushConstant), &pc);

		VkBuffer indexBuffer = m_vulkanRHI.GetBuffer(batch.mesh.indexBufferHandle);
		if (indexBuffer != lastIndexBuffer) {
			vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);
			lastIndexBuffer = indexBuffer;
		}

		vkCmdDrawIndexed(cmd, batch.mesh.indexCount, batchCount, 0, 0, 0);
		drawCallsDynamic++;

		currentTransformOffset += batchCount;
	};

	for (const auto &b : batches) {
		if (b.isLit) DispatchBatch(b);
	}
	for (const auto &b : batches) {
		if (!b.isLit) DispatchBatch(b);
	}

	return drawCallsDynamic;
}
#else
uint32_t Renderer::RenderInstanced(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Instanced Render Pass");
	uint32_t drawCallsThisFrame = 0;

	struct RenderNode {
		OOP::GameObject *obj{nullptr};
	};
	std::vector<RenderNode> renderQueue;
	renderQueue.reserve(lowPolyGameObjects.size() + midPolyGameObjects.size() + highPolyGameObjects.size());

	auto CollectRenderNodes = [&](const std::vector<std::unique_ptr<OOP::GameObject>> &tierList) {
		for (const auto &obj : tierList) {
			if (obj->IsActiveInHierarchy() && obj->GetRenderable()) {
				renderQueue.push_back(RenderNode{.obj = obj.get()});
			}
		}
	};

	CollectRenderNodes(lowPolyGameObjects);
	CollectRenderNodes(midPolyGameObjects);
	CollectRenderNodes(highPolyGameObjects);

	if (renderQueue.empty()) return 0;

	std::sort(renderQueue.begin(), renderQueue.end(), [](const RenderNode &a, const RenderNode &b) {
		const auto *matA = a.obj->GetRenderable()->GetMaterial();
		const auto *matB = b.obj->GetRenderable()->GetMaterial();
		if (matA != matB) return matA < matB;

		const auto &meshA = a.obj->GetRenderable()->GetMesh();
		const auto &meshB = b.obj->GetRenderable()->GetMesh();

		int vboCmp =
			std::memcmp(&meshA.vertexBufferHandle, &meshB.vertexBufferHandle, sizeof(meshA.vertexBufferHandle));
		if (vboCmp != 0) return vboCmp < 0;

		int iboCmp = std::memcmp(&meshA.indexBufferHandle, &meshB.indexBufferHandle, sizeof(meshA.indexBufferHandle));
		return iboCmp < 0;
	});

	void *mappedData = m_vulkanRHI.GetBufferMappedData(m_perObjectInstancedUBO.bufferHandles[frameIdx]);
	if (!mappedData) {
		DP_LOG_ERROR("Renderer: Failed to map PerObjectInstancedUBO data in DrawFrame!");
		return 0;
	}

	VkDescriptorSet perPassSet		= m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	VkPipeline		currentPipeline = VK_NULL_HANDLE;

	uint32_t		   chunkIndex = 0;
	constexpr uint32_t BATCH_SIZE = 512;

	std::vector<glm::mat4> batchTransforms;
	batchTransforms.reserve(BATCH_SIZE);

	OOP::Material *currentMaterial	  = nullptr;
	Mesh		   currentMesh {};
	bool		   hasCurrentMaterial = false;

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

		bool				isLit = (currentMaterial->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics);
		RHI::PipelineConfig objConfig{.vertexShader	  = isLit ? m_litInstancedVert : m_unlitInstancedVert,
									  .fragmentShader = currentMaterial->fragmentShader,
									  .colorFormat	  = VK_FORMAT_UNDEFINED,
									  .depthFormat	  = VK_FORMAT_UNDEFINED,
									  .layoutType	  = currentMaterial->GetPipelineLayoutType()};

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

		uint32_t		offset		 = static_cast<uint32_t>(chunkIndex * m_perObjectInstancedUBO.alignment);
		VkDescriptorSet perObjectSet = m_vulkanRHI.GetPerObjectInstancedDescriptorSet(frameIdx);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &perObjectSet, 1, &offset);

		if (currentMaterial->GetHandle().IsValid()) {
			VkDescriptorSet matSet = m_vulkanRHI.GetMaterialDescriptorSet(currentMaterial->GetHandle());
			if (matSet != VK_NULL_HANDLE) {
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 2, 1, &matSet, 0,
										nullptr);
			}
		}

		VkBuffer	 vertexBuffer = m_vulkanRHI.GetBuffer(currentMesh.vertexBufferHandle);
		VkBuffer	 indexBuffer  = m_vulkanRHI.GetBuffer(currentMesh.indexBufferHandle);
		VkDeviceSize offsets[]	  = {0};
		vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, currentMesh.indexCount, static_cast<uint32_t>(batchTransforms.size()), 0, 0, 0);
		drawCallsThisFrame++;

		batchTransforms.clear();
		chunkIndex++;
	};

	for (const auto &node : renderQueue) {
		OOP::Material *mat	= node.obj->GetRenderable()->GetMaterial();
		const Mesh	  &mesh = node.obj->GetRenderable()->GetMesh();

		mat->SyncToGPU(m_vulkanRHI);

		bool isBatchFull = (batchTransforms.size() >= BATCH_SIZE);
		bool isStateChanged =
			hasCurrentMaterial && (mat != currentMaterial || std::memcmp(&mesh.vertexBufferHandle,
																		 &currentMesh.vertexBufferHandle,
																		 sizeof(mesh.vertexBufferHandle)) != 0);

		if (isBatchFull || isStateChanged) {
			FlushBatch();
		}

		currentMaterial	   = mat;
		hasCurrentMaterial = true;
		currentMesh		   = mesh;
		batchTransforms.push_back(node.obj->GetTransform().GetWorldMatrix());
	}

	FlushBatch();
	return drawCallsThisFrame;
}

uint32_t Renderer::RenderTraditional(VkCommandBuffer cmd, const uint32_t frameIdx) {
	PROFILE_SCOPE("Traditional Render Pass");
	uint32_t drawCallsThisFrame = 0;

	VkPipeline		currentPipeline = VK_NULL_HANDLE;
	VkDescriptorSet perPassSet		= m_vulkanRHI.GetPerPassDescriptorSet(frameIdx);
	VkDescriptorSet perObjectSet	= VK_NULL_HANDLE;

	if (m_renderMode == RenderMode::kTraditionalUbo) {
		perObjectSet = m_vulkanRHI.GetPerObjectDescriptorSet(frameIdx);
	}

	struct RenderNode {
		OOP::GameObject *obj{nullptr};
		uint32_t		 uboIndex{0};
	};

	std::vector<RenderNode> renderQueue;
	renderQueue.reserve(lowPolyGameObjects.size() + midPolyGameObjects.size() + highPolyGameObjects.size());

	uint32_t currentUboIndex = 0;
	auto	 CollectNodes	  = [&](const std::vector<std::unique_ptr<OOP::GameObject>> &tierList) {
		  for (const auto &go : tierList) {
			  if (currentUboIndex < m_perObjectDynamicUBO.capacity && go->IsActiveInHierarchy() &&
				  go->GetRenderable()) {
				  renderQueue.push_back(RenderNode{.obj = go.get(), .uboIndex = currentUboIndex});
			  }
			  currentUboIndex++;
		  }
	  };

	CollectNodes(lowPolyGameObjects);
	CollectNodes(midPolyGameObjects);
	CollectNodes(highPolyGameObjects);

	std::sort(renderQueue.begin(), renderQueue.end(), [](const RenderNode &a, const RenderNode &b) {
		const auto *matA = a.obj->GetRenderable()->GetMaterial();
		const auto *matB = b.obj->GetRenderable()->GetMaterial();

		if (matA->GetPipelineLayoutType() != matB->GetPipelineLayoutType())
			return matA->GetPipelineLayoutType() < matB->GetPipelineLayoutType();

		return matA < matB;
	});

	for (const auto &node : renderQueue) {
		OOP::Material *mat	= node.obj->GetRenderable()->GetMaterial();
		const Mesh	  &mesh = node.obj->GetRenderable()->GetMesh();

		mat->SyncToGPU(m_vulkanRHI);

		bool isLit = (mat->GetPipelineLayoutType() == RHI::PipelineLayoutType::LitGraphics);

		RHI::PipelineConfig objConfig{
			.vertexShader =
				isLit ? (m_renderMode == RenderMode::kTraditionalPushConstants ? m_litPushVert : m_litVert)
					  : (m_renderMode == RenderMode::kTraditionalPushConstants ? m_unlitPushVert : m_unlitVert),
			.fragmentShader = mat->fragmentShader,
			.colorFormat	= VK_FORMAT_UNDEFINED,
			.depthFormat	= VK_FORMAT_UNDEFINED,
			.layoutType		= mat->GetPipelineLayoutType()};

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
			uint32_t offset = static_cast<uint32_t>(node.uboIndex * m_perObjectDynamicUBO.alignment);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 1, 1, &perObjectSet, 1,
									&offset);
		} else if (m_renderMode == RenderMode::kTraditionalPushConstants) {
			glm::mat4 worldMatrix = node.obj->GetTransform().GetWorldMatrix();
			vkCmdPushConstants(cmd, pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(glm::mat4), &worldMatrix);
		}

		if (mat->GetHandle().IsValid()) {
			VkDescriptorSet matSet = m_vulkanRHI.GetMaterialDescriptorSet(mat->GetHandle());
			if (matSet != VK_NULL_HANDLE) {
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 2, 1, &matSet, 0,
										nullptr);
			}
		}

		VkBuffer	 vertexBuffer = m_vulkanRHI.GetBuffer(mesh.vertexBufferHandle);
		VkBuffer	 indexBuffer  = m_vulkanRHI.GetBuffer(mesh.indexBufferHandle);
		VkDeviceSize offsets[]	  = {0};
		vkCmdBindVertexBuffers(cmd, 0, 1, &vertexBuffer, offsets);
		vkCmdBindIndexBuffer(cmd, indexBuffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
		drawCallsThisFrame++;
	}

	return drawCallsThisFrame;
}
#endif

FrameRenderStats Renderer::GetLastRenderStats() const {
	uint32_t activeObjects = 0;
	uint64_t totalIndices  = 0;
	auto	 CountHierarchy = [&](const std::vector<std::unique_ptr<OOP::GameObject>> &tierList) {
		for (const auto &go : tierList) {
			if (go->IsActiveInHierarchy() && go->GetRenderable()) {
				activeObjects++;
				totalIndices += go->GetRenderable()->GetMesh().indexCount;
			}
		}
	};
	CountHierarchy(lowPolyGameObjects);
	CountHierarchy(midPolyGameObjects);
	CountHierarchy(highPolyGameObjects);

	return FrameRenderStats{
		.drawCalls		= m_lastFrameDrawCalls,
		.activeEntities = activeObjects,
		.lowPolyCount	= static_cast<uint32_t>(lowPolyGameObjects.size()),
		.midPolyCount	= static_cast<uint32_t>(midPolyGameObjects.size()),
		.highPolyCount	= static_cast<uint32_t>(highPolyGameObjects.size()),
		.totalIndices	= totalIndices,
		.totalTriangles = totalIndices / 3};
}

void Renderer::DrawImGui() {
	if (!ImGui::GetCurrentContext()) return;

	ImGui::Begin("Scene Properties");

	// --- Rendering Statistics ---
	if (ImGui::CollapsingHeader("Rendering Stats", ImGuiTreeNodeFlags_DefaultOpen)) {
		static std::vector<float> frameTimes;
		static size_t			  frameTimeIdx = 0;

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
		size_t low1Index	  = (sortedTimes.size() >= 100) ? 1 : 0;
		float  low1PercentFps = 1.0f / (sortedTimes[low1Index] + 0.0001f);

		uint32_t activeObjects = 0;
		uint64_t totalIndices  = 0;
		uint64_t totalVertices = 0;

		auto CountHierarchy = [&](const std::vector<std::unique_ptr<OOP::GameObject>> &tierList) {
			for (const auto &go : tierList) {
				if (go->IsActiveInHierarchy() && go->GetRenderable()) {
					activeObjects++;
					totalIndices += go->GetRenderable()->GetMesh().indexCount;
					totalVertices += go->GetRenderable()->GetMesh().vertexCount;
				}
			}
		};

		CountHierarchy(lowPolyGameObjects);
		CountHierarchy(midPolyGameObjects);
		CountHierarchy(highPolyGameObjects);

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
		int			currentMode	  = 0;
		ImGui::Combo("Render Mode", &currentMode, renderModes, IM_ARRAYSIZE(renderModes));
#elif defined(DP_TRADITIONAL_GPU)
		const char *renderModes[] = {"OOP/Trad/Draw Per Obj", "OOP/Trad/Push Constants", "OOP/Trad/Instanced"};
		int			currentMode	  = static_cast<int>(m_renderMode);
		if (ImGui::Combo("Render Mode", &currentMode, renderModes, IM_ARRAYSIZE(renderModes))) {
			m_renderMode = static_cast<RenderMode>(currentMode);
		}
#endif

		ImGui::Text("Draw Calls: %u", m_lastFrameDrawCalls);
		ImGui::Text("Active Objects: %u (Low: %zu, Mid: %zu, High: %zu)", activeObjects, lowPolyGameObjects.size(),
					midPolyGameObjects.size(), highPolyGameObjects.size());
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
} // namespace DP::Graphics
#endif
