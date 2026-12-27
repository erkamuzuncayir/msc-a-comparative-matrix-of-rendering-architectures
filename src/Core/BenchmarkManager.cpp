#include "Core/BenchmarkManager.h"
#include "Core/BenchmarkConfig.h"
#include "Utilities/Profiler.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>

namespace DP::Core {

// Clears all accumulated benchmark state, scope lists, and counters.
void BenchmarkManager::Reset() {
	s_records.clear();
	s_allKnownScopes.clear();
	s_totalFramesRecorded       = 0;
	s_totalBenchmarkDurationSec = 0.0f;
	s_streamFileInitialized     = false;
	s_lastStatusMessage         = "Benchmark reset.";
}

// Records a single frame metric sample, skipping initial warmup frames.
void BenchmarkManager::RecordFrame(const FrameMetricRecord &record) {
	// Skip warmup frames to prevent shader compilation / initial pipeline stalls from skewing statistical distributions
	if (record.frameIndex < static_cast<uint64_t>(g_BenchmarkConfig.warmupFrames)) {
		return;
	}

	s_records.push_back(record);
	s_totalFramesRecorded++;
	s_totalBenchmarkDurationSec += record.frameTimeMs / 1000.0f;

	for (const auto &[scopeName, _] : record.scopeTimings) {
		s_allKnownScopes.insert(scopeName);
	}

	if (g_BenchmarkConfig.streamCsvLive) {
		StreamFrameToCSV(record);
	}
}

size_t BenchmarkManager::GetSampleCount() { return s_records.size(); }

float BenchmarkManager::GetElapsedDuration() { return s_totalBenchmarkDurationSec; }

const std::string &BenchmarkManager::GetLastStatus() { return s_lastStatusMessage; }

const std::vector<FrameMetricRecord> &BenchmarkManager::GetRecords() { return s_records; }

// Calculates statistical distributions, averages, min/max, percentiles, and standard deviations.
AggregateBenchmarkStats BenchmarkManager::CalculateAggregateStats() {
	AggregateBenchmarkStats stats{};
	stats.sampleCount      = s_records.size();
	stats.totalDurationSec = s_totalBenchmarkDurationSec;

	if (s_records.empty()) {
		return stats;
	}

	std::vector<float> frameTimes;
	std::vector<float> fpsValues;
	std::vector<float> cpuActiveTimes;
	std::vector<float> cpuWaitTimes;
	std::vector<float> gpuTimes;

	frameTimes.reserve(stats.sampleCount);
	fpsValues.reserve(stats.sampleCount);
	cpuActiveTimes.reserve(stats.sampleCount);
	cpuWaitTimes.reserve(stats.sampleCount);
	gpuTimes.reserve(stats.sampleCount);

	double totalFrametimeSum = 0.0;
	double totalFpsSum       = 0.0;
	double totalCpuActiveSum = 0.0;
	double totalCpuWaitSum   = 0.0;
	double totalGpuTimeSum   = 0.0;
	double totalGpuTimeNsSum = 0.0;
	uint64_t totalDrawCalls  = 0;
	uint64_t totalEntities   = 0;
	uint64_t totalTriangles  = 0;

	stats.minDrawCalls = UINT32_MAX;
	stats.maxDrawCalls = 0;

	std::map<std::string, double> scopeSum;

	for (const auto &r : s_records) {
		frameTimes.push_back(r.frameTimeMs);
		fpsValues.push_back(r.fps);
		cpuActiveTimes.push_back(r.cpuActiveTimeMs);
		cpuWaitTimes.push_back(r.cpuWaitTimeMs);
		gpuTimes.push_back(r.gpuTimeMs);

		totalFrametimeSum += r.frameTimeMs;
		totalFpsSum       += r.fps;
		totalCpuActiveSum += r.cpuActiveTimeMs;
		totalCpuWaitSum   += r.cpuWaitTimeMs;
		totalGpuTimeSum   += r.gpuTimeMs;
		totalGpuTimeNsSum += r.gpuTimeNs;

		totalDrawCalls += r.drawCalls;
		totalEntities  += r.activeEntities;
		totalTriangles += r.totalTriangles;

		stats.minDrawCalls = std::min(stats.minDrawCalls, r.drawCalls);
		stats.maxDrawCalls = std::max(stats.maxDrawCalls, r.drawCalls);

		for (const auto &[scopeName, duration] : r.scopeTimings) {
			scopeSum[scopeName] += duration;
		}
	}

	stats.avgFrametimeMs   = static_cast<float>(totalFrametimeSum / stats.sampleCount);
	stats.avgFps           = (totalFrametimeSum > 0.0) ? static_cast<float>(stats.sampleCount * 1000.0 / totalFrametimeSum) : 0.0f;
	stats.avgCpuActiveMs   = static_cast<float>(totalCpuActiveSum / stats.sampleCount);
	stats.avgCpuWaitMs     = static_cast<float>(totalCpuWaitSum / stats.sampleCount);
	stats.avgGpuTimeMs     = static_cast<float>(totalGpuTimeSum / stats.sampleCount);
	stats.avgGpuTimeNs     = totalGpuTimeNsSum / stats.sampleCount;
	stats.avgDrawCalls     = static_cast<float>(totalDrawCalls) / stats.sampleCount;
	stats.avgActiveEntities = static_cast<uint32_t>(totalEntities / stats.sampleCount);
	stats.avgTriangles     = totalTriangles / stats.sampleCount;

	// Scope Profiler Breakdown Averages
	for (const auto &[name, sum] : scopeSum) {
		stats.avgScopeTimesMs[name] = sum / stats.sampleCount;
	}

	// Computes min, max, and optional standard deviation
	auto ComputeStats = [](const std::vector<float> &values, float avg, float &minVal, float &maxVal, float *stdDev = nullptr) {
		if (values.empty()) return;
		minVal = *std::min_element(values.begin(), values.end());
		maxVal = *std::max_element(values.begin(), values.end());
		if (stdDev) {
			double sumSqDiff = 0.0;
			for (float v : values) {
				sumSqDiff += (v - avg) * (v - avg);
			}
			*stdDev = static_cast<float>(std::sqrt(sumSqDiff / values.size()));
		}
	};

	ComputeStats(frameTimes, stats.avgFrametimeMs, stats.minFrametimeMs, stats.maxFrametimeMs, &stats.stdDevFrametimeMs);
	ComputeStats(fpsValues, stats.avgFps, stats.minFps, stats.maxFps);
	ComputeStats(cpuActiveTimes, stats.avgCpuActiveMs, stats.minCpuActiveMs, stats.maxCpuActiveMs, &stats.stdDevCpuActiveMs);
	ComputeStats(gpuTimes, stats.avgGpuTimeMs, stats.minGpuTimeMs, stats.maxGpuTimeMs, &stats.stdDevGpuTimeMs);
	ComputeStats(cpuWaitTimes, stats.avgCpuWaitMs, stats.minCpuWaitMs, stats.maxCpuWaitMs);

	// 1% Low and 0.1% Low calculations (99th and 99.9th percentile frame times)
	std::vector<float> sortedFrameTimes = frameTimes;
	std::sort(sortedFrameTimes.begin(), sortedFrameTimes.end());

	if (!sortedFrameTimes.empty()) {
		size_t idx99  = static_cast<size_t>(std::ceil(sortedFrameTimes.size() * 0.99)) - 1;
		size_t idx999 = static_cast<size_t>(std::ceil(sortedFrameTimes.size() * 0.999)) - 1;
		idx99         = std::clamp(idx99, size_t{0}, sortedFrameTimes.size() - 1);
		idx999        = std::clamp(idx999, size_t{0}, sortedFrameTimes.size() - 1);

		float ft99  = sortedFrameTimes[idx99];
		float ft999 = sortedFrameTimes[idx999];

		stats.low1Fps  = (ft99 > 0.0001f) ? (1000.0f / ft99) : 0.0f;
		stats.low01Fps = (ft999 > 0.0001f) ? (1000.0f / ft999) : 0.0f;
	}

	return stats;
}

const char *BenchmarkManager::GetPresetName(ScenePreset preset) {
	switch (preset) {
		case ScenePreset::kMixedAAA: return "Mixed AAA World";
		case ScenePreset::kExtremeCpuStress: return "Extreme CPU Stress";
		case ScenePreset::kGpuGeometryBound: return "GPU Geometry Bound";
		case ScenePreset::kDynamicChurnMutation: return "Dynamic Churn & Mutation";
		default: return "Custom";
	}
}

// Formats and prints complete performance summary report to standard output.
void BenchmarkManager::PrintConsoleSummary() {
	auto stats = CalculateAggregateStats();

	std::cout << "\n================================================================================\n";
	std::cout << "                          DISSERTATION BENCHMARK RESULTS                        \n";
	std::cout << "================================================================================\n";
	std::cout << "Preset              : " << GetPresetName(g_BenchmarkConfig.preset) << "\n";
	std::cout << "Duration            : " << stats.totalDurationSec << " s (" << stats.sampleCount << " frames)\n";
	std::cout << "Target Entities     : Low: " << g_BenchmarkConfig.targetLowPolyCount
		<< ", Mid: " << g_BenchmarkConfig.targetMidPolyCount
		<< ", High: " << g_BenchmarkConfig.targetHighPolyCount
		<< " (Total: " << g_BenchmarkConfig.GetTotalTargetCount() << ")\n";
	std::cout << "--------------------------------------------------------------------------------\n";
	std::cout << "Framerate (FPS)     : Avg: " << stats.avgFps
		<< " | 1% Low: " << stats.low1Fps
		<< " | 0.1% Low: " << stats.low01Fps
		<< " | Min: " << stats.minFps
		<< " | Max: " << stats.maxFps << "\n";
	std::cout << "Frame Time (ms)     : Avg: " << stats.avgFrametimeMs
		<< " | Min: " << stats.minFrametimeMs
		<< " | Max: " << stats.maxFrametimeMs
		<< " | StdDev: " << stats.stdDevFrametimeMs << "\n";
	std::cout << "CPU Active (ms)     : Avg: " << stats.avgCpuActiveMs
		<< " | Min: " << stats.minCpuActiveMs
		<< " | Max: " << stats.maxCpuActiveMs
		<< " | StdDev: " << stats.stdDevCpuActiveMs << "\n";
	std::cout << "CPU Wait/Sync (ms)  : Avg: " << stats.avgCpuWaitMs
		<< " | Min: " << stats.minCpuWaitMs
		<< " | Max: " << stats.maxCpuWaitMs << "\n";
	std::cout << "GPU Render (ms)     : Avg: " << stats.avgGpuTimeMs
		<< " | Min: " << stats.minGpuTimeMs
		<< " | Max: " << stats.maxGpuTimeMs
		<< " | StdDev: " << stats.stdDevGpuTimeMs << "\n";
	std::cout << "Draw Calls          : Avg: " << stats.avgDrawCalls
		<< " | Min: " << stats.minDrawCalls
		<< " | Max: " << stats.maxDrawCalls << "\n";
	std::cout << "Avg Triangles       : " << stats.avgTriangles << "\n";

	if (!stats.avgScopeTimesMs.empty()) {
		std::cout << "--------------------------------------------------------------------------------\n";
		std::cout << "Scoped CPU Profiler Breakdown (Averages):\n";
		std::vector<std::pair<std::string, double>> sortedScopes(stats.avgScopeTimesMs.begin(), stats.avgScopeTimesMs.end());
		std::sort(sortedScopes.begin(), sortedScopes.end(), [](const auto &a, const auto &b) {
			return a.second > b.second;
		});
		for (const auto &[name, dur] : sortedScopes) {
			std::cout << "  - " << name << ": " << dur << " ms\n";
		}
	}
	std::cout << "================================================================================\n\n";
}

// Appends an aggregated benchmark summary row to the target CSV file.
bool BenchmarkManager::ExportSummaryCSV(const std::string &customPath) {
	std::string path = customPath.empty() ? g_BenchmarkConfig.csvOutputPath : customPath;
	if (path.empty()) {
		path = "benchmark_summary.csv";
	}

	bool          fileExists = std::filesystem::exists(path);
	std::ofstream csv(path, std::ios::app);
	if (!csv.is_open()) {
		s_lastStatusMessage = "Error: Failed to open CSV file " + path;
		return false;
	}

	auto stats = CalculateAggregateStats();

	if (!fileExists || std::filesystem::file_size(path) == 0) {
		csv << "Timestamp,Architecture,Pipeline,PresetID,PresetName,"
			<< "TargetLowPoly,TargetMidPoly,TargetHighPoly,TotalEntities,"
			<< "EnableChurn,LowChurnRate,MidChurnRate,HighChurnRate,"
			<< "EnableMutation,LowMutationRate,MidMutationRate,HighMutationRate,"
			<< "Seed,SceneBounds,SampleCount,WarmupFrames,DurationSec,"
			<< "AvgFPS,Low1FPS,Low01FPS,MinFPS,MaxFPS,"
			<< "AvgFrametimeMs,MinFrametimeMs,MaxFrametimeMs,StdDevFrametimeMs,"
			<< "AvgCpuActiveMs,MinCpuActiveMs,MaxCpuActiveMs,StdDevCpuActiveMs,"
			<< "AvgCpuWaitMs,MinCpuWaitMs,MaxCpuWaitMs,"
			<< "AvgGpuTimeMs,MinGpuTimeMs,MaxGpuTimeMs,StdDevGpuTimeMs,AvgGpuTimeNs,"
			<< "AvgDrawCalls,MinDrawCalls,MaxDrawCalls,AvgActiveEntities,AvgTriangles";

		for (const auto &scopeName : s_allKnownScopes) {
			csv << "," << SanitizeCsvHeader(scopeName);
		}
		csv << "\n";
	}

	std::time_t now = std::time(nullptr);
	char        timeStr[64];
	std::strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", std::localtime(&now));

#ifdef DP_DOP_CPU
	std::string archShort = "DOP";
#elif defined(DP_OOP_CPU)
	std::string archShort = "OOP";
#else
	std::string archShort = "Unknown";
#endif

#ifdef DP_BINDLESS_GPU
	std::string pipeShort = "Bindless";
#elif defined(DP_TRADITIONAL_GPU)
	std::string pipeShort = "Traditional";
#else
	std::string pipeShort = "Unknown";
#endif

	csv << timeStr << ","
		<< archShort << ","
		<< pipeShort << ","
		<< static_cast<int>(g_BenchmarkConfig.preset) << ","
		<< GetPresetName(g_BenchmarkConfig.preset) << ","
		<< g_BenchmarkConfig.targetLowPolyCount << ","
		<< g_BenchmarkConfig.targetMidPolyCount << ","
		<< g_BenchmarkConfig.targetHighPolyCount << ","
		<< g_BenchmarkConfig.GetTotalTargetCount() << ","
		<< (g_BenchmarkConfig.enableDynamicEntityChurn ? 1 : 0) << ","
		<< g_BenchmarkConfig.lowPolyChurnRate << ","
		<< g_BenchmarkConfig.midPolyChurnRate << ","
		<< g_BenchmarkConfig.highPolyChurnRate << ","
		<< (g_BenchmarkConfig.enableDynamicMaterialMutation ? 1 : 0) << ","
		<< g_BenchmarkConfig.lowPolyMutationRate << ","
		<< g_BenchmarkConfig.midPolyMutationRate << ","
		<< g_BenchmarkConfig.highPolyMutationRate << ","
		<< g_BenchmarkConfig.rngSeed << ","
		<< g_BenchmarkConfig.sceneBounds << ","
		<< stats.sampleCount << ","
		<< g_BenchmarkConfig.warmupFrames << ","
		<< std::fixed << std::setprecision(2) << stats.totalDurationSec << ","
		<< std::fixed << std::setprecision(2) << stats.avgFps << ","
		<< stats.low1Fps << ","
		<< stats.low01Fps << ","
		<< stats.minFps << ","
		<< stats.maxFps << ","
		<< std::setprecision(4) << stats.avgFrametimeMs << ","
		<< stats.minFrametimeMs << ","
		<< stats.maxFrametimeMs << ","
		<< stats.stdDevFrametimeMs << ","
		<< stats.avgCpuActiveMs << ","
		<< stats.minCpuActiveMs << ","
		<< stats.maxCpuActiveMs << ","
		<< stats.stdDevCpuActiveMs << ","
		<< stats.avgCpuWaitMs << ","
		<< stats.minCpuWaitMs << ","
		<< stats.maxCpuWaitMs << ","
		<< stats.avgGpuTimeMs << ","
		<< stats.minGpuTimeMs << ","
		<< stats.maxGpuTimeMs << ","
		<< stats.stdDevGpuTimeMs << ","
		<< stats.avgGpuTimeNs << ","
		<< std::setprecision(2) << stats.avgDrawCalls << ","
		<< stats.minDrawCalls << ","
		<< stats.maxDrawCalls << ","
		<< stats.avgActiveEntities << ","
		<< stats.avgTriangles;

	for (const auto &scopeName : s_allKnownScopes) {
		auto   it  = stats.avgScopeTimesMs.find(scopeName);
		double val = (it != stats.avgScopeTimesMs.end()) ? it->second : 0.0;
		csv << "," << std::setprecision(4) << val;
	}
	csv << "\n";
	csv.close();

	s_lastStatusMessage = "Summary appended to: " + path;
	std::cout << "[Benchmark] " << s_lastStatusMessage << "\n";
	return true;
}

// Exports full time-series frame-by-frame metric records to CSV.
bool BenchmarkManager::ExportPerFrameCSV(const std::string &customPath) {
	std::string path = customPath.empty() ? g_BenchmarkConfig.frameTimesOutputPath : customPath;
	if (path.empty()) {
		path = "benchmark_frametimes.csv";
	}

	std::ofstream ftFile(path);
	if (!ftFile.is_open()) {
		s_lastStatusMessage = "Error: Failed to open per-frame CSV " + path;
		return false;
	}

	// Header
	ftFile << "FrameIndex,FrameTimeMs,FPS,CpuActiveMs,CpuWaitMs,GpuTimeMs,GpuTimeNs,DrawCalls,ActiveEntities,LowPoly,MidPoly,HighPoly,TotalIndices,TotalTriangles";
	for (const auto &scopeName : s_allKnownScopes) {
		ftFile << "," << SanitizeCsvHeader(scopeName);
	}
	ftFile << "\n";

	// Data rows
	for (const auto &r : s_records) {
		ftFile << r.frameIndex << ","
			<< std::fixed << std::setprecision(4) << r.frameTimeMs << ","
			<< std::setprecision(2) << r.fps << ","
			<< std::setprecision(4) << r.cpuActiveTimeMs << ","
			<< r.cpuWaitTimeMs << ","
			<< r.gpuTimeMs << ","
			<< r.gpuTimeNs << ","
			<< r.drawCalls << ","
			<< r.activeEntities << ","
			<< r.lowPolyCount << ","
			<< r.midPolyCount << ","
			<< r.highPolyCount << ","
			<< r.totalIndices << ","
			<< r.totalTriangles;

		for (const auto &scopeName : s_allKnownScopes) {
			auto   it  = r.scopeTimings.find(scopeName);
			double val = (it != r.scopeTimings.end()) ? it->second : 0.0;
			ftFile << "," << std::setprecision(4) << val;
		}
		ftFile << "\n";
	}

	ftFile.close();
	s_lastStatusMessage = "Per-frame metrics exported to: " + path;
	std::cout << "[Benchmark] " << s_lastStatusMessage << "\n";
	return true;
}

// Coordinates console output printing and configured automated CSV exports.
void BenchmarkManager::ProcessAndExport() {
	PrintConsoleSummary();

	if (g_BenchmarkConfig.autoExportCsv || !g_BenchmarkConfig.csvOutputPath.empty()) {
		ExportSummaryCSV();
	}
	if (g_BenchmarkConfig.autoExportCsv || !g_BenchmarkConfig.frameTimesOutputPath.empty()) {
		ExportPerFrameCSV();
	}
}

// Replaces whitespace and commas with underscores for CSV header compatibility.
std::string BenchmarkManager::SanitizeCsvHeader(const std::string &raw) {
	std::string sanitized = raw;
	std::replace(sanitized.begin(), sanitized.end(), ' ', '_');
	std::replace(sanitized.begin(), sanitized.end(), ',', '_');
	return sanitized;
}

// Streams an individual frame metric record directly to disk.
void BenchmarkManager::StreamFrameToCSV(const FrameMetricRecord &r) {
	std::string path = g_BenchmarkConfig.frameTimesOutputPath;
	if (path.empty()) path = "benchmark_frametimes_live.csv";

	std::ofstream liveFile(path, std::ios::app);
	if (!liveFile.is_open()) return;

	if (!s_streamFileInitialized || std::filesystem::file_size(path) == 0) {
		liveFile <<
			"FrameIndex,FrameTimeMs,FPS,CpuActiveMs,CpuWaitMs,GpuTimeMs,GpuTimeNs,DrawCalls,ActiveEntities,LowPoly,MidPoly,HighPoly,TotalIndices,TotalTriangles\n";
		s_streamFileInitialized = true;
	}

	liveFile << r.frameIndex << ","
		<< std::fixed << std::setprecision(4) << r.frameTimeMs << ","
		<< std::setprecision(2) << r.fps << ","
		<< std::setprecision(4) << r.cpuActiveTimeMs << ","
		<< r.cpuWaitTimeMs << ","
		<< r.gpuTimeMs << ","
		<< r.gpuTimeNs << ","
		<< r.drawCalls << ","
		<< r.activeEntities << ","
		<< r.lowPolyCount << ","
		<< r.midPolyCount << ","
		<< r.highPolyCount << ","
		<< r.totalIndices << ","
		<< r.totalTriangles << "\n";

	liveFile.close();
}

} // namespace DP::Core
