#pragma once

#include "BenchmarkConfig.h"

#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace DP::Core {
/// @brief Per-frame performance metric snapshot captured during benchmark runs.
struct FrameMetricRecord {
	uint64_t								frameIndex {0};
	float									frameTimeMs {0.0f};
	float									fps {0.0f};
	float									cpuActiveTimeMs {0.0f};
	float									cpuWaitTimeMs {0.0f};
	float									gpuTimeMs {0.0f};
	double									gpuTimeNs {0.0};
	uint32_t								drawCalls {0};
	uint32_t								activeEntities {0};
	uint32_t								lowPolyCount {0};
	uint32_t								midPolyCount {0};
	uint32_t								highPolyCount {0};
	uint64_t								totalIndices {0};
	uint64_t								totalTriangles {0};
	std::unordered_map<std::string, double> scopeTimings {};
};

/// @brief Aggregated statistical summary calculated over recorded benchmark frames.
struct AggregateBenchmarkStats {
	size_t sampleCount {0};
	float  totalDurationSec {0.0f};

	// Frame time & FPS
	float avgFps {0.0f};
	float low1Fps {0.0f};
	float low01Fps {0.0f};
	float minFps {0.0f};
	float maxFps {0.0f};
	float avgFrametimeMs {0.0f};
	float minFrametimeMs {0.0f};
	float maxFrametimeMs {0.0f};
	float stdDevFrametimeMs {0.0f};

	// CPU Active time
	float avgCpuActiveMs {0.0f};
	float minCpuActiveMs {0.0f};
	float maxCpuActiveMs {0.0f};
	float stdDevCpuActiveMs {0.0f};

	// CPU Wait / Sync time
	float avgCpuWaitMs {0.0f};
	float minCpuWaitMs {0.0f};
	float maxCpuWaitMs {0.0f};

	// GPU Render time
	float  avgGpuTimeMs {0.0f};
	float  minGpuTimeMs {0.0f};
	float  maxGpuTimeMs {0.0f};
	float  stdDevGpuTimeMs {0.0f};
	double avgGpuTimeNs {0.0};

	// Draw calls & scene complexity
	float	 avgDrawCalls {0.0f};
	uint32_t minDrawCalls {0};
	uint32_t maxDrawCalls {0};
	uint32_t avgActiveEntities {0};
	uint64_t avgTriangles {0};

	// Scope Profiler averages (ms)
	std::map<std::string, double> avgScopeTimesMs {};
};

/// @brief Static manager collecting frame metrics, computing summary statistics, and exporting CSV reports.
class BenchmarkManager {
public:
	BenchmarkManager() = delete;

	/// @brief Clears all accumulated frame records, scope lists, and timing state.
	static void Reset();

	/// @brief Records a single frame's metric snapshot and optionally streams it to disk.
	/// @param record Complete metric data for the completed frame.
	static void RecordFrame(const FrameMetricRecord &record);

	/// @brief Returns the total number of frame samples recorded so far.
	[[nodiscard]] static size_t								   GetSampleCount();

	/// @brief Returns the total elapsed benchmark duration in seconds.
	[[nodiscard]] static float								   GetElapsedDuration();

	/// @brief Returns the last status message describing benchmark execution state.
	[[nodiscard]] static const std::string					  &GetLastStatus();

	/// @brief Returns an immutable reference to all stored per-frame records.
	[[nodiscard]] static const std::vector<FrameMetricRecord> &GetRecords();

	/// @brief Computes summary statistics including averages, percentiles (1% / 0.1% low), and standard deviations.
	static AggregateBenchmarkStats CalculateAggregateStats();

	/// @brief Formats and prints an aggregated benchmark report to standard output.
	static void					   PrintConsoleSummary();

	/// @brief Appends or writes a summary row of aggregate stats to a CSV file.
	/// @param customPath Optional explicit destination file path.
	/// @return True if file was successfully written; false on I/O failure.
	static bool					   ExportSummaryCSV(const std::string &customPath = "");

	/// @brief Exports raw per-frame timeseries data to a CSV file.
	/// @param customPath Optional explicit destination file path.
	/// @return True if file was successfully written; false on I/O failure.
	static bool					   ExportPerFrameCSV(const std::string &customPath = "");

	/// @brief Calculates statistics, prints console summary, and triggers configured CSV file exports.
	static void					   ProcessAndExport();

private:
	static std::string SanitizeCsvHeader(const std::string &raw);
	static const char *GetPresetName(ScenePreset preset);
	static void		   StreamFrameToCSV(const FrameMetricRecord &r);

	inline static std::vector<FrameMetricRecord> s_records {};
	inline static std::set<std::string>			 s_allKnownScopes {};
	inline static size_t						 s_totalFramesRecorded {0};
	inline static float							 s_totalBenchmarkDurationSec {0.0f};
	inline static std::string					 s_lastStatusMessage {"Idle"};
	inline static bool							 s_streamFileInitialized {false};
	inline static std::string					 s_streamFilePath {};
};
} // namespace DP::Core
