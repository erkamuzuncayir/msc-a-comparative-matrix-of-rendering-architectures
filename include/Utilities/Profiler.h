#pragma once

#include <algorithm>
#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

namespace DP::Utilities {

/// @brief Performance metrics recorded for a distinct profiling scope within a frame.
struct ScopeMetric {
	std::string name;
	double		durationMs {0.0};
	double		smoothedMs {0.0};
	float		percentage {0.0f};
};

/// @brief Consolidated profiling snapshot for the most recent completed frame.
struct FrameProfileStats {
	double					 totalCpuTimeMs {0.0};
	std::vector<ScopeMetric> scopes;
};

/// @brief Global static profiler managing per-frame CPU scope instrumentation and EMA smoothing.
class Profiler {
public:
	/// @brief Toggles profiling capture. Clears cached metrics when disabled.
	static void SetEnabled(bool enabled) {
		s_enabled = enabled;
		if (!enabled) {
			s_currentFrameSamples.clear();
			s_smoothedHistory.clear();
			s_lastFrameStats = {};
		}
	}

	[[nodiscard]] static bool IsEnabled() { return s_enabled; }

	/// @brief Marks the start of a frame, clearing previous sample accumulators.
	static void BeginFrame() {
		if (!s_enabled) return;
		s_currentFrameSamples.clear();
		s_frameStartTime = std::chrono::high_resolution_clock::now();
	}

	/// @brief Accumulates elapsed duration for a named scope within the current frame.
	static void RecordSample(const char *name, double durationMs) {
		if (!s_enabled) return;
		s_currentFrameSamples[name] += durationMs;
	}

	/// @brief Finalizes frame metrics, calculates percentages, and updates EMA history.
	static void EndFrame() {
		if (!s_enabled) return;

		auto   frameEndTime = std::chrono::high_resolution_clock::now();
		double frameTotalMs = std::chrono::duration<double, std::milli>(frameEndTime - s_frameStartTime).count();

		s_lastFrameStats.totalCpuTimeMs = frameTotalMs;
		s_lastFrameStats.scopes.clear();

		// Accumulate and smooth stats
		// 5% new sample weight provides responsive yet stable telemetry for ImGui overlays
		constexpr double kSmoothingFactor = 0.05;

		for (const auto &[name, durationMs] : s_currentFrameSamples) {
			double &smoothed = s_smoothedHistory[name];
			if (smoothed <= 0.0) {
				smoothed = durationMs;
			} else {
				smoothed = (smoothed * (1.0 - kSmoothingFactor)) + (durationMs * kSmoothingFactor);
			}

			float percent = (frameTotalMs > 0.0001) ? static_cast<float>((durationMs / frameTotalMs) * 100.0) : 0.0f;

			s_lastFrameStats.scopes.push_back(
				ScopeMetric {.name = name, .durationMs = durationMs, .smoothedMs = smoothed, .percentage = percent}
			);
		}

		// Sort scopes by duration descending
		std::sort(
			s_lastFrameStats.scopes.begin(), s_lastFrameStats.scopes.end(),
			[](const ScopeMetric &a, const ScopeMetric &b) { return a.durationMs > b.durationMs; }
		);
	}

	[[nodiscard]] static const FrameProfileStats &GetLastFrameStats() { return s_lastFrameStats; }

	[[nodiscard]] static double GetSmoothedScopeTime(const std::string &name) {
		auto it = s_smoothedHistory.find(name);
		return (it != s_smoothedHistory.end()) ? it->second : 0.0;
	}

private:
	inline static bool											 s_enabled {false};
	inline static std::chrono::high_resolution_clock::time_point s_frameStartTime {};
	inline static std::unordered_map<std::string, double>		 s_currentFrameSamples {};
	inline static std::unordered_map<std::string, double>		 s_smoothedHistory {};
	inline static FrameProfileStats								 s_lastFrameStats {};
};

/// @brief Scoped timer measuring the elapsed execution duration of a code block.
class ScopedCpuTimer {
public:
	/// @brief Starts the timer on construction if profiling is globally enabled.
	explicit ScopedCpuTimer(const char *name) : m_name(name) {
		if (Profiler::IsEnabled()) {
			m_startTime = std::chrono::high_resolution_clock::now();
			m_active	= true;
		}
	}

	/// @brief Stops the timer on destruction and records duration to the Profiler.
	~ScopedCpuTimer() {
		if (m_active) {
			auto   endTime	  = std::chrono::high_resolution_clock::now();
			double durationMs = std::chrono::duration<double, std::milli>(endTime - m_startTime).count();
			Profiler::RecordSample(m_name, durationMs);
		}
	}

	ScopedCpuTimer(const ScopedCpuTimer &)			  = delete;
	ScopedCpuTimer &operator=(const ScopedCpuTimer &) = delete;

private:
	const char									  *m_name;
	std::chrono::high_resolution_clock::time_point m_startTime {};
	bool										   m_active {false};
};

} // namespace DP::Utilities

// Convenience Profiling Macros
#define DP_PROFILE_SCOPE_STR_CONCAT_INNER(a, b) a##b
#define DP_PROFILE_SCOPE_STR_CONCAT(a, b)		DP_PROFILE_SCOPE_STR_CONCAT_INNER(a, b)
#define DP_PROFILE_SCOPE(name)                                                                                         \
	::DP::Utilities::ScopedCpuTimer DP_PROFILE_SCOPE_STR_CONCAT(__scoped_cpu_timer_, __LINE__)(name)
#define PROFILE_SCOPE(name)	  DP_PROFILE_SCOPE(name)
#define DP_PROFILE_FUNCTION() DP_PROFILE_SCOPE(__FUNCTION__)
