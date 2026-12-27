#pragma once

#include "BenchmarkConfig.h"

namespace DP::Core {
/// @brief Command-line argument parser for benchmark options and runtime execution flags.
class CLIParser {
public:
	CLIParser() = delete;

	/// @brief Prints command-line usage manual to standard output.
	/// @param executablePath Executable path from argv[0] to deduce program name.
	static void PrintUsage(const char *executablePath);

	/// @brief Parses command-line arguments and populates the target configuration.
	/// @param argc Number of command-line arguments.
	/// @param argv Array of argument strings.
	/// @param config Benchmark configuration structure to populate.
	/// @return True if parsing succeeded; false on invalid option.
	static bool Parse(int argc, char *argv[], BenchmarkConfig &config);
};
} // namespace DP::Core
