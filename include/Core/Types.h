#pragma once

#include <cstdint>

namespace DP::Core {
/// @brief Application window and runtime startup settings.
struct ApplicationConfig {
	const char *name {"Dissertation Project"}; ///< Window title string.
	uint32_t	initialWidth  = 1920;          ///< Initial framebuffer width in pixels.
	uint32_t	initialHeight = 1080;          ///< Initial framebuffer height in pixels.
};

/// @brief Benchmark scene presets defining object distributions and stress profiles.
enum class ScenePreset : int {
	/// @brief Realistic game workload: 80% Low-Poly, 15% Mid-Poly, 5% High-Poly.
	kMixedAAA			  = 0,

	/// @brief Cache & batch stress workload: 100% Low-Poly objects.
	kExtremeCpuStress	  = 1,

	/// @brief Rasterizer and triangle bottleneck workload: 50% Mid-Poly, 50% High-Poly.
	kGpuGeometryBound	  = 2,

	/// @brief Dynamic lifecycle stress workload: Identical object distribution to Mixed AAA (80% Low-Poly, 15% Mid-Poly, 5% High-Poly) with heavy runtime entity churn and material mutation enabled.
	kDynamicChurnMutation = 3
};
} // namespace DP::Core
