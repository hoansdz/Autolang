#include "test_support.hpp"

#ifdef _WIN32
#include <psapi.h>
#include <windows.h>

struct MemoryInfo {
	SIZE_T workingSet;
	SIZE_T peakWorkingSet;
	SIZE_T privateBytes;
	SIZE_T peakPrivateBytes;
};

static MemoryInfo getMemoryUsage() {
	PROCESS_MEMORY_COUNTERS info;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info))) {
		return {info.WorkingSetSize, info.PeakWorkingSetSize,
		        info.PagefileUsage, info.PeakPagefileUsage};
	}
	return {0, 0, 0, 0};
}

static void printMemoryUsage(const MemoryInfo &base,
                             const MemoryInfo &current) {
	std::cout << "RAM used by Autolang instance (Working Set): "
	          << (current.workingSet > base.workingSet
	                  ? (current.workingSet - base.workingSet)
	                  : 0) /
	                 (float)(1024 * 1024)
	          << " MB\n";
	std::cout << "RAM used by Autolang instance (Private Bytes): "
	          << (current.privateBytes > base.privateBytes
	                  ? (current.privateBytes - base.privateBytes)
	                  : 0) /
	                 (float)(1024 * 1024)
	          << " MB\n";
}
#endif

static bool runCorrectnessTest(Autolang::ACompiler &compiler,
                               const char *scriptPath) {
	const char *targetScript = (scriptPath != nullptr && scriptPath[0] != '\0')
	                               ? scriptPath
	                               : "./tests/correctness/main.atl";
	try {
#ifdef _WIN32
		MemoryInfo baseMem = getMemoryUsage();
#endif
		if (!compiler.compile(targetScript,
		                      Autolang::LibraryConfig(false, true, true))) {
			compiler.refresh();
			return false;
		}
#ifdef _WIN32
		MemoryInfo currentMem = getMemoryUsage();
		printMemoryUsage(baseMem, currentMem);
#endif
		compiler.run();
		std::cerr.flush();
		std::cout.flush();
		if (compiler.exceptionMessage) {
			std::cerr << "Uncaught exception: " << compiler.exceptionMessage
			          << '\n';
			compiler.refresh();
			return false;
		}
		compiler.refresh();
		return true;
	} catch (const std::exception &e) {
		std::cerr << e.what() << '\n';
		compiler.refresh();
		return false;
	}
}

static void runBenchmarkReport(const char *scriptPath) {
	AUTOLANG_PROFILE_START("0. Process Startup");

	AUTOLANG_PROFILE_MARK("1. Compiler Instantiation");
	Autolang::ACompiler compiler;
	compiler.setLimitOpcodeCount(1000000);
	compiler.setMaxManagedMemory(1024 * 1024);

	AUTOLANG_PROFILE_MARK("2. Load Main Source & Libs");
	compiler.loadMainSource(scriptPath,
	                        Autolang::LibraryConfig(false, true, true));

	AUTOLANG_PROFILE_MARK("3. Bytecode Generation");
	compiler.generateBytecodes();

	AUTOLANG_PROFILE_MARK("4. VM Execution");
	compiler.run();

	AUTOLANG_PROFILE_MARK("5. Cleanup & Refresh");
	compiler.refresh();

	AUTOLANG_PROFILE_MARK("6. Completed");

	std::cout << "\nEnvironment Spec : Windows 11 | Intel Core i5 12th Gen | "
	             "16GB RAM\n";
	std::cout << "Target Script    : " << scriptPath << "\n";
	AUTOLANG_PROFILE_REPORT("AUTOLANG BENCHMARK PERFORMANCE & RAM REPORT");
}

static void printHelp(const char *programName) {
	std::cout
	    << "AutoLang Programming Language\n"
	    << "Usage:\n"
	    << "  " << programName << " [options] [script.atl]\n"
	    << "  " << programName << " [options] -e \"<code>\"\n"
	    << "  " << programName << " [options] --test\n\n"
	    << "Options:\n"
	    << "  -h, --help             Show this help message and exit\n"
	    << "  -v, --version          Show version information and exit\n"
	    << "  -e, --eval <code>      Execute inline source code directly\n"
	    << "  -s, --strict           Enable strict compilation mode\n"
	    << "  -b, --benchmark        Run with benchmark performance and memory "
	       "profiling\n"
	    << "      --test             Run the full correctness and rule test "
	       "suite\n"
	    << "      --suite <name>     Run a specific test suite (all, "
	       "correctness, compiler, vm, libraries, bindings, intelligence, "
	       "regression, runtime_intelligence, ai_integration, rules)\n\n"
	    << "Examples:\n"
	    << "  " << programName << " script.atl\n"
	    << "  " << programName << " -e 'println(\"Hello, World!\")'\n"
	    << "  " << programName << " -b script.atl\n"
	    << "  " << programName << " --test\n"
	    << "  " << programName << " --suite libraries\n";
}

static void printVersion() { std::cout << "AutoLang 1.0.0 (C++17)\n"; }

static bool isValidSuiteName(const std::string &suite) {
	return suite == "all" || suite == "correctness" || suite == "compiler" ||
	       suite == "vm" || suite == "libraries" || suite == "bindings" ||
	       suite == "intelligence" || suite == "regression" ||
	       suite == "runtime_intelligence" || suite == "ai_integration" ||
	       suite == "tooling" || suite == "compiled_program" || suite == "rules";
}

int main(int argc, char *argv[]) {
	auto processStart = std::chrono::high_resolution_clock::now();

	bool isBenchmark = false;
	bool isStrict = false;
	std::string evalCode;
	bool hasEvalCode = false;
	std::string suiteName = "all";
	const char *scriptPath = nullptr;

	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "-h" || arg == "--help" || arg == "help") {
			printHelp(argv[0]);
			return 0;
		} else if (arg == "-v" || arg == "--version" || arg == "version") {
			printVersion();
			return 0;
		} else if (arg == "-e" || arg == "--eval") {
			if (i + 1 < argc) {
				evalCode = argv[++i];
				hasEvalCode = true;
			} else {
				std::cerr << "Error: Option '" << arg
				          << "' requires an argument.\n";
				return 1;
			}
		} else if (arg == "--suite") {
			if (i + 1 < argc) {
				suiteName = argv[++i];
				if (!isValidSuiteName(suiteName)) {
					std::cerr << "Error: Unknown test suite '" << suiteName
					          << "'.\n";
					return 1;
				}
			} else {
				std::cerr << "Error: Option '--suite' requires an argument.\n";
				return 1;
			}
		} else if (arg == "-s" || arg == "--strict") {
			isStrict = true;
		} else if (arg == "--benchmark" || arg == "benchmark" || arg == "-b" ||
		           arg == "--profile" || arg == "-p") {
			isBenchmark = true;
		} else if (arg == "--test" || arg == "test") {
			suiteName = "all";
		} else if (!arg.empty() && arg[0] != '-') {
			if (arg == "run" && i + 1 < argc && argv[i + 1][0] != '-') {
				scriptPath = argv[++i];
			} else {
				scriptPath = argv[i];
			}
		} else {
			std::cerr << "Unknown option: '" << arg
			          << "'\nUse '--help' to view available options.\n";
			return 1;
		}
	}

	if (hasEvalCode) {
		Autolang::ACompiler evalCompiler;
		evalCompiler.setLimitOpcodeCount(1000000);
		evalCompiler.setMaxManagedMemory(1024 * 1024);
		if (isStrict) {
			evalCompiler.setStrictMode(true);
		}
		bool success = evalCompiler.runSource(evalCode);
		if (!success) {
			if (!evalCompiler.getLastError().empty()) {
				std::cerr << evalCompiler.getLastError() << '\n';
			} else if (evalCompiler.exceptionMessage) {
				std::cerr << "Uncaught exception: "
				          << evalCompiler.exceptionMessage << '\n';
			} else {
				std::cerr << "Execution failed.\n";
			}
			return 1;
		}
		return 0;
	}

	if (scriptPath != nullptr) {
		if (!std::filesystem::exists(scriptPath)) {
			std::cerr << "Error: File not found: '" << scriptPath << "'\n";
			return 1;
		}

		if (isBenchmark) {
			runBenchmarkReport(scriptPath);
			return 0;
		}

		Autolang::ACompiler customCompiler;
		customCompiler.setLimitOpcodeCount(1000000);
		customCompiler.setMaxManagedMemory(1024 * 1024);
		if (isStrict) {
			customCompiler.setStrictMode(true);
		}
		try {
			if (!customCompiler.compile(
			        scriptPath, Autolang::LibraryConfig(false, true, true))) {
				std::cerr << "Compilation failed: " << scriptPath << '\n';
				return 1;
			}
			customCompiler.run();
			if (customCompiler.exceptionMessage) {
				std::cerr << "Uncaught exception: "
				          << customCompiler.exceptionMessage << '\n';
				return 1;
			}
		} catch (const std::exception &e) {
			std::cerr << "Error: " << e.what() << '\n';
			return 1;
		}
		auto end = std::chrono::high_resolution_clock::now();
		auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
		    end - processStart);
		std::cout << '\n' << "Total time : " << duration.count() << " ms"
		          << '\n';
		return 0;
	}

	if (isBenchmark) {
		runBenchmarkReport("./tests/correctness/main.atl");
		return 0;
	}

	Autolang::ACompiler sharedCompiler;
	sharedCompiler.setLimitOpcodeCount(1000000);
	sharedCompiler.setMaxManagedMemory(1024 * 1024);

	size_t passedCount = 0;
	size_t totalCount = 0;

	const bool runAll = (suiteName == "all");
	if (runAll || suiteName == "correctness") {
		bool correctnessPassed = runCorrectnessTest(sharedCompiler, scriptPath);
		totalCount++;
		if (correctnessPassed) {
			passedCount++;
		}
	}

	// Set silent error handler when transitioning to rule violation tests
	sharedCompiler.setOnError([](std::string_view) {});

	if (runAll || suiteName == "compiler") {
		AutolangTests::runCompilerTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "vm") {
		AutolangTests::runVmTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "libraries") {
		AutolangTests::runLibraryTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "bindings") {
		AutolangTests::runBindingTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "intelligence") {
		AutolangTests::runIntelligenceTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "regression") {
		AutolangTests::runRegressionTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "runtime_intelligence") {
		AutolangTests::runRuntimeIntelligenceTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "ai_integration") {
		AutolangTests::runAiIntegrationTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "tooling") {
		AutolangTests::runToolingTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "compiled_program") {
		AutolangTests::runCompiledProgramTests(totalCount, passedCount);
	}
	if (runAll || suiteName == "rules") {
		totalCount += AutolangTests::runAllCompileTimeRules(
		    sharedCompiler, "tests/rule/compile_time", passedCount);
		totalCount += AutolangTests::runAllRuntimeRules(
		    sharedCompiler, "tests/rule/runtime", passedCount);
	}

	auto end = std::chrono::high_resolution_clock::now();
	auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
	    end - processStart);
	std::cout << '\n' << "Total time : " << duration.count() << " ms" << '\n';
	std::cout << "Test summary: " << passedCount << "/" << totalCount
	          << " passed.\n";

	return (passedCount == totalCount) ? 0 : 1;
}
