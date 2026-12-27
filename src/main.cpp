#include <cstdlib>
#include <exception>
#include <iostream>

#include "Core/Application.h"
#include "Core/BenchmarkConfig.h"
#include "Core/CLIParser.h"

/**
 * @brief Application entry point. Parses CLI configuration and runs the engine loop.
 */
int main(int argc, char *argv[]) {
	if (!DP::Core::CLIParser::Parse(argc, argv, DP::Core::g_BenchmarkConfig)) {
		return EXIT_FAILURE;
	}

	DP::Core::Application app;
	app.Initialize();
	try {
		app.Run();
	} catch (const std::exception &e) {
		std::cerr << e.what() << std::endl;
		app.Shutdown();
		return EXIT_FAILURE;
	}
	app.Shutdown();

	return EXIT_SUCCESS;
}
