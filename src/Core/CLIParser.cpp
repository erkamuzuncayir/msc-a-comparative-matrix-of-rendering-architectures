#include "Core/CLIParser.h"

#include "Utilities/Profiler.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace DP::Core {
// Prints command-line usage manual to standard output.
void CLIParser::PrintUsage(const char *executablePath) {
	std::string execName = executablePath ? executablePath : "DissertationProject";
	if (const size_t lastSlash = execName.find_last_of("/\\"); lastSlash != std::string::npos) {
		execName = execName.substr(lastSlash + 1);
	}

	std::cout << "\n================================================================================\n";
	std::cout << " Dissertation Benchmark CLI - Data-Oriented vs Object-Oriented Rendering Study\n";
	std::cout << "================================================================================\n\n";
	std::cout << "USAGE:\n";
	std::cout << "  " << execName << " [OPTIONS]\n\n";

	std::cout << "BENCHMARK SCENARIO PRESETS:\n";
	std::cout << "  --preset <name|id>, -p <name|id>       Apply benchmark scenario preset:\n";
	std::cout << "                                           mixed_aaa | 0  (80% Low, 15% Mid, 5% High)\n";
	std::cout << "                                           cpu_stress | 1 (100% Low-Poly CPU bound)\n";
	std::cout << "                                           gpu_bound | 2  (50% Mid, 50% High GPU bound)\n";
	std::cout << "                                           dynamic | 3    (Dynamic churn & mutation)\n\n";

	std::cout << "ENTITY POPULATION CONTROLS (PER TIER):\n";
	std::cout << "  --low-poly <count>, --low, -l <count>   Target Low-Poly entity count (default: 800)\n";
	std::cout << "  --mid-poly <count>, --mid, -m <count>   Target Mid-Poly entity count (default: 150)\n";
	std::cout << "  --high-poly <count>, --high, -h <count> Target High-Poly entity count (default: 50)\n";
	std::cout << "  --total <count>, --scale <c>, -t <c>    Scale current tier distribution to total count\n\n";

	std::cout << "DYNAMIC ENTITY CHURN STRESS TESTING:\n";
	std::cout << "  --enable-churn, --churn                 Enable dynamic entity add/destroy per frame\n";
	std::cout << "  --disable-churn, --no-churn             Disable dynamic entity churn\n";
	std::cout << "  --churn-rate <percent>                  Set dynamic churn rate for ALL tiers (%/frame)\n";
	std::cout << "  --low-churn <percent>                   Low-Poly churn rate (%/frame, default: 1.0)\n";
	std::cout << "  --mid-churn <percent>                   Mid-Poly churn rate (%/frame, default: 1.0)\n";
	std::cout << "  --high-churn <percent>                  High-Poly churn rate (%/frame, default: 1.0)\n\n";

	std::cout << "DYNAMIC MATERIAL MUTATION STRESS TESTING:\n";
	std::cout << "  --enable-mutation, --mutation           Enable dynamic material/color mutations per frame\n";
	std::cout << "  --disable-mutation, --no-mutation       Disable dynamic material mutations\n";
	std::cout << "  --mutation-rate <percent>               Set dynamic mutation rate for ALL tiers (%/frame)\n";
	std::cout << "  --low-mutation <percent>                Low-Poly mutation rate (%/frame, default: 2.0)\n";
	std::cout << "  --mid-mutation <percent>                Mid-Poly mutation rate (%/frame, default: 2.0)\n";
	std::cout << "  --high-mutation <percent>               High-Poly mutation rate (%/frame, default: 2.0)\n\n";

	std::cout << "SCENE & DETERMINISM:\n";
	std::cout << "  --scene-bounds <float>, -b <float>      Scene bounding box half-extent (default: 200.0)\n";
	std::cout << "  --grid-spacing <float>, --spacing <f>   Distance between entities in grid (default: 0.5)\n";
	std::cout << "  --seed <uint32>, -s <uint32>            Deterministic PRNG seed (default: 1337)\n\n";

	std::cout << "RENDERING OPTIONS:\n";
	std::cout << "  --render-mode <ubo|push|instanced|id>   Initial render mode (for Traditional pipeline):\n";
	std::cout << "                                           ubo | 0        (Dynamic UBO Draw-per-object)\n";
	std::cout << "                                           push | 1       (Push Constants Draw-per-object)\n";
	std::cout << "                                           instanced | 2  (Dynamic UBO Instanced Batches)\n";
	std::cout << "  --no-ui, --disable-ui                   Disable ImGui rendering/overhead during run\n";
	std::cout << "  --enable-ui, --ui                       Enable ImGui UI rendering overlay (default)\n\n";

	std::cout << "PROFILING & METRICS:\n";
	std::cout << "  --enable-profiling, --profile           Enable CPU scoped timer profiling (default: disabled)\n";
	std::cout << "  --disable-profiling                     Disable CPU scoped timer profiling\n\n";

	std::cout << "WINDOW & DISPLAY:\n";
	std::cout << "  --width <int>, -W <int>                 Initial window width (default: 1920)\n";
	std::cout << "  --height <int>, -H <int>                Initial window height (default: 1080)\n";
	std::cout << "  --fullscreen                            Launch in fullscreen mode\n\n";

	std::cout << "AUTOMATED BENCHMARK EXPERIMENT RUNNER:\n";
	std::cout << "  --benchmark-duration <sec>, --duration, -d <sec>  Run test for N seconds then exit\n";
	std::cout << "  --benchmark-frames <N>, --frames, -f <N>          Run test for N frames then exit\n";
	std::cout << "  --warmup-duration <sec>, --warmup <sec> Warmup duration in seconds before recording (default: 2.0)\n";
	std::cout << "  --warmup-frames <N>                     Ignore first N frames for warmup (0 = use warmup-duration)\n";
	std::cout << "  --csv-output <file_path>, -o <path>     Write/append benchmark summary row to CSV file\n";
	std::cout << "  --frametimes-output <file_path>         Export all raw per-frame metrics to CSV file\n";
	std::cout << "  --per-frame-csv <file_path>             Alias for --frametimes-output\n";
	std::cout
		<< "  --auto-csv                              Auto-export summary & per-frame CSV with default filenames\n";
	std::cout << "  --stream-csv                            Stream per-frame metrics directly to disk during run\n\n";

	std::cout << "GENERAL:\n";
	std::cout << "  --help, -?                              Print this help menu and exit\n";
	std::cout << "================================================================================\n\n";
}

// Parses command-line arguments and populates configuration options.
bool CLIParser::Parse(int argc, char *argv[], BenchmarkConfig &config) {
	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];

		auto GetNextValue = [&](const std::string &optionName) -> std::string {
			if (i + 1 >= argc) {
				std::cerr << "[CLI ERROR] Option '" << optionName << "' requires a value.\n";
				PrintUsage(argv[0]);
				std::exit(EXIT_FAILURE);
			}
			return argv[++i];
		};

		if (arg == "--help" || arg == "-?" || arg == "-help") {
			PrintUsage(argv[0]);
			std::exit(EXIT_SUCCESS);
		}
		// --- Preset ---
		else if (arg == "--preset" || arg == "-p") {
			std::string val = GetNextValue(arg);
			std::transform(val.begin(), val.end(), val.begin(), ::tolower);
			if (val == "mixed_aaa" || val == "mixed" || val == "aaa" || val == "0") {
				config.ApplyPreset(ScenePreset::kMixedAAA);
			} else if (val == "cpu_stress" || val == "cpu" || val == "1") {
				config.ApplyPreset(ScenePreset::kExtremeCpuStress);
			} else if (val == "gpu_bound" || val == "gpu" || val == "geometry" || val == "2") {
				config.ApplyPreset(ScenePreset::kGpuGeometryBound);
			} else if (val == "dynamic" || val == "churn" || val == "3") {
				config.ApplyPreset(ScenePreset::kDynamicChurnMutation);
			} else {
				std::cerr << "[CLI ERROR] Unknown preset: '" << val
						  << "'. Options: mixed_aaa, cpu_stress, gpu_bound, dynamic.\n";
				return false;
			}
		}
		// --- Per-Tier Entity Target Counts ---
		else if (arg == "--low-poly" || arg == "--low" || arg == "-l") {
			config.targetLowPolyCount = std::max(0, std::stoi(GetNextValue(arg)));
		} else if (arg == "--mid-poly" || arg == "--mid" || arg == "-m") {
			config.targetMidPolyCount = std::max(0, std::stoi(GetNextValue(arg)));
		} else if (arg == "--high-poly" || arg == "--high" || arg == "-h") {
			config.targetHighPolyCount = std::max(0, std::stoi(GetNextValue(arg)));
		} else if (arg == "--total" || arg == "--scale" || arg == "-t") {
			int total		 = std::max(1, std::stoi(GetNextValue(arg)));
			int currentTotal = config.GetTotalTargetCount();
			if (currentTotal > 0) {
				float lowRatio = static_cast<float>(config.targetLowPolyCount) / currentTotal;
				float midRatio = static_cast<float>(config.targetMidPolyCount) / currentTotal;

				config.targetLowPolyCount  = static_cast<int>(std::round(total * lowRatio));
				config.targetMidPolyCount  = static_cast<int>(std::round(total * midRatio));
				config.targetHighPolyCount = total - (config.targetLowPolyCount + config.targetMidPolyCount);
			} else {
				config.targetLowPolyCount  = static_cast<int>(std::round(total * 0.80f));
				config.targetMidPolyCount  = static_cast<int>(std::round(total * 0.15f));
				config.targetHighPolyCount = total - (config.targetLowPolyCount + config.targetMidPolyCount);
			}
		}
		// --- Dynamic Churn Stress Testing ---
		else if (arg == "--enable-churn" || arg == "--churn") {
			config.enableDynamicEntityChurn = true;
		} else if (arg == "--disable-churn" || arg == "--no-churn") {
			config.enableDynamicEntityChurn = false;
		} else if (arg == "--churn-rate") {
			float rate						= std::stof(GetNextValue(arg));
			config.enableDynamicEntityChurn = true;
			config.lowPolyChurnRate			= rate;
			config.midPolyChurnRate			= rate;
			config.highPolyChurnRate		= rate;
		} else if (arg == "--low-churn") {
			config.lowPolyChurnRate = std::stof(GetNextValue(arg));
		} else if (arg == "--mid-churn") {
			config.midPolyChurnRate = std::stof(GetNextValue(arg));
		} else if (arg == "--high-churn") {
			config.highPolyChurnRate = std::stof(GetNextValue(arg));
		}
		// --- Dynamic Material Mutation Stress Testing ---
		else if (arg == "--enable-mutation" || arg == "--mutation") {
			config.enableDynamicMaterialMutation = true;
		} else if (arg == "--disable-mutation" || arg == "--no-mutation") {
			config.enableDynamicMaterialMutation = false;
		} else if (arg == "--mutation-rate") {
			float rate							 = std::stof(GetNextValue(arg));
			config.enableDynamicMaterialMutation = true;
			config.lowPolyMutationRate			 = rate;
			config.midPolyMutationRate			 = rate;
			config.highPolyMutationRate			 = rate;
		} else if (arg == "--low-mutation") {
			config.lowPolyMutationRate = std::stof(GetNextValue(arg));
		} else if (arg == "--mid-mutation") {
			config.midPolyMutationRate = std::stof(GetNextValue(arg));
		} else if (arg == "--high-mutation") {
			config.highPolyMutationRate = std::stof(GetNextValue(arg));
		}
		// --- Scene & Determinism ---
		else if (arg == "--scene-bounds" || arg == "-b") {
			config.sceneBounds = std::stof(GetNextValue(arg));
		} else if (arg == "--grid-spacing" || arg == "--spacing") {
			config.gridSpacing = std::stof(GetNextValue(arg));
		} else if (arg == "--seed" || arg == "-s") {
			config.rngSeed = static_cast<uint32_t>(std::stoul(GetNextValue(arg)));
		}
		// --- Rendering Options ---
		else if (arg == "--render-mode") {
			std::string modeStr = GetNextValue(arg);
			std::transform(modeStr.begin(), modeStr.end(), modeStr.begin(), ::tolower);
			if (modeStr == "ubo" || modeStr == "0") {
				config.initialRenderMode = 0;
			} else if (modeStr == "push" || modeStr == "push_constants" || modeStr == "1") {
				config.initialRenderMode = 1;
			} else if (modeStr == "instanced" || modeStr == "instancing" || modeStr == "2") {
				config.initialRenderMode = 2;
			} else {
				std::cerr << "[CLI ERROR] Unknown render mode: '" << modeStr << "'. Options: ubo, push, instanced.\n";
				return false;
			}
		}
		// --- UI Controls ---
		else if (arg == "--no-ui" || arg == "--disable-ui") {
			config.enableUI = false;
		} else if (arg == "--enable-ui" || arg == "--ui") {
			config.enableUI = true;
		}
		// --- Profiling & Metrics ---
		else if (arg == "--enable-profiling" || arg == "--profile") {
			DP::Utilities::Profiler::SetEnabled(true);
		} else if (arg == "--disable-profiling") {
			DP::Utilities::Profiler::SetEnabled(false);
		}
		// --- Window & Display ---
		else if (arg == "--width" || arg == "-W") {
			config.windowWidth = std::max(320, std::stoi(GetNextValue(arg)));
		} else if (arg == "--height" || arg == "-H") {
			config.windowHeight = std::max(240, std::stoi(GetNextValue(arg)));
		} else if (arg == "--fullscreen") {
			config.fullscreen = true;
		}
		// --- Automated Benchmark Runner ---
		else if (arg == "--benchmark-duration" || arg == "--duration" || arg == "-d") {
			config.benchmarkDuration = std::stof(GetNextValue(arg));
		} else if (arg == "--benchmark-frames" || arg == "--frames" || arg == "-f") {
			config.benchmarkFrames = std::max(1, std::stoi(GetNextValue(arg)));
		} else if (arg == "--warmup-duration" || arg == "--warmup") {
			config.warmupDuration = std::stof(GetNextValue(arg));
			config.warmupFrames = 0;
		} else if (arg == "--warmup-frames") {
			config.warmupFrames = std::max(0, std::stoi(GetNextValue(arg)));
			config.warmupDuration = 0.0f;
		} else if (arg == "--csv-output" || arg == "-o") {
			config.csvOutputPath = GetNextValue(arg);
		} else if (arg == "--frametimes-output" || arg == "--per-frame-csv") {
			config.frameTimesOutputPath = GetNextValue(arg);
		} else if (arg == "--auto-csv") {
			config.autoExportCsv = true;
		} else if (arg == "--stream-csv") {
			config.streamCsvLive = true;
		} else {
			std::cerr << "[CLI WARNING] Unrecognized option ignored: '" << arg << "'\n";
		}
	}

	return true;
}
} // namespace DP::Core
