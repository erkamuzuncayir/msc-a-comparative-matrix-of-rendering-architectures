#pragma once

#include "Common/Random.h"
#include "Core/Types.h"

#include <cstdint>
#include <string>

namespace DP::Core {

/// @brief Global configuration holding benchmark parameters, entity distributions,
///        workload mutation rates, and output export settings.
struct BenchmarkConfig {
	ScenePreset preset {ScenePreset::kMixedAAA};
	uint32_t	rngSeed {1337};

	int targetLowPolyCount {800};
	int targetMidPolyCount {150};
	int targetHighPolyCount {50};

	bool  enableDynamicEntityChurn {false};
	float lowPolyChurnRate {1.0f};	// % per frame
	float midPolyChurnRate {1.0f};	// % per frame
	float highPolyChurnRate {1.0f}; // % per frame

	bool  enableDynamicMaterialMutation {false};
	float lowPolyMutationRate {2.0f};  // % per frame
	float midPolyMutationRate {2.0f};  // % per frame
	float highPolyMutationRate {2.0f}; // % per frame

	float sceneBounds {200.0F};
	float gridSpacing {.5F};

	// Automated Benchmark Execution Options
	float		benchmarkDuration {0.0f}; // In seconds (0 = disabled/infinite)
	uint32_t	benchmarkFrames {0};	  // In frame count (0 = disabled/infinite)
	float		warmupDuration {2.0f};	  // Warmup duration in seconds (default: 2.0s)
	uint32_t	warmupFrames {0};		  // Warmup frames (0 = use warmupDuration)
	std::string csvOutputPath {};		  // Path to append/write CSV summary row
	std::string frameTimesOutputPath {};  // Path to export raw frame times (ms)
	bool		autoExportCsv {false};	  // Automatically export summary and per-frame CSVs on completion
	bool		streamCsvLive {false};	  // Stream per-frame metrics live to disk
	int			initialRenderMode {-1};	  // -1 = default, 0 = UBO, 1 = Push, 2 = Instanced
	bool		fullscreen {false};
	uint32_t	windowWidth {1920};
	uint32_t	windowHeight {1080};
	bool		enableUI {true};		  // Whether to render ImGui UI overlay

	/// @brief Computes total target entity count across all three visual tiers.
	[[nodiscard]] int GetTotalTargetCount() const {
		return targetLowPolyCount + targetMidPolyCount + targetHighPolyCount;
	}

	/// @brief Calculates entity count to process using stochastic rounding for fractional rates.
	/// @param currentActiveCount Current number of active entities in the target tier.
	/// @param ratePercent Rate expressed as a percentage (e.g. 1.0f = 1%).
	/// @return Integer count of entities to churn or mutate this frame.
	[[nodiscard]] static size_t CalculateCountFromRate(size_t currentActiveCount, float ratePercent) {
		if (currentActiveCount == 0 || ratePercent <= 0.0f) return 0;
		float  countFloat = static_cast<float>(currentActiveCount) * (ratePercent / 100.0f);
		size_t base		  = static_cast<size_t>(countFloat);
		float  remainder  = countFloat - static_cast<float>(base);
		if (remainder > 0.0f && Common::Random::RandomFloat(0.0f, 1.0f) < remainder) {
			base += 1;
		}
		return base;
	}

	/// @brief Applies standard workload parameters matching the selected benchmark preset.
	/// @param newPreset Target scene preset to configure.
	void ApplyPreset(const ScenePreset newPreset) {
		preset = newPreset;
		switch (newPreset) {
			case ScenePreset::kMixedAAA:
				targetLowPolyCount			  = 800;
				targetMidPolyCount			  = 150;
				targetHighPolyCount			  = 50;
				enableDynamicEntityChurn	  = false;
				lowPolyChurnRate			  = 1.0f;
				midPolyChurnRate			  = 1.0f;
				highPolyChurnRate			  = 1.0f;
				enableDynamicMaterialMutation = false;
				lowPolyMutationRate			  = 2.0f;
				midPolyMutationRate			  = 2.0f;
				highPolyMutationRate		  = 2.0f;
				break;
			case ScenePreset::kExtremeCpuStress:
				targetLowPolyCount			  = 100000;
				targetMidPolyCount			  = 0;
				targetHighPolyCount			  = 0;
				enableDynamicEntityChurn	  = false;
				lowPolyChurnRate			  = 1.0f;
				midPolyChurnRate			  = 0.0f;
				highPolyChurnRate			  = 0.0f;
				enableDynamicMaterialMutation = false;
				lowPolyMutationRate			  = 2.0f;
				midPolyMutationRate			  = 0.0f;
				highPolyMutationRate		  = 0.0f;
				break;
			case ScenePreset::kGpuGeometryBound:
				targetLowPolyCount			  = 0;
				targetMidPolyCount			  = 500;
				targetHighPolyCount			  = 500;
				enableDynamicEntityChurn	  = false;
				lowPolyChurnRate			  = 0.0f;
				midPolyChurnRate			  = 1.0f;
				highPolyChurnRate			  = 1.0f;
				enableDynamicMaterialMutation = false;
				lowPolyMutationRate			  = 0.0f;
				midPolyMutationRate			  = 2.0f;
				highPolyMutationRate		  = 2.0f;
				break;
			case ScenePreset::kDynamicChurnMutation:
				targetLowPolyCount			  = 800;
				targetMidPolyCount			  = 150;
				targetHighPolyCount			  = 50;
				enableDynamicEntityChurn	  = true;
				lowPolyChurnRate			  = 2.0f;
				midPolyChurnRate			  = 2.0f;
				highPolyChurnRate			  = 2.0f;
				enableDynamicMaterialMutation = true;
				lowPolyMutationRate			  = 2.0f;
				midPolyMutationRate			  = 2.0f;
				highPolyMutationRate		  = 2.0f;
				break;
		}
	}
};

/// @brief Global benchmark configuration instance accessed across modules.
inline BenchmarkConfig g_BenchmarkConfig;

} // namespace DP::Core
