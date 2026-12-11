#define AUTOLANG_LIMIT_OPCODE
// #define NO_INCLUDE_LIBS_HTTP
#include <Autolang.hpp>
#include "backend/vm/ANotifier.hpp"
#include "shared/Profiler.hpp"
#include <unordered_set>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

namespace AutolangTests {

inline bool runCompileTimeRuleTest(Autolang::ACompiler &compiler, const std::string &filepath) {
	bool success = false;
	try {
		compiler.setStrictMode(true);
		success = compiler.compile(filepath.c_str(),
		                           Autolang::LibraryConfig(false, true, true));
		compiler.setStrictMode(false);
	} catch (...) {
		compiler.setStrictMode(false);
		compiler.refresh();
		std::cerr << "[Compile Rule] Exception threw during compile: " << filepath << "\n";
		return false;
	}
	bool isExpectedError = !success || compiler.hasError();
	if (!isExpectedError) {
		std::cerr << "[Compile Rule] Expected compile error but it compiled successfully: " << filepath << "\n";
	}
	compiler.refresh();
	return isExpectedError;
}

inline bool runRuntimeRuleTest(Autolang::ACompiler &compiler, const std::string &filepath) {
	try {
		bool compiled = compiler.compile(filepath.c_str(),
		                                 Autolang::LibraryConfig(false, true, true));
		if (!compiled || compiler.hasError()) {
			std::cerr << "[Runtime Rule] Expected compile success but got compile error: " << filepath << "\n";
			compiler.refresh();
			return false;
		}

		std::streambuf* oldCerr = std::cerr.rdbuf();
		std::ostringstream nullStream;
		std::cerr.rdbuf(nullStream.rdbuf());
		
		try {
			compiler.run();
		} catch (...) {
			std::cerr.rdbuf(oldCerr);
			throw;
		}
		
		std::cerr.rdbuf(oldCerr);

		bool hasExc = compiler.hasException();
		if (!hasExc) {
			std::cerr << "[Runtime Rule] Expected runtime exception but none occurred: " << filepath << "\n";
		}
		compiler.refresh();
		return hasExc;
	} catch (...) {
		std::cerr << "[Runtime Rule] Exception threw during compile/run: " << filepath << "\n";
		compiler.refresh();
		return false;
	}
}

inline size_t runAllCompileTimeRules(Autolang::ACompiler &compiler, const std::string &dirPath, size_t &passedCount) {
	size_t total = 0;
	if (!std::filesystem::exists(dirPath)) return 0;
	for (const auto &entry : std::filesystem::directory_iterator(dirPath)) {
		if (entry.is_regular_file() && entry.path().extension() == ".atl") {
			total++;
			bool passed = runCompileTimeRuleTest(compiler, entry.path().string());
			if (passed) {
				std::cout << "Passed [CompileTime] " << entry.path().filename().string() << '\n';
				passedCount++;
			} else {
				std::cerr << "Failed [CompileTime] " << entry.path().filename().string() << '\n';
			}
		}
	}
	return total;
}

inline size_t runAllRuntimeRules(Autolang::ACompiler &compiler, const std::string &dirPath, size_t &passedCount) {
	size_t total = 0;
	if (!std::filesystem::exists(dirPath)) return 0;
	for (const auto &entry : std::filesystem::directory_iterator(dirPath)) {
		if (entry.is_regular_file() && entry.path().extension() == ".atl") {
			total++;
			bool passed = runRuntimeRuleTest(compiler, entry.path().string());
			if (passed) {
				std::cout << "Passed [Runtime] " << entry.path().filename().string() << '\n';
				passedCount++;
			} else {
				std::cerr << "Failed [Runtime] " << entry.path().filename().string() << '\n';
			}
		}
	}
	return total;
}
} // namespace AutolangTests

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>

struct MemoryInfo {
	SIZE_T workingSet;
	SIZE_T peakWorkingSet;
	SIZE_T privateBytes;
	SIZE_T peakPrivateBytes;
};

MemoryInfo getMemoryUsage() {
	PROCESS_MEMORY_COUNTERS info;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info))) {
		return {info.WorkingSetSize, info.PeakWorkingSetSize, info.PagefileUsage, info.PeakPagefileUsage};
	}
	return {0, 0, 0, 0};
}

void printMemoryUsage(const MemoryInfo &base, const MemoryInfo &current) {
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

bool runCorrectnessTest(Autolang::ACompiler &compiler, const char *scriptPath) {
	const char *targetScript = (scriptPath != nullptr && scriptPath[0] != '\0')
	    ? scriptPath
	    : "./tests/correctness/main.atl";
	try {
#ifdef _WIN32
		MemoryInfo baseMem = getMemoryUsage();
#endif
		if (!compiler.compile(targetScript, Autolang::LibraryConfig(false, true, true))) {
			compiler.refresh();
			return false;
		}
#ifdef _WIN32
		MemoryInfo currentMem = getMemoryUsage();
		printMemoryUsage(baseMem, currentMem);
#endif
		compiler.run();
		if (compiler.exceptionMessage) {
			std::cerr << "Uncaught exception: " << compiler.exceptionMessage << '\n';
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

void runBenchmarkReport(const std::chrono::high_resolution_clock::time_point &processStart, const char* scriptPath) {
	AUTOLANG_PROFILE_START("0. Process Startup");

	AUTOLANG_PROFILE_MARK("1. Compiler Instantiation");
	Autolang::ACompiler compiler;
	compiler.setLimitOpcodeCount(1000000);
	compiler.setMaxManagedMemory(1024 * 1024);

	AUTOLANG_PROFILE_MARK("2. Load Main Source & Libs");
	compiler.loadMainSource(scriptPath, Autolang::LibraryConfig(false, true, true));

	AUTOLANG_PROFILE_MARK("3. Bytecode Generation");
	compiler.generateBytecodes();

	AUTOLANG_PROFILE_MARK("4. VM Execution");
	compiler.run();

	AUTOLANG_PROFILE_MARK("5. Cleanup & Refresh");
	compiler.refresh();

	AUTOLANG_PROFILE_MARK("6. Completed");

	std::cout << "\nEnvironment Spec : Windows 11 | Intel Core i5 12th Gen | 16GB RAM\n";
	std::cout << "Target Script    : " << scriptPath << "\n";
	AUTOLANG_PROFILE_REPORT("AUTOLANG BENCHMARK PERFORMANCE & RAM REPORT");
}

void printHelp(const char *programName) {
	std::cout << "AutoLang Programming Language\n"
	          << "Usage:\n"
	          << "  " << programName << " [options] [script.atl]\n"
	          << "  " << programName << " [options] -e \"<code>\"\n"
	          << "  " << programName << " [options] --test\n\n"
	          << "Options:\n"
	          << "  -h, --help             Show this help message and exit\n"
	          << "  -v, --version          Show version information and exit\n"
	          << "  -e, --eval <code>      Execute inline source code directly\n"
	          << "  -s, --strict           Enable strict compilation mode\n"
	          << "  -b, --benchmark        Run with benchmark performance and memory profiling\n"
	          << "      --test             Run the full correctness and rule test suite\n\n"
	          << "Examples:\n"
	          << "  " << programName << " script.atl\n"
	          << "  " << programName << " -e 'println(\"Hello, World!\")'\n"
	          << "  " << programName << " -b script.atl\n"
	          << "  " << programName << " --test\n";
}

void printVersion() {
	std::cout << "AutoLang 1.0.0 (C++17)\n";
}

int main(int argc, char *argv[]) {
	auto processStart = std::chrono::high_resolution_clock::now();

	bool isBenchmark = false;
	bool isStrict = false;
	bool isRunTests = false;
	std::string evalCode;
	bool hasEvalCode = false;
	const char* scriptPath = nullptr;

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
				std::cerr << "Error: Option '" << arg << "' requires an argument.\n";
				return 1;
			}
		} else if (arg == "-s" || arg == "--strict") {
			isStrict = true;
		} else if (arg == "--benchmark" || arg == "benchmark" || arg == "-b" || arg == "--profile" || arg == "-p") {
			isBenchmark = true;
		} else if (arg == "--test" || arg == "test") {
			isRunTests = true;
		} else if (arg.length() > 0 && arg[0] != '-') {
			if (arg == "run" && i + 1 < argc && argv[i + 1][0] != '-') {
				scriptPath = argv[++i];
			} else {
				scriptPath = argv[i];
			}
		} else {
			std::cerr << "Unknown option: '" << arg << "'\nUse '--help' to view available options.\n";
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
				std::cerr << "Uncaught exception: " << evalCompiler.exceptionMessage << '\n';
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
			runBenchmarkReport(processStart, scriptPath);
			return 0;
		}

		Autolang::ACompiler customCompiler;
		customCompiler.setLimitOpcodeCount(1000000);
		customCompiler.setMaxManagedMemory(1024 * 1024);
		if (isStrict) {
			customCompiler.setStrictMode(true);
		}
		try {
			if (!customCompiler.compile(scriptPath, Autolang::LibraryConfig(false, true, true))) {
				std::cerr << "Compilation failed: " << scriptPath << '\n';
				return 1;
			}
			customCompiler.run();
			if (customCompiler.exceptionMessage) {
				std::cerr << "Uncaught exception: " << customCompiler.exceptionMessage << '\n';
				return 1;
			}
		} catch (const std::exception &e) {
			std::cerr << "Error: " << e.what() << '\n';
			return 1;
		}
		auto end = std::chrono::high_resolution_clock::now();
		auto duration =
		    std::chrono::duration_cast<std::chrono::milliseconds>(end - processStart);
		std::cout << '\n' << "Total time : " << duration.count() << " ms" << '\n';
		return 0;
	}

	if (isBenchmark) {
		runBenchmarkReport(processStart, "./tests/correctness/main.atl");
		return 0;
	}

	// Full test suite execution: Correctness + CompileTime Rules + Runtime Rules
	Autolang::ACompiler sharedCompiler;
	sharedCompiler.setLimitOpcodeCount(1000000);
	sharedCompiler.setMaxManagedMemory(1024 * 1024);

	bool correctnessPassed = runCorrectnessTest(sharedCompiler, scriptPath);

	// Set silent error handler when transitioning to rule violation tests
	sharedCompiler.setOnError([](std::string_view) {});

	size_t passedCount = correctnessPassed ? 1 : 0;
	size_t totalCount = 1;

	// Verify new ergonomic compiler APIs
	{
		totalCount++;
		Autolang::ACompiler apiCompiler;
		std::string capturedError;
		apiCompiler.setOnError([&](std::string_view err) {
			capturedError = std::string(err);
		});
		bool compileFail = apiCompiler.compileSource("val a: Int = \"invalid string\"");
		bool errorRecorded = !compileFail && !apiCompiler.getLastError().empty() && !capturedError.empty();

		apiCompiler.reset();
		bool ran = apiCompiler.runSource("val x = 10 + 20");

		apiCompiler.reset();
		int hostCalled = 0;
		ANativeMap customNatives;
		customNatives["hostAdd"] = Autolang::ANativeFunctionData([&](NativeFuncInData) -> Autolang::AObject* {
			hostCalled++;
			return notifier.createInt(100);
		});
		bool hostRan = apiCompiler.runSource("@native(\"hostAdd\") fun hostAdd(): Int\nval res = hostAdd()", "main.atl", Autolang::LibraryConfig(), customNatives);

		if (errorRecorded && ran && hostRan && hostCalled == 1) {
			passedCount++;
			std::cout << "Passed testCompilerConvenienceApi\n";
		} else {
			std::cerr << "Failed testCompilerConvenienceApi: errorRecorded=" << errorRecorded
			          << " ran=" << ran << " hostRan=" << hostRan << " hostCalled=" << hostCalled
			          << " exception=" << apiCompiler.getException()
			          << " lastError=" << apiCompiler.getLastError() << "\n";
		}
	}

	// Verify strict mode differential rules (strictMode=true vs strictMode=false)
	{
		totalCount++;
		Autolang::ACompiler strictTestCompiler;
		strictTestCompiler.setLimitOpcodeCount(1000000);
		strictTestCompiler.setMaxManagedMemory(1024 * 1024);
		strictTestCompiler.setOnError([](std::string_view) {});

		bool allPassed = true;

		struct StrictCase {
			const char *name;
			const char *code;
		};

		StrictCase cases[] = {
			{"uninit_class_member", "class StrictBox {\nval name: String\nconstructor(n: String) { this.name = n }\n}"},
			{"val_reassign_local", "fun testLocal(): Void {\nval x = 10\nx = 20\n}"},
			{"val_reassign_member", "class ValMember(val v: Int)\nfun testMem(m: ValMember): Void {\nm.v = 20\n}"},
			{"float_to_int_assign", "fun testFloat(): Void {\nvar a: Int = 10\na = 3.14\n}"},
			{"for_without_parentheses", "fun testFor(): Void {\nvar sum = 0\nfor i in 1..5 {\nsum += i\n}\n}"}
		};

		for (const auto &c : cases) {
			// In strict mode (true): must fail compilation
			{
				Autolang::ACompiler strictComp;
				strictComp.setOnError([](std::string_view) {});
				strictComp.setStrictMode(true);
				bool strictSuccess = strictComp.compileSource(c.code);
				if (strictSuccess) {
					std::cerr << "Strict mode rule failed: Expected compilation failure in strict mode for '" << c.name << "' but it succeeded.\n";
					allPassed = false;
				}
			}

			// In relaxed mode (false): must compile successfully
			{
				Autolang::ACompiler relaxedComp;
				relaxedComp.setOnError([](std::string_view) {});
				relaxedComp.setStrictMode(false);
				bool relaxedSuccess = relaxedComp.compileSource(c.code);
				if (!relaxedSuccess) {
					std::cerr << "Strict mode rule failed: Expected success in non-strict mode for '" << c.name
					          << "' but got error: " << relaxedComp.getLastError() << "\n";
					allPassed = false;
				}
			}
		}

		if (allPassed) {
			passedCount++;
			std::cout << "Passed testStrictModeDualRules\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler timeoutCompiler;
		timeoutCompiler.setExecutionTimeoutMs(50);
		timeoutCompiler.setLimitOpcodeCount(UINT32_MAX);
		timeoutCompiler.runSource("while (true) {}");
		if (timeoutCompiler.hasException() && timeoutCompiler.exceptionMessage &&
		    std::string(timeoutCompiler.exceptionMessage).find("Execution timed out") != std::string::npos) {
			passedCount++;
			std::cout << "Passed testExecutionTimeout\n";
		} else {
			std::cerr << "Failed testExecutionTimeout: Expected 'Execution timed out' exception.\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler availCompiler;
		bool ok = true;
		if (availCompiler.isAvailableGlobalVariable("g_test_var")) ok = false;
		availCompiler.compileSource("val g_test_var = 123;\nfun myHelper(): Void {}\n");

		if (!availCompiler.isAvailableClass("String") || !availCompiler.isAvailableClass("Int") ||
		    !availCompiler.isAvailableClass("Array") || !availCompiler.isAvailableClass("Map")) {
			ok = false;
		}
		if (availCompiler.isAvailableClass("NonExistentClassXYZ")) ok = false;
		if (!availCompiler.isAvailableType("Int") || !availCompiler.isAvailableType("Int?") ||
		    !availCompiler.isAvailableType("String?") || !availCompiler.isAvailableType("Array<Int>")) {
			ok = false;
		}
		if (availCompiler.isAvailableType("NonExistentTypeXYZ")) ok = false;
		if (!availCompiler.isAvailableFunction("println") || !availCompiler.isAvailableFunction("print") ||
		    !availCompiler.isAvailableFunction("range")) {
			ok = false;
		}
		if (availCompiler.isAvailableFunction("non_existent_func_xyz")) ok = false;
		if (!availCompiler.isAvailableGlobalVariable("g_test_var")) ok = false;
		if (availCompiler.isAvailableGlobalVariable("local_var")) ok = false;
		if (!availCompiler.isAvailableFunction("myHelper")) ok = false;

		if (ok) {
			passedCount++;
			std::cout << "Passed testAvailabilityApis\n";
		} else {
			std::cerr << "Failed testAvailabilityApis: availability checks returned unexpected results.\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler reflCompiler;
		bool ok = true;
		reflCompiler.compileSource(
		    "@import(\"std/time\")\n"
		    "class User {\n"
		    "    var age: Int = 20;\n"
		    "    static var tag: String = \"admin\";\n"
		    "    fun getAge(): Int { return age; }\n"
		    "    static fun create(): User { return User(); }\n"
		    "}\n"
		    "val g_const_val: Int = 100;\n"
		    "var g_mut_var: String = \"hello\";\n"
		    "fun doAction(cb: (Int) -> Void): Void {}\n"
		);

		#define CHECK(cond, msg) if (!(cond)) { std::cerr << "FAIL: " << msg << "\n"; ok = false; }
		// 1. Members
		uint32_t ageId = reflCompiler.getMemberId("User", "age");
		CHECK(ageId != UINT32_MAX, "ageId != UINT32_MAX");
		CHECK(reflCompiler.isAvailableMember("User", "age"), "isAvailableMember User.age");
		CHECK(!reflCompiler.isMemberMethod(ageId), "!isMemberMethod ageId");
		CHECK(!reflCompiler.isMemberStatic(ageId), "!isMemberStatic ageId");
		CHECK(reflCompiler.getMemberParamCount(ageId) == -1, "getMemberParamCount ageId == -1");
		CHECK(std::string_view(reflCompiler.getMemberReturnType(ageId)) == "Int", "getMemberReturnType ageId == Int");

		uint32_t tagId = reflCompiler.getMemberId("User", "tag");
		CHECK(tagId != UINT32_MAX, "tagId != UINT32_MAX");
		CHECK(reflCompiler.isMemberStatic(tagId), "isMemberStatic tagId");

		uint32_t getAgeId = reflCompiler.getMemberId("User", "getAge");
		CHECK(getAgeId != UINT32_MAX, "getAgeId != UINT32_MAX");
		CHECK(reflCompiler.isMemberMethod(getAgeId), "isMemberMethod getAgeId");
		CHECK(!reflCompiler.isMemberStatic(getAgeId), "!isMemberStatic getAgeId");
		CHECK(reflCompiler.getMemberParamCount(getAgeId) == 0, "getMemberParamCount getAgeId == 0");
		CHECK(std::string_view(reflCompiler.getMemberReturnType(getAgeId)) == "Int", "getMemberReturnType getAgeId == Int");

		CHECK(reflCompiler.getMemberId("User", "nonExistentMember") == UINT32_MAX, "nonExistentMember getMemberId");
		CHECK(!reflCompiler.isAvailableMember("User", "nonExistentMember"), "nonExistentMember isAvailableMember");

		auto members = reflCompiler.getMembersForType("User");
		CHECK(!members.empty(), "User members not empty");

		// 2. Global variables
		uint32_t constValId = reflCompiler.getGlobalVariableId("g_const_val");
		CHECK(constValId != UINT32_MAX, "constValId != UINT32_MAX");
		CHECK(reflCompiler.isGlobalVariableConst(constValId), "isGlobalVariableConst constValId");
		CHECK(std::string_view(reflCompiler.getGlobalVariableType(constValId)) == "Int", "getGlobalVariableType constValId == Int");

		uint32_t mutVarId = reflCompiler.getGlobalVariableId("g_mut_var");
		CHECK(mutVarId != UINT32_MAX, "mutVarId != UINT32_MAX");
		CHECK(!reflCompiler.isGlobalVariableConst(mutVarId), "!isGlobalVariableConst mutVarId");
		CHECK(std::string_view(reflCompiler.getGlobalVariableType(mutVarId)) == "String", "getGlobalVariableType mutVarId == String");

		CHECK(reflCompiler.getGlobalVariableId("nonExistentVar") == UINT32_MAX, "nonExistentVar");

		// 3. Functions
		uint32_t funcId = reflCompiler.getFunctionId("doAction");
		CHECK(funcId != UINT32_MAX, "funcId != UINT32_MAX");
		CHECK(reflCompiler.getFunctionParamCount("doAction") == 1, "getFunctionParamCount doAction == 1");
		CHECK(reflCompiler.getFunctionReturnType("doAction") == "Void", "getFunctionReturnType doAction == Void");
		CHECK(reflCompiler.hasTrailingClosure("doAction"), "hasTrailingClosure doAction");

		CHECK(reflCompiler.getFunctionId("nonExistentFunc") == UINT32_MAX, "nonExistentFunc getFunctionId");
		CHECK(reflCompiler.getFunctionParamCount("nonExistentFunc") == -1, "nonExistentFunc getFunctionParamCount");

		// 4. New P0, P1, P2, P3 API checks
		uint32_t userTypeId = reflCompiler.getTypeId("User");
		CHECK(userTypeId != UINT32_MAX, "userTypeId != UINT32_MAX");
		CHECK(reflCompiler.getTypeId("Array") != UINT32_MAX, "Array getTypeId != UINT32_MAX");
		CHECK(reflCompiler.getTypeId("NonExistentType") == UINT32_MAX, "NonExistentType getTypeId == UINT32_MAX");

		uint32_t userAgeIdByType = reflCompiler.getMemberIdByType(userTypeId, "age");
		CHECK(userAgeIdByType == ageId, "userAgeIdByType == ageId");
		CHECK(reflCompiler.getMemberIdByType(UINT32_MAX, "age") == UINT32_MAX, "getMemberIdByType UINT32_MAX == UINT32_MAX");

		CHECK(std::string_view(reflCompiler.getMemberNameById(ageId)) == "age", "getMemberNameById ageId == age");
		CHECK(std::string_view(reflCompiler.getMemberNameById(UINT32_MAX)) == "", "getMemberNameById UINT32_MAX == empty");

		CHECK(reflCompiler.getMemberCountByType(userTypeId) > 0, "getMemberCountByType userTypeId > 0");
		CHECK(reflCompiler.getMemberCountByType(UINT32_MAX) == 0, "getMemberCountByType UINT32_MAX == 0");

		uint32_t arrayTypeId = reflCompiler.getTypeId("Array");
		uint32_t forEachId = reflCompiler.getMemberIdByType(arrayTypeId, "forEach");
		CHECK(forEachId != UINT32_MAX, "forEachId != UINT32_MAX");
		CHECK(reflCompiler.isMemberTrailingClosure(forEachId), "isMemberTrailingClosure forEachId");

		uint32_t mathTypeId = reflCompiler.getTypeId("Math");
		if (mathTypeId != UINT32_MAX) {
			uint32_t sqrtId = reflCompiler.getMemberIdByType(mathTypeId, "sqrt");
			if (sqrtId != UINT32_MAX) {
				CHECK(!reflCompiler.isMemberTrailingClosure(sqrtId), "!isMemberTrailingClosure sqrtId");
			}
		}

		CHECK(!reflCompiler.isMemberTrailingClosure(ageId), "!isMemberTrailingClosure ageId");
		CHECK(!reflCompiler.isMemberTrailingClosure(UINT32_MAX), "!isMemberTrailingClosure UINT32_MAX");

		CHECK(reflCompiler.isFunctionTrailingClosure(funcId), "isFunctionTrailingClosure funcId");
		CHECK(!reflCompiler.isFunctionTrailingClosure(UINT32_MAX), "!isFunctionTrailingClosure UINT32_MAX");
		CHECK(reflCompiler.getFunctionParamCountById(funcId) == 1, "getFunctionParamCountById funcId == 1");
		CHECK(reflCompiler.getFunctionParamCountById(UINT32_MAX) == -1, "getFunctionParamCountById UINT32_MAX == -1");
		CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(funcId)) == "Void", "getFunctionReturnTypeById funcId == Void");
		CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(UINT32_MAX)) == "", "getFunctionReturnTypeById UINT32_MAX == empty");

		uint32_t repeatId = reflCompiler.getFunctionId("repeat");
		if (repeatId != UINT32_MAX) {
			CHECK(reflCompiler.isFunctionTrailingClosure(repeatId), "isFunctionTrailingClosure repeatId");
			CHECK(reflCompiler.isFunctionTrailingClosure(repeatId) == reflCompiler.hasTrailingClosure("repeat"), "repeat isFunctionTrailingClosure == hasTrailingClosure");
			CHECK(reflCompiler.getFunctionParamCountById(repeatId) == reflCompiler.getFunctionParamCount("repeat"), "repeat getFunctionParamCountById == getFunctionParamCount");
			CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(repeatId)) == reflCompiler.getFunctionReturnType("repeat"), "repeat getFunctionReturnTypeById == getFunctionReturnType");
		}

		// 5. P5 global function and type enumeration
		Autolang::ACompiler catalogCompiler;
		CHECK(catalogCompiler.compile("init_preload.al", ""),
		      "compile built-in preload catalog");
		std::vector<std::string> functionNames;
		for (uint32_t i = 0; i < catalogCompiler.getFunctionCount(); ++i) {
			uint32_t id = catalogCompiler.getFunctionIdAt(i);
			const char *name = catalogCompiler.getFunctionNameById(id);
			CHECK(id != UINT32_MAX, "getFunctionIdAt valid index");
			CHECK(name[0] != '\0', "getFunctionNameById valid id");
			CHECK(catalogCompiler.getFunctionId(name) == id, "function id/name round trip");
			functionNames.emplace_back(name);
		}
		for (const char *name : {"print", "println", "repeat"}) {
			CHECK(std::find(functionNames.begin(), functionNames.end(), name) != functionNames.end(),
			      std::string("global function list contains ") + name);
		}
		CHECK(catalogCompiler.getFunctionId("println") != UINT32_MAX,
		      "println getFunctionId != UINT32_MAX");
		CHECK(!catalogCompiler.isFunctionTrailingClosure(
		          catalogCompiler.getFunctionId("println")),
		      "println is not a trailing closure");
		CHECK(catalogCompiler.isFunctionTrailingClosure(
		          catalogCompiler.getFunctionId("repeat")),
		      "repeat is a trailing closure");
		CHECK(catalogCompiler.getFunctionIdAt(catalogCompiler.getFunctionCount()) ==
		          UINT32_MAX,
		      "getFunctionIdAt out of range");
		CHECK(std::string_view(
		          catalogCompiler.getFunctionNameById(UINT32_MAX)).empty(),
		      "getFunctionNameById invalid id is empty");

		std::vector<std::string> typeNames;
		for (uint32_t i = 0; i < catalogCompiler.getTypeCount(); ++i) {
			uint32_t id = catalogCompiler.getTypeIdAt(i);
			const char *name = catalogCompiler.getTypeNameById(id);
			CHECK(id != UINT32_MAX, "getTypeIdAt valid index");
			CHECK(name[0] != '\0', "getTypeNameById valid id");
			CHECK(catalogCompiler.getTypeId(name) == id,
			      std::string("type id/name round trip for ") + name +
			          " (id=" + std::to_string(id) + ", got=" +
			          std::to_string(catalogCompiler.getTypeId(name)) + ")");
			typeNames.emplace_back(name);
		}
		for (const char *name : {"Math", "Array", "String", "Int"}) {
			CHECK(std::find(typeNames.begin(), typeNames.end(), name) != typeNames.end(),
			      std::string("type list contains ") + name);
		}
		CHECK(catalogCompiler.getTypeIdAt(catalogCompiler.getTypeCount()) ==
		          UINT32_MAX,
		      "getTypeIdAt out of range");
		CHECK(std::string_view(catalogCompiler.getTypeNameById(UINT32_MAX)).empty(),
		      "getTypeNameById invalid id is empty");

		// 6. P4 member enumeration
		for (const char *typeName : {"Array", "String", "Map", "Set", "Math",
		                             "Json", "Time", "File"}) {
			uint32_t typeId = reflCompiler.getTypeId(typeName);
			CHECK(typeId != UINT32_MAX,
			      std::string("P4 type exists: ") + typeName);
			auto expectedMembers = reflCompiler.getMembersForType(typeName);
			uint32_t memberCount = reflCompiler.getMemberCountByType(typeId);
			CHECK(memberCount == expectedMembers.size(),
			      std::string("P4 member count matches legacy API: ") + typeName);
			for (uint32_t i = 0; i < memberCount; ++i) {
				uint32_t memberId = reflCompiler.getMemberIdAt(typeId, i);
				CHECK(memberId != UINT32_MAX,
				      std::string("P4 member id exists: ") + typeName);
				const char *memberName = reflCompiler.getMemberNameById(memberId);
				bool found = false;
				for (const auto &expected : expectedMembers) {
					if (expected == memberName) {
						found = true;
						break;
					}
				}
				CHECK(found, std::string("P4 member set matches legacy API: ") +
				                typeName);
				CHECK(reflCompiler.getMemberIdByType(typeId, memberName) ==
				          memberId,
				      std::string("P4 member id/name round trip: ") + typeName);
			}
			CHECK(reflCompiler.getMemberIdAt(typeId, memberCount) == UINT32_MAX,
			      std::string("P4 member index out of range: ") + typeName);
		}
		CHECK(reflCompiler.getMemberIdAt(UINT32_MAX, 0) == UINT32_MAX,
		      "P4 invalid type id");

		if (ok) {
			passedCount++;
			std::cout << "Passed testReflectionApis\n";
		} else {
			std::cerr << "Failed testReflectionApis\n";
		}
		#undef CHECK
	}

	// -------------------------------------------------------------
	// P7: API phản chiếu metadata đầy đủ (getLibraries, getClasses, getClass, getFunctions, getFunction, getAliases)
	// -------------------------------------------------------------
	{
		totalCount++;
		bool ok = true;
		#define CHECK(cond, msg) \
			if (!(cond)) { \
				std::cerr << "FAIL [testReflectionMetadataApisP7]: " << (msg) << "\n"; \
				ok = false; \
			}

		Autolang::ACompiler p7Compiler;
		// 1. getLibraries trước khi nạp
		auto libsBefore = p7Compiler.getLibraries();
		CHECK(!libsBefore.empty(), "getLibraries is not empty before compile");
		bool foundStdlib = false;
		bool foundStdMath = false;
		for (const auto &lib : libsBefore) {
			if (lib.name == "stdlib") {
				foundStdlib = true;
				CHECK(lib.autoImport == true, "stdlib autoImport is true");
				CHECK(lib.loaded == false, "stdlib loaded is false before compile");
			} else if (lib.name == "std/math") {
				foundStdMath = true;
				CHECK(lib.autoImport == false, "std/math autoImport is false");
				CHECK(lib.loaded == false, "std/math loaded is false before compile");
			}
		}
		CHECK(foundStdlib, "stdlib registered in getLibraries");
		CHECK(foundStdMath, "std/math registered in getLibraries");

		// 2. Biên dịch script kiểm thử P7
		const char *p7Script = R"###(
@import("std/math")
@import("std/time")
class Box<T extends Math, R> {
    val x: Int = 10
    var y: String? = null
    lateinit var z: Array<Int>
    var m: Map<String, Array<Int>>? = null
    fun getX(): Int = x
}

enum Color {
    RED, GREEN, BLUE;
}

var m: Map<String, Array<Int>>? = null
fun customGlobalFunc(a: Int, b: String = "default", mapParam: Map<String, Array<Int>>? = null): Void {}
)###";

		bool compOk = p7Compiler.compile("p7_main.al", p7Script);
		CHECK(compOk, "p7Script compiled successfully");
		CHECK(!p7Compiler.hasError(), "p7Script no compiler errors");

		// Kiểm tra getLibraries sau khi nạp
		auto libsAfter = p7Compiler.getLibraries();
		for (const auto &lib : libsAfter) {
			if (lib.name == "stdlib") {
				CHECK(lib.loaded == true, "stdlib loaded is true after compile");
			} else if (lib.name == "std/math") {
				CHECK(lib.loaded == true, "std/math loaded is true after import");
			} else if (lib.name == "std/time") {
				CHECK(lib.loaded == true, "std/time loaded is true after import");
			}
		}

		// 3. Kiểm tra Math và các hàm nạp chồng
		uint32_t mathId = p7Compiler.getTypeId("Math");
		CHECK(mathId != UINT32_MAX, "Math class id resolved");
		auto mathMetaOpt = p7Compiler.getClass(mathId);
		CHECK(mathMetaOpt.has_value(), "getClass(mathId) found Math");
		if (mathMetaOpt.has_value()) {
			const auto &mathMeta = *mathMetaOpt;
			CHECK(mathMeta.name == "Math", "Math name matches");
			CHECK(mathMeta.library == "stdlib", "Math class library is stdlib");

			auto itSin = mathMeta.functions.find("sin");
			CHECK(itSin != mathMeta.functions.end(), "Math has sin function");
			if (itSin != mathMeta.functions.end()) {
				CHECK(itSin->second.size() >= 2, "Math.sin has at least 2 overloads");
				for (const auto &sinFn : itSin->second) {
					CHECK(sinFn.library == "std/math", "Math.sin library is std/math");
					CHECK(sinFn.ownerClassId.has_value() && *sinFn.ownerClassId == mathId,
					      "Math.sin ownerClassId is Math");
					CHECK(sinFn.isInfix == false, "Math.sin isInfix == false");
					CHECK(sinFn.infixPrecedence == -1, "Math.sin infixPrecedence == -1");
				}
			}

			// Kiểm tra mọi hàm khai báo trong math.cpp có mặt trong ClassMeta của Math
			const std::vector<std::string> mathCppFunctions = {
			    "roundToInt", "roundToLong", "trunc", "truncate", "exp", "log", "ln", "log2", "log10",
			    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh",
			    "asinh", "acosh", "atanh", "hypot", "IEEErem", "cbrt", "expm1", "ln1p",
			    "withSign", "nextUp", "nextDown", "nextAfter", "ulp", "fmod", "random"
			};
			for (const auto &fnName : mathCppFunctions) {
				auto itFn = mathMeta.functions.find(fnName);
				CHECK(itFn != mathMeta.functions.end(), std::string("Math has function from math.cpp: ") + fnName);
				if (itFn != mathMeta.functions.end()) {
					bool hasStdMathLib = false;
					for (const auto &fn : itFn->second) {
						if (fn.library == "std/math") {
							hasStdMathLib = true;
							break;
						}
					}
					CHECK(hasStdMathLib, std::string("Math function ") + fnName + " has overload with library std/math");
				}
			}

			// Kiểm tra hàm cơ bản của Math mang library = "stdlib"
			for (const char *basicMathFn : {"abs", "min", "max"}) {
				auto itBasic = mathMeta.functions.find(basicMathFn);
				if (itBasic != mathMeta.functions.end()) {
					for (const auto &fn : itBasic->second) {
						CHECK(fn.library == "stdlib", std::string("Basic Math.") + basicMathFn + " has library stdlib");
					}
				}
			}
		}

		// 4. Kiểm tra hasDefault, isVal, isLateinit
		auto globalFuncs = p7Compiler.getFunctions();
		CHECK(!globalFuncs.empty(), "getFunctions is not empty");
		bool foundPrintln = false;
		bool foundCustomGlobal = false;
		for (const auto &fn : globalFuncs) {
			if (fn.name == "println") {
				foundPrintln = true;
				CHECK(!fn.params.empty(), "println has params");
				if (!fn.params.empty()) {
					CHECK(fn.params[0].hasDefault == true, "println param 0 hasDefault == true");
				}
				CHECK(!fn.ownerClassId.has_value(), "println ownerClassId is nullopt");
				CHECK(fn.isInfix == false, "println isInfix == false");
				CHECK(fn.infixPrecedence == -1, "println infixPrecedence == -1");
			} else if (fn.name == "customGlobalFunc") {
				foundCustomGlobal = true;
				CHECK(fn.params.size() == 3, "customGlobalFunc has 3 params");
				if (fn.params.size() == 3) {
					const auto &pMap = fn.params[2];
					CHECK(pMap.name == "mapParam", "customGlobalFunc param 2 is mapParam");
					CHECK(pMap.hasDefault == true, "customGlobalFunc param 2 hasDefault == true");
					CHECK(pMap.type.name == "Map", "param mapParam type is Map");
					CHECK(pMap.type.nullable == true, "param mapParam is nullable");
					CHECK(pMap.type.inputs.size() == 2, "param mapParam inputs size 2");
					if (pMap.type.inputs.size() == 2) {
						CHECK(pMap.type.inputs[0].name == "String", "param mapParam inputs[0] is String");
						CHECK(pMap.type.inputs[1].name == "Array", "param mapParam inputs[1] is Array");
					}
				}
			}
		}
		CHECK(foundPrintln, "found println in globalFuncs");
		CHECK(foundCustomGlobal, "found customGlobalFunc in globalFuncs");

		// joinToString: 5 tham số đều có mặc định
		uint32_t arrId = p7Compiler.getTypeId("Array");
		auto arrMetaOpt = p7Compiler.getClass(arrId);
		CHECK(arrMetaOpt.has_value(), "getClass(Array) found");
		if (arrMetaOpt.has_value()) {
			auto itJoin = arrMetaOpt->functions.find("joinToString");
			CHECK(itJoin != arrMetaOpt->functions.end(), "Array has joinToString");
			if (itJoin != arrMetaOpt->functions.end() && !itJoin->second.empty()) {
				const auto &joinFn = itJoin->second[0];
				CHECK(joinFn.params.size() == 5, "joinToString has 5 parameters");
				for (size_t i = 0; i < joinFn.params.size(); ++i) {
					CHECK(joinFn.params[i].hasDefault == true,
					      "joinToString param hasDefault == true");
				}
			}

			// withIndex
			auto itWithIndex = arrMetaOpt->functions.find("withIndex");
			CHECK(itWithIndex != arrMetaOpt->functions.end(), "Array has withIndex");
			if (itWithIndex != arrMetaOpt->functions.end() && !itWithIndex->second.empty()) {
				const auto &wiFn = itWithIndex->second[0];
				CHECK(!wiFn.params.empty(), "withIndex has params");
				if (!wiFn.params.empty()) {
					CHECK(wiFn.params[0].hasDefault == true, "withIndex param 0 hasDefault == true");
				}
			}
		}

		// indexOf(str, startIndex = 0): chỉ tham số 2
		uint32_t sbId = p7Compiler.getTypeId("StringBuilder");
		auto sbMetaOpt = p7Compiler.getClass(sbId);
		CHECK(sbMetaOpt.has_value(), "getClass(StringBuilder) found");
		if (sbMetaOpt.has_value()) {
			auto itIdx = sbMetaOpt->functions.find("indexOf");
			CHECK(itIdx != sbMetaOpt->functions.end(), "StringBuilder has indexOf");
			if (itIdx != sbMetaOpt->functions.end()) {
				bool foundStrIndexOf = false;
				for (const auto &fn : itIdx->second) {
					if (fn.params.size() == 2 && fn.params[0].name == "str") {
						foundStrIndexOf = true;
						CHECK(fn.params[0].hasDefault == false, "indexOf param 0 hasDefault == false");
						CHECK(fn.params[1].hasDefault == true, "indexOf param 1 hasDefault == true");
					}
				}
				CHECK(foundStrIndexOf, "found StringBuilder.indexOf(str, startIndex)");
			}
		}

		// Kiểm tra cờ isInfix và infixPrecedence cho Int.downTo và Array.step
		uint32_t intId = p7Compiler.getTypeId("Int");
		auto intMetaOpt = p7Compiler.getClass(intId);
		CHECK(intMetaOpt.has_value(), "getClass(Int) found");
		if (intMetaOpt.has_value()) {
			auto itDownTo = intMetaOpt->functions.find("downTo");
			CHECK(itDownTo != intMetaOpt->functions.end(), "Int has downTo");
			if (itDownTo != intMetaOpt->functions.end() && !itDownTo->second.empty()) {
				for (const auto &fn : itDownTo->second) {
					CHECK(fn.isInfix == true, "Int.downTo isInfix == true");
					CHECK(fn.infixPrecedence == 9, "Int.downTo infixPrecedence == 9");
				}
			}
		}

		if (arrMetaOpt.has_value()) {
			auto itStep = arrMetaOpt->functions.find("step");
			CHECK(itStep != arrMetaOpt->functions.end(), "Array has step");
			if (itStep != arrMetaOpt->functions.end() && !itStep->second.empty()) {
				for (const auto &fn : itStep->second) {
					CHECK(fn.isInfix == true, "Array.step isInfix == true");
					CHECK(fn.infixPrecedence == 8, "Array.step infixPrecedence == 8");
				}
			}
		}

		// 5. Kiểm tra Box: generics <T extends Math, R> và properties
		uint32_t boxId = p7Compiler.getTypeId("Box");
		CHECK(boxId != UINT32_MAX, "Box class id resolved");
		auto boxMetaOpt = p7Compiler.getClass(boxId);
		CHECK(boxMetaOpt.has_value(), "getClass(Box) found");
		if (boxMetaOpt.has_value()) {
			const auto &boxMeta = *boxMetaOpt;
			CHECK(boxMeta.name == "Box", "Box name matches");
			CHECK(boxMeta.library.empty(), "Box library is empty (user code)");

			// generics
			CHECK(boxMeta.generics.size() == 2, "Box has 2 generic params");
			if (boxMeta.generics.size() == 2) {
				CHECK(boxMeta.generics[0].name == "T", "generic 0 is T");
				CHECK(boxMeta.generics[0].mustBeExtends == true, "generic T mustBeExtends is true");
				CHECK(boxMeta.generics[0].extendClassId.has_value() && *boxMeta.generics[0].extendClassId == mathId,
				      "generic T extendClassId is Math");

				CHECK(boxMeta.generics[1].name == "R", "generic 1 is R");
				CHECK(boxMeta.generics[1].mustBeExtends == false, "generic R mustBeExtends is false");
				CHECK(!boxMeta.generics[1].extendClassId.has_value(), "generic R extendClassId is nullopt");
			}

			// properties
			bool foundX = false, foundY = false, foundZ = false, foundM = false;
			for (const auto &p : boxMeta.properties) {
				if (p.name == "x") {
					foundX = true;
					CHECK(p.isVal == true, "Box.x isVal == true");
					CHECK(p.isLateinit == false, "Box.x isLateinit == false");
					CHECK(p.isStatic == false, "Box.x isStatic == false");
					CHECK(p.type.name == "Int", "Box.x type is Int");
					CHECK(p.type.nullable == false, "Box.x is not nullable");
				} else if (p.name == "y") {
					foundY = true;
					CHECK(p.isVal == false, "Box.y isVal == false");
					CHECK(p.isLateinit == false, "Box.y isLateinit == false");
					CHECK(p.type.name == "String", "Box.y type is String");
					CHECK(p.type.nullable == true, "Box.y is nullable");
				} else if (p.name == "z") {
					foundZ = true;
					CHECK(p.isVal == false, "Box.z isVal == false");
					CHECK(p.isLateinit == true, "Box.z isLateinit == true");
					CHECK(p.type.name == "Array", "Box.z type is Array");
					CHECK(p.type.inputs.size() == 1, "Box.z inputs has size 1");
					if (!p.type.inputs.empty()) {
						CHECK(p.type.inputs[0].name == "Int", "Box.z inner type is Int");
					}
				} else if (p.name == "m") {
					foundM = true;
					CHECK(p.isVal == false, "Box.m isVal == false");
					CHECK(p.isLateinit == false, "Box.m isLateinit == false");
					CHECK(p.isStatic == false, "Box.m isStatic == false");
					CHECK(p.type.name == "Map", "Box.m type is Map");
					CHECK(p.type.nullable == true, "Box.m is nullable");
					CHECK(p.type.isGeneric == false, "Box.m is not generic");
					CHECK(p.type.inputs.size() == 2, "Box.m inputs size == 2");
					if (p.type.inputs.size() == 2) {
						CHECK(p.type.inputs[0].name == "String", "Box.m inputs[0] is String");
						CHECK(p.type.inputs[0].nullable == false, "Box.m inputs[0] not nullable");
						CHECK(p.type.inputs[0].inputs.empty(), "Box.m inputs[0] inputs empty");
						CHECK(p.type.inputs[1].name == "Array", "Box.m inputs[1] is Array");
						CHECK(p.type.inputs[1].nullable == false, "Box.m inputs[1] not nullable");
						CHECK(p.type.inputs[1].inputs.size() == 1, "Box.m inputs[1] inputs size 1");
						if (!p.type.inputs[1].inputs.empty()) {
							CHECK(p.type.inputs[1].inputs[0].name == "Int", "Box.m inputs[1][0] is Int");
							CHECK(p.type.inputs[1].inputs[0].nullable == false, "Box.m inputs[1][0] not nullable");
							CHECK(p.type.inputs[1].inputs[0].inputs.empty(), "Box.m inputs[1][0] inputs empty");
						}
					}
				}
			}
			CHECK(foundX, "Box.x property found");
			CHECK(foundY, "Box.y property found");
			CHECK(foundZ, "Box.z property found");
			CHECK(foundM, "Box.m property found");
		}

		// 6. Kiểm tra enumEntries
		uint32_t colorId = p7Compiler.getTypeId("Color");
		CHECK(colorId != UINT32_MAX, "Color enum id resolved");
		auto colorMetaOpt = p7Compiler.getClass(colorId);
		CHECK(colorMetaOpt.has_value(), "getClass(Color) found");
		if (colorMetaOpt.has_value()) {
			const auto &colorMeta = *colorMetaOpt;
			CHECK(colorMeta.enumEntries.size() == 3, "Color enumEntries size == 3");
			std::vector<std::string> expectedColors = {"RED", "GREEN", "BLUE"};
			for (const auto &exp : expectedColors) {
				CHECK(std::find(colorMeta.enumEntries.begin(), colorMeta.enumEntries.end(), exp) !=
				          colorMeta.enumEntries.end(),
				      std::string("Color contains ") + exp);
			}
		}

		// 7. Kiểm tra getAliases()
		auto aliases = p7Compiler.getAliases();
		CHECK(!aliases.empty(), "getAliases is not empty");
		bool foundKotlinMath = false;
		for (const auto &alias : aliases) {
			if (alias.name == "kotlin.math") {
				foundKotlinMath = true;
				CHECK(alias.target == "Math", "kotlin.math target is Math");
			}
		}
		CHECK(foundKotlinMath, "found kotlin.math in getAliases()");

		// 8. Kiểm tra tương thích dữ liệu API cũ
		for (const char *typeName : {"Array", "String", "Map", "Set", "Math", "Json", "Time", "File"}) {
			uint32_t tid = p7Compiler.getTypeId(typeName);
			CHECK(tid != UINT32_MAX, std::string("Type exists: ") + typeName);
			auto cMetaOpt = p7Compiler.getClass(tid);
			CHECK(cMetaOpt.has_value(), std::string("ClassMeta exists: ") + typeName);
			if (cMetaOpt.has_value()) {
				auto expectedMembers = p7Compiler.getMembersForType(typeName);
				for (const auto &expected : expectedMembers) {
					bool hasMember = false;
					for (const auto &p : cMetaOpt->properties) {
						if (p.name == expected) {
							hasMember = true;
							break;
						}
					}
					if (!hasMember) {
						if (cMetaOpt->functions.find(expected) != cMetaOpt->functions.end()) {
							hasMember = true;
						}
					}
					CHECK(hasMember, std::string("P7 ClassMeta contains member: ") + expected + " in " + typeName);
				}
			}
		}

		// 9. Không thấy id -> None/nullopt, không ném lỗi
		auto nonExistentClass = p7Compiler.getClass(999999);
		CHECK(!nonExistentClass.has_value(), "getClass invalid id returns nullopt");
		auto nonExistentFunc = p7Compiler.getFunction(999999);
		CHECK(!nonExistentFunc.has_value(), "getFunction invalid id returns nullopt");

		if (ok) {
			passedCount++;
			std::cout << "Passed testReflectionMetadataApisP7\n";
		} else {
			std::cerr << "Failed testReflectionMetadataApisP7\n";
		}
		#undef CHECK
	}

	totalCount++;
	{
		bool ok = true;
		#define CHECK_INT(cond, msg) \
			if (!(cond)) { \
				std::cerr << "FAIL [testIntrinsicFunctionsReflection]: " << (msg) << "\n"; \
				ok = false; \
			}

		Autolang::ACompiler compiler;
		auto intrinsics = compiler.getIntrinsicFunctions();
		CHECK_INT(!intrinsics.empty(), "getIntrinsicFunctions is not empty");
		CHECK_INT(intrinsics.size() == 39, "getIntrinsicFunctions contains 39 intrinsics");

		ankerl::unordered_dense::map<std::string, Autolang::IntrinsicMeta> map;
		for (const auto &item : intrinsics) {
			map[item.name] = item;
		}

		// 1. listOf
		CHECK_INT(map.find("listOf") != map.end(), "listOf exists");
		if (map.find("listOf") != map.end()) {
			CHECK_INT(map["listOf"].returnClass == "Array", "listOf returnClass is Array");
			CHECK_INT(map["listOf"].elementFromArguments == true, "listOf elementFromArguments is true");
			CHECK_INT(map["listOf"].minArgs == 0, "listOf minArgs is 0");
			CHECK_INT(map["listOf"].maxArgs == -1, "listOf maxArgs is -1");
		}

		// 2. emptyList
		CHECK_INT(map.find("emptyList") != map.end(), "emptyList exists");
		if (map.find("emptyList") != map.end()) {
			CHECK_INT(map["emptyList"].returnClass == "Array", "emptyList returnClass is Array");
			CHECK_INT(map["emptyList"].elementFromArguments == false, "emptyList elementFromArguments is false");
			CHECK_INT(map["emptyList"].minArgs == 0, "emptyList minArgs is 0");
			CHECK_INT(map["emptyList"].maxArgs == 0, "emptyList maxArgs is 0");
		}

		// 3. mapOf
		CHECK_INT(map.find("mapOf") != map.end(), "mapOf exists");
		if (map.find("mapOf") != map.end()) {
			CHECK_INT(map["mapOf"].returnClass == "Map", "mapOf returnClass is Map");
			CHECK_INT(map["mapOf"].elementFromArguments == true, "mapOf elementFromArguments is true");
			CHECK_INT(map["mapOf"].minArgs == 0, "mapOf minArgs is 0");
			CHECK_INT(map["mapOf"].maxArgs == -1, "mapOf maxArgs is -1");
		}

		// 4. setOf
		CHECK_INT(map.find("setOf") != map.end(), "setOf exists");
		if (map.find("setOf") != map.end()) {
			CHECK_INT(map["setOf"].returnClass == "Set", "setOf returnClass is Set");
			CHECK_INT(map["setOf"].elementFromArguments == true, "setOf elementFromArguments is true");
			CHECK_INT(map["setOf"].minArgs == 0, "setOf minArgs is 0");
			CHECK_INT(map["setOf"].maxArgs == -1, "setOf maxArgs is -1");
		}

		// 5. intArrayOf
		CHECK_INT(map.find("intArrayOf") != map.end(), "intArrayOf exists");
		if (map.find("intArrayOf") != map.end()) {
			CHECK_INT(map["intArrayOf"].returnClass == "Array", "intArrayOf returnClass is Array");
			CHECK_INT(map["intArrayOf"].elementFromArguments == true, "intArrayOf elementFromArguments is true");
			CHECK_INT(map["intArrayOf"].minArgs == 0, "intArrayOf minArgs is 0");
			CHECK_INT(map["intArrayOf"].maxArgs == -1, "intArrayOf maxArgs is -1");
		}

		// 6. Đối chiếu với kết quả compile thực tế của compiler
		const char *testScript = R"###(
val resListOf = listOf(1, 2)
val resEmptyList = emptyList<Int>()
val resMapOf = mapOf(1 to 2)
val resSetOf = setOf(1, 2)
val resIntArrayOf = intArrayOf(1, 2)
val resPairOf = pairOf(1, 2)
val resSetOfNotNull = setOfNotNull(1, null)
)###";
		bool compOk = compiler.compile("test_intrinsics.al", testScript);
		CHECK_INT(compOk, "compiler compiled testScript successfully");

		auto checkVarClass = [&](const std::string &varName, const std::string &expectedClass) {
			uint32_t vid = compiler.getGlobalVariableId(varName);
			CHECK_INT(vid != UINT32_MAX, varName + " variable found");
			std::string typeStr = compiler.getGlobalVariableType(vid);
			CHECK_INT(typeStr.rfind(expectedClass, 0) == 0, varName + " resolved type begins with " + expectedClass + ", got: " + typeStr);
		};

		checkVarClass("resListOf", map["listOf"].returnClass);
		checkVarClass("resEmptyList", map["emptyList"].returnClass);
		checkVarClass("resMapOf", map["mapOf"].returnClass);
		checkVarClass("resSetOf", map["setOf"].returnClass);
		checkVarClass("resIntArrayOf", map["intArrayOf"].returnClass);
		checkVarClass("resPairOf", map["pairOf"].returnClass);
		checkVarClass("resSetOfNotNull", map["setOfNotNull"].returnClass);

		if (ok) {
			passedCount++;
			std::cout << "Passed testIntrinsicFunctionsReflection\n";
		} else {
			std::cerr << "Failed testIntrinsicFunctionsReflection\n";
		}
		#undef CHECK_INT
	}

	{
		totalCount++;
		Autolang::ACompiler compiler;
		auto scopeFuncs = compiler.getScopeFunctions();
		bool ok = (scopeFuncs.size() == 6);
		std::unordered_set<std::string> names;
		for (const auto &sf : scopeFuncs) {
			names.insert(sf.name);
		}
		ok = ok && names.count("let") && names.count("also") && names.count("apply") &&
		     names.count("run") && names.count("takeIf") && names.count("takeUnless");
		if (ok) {
			passedCount++;
			std::cout << "Passed testScopeFunctionsReflection\n";
		} else {
			std::cerr << "Failed testScopeFunctionsReflection\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler compiler;
		bool ok = true;

		// 1. Single letter class names colliding with stdlib generic parameters (Bug 2)
		const char *classTest = R"###(
class A(val x: Int)
class B(val y: String)
class C(val z: Double)
class T(val flag: Bool)

val a = A(42)
val b = B("hello")
val c = C(3.14)
val t = T(true)

val p = Pair(a.x, b.y)
val tr = Triple(a.x, b.y, c.z)
val arr: Array<T> = [t]

assert(p.first == 42, "Pair with class A")
assert(p.second == "hello", "Pair with class B")
assert(tr.first == 42 && tr.second == "hello" && tr.third == 3.14, "Triple with A, B, C")
assert(arr[0].flag == true, "Array with class T")
)###";
		bool compClass = compiler.compile("test_single_letter_classes.al", classTest);
		if (!compClass || compiler.hasError()) {
			ok = false;
			std::cerr << "Compilation failed for single letter classes A, B, C, T\n";
		} else {
			try {
				compiler.run();
			} catch (const std::exception &e) {
				ok = false;
				std::cerr << "Execution exception for single letter classes: " << e.what() << "\n";
			}
		}

		// 2. Scope functions with non-function arguments must fail compilation (Bug 1)
		const std::vector<std::string> invalidScopeCodes = {
			"val k = 5\nval m = k.let(5)",
			"val k = 5\nval m = k.also(5)",
			"val k = 5\nval m = k.apply(5)",
			"val k = 5\nval m = k.takeIf(5)",
			"val k = 5\nval m = k.takeUnless(5)",
			"val k = 5\nval m = k.run(5)",
			"val k = 5\nval m = with(k, 5)",
			"val k = 5\nval m = k.takeIf { 5 }",
		};

		for (const auto &code : invalidScopeCodes) {
			compiler.refresh();
			bool comp = compiler.compile("test_invalid_scope.al", code.c_str());
			if (comp && !compiler.hasError()) {
				ok = false;
				std::cerr << "Expected compile error for non-function scope argument but got success: " << code << "\n";
			}
		}

		// 3. Valid scope functions should succeed
		const char *validScopeCode = R"###(
val k = 5
val m1 = k.let { it * 2 }
val m2 = k.also { it }
val m3 = k.apply { }
val m4 = k.run { it + 10 }
val m5 = k.takeIf { it > 0 }
val m6 = k.takeUnless { it < 0 }
assert(m1 == 10 && m2 == 5 && m3 == 5 && m4 == 15 && m5 == 5 && m6 == 5, "valid scope functions")
)###";
		compiler.refresh();
		bool compValid = compiler.compile("test_valid_scope.al", validScopeCode);
		if (!compValid || compiler.hasError()) {
			ok = false;
			std::cerr << "Compilation failed for valid scope functions\n";
		} else {
			try {
				compiler.run();
			} catch (const std::exception &e) {
				ok = false;
				std::cerr << "Execution exception for valid scope functions: " << e.what() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testSingleLetterClassesAndScopeFunctionsValidation\n";
		} else {
			std::cerr << "Failed testSingleLetterClassesAndScopeFunctionsValidation\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		// 1. P8 Minimal case: when branch with less-than condition
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val a = 1
val t = 50
val r = when {
    a < t -> "LT"
    else -> "GE"
}
assert(r == "LT", "when branch a < t")
)###";
			bool res = comp.compileAndRun("test_p8_minimal.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling minimal when case: " << comp.getLastError() << "\n";
			}
		}

		// 2. P8 when branch with nullable and logical OR, plus C14 benchmark scenario
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
fun getProfileId(name: String): Int? {
    if (name == "Alice") return 123
    return null
}
fun getProfileScore(id: Int): Int? {
    if (id == 123) return 40
    return null
}

val stepIdResult = getProfileId("Alice")
val stepScoreResult = if (stepIdResult != null) getProfileScore(stepIdResult) else null
val thresholdScore = 50
val finalResult = when {
    stepIdResult == null -> "NO_PROFILE"
    stepScoreResult == null || stepScoreResult < thresholdScore -> "FAIL"
    else -> "PASS"
}
assert(finalResult == "FAIL", "C14 finalResult == FAIL")
)###";
			bool res = comp.compileAndRun("test_p8_c14.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling C14 case: " << comp.getLastError() << "\n";
			}
		}

		// 3. P8 if (a < t), a < t && t > a, and println(a < t)
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val a = 1
val t = 50
val rIf = if (a < t) "YES" else "NO"
assert(rIf == "YES", "if a < t")

val rLogic = a < t && t > a
assert(rLogic == true, "a < t && t > a")

fun helperCheck(v: Bool): Bool = v
assert(helperCheck(a < t) == true, "call with a < t")
)###";
			bool res = comp.compileAndRun("test_p8_casual.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling casual cases: " << comp.getLastError() << "\n";
			}
		}

		// 4. P8 Existing generic constructs must remain fully functional
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
typealias IntList = Array<Int>
class Box<T, R>(val item: T, val tag: R)
class NumBox<T extends Box<Int, String>, R>(val box: T, val extra: R)

fun <T> idGeneric(x: T): T = x

val arr = Array<Int>()
arr.push(42)
assert(arr[0] == 42, "Array<Int>()")

val map = Map<String, Array<Int>>()
map["key"] = arr
assert(map["key"] != null && map["key"]![0] == 42, "Map<String, Array<Int>>()")

val s = Set<String>()
s.add("autolang")
assert(s.has("autolang"), "Set<String>()")

val b = Box<Int, String>(10, "tag")
assert(b.item == 10 && b.tag == "tag", "Box<T, R>")

val nb = NumBox<Box<Int, String>, Bool>(b, true)
assert(nb.box.item == 10 && nb.extra == true, "NumBox with extends")

val genericCallRes = idGeneric<Int>(99)
assert(genericCallRes == 99, "idGeneric<Int>")

val idAliased: IntList = [1, 2, 3]
assert(idAliased.size() == 3, "typealias IntList")
)###";
			bool res = comp.compileAndRun("test_p8_generics.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling generics case: " << comp.getLastError() << "\n";
			}
		}

		// 5. P8 Syntax error robustness: must return false with error message, no crash
		{
			const std::vector<std::string> syntaxErrorCodes = {
				"val x = Array<Int>",                    // Standalone generic type without constructor
				"val y = when {\n    a < < -> 1\n}",      // Malformed operator inside when condition
				"val z = if (a < ) 1 else 2",             // Incomplete comparison in if condition
				"val bad = 10 < < 20",                    // Consecutive less-than operators
			};

			for (const auto &badCode : syntaxErrorCodes) {
				Autolang::ACompiler comp;
				comp.setOnError([](std::string_view) {});
				bool res = comp.compileAndRun("test_syntax_error.al", badCode.c_str());
				if (res != false) {
					ok = false;
					std::cerr << "P8: Expected compileAndRun to return false for syntax error: " << badCode << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP8LessThanAmbiguityAndNoCrash\n";
		} else {
			std::cerr << "Failed testP8LessThanAmbiguityAndNoCrash\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		// 1. P9 Minimal case: if condition with safe call and elvis in parentheses
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val r = "ab"
var m: String? = null
if (r.length > (m?.length ?: 0)) {
    m = r
}
assert(m == "ab", "P9 minimal if with parentheses")
)###";
			bool res = comp.compileAndRun("test_p9_minimal.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running minimal case with parens\n";
			}
		}

		// 2. P9 Minimal case: without parentheses
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val r = "ab"
var m: String? = null
if (r.length > m?.length ?: 0) {
    m = r
}
assert(m == "ab", "P9 minimal if without parentheses")
)###";
			bool res = comp.compileAndRun("test_p9_minimal_no_paren.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running minimal case without parens\n";
			}
		}

		// 3. P9 Loop over street names to find longest
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val streets = ["Le Loi", "Hai Ba Trung", "Ba Dinh"]
var longest: String? = null
for (s in streets) {
    if (longest == null || s.length > (longest?.length ?: 0)) {
        longest = s
    }
}
assert(longest == "Hai Ba Trung", "P9 longest street name")
)###";
			bool res = comp.compileAndRun("test_p9_street_loop.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running street loop\n";
			}
		}

		// 4. P9 while loop with safe call
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
var x: String? = "a"
var count = 0
while ((x?.length ?: 0) < 3) {
    x = x + "a"
    count = count + 1
}
assert(count == 2 && x == "aaa", "P9 while with safe call")
)###";
			bool res = comp.compileAndRun("test_p9_while_safe.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running while with safe call\n";
			}
		}

		// 5. P9 when condition with safe call
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
var s: String? = "hello"
val res = when {
    (s?.length ?: 0) > 3 -> "LONG"
    else -> "SHORT"
}
assert(res == "LONG", "P9 when with safe call")
)###";
			bool res = comp.compileAndRun("test_p9_when_safe.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running when with safe call\n";
			}
		}

		// 6. P9 Safe call chaining, ?.let, and elvis return
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
class Item(val score: Int?)
class Wrapper(val item: Item?)

val w: Wrapper? = Wrapper(Item(10))
val score = w?.item?.score ?: 0
assert(score == 10, "P9 safe call chain")

val letRes = w?.item?.let { it.score ?: 0 } ?: -1
assert(letRes == 10, "P9 safe call let")

fun testElvisReturn(arg: String?): Int {
    val len = arg?.length ?: return -1
    return len
}
assert(testElvisReturn(null) == -1, "P9 elvis return on null")
assert(testElvisReturn("test") == 4, "P9 elvis return with value")
)###";
			bool res = comp.compileAndRun("test_p9_chain_and_elvis.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running chain and elvis\n";
			}
		}

		// 7. P9 VM crash does not corrupt compiler (recovery test on same compiler instance)
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			// First run: crash via runtime division by zero
			const char *crashCode = R"###(
var zero = 0
val x = 100 / zero
)###";
			bool crashRes = comp.compileAndRun("test_crash.al", crashCode);
			if (crashRes != false || !comp.hasException()) {
				ok = false;
				std::cerr << "P9: Expected crash run to fail with hasException == true\n";
			}

			// Second run on the EXACT same compiler instance
			const char *okCode = R"###(
val res = 1 + 2
assert(res == 3, "1 + 2 == 3")
)###";
			bool okRes = comp.compileAndRun("test_ok.al", okCode);
			if (!okRes || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Recovery run failed on reused compiler instance\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP9SafeCallInConditionAndVMRecovery\n";
		} else {
			std::cerr << "Failed testP9SafeCallInConditionAndVMRecovery\n";
		}
	}

	// ==================== P10. Lambda Return and If/When Branch Expressions ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// 1. Untyped/typed lambda return in void/untyped function must fail compilation without crash
		const char *p10ErrCodes[] = {
			"fun f(x: Int) {\n    return {| y | x + y }\n}\n",
			"fun f(x: Int) {\n    return { y: Int -> x + y }\n}\n",
			"fun f() {\n    return { 42 }\n}\n",
			"class C {\n    fun f(x: Int) {\n        return {| y | x + y }\n    }\n}\n"
		};
		for (size_t i = 0; i < sizeof(p10ErrCodes) / sizeof(p10ErrCodes[0]); ++i) {
			comp.refresh();
			bool res = comp.compile("test_p10_bug1.al", p10ErrCodes[i]);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P10: Expected compile error on lambda return in void function index " << i << "\n";
			}
		}

		// Valid closure call
		{
			comp.refresh();
			const char *codeValid = R"###(
fun f(x: Int): (Int) -> Int {
    return {| y | x + y }
}
val g = f(10)
assert(g(20) == 30, "P10 top-level closure call")

class Cls {
    fun f(x: Int): (Int) -> Int {
        return {| y | x + y }
    }
}
val obj = Cls()
val h = obj.f(100)
assert(h(50) == 150, "P10 class method closure call")
)###";
			bool res = comp.compileAndRun("test_p10_bug1_call.al", codeValid);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed valid closure call\n";
			}
		}

		// 2. If/when branch expressions with map
		{
			comp.refresh();
			const char *codeIf = R"###(
val y = if (true) {
    listOf(1).map { a -> a }
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 if branch map lambda")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_if.al", codeIf);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed if expression ending with map\n";
			}
		}

		{
			comp.refresh();
			const char *codeWhen = R"###(
val x = 1
val y = when (x) {
    1 -> { listOf(1).map { a -> a } }
    else -> listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 when branch map lambda")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_when.al", codeWhen);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed when expression ending with map\n";
			}
		}

		{
			comp.refresh();
			const char *codeVar = R"###(
val z = listOf(1)
val y = if (true) {
    z.map { a -> a }
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 var z map in if")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_var.al", codeVar);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed var z map in if\n";
			}
		}

		{
			comp.refresh();
			const char *codeBefore = R"###(
val y = if (true) {
    val q = listOf(1).map { a -> a }
    q
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 statement before last expression")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_before.al", codeBefore);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed statement before last expression\n";
			}
		}

		{
			comp.refresh();
			const char *codeNoVal = R"###(
val y = if (true) {
    println(1)
} else {
    2
}
)###";
			bool res = comp.compile("test_p10_bug2_noval.al", codeNoVal);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P10: Expected rejection on if-branch truly without return value\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP10LambdaReturnAndIfBranchExpressions\n";
		} else {
			std::cerr << "Failed testP10LambdaReturnAndIfBranchExpressions\n";
		}
	}

	// ==================== P11. Function as Value and Generic Inference ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		{
			comp.refresh();
			const char *code1 = "fun g(): Int {\n    return 1\n}\nfun <T> k(x: T) {\n    println(1)\n}\nk(g)\n";
			bool res = comp.compile("test_p11_bug1.al", code1);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on generic k(g)\n";
			}
		}

		{
			comp.refresh();
			const char *codeColon = "fun g(): Int {\n    return 1\n}\nfun <T> k(x: T) {\n    println(1)\n}\nk(::g)\n";
			bool res = comp.compile("test_p11_colon.al", codeColon);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on generic k(::g)\n";
			}
		}

		{
			comp.refresh();
			const char *code2 = "fun g(): Int {\n    return 1\n}\nval n = g + 1\n";
			bool res = comp.compile("test_p11_bug2.al", code2);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on g + 1\n";
			}
		}

		{
			comp.refresh();
			const char *code3 = "fun g(x: Int): Int {\n    return x\n}\nval b = [1, 2].contains(g)\n";
			bool res = comp.compile("test_p11_bug3.al", code3);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on [1, 2].contains(g)\n";
			}
		}

		// Neighbor errors
		const char *neighborErrCodes[] = {
			"fun g(): Int { return 1 }; val b = (g == g)",
			"fun g(): Int { return 1 }; val b = g - 1",
			"fun g(): Int { return 1 }; val b = -g",
			"fun g(): Int { return 1 }; val b = !g",
			"fun g(x: Int): Int { return x }; val idx = [1, 2].indexOf(g)",
			"val m = mutableListOf(1); fun g(): Int { return 1 }; val r = m.remove(g)"
		};
		for (const auto &code : neighborErrCodes) {
			comp.refresh();
			bool res = comp.compile("test_p11_neighbor_err.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on: " << code << "\n";
			}
		}

		// Neighbor valid
		{
			comp.refresh();
			const char *codeNeighborValid = "fun g(): Int { return 1 }\nval s = \"a\" + g\nfun <T> k(x: List<T>) { println(1) }\nk(listOf(g))\nval c = listOf(g).contains(g)\n";
			bool res = comp.compile("test_p11_neighbor_valid.al", codeNeighborValid);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on \"a\" + g, k(listOf(g)) and listOf(g).contains(g)\n";
			}
		}

		// Existing valid
		{
			comp.refresh();
			const char *codeExistingValid = R"###(
fun g(): Int { return 1 }
val h = g
val arr = [g]
val lst = listOf(g)
println("${g}")
val x: () -> Int = g
fun k(f: () -> Int) { assert(f() == 1, "f() == 1") }
k(g)
fun gFilter(x: Int): Boolean { return x > 1 }
val resFilter = [1, 2].filter(gFilter)
assert(resFilter.size == 1 && resFilter[0] == 2, "filter(g)")
fun gFold(a: Int, b: Int): Int { return a + b }
val resFold = [1, 2].fold(0, gFold)
assert(resFold == 3, "fold(0, g)")
)###";
			bool res = comp.compileAndRun("test_p11_existing_valid.al", codeExistingValid);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P11: Existing valid cases must succeed\n";
			}
		}

		// Existing invalid
		const char *existingErrCodes[] = {
			"fun g(): Int { return 1 }; fun k(x: Int) {}; k(g)",
			"fun g(): Int { return 1 }; println(::g)",
			"fun g(): Int { return 1 }; val n: Int = g",
			"fun g(): Int { return 1 }; fun f(): Int { return g }",
			"fun g(x: Int): Int { return x }; val res = [1, 2].filter(g)"
		};
		for (const auto &code : existingErrCodes) {
			comp.refresh();
			bool res = comp.compile("test_p11_existing_err.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected rejection on existing invalid: " << code << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP11FunctionAsValueNoCrashAndGenericInference\n";
		} else {
			std::cerr << "Failed testP11FunctionAsValueNoCrashAndGenericInference\n";
		}
	}

	// ==================== P12. Implicit It with Outer Capture ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const char *mandatoryCodes[] = {
			"fun f(xs: List<Int>) { xs.forEach { val y = xs } }",
			"fun f(xs: List<Int>) { xs.forEach { println(\"a$xs\") } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = xs.toString() } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a\"\nprintln(xs) } }",
			"fun f(xs: List<Int>) { val n = 1\nxs.forEach { val y = \"a$n\" } }",
			"fun f(xs: List<Int>) { xs.map { val y = \"a$xs\" } }"
		};
		for (const auto &code : mandatoryCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_mandatory.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on mandatory case: " << code << "\n";
			}
		}

		const char *existingCodes[] = {
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a$it\" } }",
			"fun f(xs: List<Int>) { xs.forEach { x -> val y = \"a$xs\" } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a\" } }",
			"fun f(xs: List<Int>) { val y = \"a$xs\" }"
		};
		for (const auto &code : existingCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_existing.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on existing case: " << code << "\n";
			}
		}

		const char *additionalCodes[] = {
			"fun f(xs: List<Int>) { val g: (Int) -> Unit = { println(xs) } }",
			"fun h(f: (Int) -> Int) {}; fun f() { val n = 1; h { n } }",
			"fun f(xs: List<Int>) { run { xs.size } }",
			"fun f(xs: List<Int>) { xs.filter { xs.size > 1 } }",
			"fun f(xs: List<Int>, ys: List<Int>) { xs.forEach { ys.forEach { println(xs) } } }"
		};
		for (const auto &code : additionalCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_additional.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on additional case: " << code << "\n";
			}
		}

		const char *invalidCodes[] = {
			"fun f() { val g: () -> Unit = { println(it) } }",
			"fun f(xs: List<Int>) { xs.forEach { a, b, c -> println(xs) } }",
			"fun f(xs: List<Int>) { xs.map { a, b -> println(xs) } }"
		};
		for (const auto &code : invalidCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_invalid.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation error on invalid case: " << code << "\n";
			}
		}

		{
			comp.refresh();
			const char *runtimeCode = R"###(
val xs = [1, 2]
var sum = 0
xs.forEach { val y = xs; sum += y.size }
assert(sum == 4, "p12 runtime forEach capture xs")

val ys = [10, 20]
var nestedCount = 0
xs.forEach { ys.forEach { nestedCount += xs.size } }
assert(nestedCount == 8, "p12 runtime nested forEach")

val mapped = xs.map { xs.size }
assert(mapped.size == 2 && mapped[0] == 2 && mapped[1] == 2, "p12 runtime map capture xs")

fun h(f: (Int) -> Int): Int {
    return f(5)
}
val n = 100
val hRes = h { n }
assert(hRes == 100, "p12 runtime h { n }")

val filtered = xs.filter { xs.size > 1 }
assert(filtered.size == 2, "p12 runtime filter")

val rVal = run { xs.size }
assert(rVal == 2, "p12 runtime run")

var gFlag = 0
val g: (Int) -> Unit = { gFlag += xs.size }
g(42)
assert(gFlag == 2, "p12 runtime g closure call")
)###";
			bool res = comp.compileAndRun("test_p12_runtime.al", runtimeCode);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P12: Failed runtime execution test\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP12ImplicitItWithOuterCapture\n";
		} else {
			std::cerr << "Failed testP12ImplicitItWithOuterCapture\n";
		}
	}

	// ==================== P13. Semantic API ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// 1. checkScript
		{
			auto res = comp.checkScript("val a: Int = 1\nval b: String = a\n");
			if (res.ok) {
				ok = false;
				std::cerr << "P13: checkScript expected ok=false\n";
			}
			if (res.diagnostics.empty()) {
				ok = false;
				std::cerr << "P13: checkScript expected at least 1 diagnostic\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.line != 2 || d.col != 17 || d.code != "TYPE_MISMATCH") {
					ok = false;
					std::cerr << "P13: Expected line=2, col=17, code=TYPE_MISMATCH, got line="
					          << d.line << ", col=" << d.col << ", code=" << d.code << "\n";
				}
			}
		}

		// 2. getScriptSymbols
		{
			auto syms = comp.getScriptSymbols("class A { fun <T> m(x: T): T = x }\nfun g(): Int = 1\nfun h() = \"a\"\n");
			if (!syms) {
				ok = false;
				std::cerr << "P13: getScriptSymbols returned null\n";
			} else {
				bool foundA = false, foundG = false, foundH = false;
				for (const auto &c : syms->classes) {
					if (c.name == "A") {
						foundA = true;
						auto itM = c.functions.find("m");
						if (itM == c.functions.end() || itM->second.empty()) {
							ok = false;
							std::cerr << "P13: class A missing method m\n";
						} else {
							if (itM->second[0].generics.empty()) {
								ok = false;
								std::cerr << "P13: method m missing generic T\n";
							}
						}
					}
				}
				if (!foundA) {
					ok = false;
					std::cerr << "P13: class A not found in script symbols\n";
				}
				for (const auto &f : syms->functions) {
					if (f.name == "g") {
						foundG = true;
						if (f.returnType.name != "Int") {
							ok = false;
							std::cerr << "P13: function g returnType not Int, got: " << f.returnType.name << "\n";
						}
					}
					if (f.name == "h") {
						foundH = true;
						if (f.returnType.name != "String") {
							ok = false;
							std::cerr << "P13: function h returnType not String, got: " << f.returnType.name << "\n";
						}
					}
				}
				if (!foundG || !foundH) {
					ok = false;
					std::cerr << "P13: function g or h not found in script symbols\n";
				}
			}
		}

		// 3. typeOf & diagnostics checks
		{
			auto t1 = comp.typeOf("listOf(1).map { it }", 1, 10);
			if (!t1.has_value()) {
				ok = false;
				std::cerr << "P13: typeOf listOf(1).map { it } returned null\n";
			} else if (t1->name != "List" && t1->name != "Array") {
				ok = false;
				std::cerr << "P13: typeOf listOf(1).map { it } expected List<Int>, got " << t1->name << "\n";
			}

			auto t2 = comp.typeOf("val n = 1 as Int?\nn\n", 2, 2);
			if (!t2.has_value()) {
				ok = false;
				std::cerr << "P13: typeOf n returned null\n";
			} else if (t2->name != "Int" || !t2->nullable) {
				ok = false;
				std::cerr << "P13: typeOf n expected Int?, got " << t2->name << ", nullable=" << t2->nullable << "\n";
			}

			// Diagnostic error codes
			auto rUnres = comp.checkScript("val x = undefinedVar\n");
			if (rUnres.diagnostics.empty() || rUnres.diagnostics[0].code != "UNRESOLVED_NAME") {
				ok = false;
				std::cerr << "P13: checkScript expected UNRESOLVED_NAME error\n";
			} else if (rUnres.diagnostics[0].col != 9) {
				ok = false;
				std::cerr << "P13: UNRESOLVED_NAME expected col=9, got " << rUnres.diagnostics[0].col << "\n";
			}

			auto rNull = comp.checkScript("var s: String? = null\nval l = s.length\n");
			if (rNull.diagnostics.empty() || rNull.diagnostics[0].code != "NULLABLE_NOT_CHECKED") {
				ok = false;
				std::cerr << "P13: checkScript expected NULLABLE_NOT_CHECKED error\n";
			} else if (rNull.diagnostics[0].col != 9) {
				ok = false;
				std::cerr << "P13: NULLABLE_NOT_CHECKED expected col=9, got " << rNull.diagnostics[0].col << "\n";
			}

			auto rInfer = comp.checkScript("val f = { x -> x }\n");
			if (rInfer.diagnostics.empty() || rInfer.diagnostics[0].code != "CANNOT_INFER_TYPE_PARAM") {
				ok = false;
				std::cerr << "P13: checkScript expected CANNOT_INFER_TYPE_PARAM error\n";
			} else if (rInfer.diagnostics[0].col != 11) {
				ok = false;
				std::cerr << "P13: CANNOT_INFER_TYPE_PARAM expected col=11, got " << rInfer.diagnostics[0].col << "\n";
			}

			auto rMismatch = comp.checkScript("val f: (Int) -> Int = { a, b -> a + b }\n");
			if (rMismatch.diagnostics.empty() || rMismatch.diagnostics[0].code != "TYPE_MISMATCH") {
				ok = false;
				std::cerr << "P13: checkScript expected lambda param count error\n";
			}

			// Position queries
			auto tMap21 = comp.typeOf("listOf(1).map { it }", 1, 21);
			if (!tMap21.has_value()) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 21) failed\n";
			}
			auto tMap20 = comp.typeOf("listOf(1).map { it }", 1, 20);
			if (!tMap20.has_value()) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 20) failed\n";
			}
			auto tMap19 = comp.typeOf("listOf(1).map { it }", 1, 19);
			if (!tMap19.has_value() || tMap19->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 19) expected Int, got "
				          << (tMap19.has_value() ? tMap19->name : "null") << "\n";
			}

			const char *codeA = "val a = 1\nprintln(a)\n";
			auto tA1 = comp.typeOf(codeA, 1, 5);
			if (!tA1.has_value() || tA1->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: val a at (1, 5) expected Int\n";
			}
			auto tA2 = comp.typeOf(codeA, 1, 10);
			if (!tA2.has_value() || tA2->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: 1 at (1, 10) expected Int\n";
			}
			auto tA3 = comp.typeOf(codeA, 2, 10);
			if (!tA3.has_value() || tA3->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: a at (2, 10) expected Int\n";
			}

			const char *codeS = "val s = \"ab\"\ns.length\n";
			auto tSlen = comp.typeOf(codeS, 2, 9);
			if (!tSlen.has_value() || tSlen->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: s.length at (2, 9) expected Int\n";
			}
			auto tS = comp.typeOf(codeS, 2, 2);
			if (!tS.has_value() || tS->name != "String") {
				ok = false;
				std::cerr << "P13 typeOf: s at (2, 2) expected String\n";
			}

			auto tGenericId = comp.typeOf("fun <T> id(x: T): T = x\nid(\"q\")\n", 2, 8);
			if (!tGenericId.has_value() || tGenericId->name != "String") {
				ok = false;
				std::cerr << "P13 typeOf: id(\"q\") at (2, 8) expected String, got "
				          << (tGenericId.has_value() ? tGenericId->name : "null") << "\n";
			}

			auto tWhitespace = comp.typeOf("val a = 1\n", 1, 8);
			if (tWhitespace.has_value()) {
				ok = false;
				std::cerr << "P13 typeOf: whitespace (1, 8) expected null, got " << tWhitespace->name << "\n";
			}

			const char *codeOtherErr = "val a = 1\nval bad: Int = \"str\"\nprintln(a)\n";
			auto tOther = comp.typeOf(codeOtherErr, 3, 10);
			if (!tOther.has_value() || tOther->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: error on other line returned wrong type\n";
			}

			// P13b ca nghiem thu:
			const char *codeForG = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) { val y = x }\n";
			auto tForX = comp.typeOf(codeForG, 2, 32);
			if (!tForX.has_value() || tForX->name != "Int" || !tForX->nullable) {
				ok = false;
				std::cerr << "P13b: typeOf for (x in g()) at (2, 32) expected Int?, got "
				          << (tForX.has_value() ? tForX->name : "null") << "\n";
			}

			const char *codeSmartInside = "fun f(n: Int?) {\n if (n != null) { val y = n }\n}\n";
			auto tSmartIn = comp.typeOf(codeSmartInside, 2, 30);
			if (!tSmartIn.has_value() || tSmartIn->name != "Int" || tSmartIn->nullable) {
				ok = false;
				std::cerr << "P13b: smart cast in if expected Int (nullable=false), got nullable="
				          << (tSmartIn.has_value() ? (tSmartIn->nullable ? "true" : "false") : "null") << "\n";
			}

			const char *codeSmartOutside = "fun f(n: Int?) {\n if (n != null) {\n  val y = n\n }\n val z = n\n}\n";
			auto tSmartOut = comp.typeOf(codeSmartOutside, 5, 11);
			if (!tSmartOut.has_value() || tSmartOut->name != "Int" || !tSmartOut->nullable) {
				ok = false;
				std::cerr << "P13b: outside if expected Int? (nullable=true)\n";
			}

			const char *codeUnclosed = "fun f() {\n  val a = 1\n";
			auto tUnclosed = comp.typeOf(codeUnclosed, 2, 8);
			if (!tUnclosed.has_value() || tUnclosed->name != "Int") {
				ok = false;
				std::cerr << "P13b: unclosed code expected Int\n";
			}

			// ScopeAt co ban
			const char *codeScFe = "fun f(p: Int) { val a = \"s\"\n  listOf(1).forEach { \n";
			auto scFe = comp.scopeAt(codeScFe, 2, 23);
			bool hasP = false, hasA = false, hasIt = false;
			for (const auto &v : scFe) {
				if (v.name == "p" && v.type.name == "Int") hasP = true;
				if (v.name == "a" && v.type.name == "String") hasA = true;
				if (v.name == "it" && v.type.name == "Int") hasIt = true;
			}
			if (!hasP || !hasA || !hasIt) {
				ok = false;
				std::cerr << "P13c: scopeAt forEach expected p: Int, a: String, it: Int; got hasP="
				          << hasP << ", hasA=" << hasA << ", hasIt=" << hasIt << "\n";
			}

			const char *codeScMap = "val mp: Map<String, Int?> = mapOf(\"k\" to 1)\nfor ((k, v) in mp) { \n";
			auto scMap = comp.scopeAt(codeScMap, 2, 22);
			bool hasK = false, hasV = false;
			for (const auto &v : scMap) {
				if (v.name == "k" && v.type.name == "String" && !v.type.nullable) hasK = true;
				if (v.name == "v" && v.type.name == "Int" && v.type.nullable) hasV = true;
			}
			if (!hasK || !hasV) {
				ok = false;
				std::cerr << "P13c: scopeAt Map destructure expected k: String, v: Int?; got hasK="
				          << hasK << ", hasV=" << hasV << "; varsMap.size=" << scMap.size() << "\n";
				for (const auto &v : scMap) {
					std::cerr << "  var: " << v.name << ", type: " << v.type.name << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP13SemanticAPI\n";
		} else {
			std::cerr << "Failed testP13SemanticAPI\n";
		}
	}

	// ==================== P13c. ScopeAt Semantic Tests ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// Ca 1: fun f(p: Int) { val a = "s"\n  
		{
			const char *code1 = "fun f(p: Int) { val a = \"s\"\n  ";
			auto vars1 = comp.scopeAt(code1, 2, 3);
			bool c1P = false, c1A = false;
			for (const auto &v : vars1) {
				if (v.name == "p" && v.type.name == "Int") c1P = true;
				if (v.name == "a" && v.type.name == "String") c1A = true;
			}
			if (!c1P || !c1A) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 1 expected p: Int, a: String; got c1P=" << c1P << ", c1A=" << c1A << "\n";
			}
		}

		// Ca 2: fun f(x: String) {\n  val q = 1\n  \n}\n
		{
			const char *code2 = "fun f(x: String) {\n  val q = 1\n  \n}\n";
			auto vars2 = comp.scopeAt(code2, 3, 3);
			bool c2X = false, c2Q = false;
			for (const auto &v : vars2) {
				if (v.name == "x" && v.type.name == "String") c2X = true;
				if (v.name == "q" && v.type.name == "Int") c2Q = true;
			}
			if (!c2X || !c2Q) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 2 expected x: String, q: Int; got c2X=" << c2X << ", c2Q=" << c2Q << "\n";
			}
		}

		// Ca 3: val x = 1\nfun f(x: String) { 
		{
			const char *code3 = "val x = 1\nfun f(x: String) { ";
			auto vars3 = comp.scopeAt(code3, 2, 20);
			bool c3XStr = false, c3XInt = false;
			for (const auto &v : vars3) {
				if (v.name == "x" && v.type.name == "String") c3XStr = true;
				if (v.name == "x" && v.type.name == "Int") c3XInt = true;
			}
			if (!c3XStr || c3XInt) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 3 expected x: String (shadowing x: Int); got c3XStr=" << c3XStr << ", c3XInt=" << c3XInt << "\n";
			}
		}

		// Ca 4: val x = 1\nfun f() {\n val x = "s"\n \n}\n
		{
			const char *code4 = "val x = 1\nfun f() {\n val x = \"s\"\n \n}\n";
			auto vars4 = comp.scopeAt(code4, 4, 2);
			bool c4XStr = false, c4XInt = false;
			for (const auto &v : vars4) {
				if (v.name == "x" && v.type.name == "String") c4XStr = true;
				if (v.name == "x" && v.type.name == "Int") c4XInt = true;
			}
			if (!c4XStr || c4XInt) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 4 expected x: String (shadowing x: Int); got c4XStr=" << c4XStr << ", c4XInt=" << c4XInt << "\n";
			}
		}

		// Smart cast tại dòng trống trong if
		{
			const char *codeIf = "fun f(n: Int?) {\n  if (n != null) {\n    \n  }\n}\n";
			auto varsIf = comp.scopeAt(codeIf, 3, 5);
			bool ifN = false;
			for (const auto &v : varsIf) {
				if (v.name == "n" && v.type.name == "Int" && !v.type.nullable) ifN = true;
			}
			if (!ifN) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in if expected n: Int (nullable=false)\n";
			}
		}

		// Biến lặp tại dòng trống trong for
		{
			const char *codeFor = "fun f() {\n  for (item in listOf(1, 2)) {\n    \n  }\n}\n";
			auto varsFor = comp.scopeAt(codeFor, 3, 5);
			bool forItem = false;
			for (const auto &v : varsFor) {
				if (v.name == "item" && v.type.name == "Int") forItem = true;
			}
			if (!forItem) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in for expected item: Int\n";
			}
		}

		// Biến lambda nhiều dòng tại dòng trống
		{
			const char *codeLam = "fun f() {\n  listOf(\"hello\").forEach {\n    \n  }\n}\n";
			auto varsLam = comp.scopeAt(codeLam, 3, 5);
			bool lamIt = false;
			for (const auto &v : varsLam) {
				if (v.name == "it" && v.type.name == "String") lamIt = true;
			}
			if (!lamIt) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in multiline lambda expected it: String\n";
			}
		}

		// Vị trí sau '}' đóng hàm không thấy tham số hoặc biến hàm
		{
			const char *codeAfter = "fun f(p: Int) {\n  val a = 1\n}\n\n";
			auto varsAfter = comp.scopeAt(codeAfter, 4, 1);
			bool hasAfterP = false, hasAfterA = false;
			for (const auto &v : varsAfter) {
				if (v.name == "p") hasAfterP = true;
				if (v.name == "a") hasAfterA = true;
			}
			if (hasAfterP || hasAfterA) {
				ok = false;
				std::cerr << "P13c: scopeAt after closing brace of function should not contain parameter p or local a\n";
			}
		}

		// Ca nghiệm thu: Smart cast không rò ra ngoài if
		{
			const char *codeNoLeak = "fun f(n: Int?) {\n if (n != null) { }\n val z = n\n}\n";
			auto tNoLeak = comp.typeOf(codeNoLeak, 3, 11);
			if (!tNoLeak.has_value() || tNoLeak->name != "Int" || !tNoLeak->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast leaked outside if, expected Int?, nullable=true\n";
			}
		}

		// Ca nghiệm thu: Smart cast sau ?: return
		{
			const char *codeElvis = "fun f(n: Int?) {\n val x = n ?: return\n val z = n\n}\n";
			auto tElvis = comp.typeOf(codeElvis, 3, 11);
			if (!tElvis.has_value() || tElvis->name != "Int" || tElvis->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast after ?: return expected Int, nullable=false\n";
			}
		}

		// Ca nghiệm thu: Smart cast sau if (n == null) return
		{
			const char *codeGuard = "fun f(n: Int?) {\n if (n == null) return\n val z = n\n}\n";
			auto tGuard = comp.typeOf(codeGuard, 3, 11);
			if (!tGuard.has_value() || tGuard->name != "Int" || tGuard->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast after if == null return expected Int, nullable=false\n";
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf trong for ở cấp file
		{
			const char *codeFileXs = "val xs = listOf<Int?>(1)\nfor (x in xs) {\n  \n}\n";
			auto vars = comp.scopeAt(codeFileXs, 3, 3);
			bool hasXs = false, hasX = false;
			for (const auto &v : vars) {
				if (v.name == "xs") hasXs = true;
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasX = true;
			}
			if (!hasXs || !hasX) {
				ok = false;
				std::cerr << "P13c: scopeAt in file scope for expected xs, x: Int? (nullable=true)\n";
			}
			auto tX = comp.typeOf(codeFileXs, 2, 6);
			if (!tX.has_value() || tX->name != "Int" || !tX->nullable) {
				ok = false;
				std::cerr << "P13c: typeOf x in file scope for expected Int? (nullable=true)\n";
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf trong for trong hàm
		{
			const char *codeFnXs = "fun f() {\n  val xs = listOf<Int?>(1)\n  for (x in xs) {\n    \n  }\n}\n";
			auto vars = comp.scopeAt(codeFnXs, 4, 5);
			bool hasXs = false, hasX = false;
			for (const auto &v : vars) {
				if (v.name == "xs") hasXs = true;
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasX = true;
			}
			if (!hasXs || !hasX) {
				ok = false;
				std::cerr << "P13c: scopeAt in function scope for expected xs, x: Int? (nullable=true)\n";
			}
			auto tX = comp.typeOf(codeFnXs, 3, 8);
			if (!tX.has_value() || tX->name != "Int" || !tX->nullable) {
				ok = false;
				std::cerr << "P13c: typeOf x in function scope for expected Int? (nullable=true)\n";
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf với g() và mp
		{
			const char *codeFileG = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) {\n  \n}\n";
			auto varsG = comp.scopeAt(codeFileG, 3, 3);
			bool hasXG = false;
			for (const auto &v : varsG) {
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasXG = true;
			}
			if (!hasXG) {
				ok = false;
				std::cerr << "P13c: scopeAt in for (x in g()) expected x: Int? (nullable=true)\n";
			}

			const char *codeFileMp = "val mp: Map<String, Int?> = mapOf(\"k\" to 1)\nfor ((k, v) in mp) {\n  \n}\n";
			auto varsMp = comp.scopeAt(codeFileMp, 3, 3);
			bool hasKMp = false, hasVMp = false;
			for (const auto &v : varsMp) {
				if (v.name == "k" && v.type.name == "String" && !v.type.nullable) hasKMp = true;
				if (v.name == "v" && v.type.name == "Int" && v.type.nullable) hasVMp = true;
			}
			if (!hasKMp || !hasVMp) {
				ok = false;
				std::cerr << "P13c: scopeAt in file scope for Map destructure expected k: String, v: Int?\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP13cScopeAt\n";
		} else {
			std::cerr << "Failed testP13cScopeAt\n";
		}
	}

	// ==================== P14. Leading Binary Operator Tests ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// Ca 1: fun main() {\n    val n = 1\n        && true\n}\n (khong segfault, loi kieu Int && Bool)
		{
			const char *code1 = "fun main() {\n    val n = 1\n        && true\n}\n";
			auto res = comp.checkScript(code1);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 1 expected compile error for 1 && true but succeeded\n";
			}
		}

		// Ca 2: val n = 1\n    && true\n (khong segfault, loi kieu cap file)
		{
			const char *code2 = "val n = 1\n    && true\n";
			auto res = comp.checkScript(code2);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 2 expected compile error for top-level 1 && true but succeeded\n";
			}
		}

		// Ca 3: fun main() {\n    val xs = listOf(1)\n    val n = xs.first\n        + 1\n    println(n)\n}\n (chap nhan, noi dong truoc)
		{
			const char *code3 = "fun main() {\n    val xs = listOf(1)\n    val n = xs.first\n        + 1\n    println(n)\n}\n";
			auto res = comp.checkScript(code3);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 3 expected compile success for xs.first + 1 but got error\n";
			}
		}

		// Ca 4: fun main() {\n    val b = true\n    val c = b\n        || false\n    println(c)\n}\n (chap nhan)
		{
			const char *code4 = "fun main() {\n    val b = true\n    val c = b\n        || false\n    println(c)\n}\n";
			auto res = comp.checkScript(code4);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 4 expected compile success for b || false but got error\n";
			}
		}

		// Ca 5: fun main() {\n    val n = 1\n    * 2\n}\n (chap nhan 1 * 2)
		{
			const char *code5 = "fun main() {\n    val n = 1\n    * 2\n}\n";
			auto res = comp.checkScript(code5);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 5 expected compile success for 1 * 2 but got error\n";
			}
		}

		// Ca 6: fun main() {\n    println(1)\n    && true\n}\n (loi Void && Bool, khong segfault)
		{
			const char *code6 = "fun main() {\n    println(1)\n    && true\n}\n";
			auto res = comp.checkScript(code6);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 6 expected compile error for println(1) && true but succeeded\n";
			}
		}

		// Bien the: cac toan tu ||, *, /, %, ==, <, ?:, .. dau dong
		{
			// 1 || true -> error Int || Bool
			auto rOr = comp.checkScript("fun main() {\n    val n = 1\n        || true\n}\n");
			if (rOr.ok) { ok = false; std::cerr << "P14: expected error for 1 || true\n"; }

			// true && 1 -> error Bool && Int
			auto rAndInt = comp.checkScript("fun main() {\n    val n = true\n        && 1\n}\n");
			if (rAndInt.ok) { ok = false; std::cerr << "P14: expected error for true && 1\n"; }

			// true || 1 -> error Bool || Int
			auto rOrInt = comp.checkScript("fun main() {\n    val n = true\n        || 1\n}\n");
			if (rOrInt.ok) { ok = false; std::cerr << "P14: expected error for true || 1\n"; }

			// 1 / 2, 1 % 2, 1 == 2, 1 < 2, 1 ?: 2, 1 .. 2 -> compile success
			auto rDiv = comp.checkScript("fun main() {\n    val n = 1\n        / 2\n}\n");
			if (!rDiv.ok) { ok = false; std::cerr << "P14: expected success for 1 / 2\n"; }

			auto rMod = comp.checkScript("fun main() {\n    val n = 1\n        % 2\n}\n");
			if (!rMod.ok) { ok = false; std::cerr << "P14: expected success for 1 % 2\n"; }

			auto rEq = comp.checkScript("fun main() {\n    val n = 1\n        == 2\n}\n");
			if (!rEq.ok) { ok = false; std::cerr << "P14: expected success for 1 == 2\n"; }

			auto rLt = comp.checkScript("fun main() {\n    val n = 1\n        < 2\n}\n");
			if (!rLt.ok) { ok = false; std::cerr << "P14: expected success for 1 < 2\n"; }

			auto rElvis = comp.checkScript("fun main() {\n    val n = 1\n        ?: 2\n}\n");
			if (!rElvis.ok) { ok = false; std::cerr << "P14: expected success for 1 ?: 2\n"; }

			auto rRange = comp.checkScript("fun main() {\n    val n = 1\n        .. 2\n}\n");
			if (!rRange.ok) { ok = false; std::cerr << "P14: expected success for 1 .. 2\n"; }

			// Cap file: val n = 1 * 2
			auto rFileMul = comp.checkScript("val n = 1\n    * 2\n");
			if (!rFileMul.ok) { ok = false; std::cerr << "P14: expected success for file level 1 * 2\n"; }

			// Sau return co bieu thuc
			auto rRetExpr = comp.checkScript("fun f(): Int {\n    return 1\n        + 2\n}\n");
			if (!rRetExpr.ok) { ok = false; std::cerr << "P14: expected success for return 1 + 2\n"; }

			// Sau return khong co bieu thuc (cau lenh khong the noi) -> loi cu phap co dong/cot
			auto rRetBare = comp.checkScript("fun f() {\n    return\n    && true\n}\n");
			if (rRetBare.ok || rRetBare.diagnostics.empty() || rRetBare.diagnostics[0].line == 0) {
				ok = false;
				std::cerr << "P14: expected syntax error with line/col for bare return && true\n";
			}

			// Sau break (cau lenh khong the noi) -> loi cu phap co dong/cot
			auto rBreak = comp.checkScript("fun main() {\n    while (true) {\n        break\n        && true\n    }\n}\n");
			if (rBreak.ok || rBreak.diagnostics.empty() || rBreak.diagnostics[0].line == 0) {
				ok = false;
				std::cerr << "P14: expected syntax error with line/col for break && true\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP14LeadOp\n";
		} else {
			std::cerr << "Failed testP14LeadOp\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesOk[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)))\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(g(1)), 2)\n    println(p.first)\n}\n",
			"fun main() {\n    val p = Pair(listOf(maxOf(1, 2)), 2)\n    println(p.first)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(1), g(2))\n    println(p.first)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val f: () -> Any = { listOf(g(1)) }\n    println(f())\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mutableListOf(g(1))\n    println(a)\n}\n",
			"fun main() {\n    val a: Any = listOf(maxOf(1, 2))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = setOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n",
			"fun main() {\n    val a: Any = listOf(1)\n    println(a)\n}\n",
			"fun main() {\n    println(listOf(1))\n}\n",
			"fun main() {\n    val p = Pair(listOf(1), 2)\n    println(p.first)\n}\n",
			"fun main() {\n    val a: Any = listOf(minOf(1, 2))\n    val b: Any = listOf(abs(-5))\n}\n",
			"fun gs(): String = \"hi\"\nfun gb(): Bool = true\nfun gl(): List<Int> = listOf(1, 2)\nfun main() {\n    val a: Any = listOf(gs())\n    val b: Any = listOf(gb())\n    val c: Any = listOf(gl())\n}\n",
			"fun main() {\n    val s = \"hello\"\n    val a: Any = listOf(s.length)\n    val xs = listOf(1, 2)\n    val b: Any = listOf(xs.size)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mapOf(g(1) to \"a\")\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = arrayOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any? = listOf(g(1))\n    println(a)\n}\n",
			"fun consume(x: Any) {}\nfun g(x: Int): Int = x\nfun main() {\n    consume(listOf(g(1)))\n}\n",
			"fun g(x: Int): Int = x\nfun main() { val a = listOf(g(1)) }\n",
			"fun g(x: Int): Int = x\nfun main() { val p = Pair(g(1), 2) }\n",
			"fun g(x: Int): Int = x\nfun main() { val xs = listOf(g(1)); val p = Pair(xs, 2) }\n",
			"fun g(x: Int): Int = x\nfun main() { val ll = listOf(listOf(g(1))) }\n",
			"fun main() { val a: Any = 1 }\n"
		};

		for (size_t i = 0; i < sizeof(casesOk) / sizeof(casesOk[0]); i++) {
			auto res = comp.checkScript(casesOk[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P15: Case " << i << " expected compile success but failed\n";
			}
		}

		const char *casesFail[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: List<String> = listOf(g(1))\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p: Pair<Int, Int> = Pair(listOf(g(1)), 2)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)).first.length)\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesFail) / sizeof(casesFail[0]); i++) {
			auto res = comp.checkScript(casesFail[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P15: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP15GenInfer\n";
		} else {
			std::cerr << "Failed testP15GenInfer\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesFail[] = {
			"fun f() {\n    return listOf(1)\n}\n",
			"fun f(): Unit {\n    return listOf(1)\n}\n",
			"fun f() {\n    return setOf(1)\n}\n",
			"fun f() {\n    return arrayOf(1)\n}\n",
			"fun f(): Int {\n    return listOf(1)\n}\n",
			"fun f(): String = listOf(1)\n",
			"fun main() {\n    val x: Int = if (true) listOf(1) else 1\n}\n",
			"fun main() {\n    val f: () -> Int = { listOf(1) }\n}\n",
			"fun f(): Int = if (true) listOf(1) else 2\n",
			"fun main() {\n    val x: Int = when (1) {\n        1 -> listOf(1)\n        else -> 2\n    }\n}\n",
			"fun f(): Int {\n    return mapOf(1 to 2)\n}\n",
			"fun f(): Int {\n    return mutableListOf(1)\n}\n",
			"fun f(): Int {\n    return mutableSetOf(1)\n}\n",
			"fun f(): Int {\n    return mutableMapOf(1 to 2)\n}\n",
			"fun g(x: Int): Int = x\nfun f() {\n    return listOf(g(1))\n}\n",
			"fun main() {\n    var x = 1\n    x = listOf(1)\n}\n",
			"fun k(x: Int) {}\nfun main() {\n    k(listOf(1))\n}\n",
			"fun main() {\n    val xs: List<String> = listOf(listOf(1))\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesFail) / sizeof(casesFail[0]); i++) {
			auto res = comp.checkScript(casesFail[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P15b: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		const char *casesPass[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = if (true) listOf(g(1)) else 1\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n",
			"fun main() {\n    val a: List<Int> = if (true) listOf(1) else listOf(2)\n    println(a.size)\n}\n",
			"fun main() {\n    val f: () -> Any = { listOf(1) }\n    println(f())\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesPass) / sizeof(casesPass[0]); i++) {
			auto res = comp.checkScript(casesPass[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P15b: Case " << i << " expected compile success but failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP15bCollectionTypeChecking\n";
		} else {
			std::cerr << "Failed testP15bCollectionTypeChecking\n";
		}
	}

	// Test P16: Expression body reading inferred global var & script function shadowing built-in
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesPassP16[] = {
			// Issue A: expression body reading inferred global var
			"val c = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g() = c\nfun main() { println(g()) }\n",
			"val c = 1\nclass A {\n    fun m(): Int = c\n}\nfun main() { println(A().m()) }\n",
			"val c = 1\nfun g(x: Int): Int = c\nfun main() { println(g(1)) }\n",
			"val c = 1\nfun g(): Int = c * 2\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = c + 1\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = if (c > 0) c else 0\nfun main() { println(g()) }\n",
			"var c = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 2.5\nfun g(): Double = c\nfun main() { println(g()) }\n",
			"val c = listOf(1, 2)\nfun g(): List<Int> = c\nfun main() { println(g().size) }\n",
			"val c = listOf(1, 2)\nfun g(): Int = c.size\nfun main() { println(g()) }\n",
			"val c = \"a\".length\nfun g(): Int = c * 2\nfun main() { println(g()) }\n",
			// Issue B: script function shadowing built-in overload
			"fun max(a: Int, b: Int): Int = if (a > b) a + 100 else b + 100\nfun main() { println(max(1, 2)) }\n",
			"fun min(a: Int, b: Int): Int = if (a < b) a - 100 else b - 100\nfun main() { println(min(3, 4)) }\n",
			"fun maxOf(a: Int, b: Int): Int = a + b\nfun main() { println(maxOf(3, 4)) }\n",
			"fun minOf(a: Int, b: Int): Int = a * b\nfun main() { println(minOf(3, 4)) }\n",
			"fun sqrt(x: Int): Int = x * x\nfun main() { println(sqrt(3)) }\n",
			"fun sum(xs: List<Int>): Int = 12\nfun main() { println(sum(listOf(1, 2, 3))) }\n",
			"fun max(a: Int, b: Int, c: Int): Int = a + b + c\nfun main() { println(max(1, 2)) }\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16) / sizeof(casesPassP16[0]); i++) {
			auto res = comp.checkScript(casesPassP16[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16: Case " << i << " expected compile success but failed\n";
			}
		}

		const char *casesFailP16[] = {
			// Issue A invalid cases
			"val c = \"a\"\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c: Int? = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): String = c\nfun main() { println(g()) }\n",
			"val c = listOf(1)\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = c.length\nfun main() { println(g()) }\n",
			"val c = 1.5\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = true\nfun g(): String = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Unit = c\n",
			// Issue B invalid cases: duplicate script functions
			"fun max(a: Int, b: Int): Int = a\nfun max(a: Int, b: Int): Int = b\nfun main() { println(max(1, 2)) }\n",
			"fun max(a: Int, b: Int): Int = a\nfun main() { max(1, \"x\") }\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16) / sizeof(casesFailP16[0]); i++) {
			auto res = comp.checkScript(casesFailP16[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16GlobalVarAndOverload\n";
		} else {
			std::cerr << "Failed testP16GlobalVarAndOverload\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesFailP16b[] = {
			"val a = Array { it }\n",
			"val a = listOf { it }\n",
			"val a = Array(3) { it }\n",
			"val a = List { it }\n",
			"val a = mapOf { it }\n",
			"println(Array { it })\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16b) / sizeof(casesFailP16b[0]); i++) {
			auto res = comp.checkScript(casesFailP16b[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16b: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		const char *casesPassP16b[] = {
			"val a = Array { 1 }\n",
			"val a = Array()\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16b) / sizeof(casesPassP16b[0]); i++) {
			auto res = comp.checkScript(casesPassP16b[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16b: Expected compile success for valid case " << i << " but failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16bTrailingLambdaNoCrash\n";
		} else {
			std::cerr << "Failed testP16bTrailingLambdaNoCrash\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesPassP17[] = {
			"class S<T> { val items = mutableListOf<T>() }\nval s = S<Int>()\n",
			"class S<T> { val items = listOf<T>() }\nval s = S<Int>()\n",
			"class S<T> { val items = ArrayList<T>() }\nval s = S<Int>()\n",
			"class S<K, V> { val m = mutableMapOf<K, V>() }\nval s = S<String, Int>()\n",
			"class S<T> { fun f() { val xs = mutableListOf<T>(); println(xs.size) } }\nS<Int>().f()\n",
			"fun <T> mk(): MutableList<T> = mutableListOf<T>()\nval a = mk<Int>()\nprintln(a)\n",
			"class Stack<T> { private val items = mutableListOf<T>()\nfun push(x: T) { items.add(x) }\nfun pop(): T? = if (items.isEmpty()) null else items.removeAt(items.size - 1) }\nval s = Stack<Int>()\ns.push(1)\nprintln(s.pop())\n",
			"class S<T> { val items = mutableListOf<T>() }\nval s1 = S<Int>()\nval s2 = S<String>()\n",
			"class S<T> { val items = mutableListOf<T>() }\n",
			"class S<T> { val items: MutableList<T> = mutableListOf() }\nval s = S<Int>()\n",
			"class Box<T>\nclass S<T> { val b = Box<T>() }\nval s = S<Int>()\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP17) / sizeof(casesPassP17[0]); i++) {
			auto res = comp.checkScript(casesPassP17[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P17: Expected compile success for valid case " << i << " but failed: "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
			}
		}

		const char *casesFailP17[] = {
			"val a = mutableListOf<Q>()\n",
			"class S<T> { val x: Int = mutableListOf<T>() }\nval s = S<Int>()\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP17) / sizeof(casesFailP17[0]); i++) {
			auto res = comp.checkScript(casesFailP17[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P17: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP17BuiltinGenericCallInGenericClassOrFunc\n";
		} else {
			std::cerr << "Failed testP17BuiltinGenericCallInGenericClassOrFunc\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesPassP16c[] = {
			"val pair = 1 to 2\nval (x, y) = pair\n",
			"val p = Pair(1, 2)\nval (x, y) = p\nprintln(x)\n",
			"val t = Triple(1, 2, 3)\nval (a, b, c) = t\n",
			"val xs = listOf(1, 2)\nval (a, b) = xs\n",
			"val (a, b) = \"A\" to 1\nval pair = 1 to 2\nval (x, y) = pair\nval (first, _, third) = [10, 20, 30]\n",
			"fun main() {\nval pair = 1 to 2\nval (x, y) = pair\n}\n",
			"val m = mapOf(\"a\" to 1, \"b\" to 2)\nfor ((k, v) in m) {\nprintln(k)\n}\n",
			"val nested = (1 to 2) to 3\nval (pair, three) = nested\nval (x, y) = pair\nprintln(x)\n",
			"val pair = 1 to 2\nfun test() {\n    val (x, y) = pair\n    println(x)\n}\ntest()\n",
			"val pair = 1 to 2\nval (x, y) = pair\nfun foo(): Int = x\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16c) / sizeof(casesPassP16c[0]); i++) {
			auto res = comp.checkScript(casesPassP16c[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16c: Expected compile success for valid case " << i << " but failed: "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
			}
		}

		const char *casesFailP16c[] = {
			"val n = 1\nval (a, b) = n\n",
			"val xs = listOf(null)\nprintln(xs[0].length)\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16c) / sizeof(casesFailP16c[0]); i++) {
			auto res = comp.checkScript(casesFailP16c[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16c: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16cGlobalDestructureWithoutType\n";
		} else {
			std::cerr << "Failed testP16cGlobalDestructureWithoutType\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		struct CyclicCase {
			const char *name;
			const char *code;
			bool requireCyclicMessage;
		};

		CyclicCase failCases[] = {
			{
				"self_empty",
				"class Square extends Square {}\n",
				true
			},
			{
				"self_ctor_method",
				"class Square extends Square {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"    fun area(): Int { return 0 }\n"
				"}\n",
				true
			},
			{
				"self_no_constructor",
				"@no_constructor class Square extends Square {\n"
				"    fun area(): Int { return 0 }\n"
				"}\n",
				true
			},
			{
				"self_typealias",
				"typealias SquareAlias = Square\n"
				"class Square extends SquareAlias {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n",
				true
			},
			{
				"cycle_2_no_ctor",
				"class A extends B {}\n"
				"class B extends A {}\n",
				false
			},
			{
				"cycle_2_ctor_method",
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n",
				true
			},
			{
				"cycle_3_ctor_method",
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends C {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n"
				"class C extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 3 }\n"
				"}\n",
				true
			},
			{
				"cycle_rho_ctor_method",
				"class D extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 4 }\n"
				"}\n"
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n",
				true
			},
			{
				"generic_self",
				"class Box<T> extends Box<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val b = Box<Int>()\n",
				true
			},
			{
				"generic_cycle_2",
				"class GA<T> extends GB<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"class GB<T> extends GA<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val a = GA<Int>()\n",
				true
			},
			{
				"generic_recursive_super",
				"class GR<T> extends GR<Array<T>> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val r = GR<Int>()\n",
				true
			}
		};

		for (const auto &c : failCases) {
			auto res = comp.checkScript(c.code);
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected compile error with diagnostics for '" << c.name << "'\n";
				continue;
			}
			if (c.requireCyclicMessage) {
				bool hasCyclicMsg = false;
				for (const auto &diag : res.diagnostics) {
					if (diag.message.find("Cyclic inheritance") != std::string::npos) {
						hasCyclicMsg = true;
						break;
					}
				}
				if (!hasCyclicMsg) {
					ok = false;
					std::cerr << "CyclicInheritance: Expected 'Cyclic inheritance' message for '" << c.name
					          << "', got '" << res.diagnostics[0].message << "'\n";
				}
			}
		}

		// Reflection traversal safety after a failed cyclic compile
		{
			Autolang::ACompiler reflCycleComp;
			reflCycleComp.setOnError([](std::string_view) {});
			bool compiledCycle = reflCycleComp.compileSource(
			    "class A extends B {\n"
			    "    constructor() { super() }\n"
			    "    fun ping(): Int { return 1 }\n"
			    "}\n"
			    "class B extends A {\n"
			    "    constructor() { super() }\n"
			    "    fun ping(): Int { return 2 }\n"
			    "}\n");
			if (compiledCycle) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected compileSource to fail for 2-class cycle\n";
			}
			uint32_t aId = reflCycleComp.getTypeId("A");
			if (aId != UINT32_MAX) {
				auto members = reflCycleComp.getMembersForType("A");
				uint32_t cnt = reflCycleComp.getMemberCountByType(aId);
				uint32_t pingId = reflCycleComp.getMemberIdByType(aId, "ping");
				(void)members;
				(void)cnt;
				(void)pingId;
			}
		}

		const char *validMultilevel =
			"class Animal {\n"
			"    val name: String\n"
			"    constructor(n: String) {\n"
			"        this.name = n\n"
			"    }\n"
			"    fun speak(): String { return \"...\" }\n"
			"    fun kind(): String { return \"animal\" }\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"class Dog extends Animal {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Woof\" }\n"
			"    @override\n"
			"    fun kind(): String { return \"dog\" }\n"
			"}\n"
			"class Puppy extends Dog {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Yip\" }\n"
			"    @override\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"val a: Animal = Animal(\"A\")\n"
			"val d: Animal = Dog(\"D\")\n"
			"val p: Animal = Puppy(\"P\")\n"
			"val p2: Puppy = Puppy(\"Milo\")\n"
			"assert(a.speak() == \"...\")\n"
			"assert(d.speak() == \"Woof\")\n"
			"assert(p.speak() == \"Yip\")\n"
			"assert(d.kind() == \"dog\")\n"
			"assert(p.kind() == \"dog\")\n"
			"assert(p.legs() == 4)\n"
			"assert(p2.name == \"Milo\")\n";

		const char *validForwardMultilevel =
			"class Puppy extends Dog {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Yip\" }\n"
			"    @override\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"class Dog extends Animal {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Woof\" }\n"
			"    @override\n"
			"    fun kind(): String { return \"dog\" }\n"
			"}\n"
			"class Animal {\n"
			"    val name: String\n"
			"    constructor(n: String) {\n"
			"        this.name = n\n"
			"    }\n"
			"    fun speak(): String { return \"...\" }\n"
			"    fun kind(): String { return \"animal\" }\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"val a: Animal = Animal(\"A\")\n"
			"val d: Animal = Dog(\"D\")\n"
			"val p: Animal = Puppy(\"P\")\n"
			"val p2: Puppy = Puppy(\"Milo\")\n"
			"assert(a.speak() == \"...\")\n"
			"assert(d.speak() == \"Woof\")\n"
			"assert(p.speak() == \"Yip\")\n"
			"assert(d.kind() == \"dog\")\n"
			"assert(p.kind() == \"dog\")\n"
			"assert(p.legs() == 4)\n"
			"assert(p2.name == \"Milo\")\n";

		for (const char *src : {validMultilevel, validForwardMultilevel}) {
			auto checkRes = comp.checkScript(src);
			if (!checkRes.ok) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected valid multilevel inheritance to checkScript pass: "
				          << (checkRes.diagnostics.empty() ? "" : checkRes.diagnostics[0].message) << "\n";
			}
			Autolang::ACompiler runComp;
			runComp.setLimitOpcodeCount(1000000);
			runComp.setMaxManagedMemory(1024 * 1024);
			if (!runComp.compileSource(src)) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected valid multilevel inheritance to compile: "
				          << runComp.getLastError() << "\n";
			} else {
				runComp.run();
				if (runComp.hasException()) {
					ok = false;
					std::cerr << "CyclicInheritance: Runtime exception in multilevel inheritance: "
					          << runComp.getException() << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testCyclicAndMultilevelInheritance\n";
		} else {
			std::cerr << "Failed testCyclicAndMultilevelInheritance\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		comp.setShowWarnings(false);
		std::string allErrors;
		comp.setOnError([&](std::string_view err) {
			if (!allErrors.empty()) allErrors += "\n";
			allErrors += err;
		});
		bool ok = true;

		const char *preloadScript =
			"@import(\"std/date\")\n"
			"@import(\"std/http\")\n"
			"@import(\"std/json\")\n"
			"@import(\"std/math\")\n"
			"@import(\"std/regex\")\n"
			"@import(\"std/time\")\n";

		if (!comp.compile("init_preload.al", "")) {
			ok = false;
			std::cerr << "GenericTypealiasCast: init_preload failed: " << allErrors << "\n";
		}

		for (int round = 0; round < 5 && ok; ++round) {
			const char *okScripts[] = {
				"fun f() {\n}\n",
				"fun fX(v: Int) {\n}\n",
				"fun f(v: Int) {\n}\n"
			};
			for (const char *s : okScripts) {
				allErrors.clear();
				if (!comp.compile("reflection_preload.al", preloadScript) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: preload failed: " << allErrors << "\n";
					break;
				}
				allErrors.clear();
				if (!comp.compile("script.al", s) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: valid script failed: " << allErrors << "\n";
					break;
				}
			}

			const char *badScripts[] = {
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: AdaaiProbeClass = adaaiProbeArgR!!\n"
				"}\n",
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: Int = adaaiProbeArgR\n"
				"}\n",
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: Int? = adaaiProbeArgR\n"
				"}\n"
			};
			for (size_t idx = 0; idx < sizeof(badScripts) / sizeof(badScripts[0]); ++idx) {
				allErrors.clear();
				if (!comp.compile("reflection_preload.al", preloadScript) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: preload before bad failed: " << allErrors << "\n";
					break;
				}
				allErrors.clear();
				bool compiled = comp.compile("script.al", badScripts[idx]);
				if (compiled || !comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: expected error for bare 'as? List' case " << idx << "\n";
					break;
				}
				if (allErrors.find("expects") == std::string::npos ||
				    allErrors.find("type argument") == std::string::npos ||
				    allErrors.find("found 'Int'") != std::string::npos) {
					ok = false;
					std::cerr << "GenericTypealiasCast: unexpected error message for case " << idx
					          << ": " << allErrors << "\n";
					break;
				}
			}
		}

		const char *otherGenericAliases[] = {
			"fun f(x: Any) { val n = x as List }\n",
			"fun f(x: Any) { val n = x is List }\n",
			"fun f(x: Any) { val n = x as? MutableList }\n",
			"fun f(x: Any) { val n = x as? HashMap }\n",
			"fun f(x: Any) { val n = x as? Optional }\n"
		};
		for (const char *code : otherGenericAliases) {
			allErrors.clear();
			if (comp.compile("alias_err.al", code) || !comp.hasError()) {
				ok = false;
				std::cerr << "GenericTypealiasCast: expected compile error for: " << code << "\n";
			} else if (allErrors.find("expects") == std::string::npos) {
				ok = false;
				std::cerr << "GenericTypealiasCast: expected 'expects' in error, got: " << allErrors << "\n";
			}
		}

		const char *validAliases =
			"typealias MyAlias = Int\n"
			"typealias MyArr = Array<Int>\n"
			"fun f(x: Any): Int? {\n"
			"    val a = x as? IntArray\n"
			"    val b = x as? Double\n"
			"    val c = x as? MyAlias\n"
			"    val d = x as? MyArr\n"
			"    if (a != null && d != null) return d.size()\n"
			"    return c\n"
			"}\n"
			"assert(f(42) == 42)\n"
			"assert(f([1, 2, 3]) == 3)\n";
		allErrors.clear();
		if (!comp.compileAndRun("valid_aliases.al", validAliases) || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "GenericTypealiasCast: valid non-generic typealiases failed: " << allErrors << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGenericTypealiasCastAfterRefresh\n";
		} else {
			std::cerr << "Failed testGenericTypealiasCastAfterRefresh\n";
		}
	}

	// ==================== Non-local return value aliasing & COW ====================
	{
		totalCount++;
		bool ok = true;

		struct AliasCase {
			const char *name;
			const char *code;
		};

		const AliasCase cases[] = {
			{
				"case1_object_field_plus_eq",
				R"###(
class C {
    var n = 0
    fun inc(): Int {
        n += 1
        return n
    }
}
val c = C()
val a1 = c.inc()
val a2 = c.inc()
assert(a1 == 1, "case1: a1 must stay 1")
assert(a2 == 2, "case1: a2 must be 2")
assert(c.n == 2, "case1: c.n must be 2")
)###"
			},
			{
				"case2_global_expr_body_plus_eq",
				R"###(
var g = 10
fun get(): Int = g
val a1 = get()
g += 1
assert(a1 == 10, "case2: a1 must stay 10")
assert(g == 11, "case2: g must be 11")
)###"
			},
			{
				"case3_static_var_in_function",
				R"###(
fun tick(): Int {
    static var count = 10
    count += 1
    return count
}
val a = tick()
val b = tick()
assert(a == 11, "case3: a must stay 11")
assert(b == 12, "case3: b must be 12")
)###"
			},
			{
				"case4_static_var_in_class",
				R"###(
class Counter {
    static var total = 10
    static fun next(): Int {
        total += 1
        return total
    }
}
val a = Counter.next()
val b = Counter.next()
assert(a == 11, "case4: a must stay 11")
assert(b == 12, "case4: b must be 12")
)###"
			},
			{
				"case5_global_block_return_minus_eq",
				R"###(
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g -= 3
assert(a1 == 10, "case5: a1 must stay 10")
assert(g == 7, "case5: g must be 7")
)###"
			},
			{
				"case6_float_global_plus_eq",
				R"###(
var f = 1.5
fun get(): Float {
    return f
}
val a1 = get()
f += 1.0
assert(a1 == 1.5, "case6: a1 must stay 1.5")
assert(f == 2.5, "case6: f must be 2.5")
)###"
			},
			{
				"preserved_local_var_return",
				R"###(
fun getLocal(): Int {
    var loc = 5
    return loc
}
val a1 = getLocal()
assert(a1 == 5, "local var return must stay 5")
)###"
			},
			{
				"preserved_global_assign_plus",
				R"###(
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g = g + 1
assert(a1 == 10, "g = g + 1: a1 must stay 10")
assert(g == 11, "g = g + 1: g must be 11")
)###"
			},
			{
				"preserved_string_plus_eq",
				R"###(
var s = "a"
fun get(): String {
    return s
}
val a1 = get()
s += "b"
assert(a1 == "a", "string +=: a1 must stay 'a'")
assert(s == "ab", "string +=: s must be 'ab'")
)###"
			},
			{
				"extra_compound_ops_mul_div_mod_inc_dec",
				R"###(
var x = 20
fun getX(): Int = x
val s1 = getX()
x *= 3
assert(s1 == 20 && x == 60, "*= must not alias")
val s2 = getX()
x /= 4
assert(s2 == 60 && x == 15, "/= must not alias")
val s3 = getX()
x %= 4
assert(s3 == 15 && x == 3, "%= must not alias")
fun two(): Int = 2
val s4 = getX()
x %= two()
assert(s4 == 3 && x == 1, "%= call RHS must work and not alias")
val s5 = getX()
x++
assert(s5 == 1 && x == 2, "x++ must not alias")
val s6 = ++x
val s6b = ++x
assert(s6 == 3 && s6b == 4 && x == 4, "++x result must not alias subsequent ++x")
val s7 = getX()
x--
assert(s7 == 4 && x == 3, "x-- must not alias")
)###"
			},
			{
				"extra_any_aliasing_and_nested_rhs",
				R"###(
var g = 10
val anyRef: Any = g
g += 5
assert(anyRef == 10 && g == 15, "Any alias must not mutate on +=")

var other = 1
var snap: Any = 0
fun bumpAndSnap(): Int {
    other += 10
    snap = g
    return 7
}
g += bumpAndSnap()
assert(other == 11, "nested += in RHS must update other")
assert(snap == 15, "snap taken during RHS must stay 15")
assert(g == 22, "outer += must add 7 to g")

class Box {
    var v = 42
}
val b = Box()
fun getBox(): Box = b
val bv = getBox().v
b.v += 8
assert(bv == 42 && b.v == 50, "chained property load must not alias")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "NonLocalReturnAlias failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testNonLocalReturnNoAliasing\n";
		} else {
			std::cerr << "Failed testNonLocalReturnNoAliasing\n";
		}
	}

	// Regression tests for Float.toInt() / toLong() / toChar() / toByte() / toShort() truncation toward zero
	{
		totalCount++;
		bool ok = true;
		struct FloatTruncCase {
			const char *name;
			const char *code;
		};
		const std::vector<FloatTruncCase> cases = {
			{
				"float_to_int_truncation_cases",
				R"###(
val f = 3.7
assert(f.toInt() == 3, "3.7.toInt() must truncate to 3")
assert(f.toLong() == 3, "3.7.toLong() must truncate to 3")
assert(f.toByte() == 3, "3.7.toByte() must truncate to 3")
assert(f.toShort() == 3, "3.7.toShort() must truncate to 3")
val ch = 65.9
assert(ch.toChar() == 65, "65.9.toChar() must truncate to 65")

val g = -3.7
assert(g.toInt() == -3, "-3.7.toInt() must truncate toward zero to -3")
assert(g.toLong() == -3, "-3.7.toLong() must truncate toward zero to -3")

val h = 2.5
assert(h.toInt() == 2, "2.5.toInt() must truncate to 2")
val nh = -2.5
assert(nh.toInt() == -2, "-2.5.toInt() must truncate toward zero to -2")

val smallPos = 0.99
assert(smallPos.toInt() == 0, "0.99.toInt() must truncate to 0")
val smallNeg = -0.99
assert(smallNeg.toInt() == 0, "-0.99.toInt() must truncate to 0")

assert((7.0 / 2.0).toInt() == 3, "(7.0 / 2.0).toInt() must be 3")
assert((-7.0 / 2.0).toInt() == -3, "(-7.0 / 2.0).toInt() must be -3")

val nanVal = (-1.0).sqrt()
assert(nanVal.isNaN(), "(-1.0).sqrt() must be NaN")
assert(nanVal.toInt() == 0, "NaN.toInt() must be 0")
assert(nanVal.toLong() == 0, "NaN.toLong() must be 0")

val implicitPos: Int = 3.7
assert(implicitPos == f.toInt(), "implicit Int assignment must match Float.toInt()")
)###"
			},
			{
				"float_rounding_and_other_to_int_preserved",
				R"###(
val f = 3.7
val g = -3.7
val h = 2.5
assert(f.roundToInt() == 4, "3.7.roundToInt() must stay 4")
assert(f.roundToLong() == 4, "3.7.roundToLong() must stay 4")
assert(g.roundToInt() == -4, "-3.7.roundToInt() must stay -4")
assert(h.roundToInt() == 3, "2.5.roundToInt() must stay 3")

assert(f.round() == 4.0, "3.7.round() must stay 4.0")
assert(f.truncate() == 3.0, "3.7.truncate() must stay 3.0")
assert(g.truncate() == -3.0, "-3.7.truncate() must stay -3.0")
assert(f.floor() == 3.0, "3.7.floor() must stay 3.0")
assert(g.floor() == -4.0, "-3.7.floor() must stay -4.0")
assert(f.ceil() == 4.0, "3.7.ceil() must stay 4.0")
assert(g.ceil() == -3.0, "-3.7.ceil() must stay -3.0")

val iv: Int = 42
assert(iv.toInt() == 42, "Int.toInt() must stay 42")
val sv: String = "42"
assert(sv.toInt() == 42, "String.toInt() must stay 42")
val cv: Char = 'A'
assert(cv.toInt() == 65, "Char.toInt() must stay 65")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "FloatToIntTruncate failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testFloatToIntTruncate\n";
		} else {
			std::cerr << "Failed testFloatToIntTruncate\n";
		}
	}

	// Regression tests for sibling subclass vtable when a later sibling overrides a base method
	{
		totalCount++;
		bool ok = true;
		struct InheritSiblingCase {
			const char *name;
			const char *code;
		};
		const std::vector<InheritSiblingCase> cases = {
			{
				"sibling_override_basic_before_pro",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
assert(BasicPlan().limit() == 100, "BasicPlan().limit() must be 100")
)###"
			},
			{
				"sibling_override_both_calls",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val b = BasicPlan()
val p = ProPlan()
assert(b.limit() == 100, "BasicPlan limit must be 100")
assert(p.limit() == 500, "ProPlan limit must be 500")
assert(ProPlan().limit() == 500, "ProPlan temp limit must be 500")
assert(BasicPlan().limit() == 100, "BasicPlan temp limit must be 100")
)###"
			},
			{
				"sibling_override_array_polymorphism",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val plans: Array<Plan> = [BasicPlan(), ProPlan(), Plan()]
assert(plans[0].limit() == 100, "plans[0] BasicPlan must be 100")
assert(plans[1].limit() == 500, "plans[1] ProPlan must be 500")
assert(plans[2].limit() == 100, "plans[2] Plan must be 100")
var total = 0
for (item in plans) {
    total += item.limit()
}
assert(total == 700, "sum of polymorphic limits must be 700")
)###"
			},
			{
				"sibling_override_three_subclasses_orders",
				R"###(
class BaseA {
    fun value(): Int = 10
}
class PlainA1 extends BaseA {
    constructor() { super() }
}
class OverA extends BaseA {
    constructor() { super() }
    override fun value(): Int = 99
}
class PlainA2 extends BaseA {
    constructor() { super() }
}

class BaseB {
    fun value(): Int = 20
}
class PlainB1 extends BaseB {
    constructor() { super() }
}
class PlainB2 extends BaseB {
    constructor() { super() }
}
class OverB extends BaseB {
    constructor() { super() }
    override fun value(): Int = 88
}

class BaseC {
    fun value(): Int = 30
}
class OverC extends BaseC {
    constructor() { super() }
    override fun value(): Int = 77
}
class PlainC1 extends BaseC {
    constructor() { super() }
}
class PlainC2 extends BaseC {
    constructor() { super() }
}

assert(PlainA1().value() == 10 && OverA().value() == 99 && PlainA2().value() == 10, "order plain-over-plain")
assert(PlainB1().value() == 20 && PlainB2().value() == 20 && OverB().value() == 88, "order plain-plain-over")
assert(OverC().value() == 77 && PlainC1().value() == 30 && PlainC2().value() == 30, "order over-plain-plain")
)###"
			},
			{
				"multilevel_vtable_no_slot_collision",
				R"###(
class A {
    fun f(): Int = 1
    fun g(): Int = 10
}
class B extends A {
    constructor() { super() }
    override fun f(): Int = 2
    fun bOnly(): Int = 20
}
class B1 extends B {
    constructor() { super() }
    override fun bOnly(): Int = 21
}
class B2 extends B {
    constructor() { super() }
}
class C extends A {
    constructor() { super() }
    override fun g(): Int = 30
}
val arr: Array<A> = [A(), B(), B1(), B2(), C()]
assert(arr[0].f() == 1 && arr[0].g() == 10, "A virtuals")
assert(arr[1].f() == 2 && arr[1].g() == 10, "B virtuals")
assert(arr[2].f() == 2 && arr[2].g() == 10, "B1 virtuals")
assert(arr[3].f() == 2 && arr[3].g() == 10, "B2 virtuals")
assert(arr[4].f() == 1 && arr[4].g() == 30, "C virtuals")
val bs: Array<B> = [B(), B1(), B2()]
assert(bs[0].bOnly() == 20 && bs[1].bOnly() == 21 && bs[2].bOnly() == 20, "B hierarchy bOnly virtuals")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "InheritSiblingOverride failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testInheritSiblingOverride\n";
		} else {
			std::cerr << "Failed testInheritSiblingOverride\n";
		}
	}

	// Regression tests for member access on float literals while preserving ranges
	{
		totalCount++;
		bool ok = true;
		struct FloatLiteralMemberCase {
			const char *name;
			const char *code;
		};
		const std::vector<FloatLiteralMemberCase> cases = {
			{
				"float_literal_member_calls",
				R"###(
assert(3.7.toInt() == 3, "3.7.toInt() must be 3")
assert((3.7).toInt() == 3, "(3.7).toInt() must be 3")
assert(2.5.toString() == "2.500000", "2.5.toString() must work")
assert((-1.5).toInt() == -1, "(-1.5).toInt() must be -1")
assert(3.7.roundToInt() == 4, "3.7.roundToInt() must be 4")
assert(1e2.toInt() == 100, "1e2.toInt() must be 100")
assert(1.5e1.toInt() == 15, "1.5e1.toInt() must be 15")
)###"
			},
			{
				"range_syntax_preserved",
				R"###(
val r = 1..3
var sum1 = 0
for (i in r) {
    sum1 += i
}
assert(sum1 == 6, "val r = 1..3 sum must be 6")

var sum2 = 0
for (i in 1..3) {
    sum2 += i
}
assert(sum2 == 6, "for (i in 1..3) sum must be 6")

var sum3 = 0
for (i in 1..5) {
    sum3 += i
}
assert(sum3 == 15, "1..5 sum must be 15")

var sum4 = 0
for (i in 1..<4) {
    sum4 += i
}
assert(sum4 == 6, "1..<4 sum must be 6")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "FloatLiteralMember failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		// Invalid double-dot decimal literals must still be rejected by lexer
		const char *invalidCases[] = {
			"val x = 3.7.2",
			"val y = 1e2.5"
		};
		for (const char *badCode : invalidCases) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			bool compiled = comp.compile("invalid_float_literal.atl", badCode);
			if (compiled && !comp.hasError()) {
				ok = false;
				std::cerr << "FloatLiteralMember expected compile error for: " << badCode << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testFloatLiteralMember\n";
		} else {
			std::cerr << "Failed testFloatLiteralMember\n";
		}
	}

	// Regression tests for .indices() and concrete generic return types across generic specializations
	{
		totalCount++;
		bool ok = true;
		struct GenericConcreteReturnCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		const std::vector<GenericConcreteReturnCase> cases = {
			{
				"indices_int_then_string_loop",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
for (k in a.indices()) {
    println(k)
}
for (i in d.indices()) {
    println(i)
}
)###",
				"0\n1\n0\n1\n"
			},
			{
				"indices_string_then_int_inference",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
val x = d.indices()
val y = a.indices()
println(x.size() + y.size())
)###",
				"4\n"
			},
			{
				"indices_string_then_int_loop",
				R"###(
val d = ["R", "U"]
val a = [1, 2]
for (i in d.indices()) {
    println(i)
}
for (k in a.indices()) {
    println(k)
}
)###",
				"0\n1\n0\n1\n"
			},
			{
				"indices_nested_loops",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
for (k in a.indices()) {
    for (i in d.indices()) {
        println("$k:$i")
    }
}
)###",
				"0:0\n0:1\n1:0\n1:1\n"
			},
			{
				"indices_in_function_with_array_int_param",
				R"###(
fun sumIndices(arr: Array<Int>): Int {
    var total = 0
    for (k in arr.indices()) {
        total += k
    }
    val idx = arr.indices()
    return total + idx.size()
}
val a = [10, 20, 30]
val d = ["R", "U"]
val s1 = sumIndices(a)
var s2 = 0
for (i in d.indices()) {
    s2 += i
}
val di = d.indices()
println(s1 + s2 + di.size())
)###",
				"9\n"
			},
			{
				"indices_int_string_float_same_script",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
val f = [1.5, 2.5, 3.5]
val ia = a.indices()
val id = d.indices()
val ifl = f.indices()
var sum = 0
for (i in a.indices()) { sum += i }
for (i in d.indices()) { sum += i }
for (i in f.indices()) { sum += i }
println("${ia.size()} ${id.size()} ${ifl.size()} $sum")
)###",
				"2 2 3 5\n"
			},
			{
				"stdlib_and_user_generic_concrete_returns",
				R"###(
class Box<T>(val v: T) {
    fun nums(): Array<Int> = [1, 2]
    fun emptyNums(): Array<Int> {
        return []
    }
    fun info(): Map<String, Int> = mapOf("a" to 1)
}
val b1 = Box<Int>(1)
val b2 = Box<String>("a")
val bn1 = b1.nums()
val bn2 = b2.nums()
val be1 = b1.emptyNums()
val be2 = b2.emptyNums()
val bm1 = b1.info()
val bm2 = b2.info()
assert(bn1.size() + bn2.size() == 4, "Box.nums() must work across specializations")
assert(be1.size() + be2.size() == 0, "Box.emptyNums() must infer [] from Array<Int>")
assert(bm1.size() + bm2.size() == 2, "Box.info() must work across specializations")

val p1 = Pair<Int, Int>(1, 2)
val p2 = Pair<String, String>("a", "b")
val pl1 = p1.toList()
val pl2 = p2.toList()
assert(pl1.size() + pl2.size() == 4, "Pair.toList() must work across specializations")

val t1 = Triple<Int, Int, Int>(1, 2, 3)
val t2 = Triple<String, String, String>("a", "b", "c")
val tl1 = t1.toList()
val tl2 = t2.toList()
assert(tl1.size() + tl2.size() == 6, "Triple.toList() must work across specializations")

val m1 = mapOf("a" to 1, "b" to 2)
val m2 = mapOf(1 to "x", 2 to "y")
val mk1 = m1.keys()
val mk2 = m2.keys()
val mv1 = m1.values()
val mv2 = m2.values()
val me1 = m1.entries()
val me2 = m2.entries()
val ml1 = m1.toList()
val ml2 = m2.toList()
assert(mk1.size() + mk2.size() + mv1.size() + mv2.size() == 8, "Map keys/values must work")
assert(me1.size() + me2.size() + ml1.size() + ml2.size() == 8, "Map entries/toList must work")

val s1 = setOf(3, 1, 2)
val s2 = setOf("b", "a")
val sa1 = s1.toArray()
val sa2 = s2.toArray()
val sl1 = s1.toList()
val sl2 = s2.toList()
val ss1 = s1.sorted()
val ss2 = s2.sorted()
assert(sa1.size() + sa2.size() + sl1.size() + sl2.size() + ss1.size() + ss2.size() == 15, "Set methods must work")

val arr1 = [10, 20, 30]
val arr2 = ["x", "y", "z"]
val as1 = arr1.toSet()
val as2 = arr2.toSet()
val ac1 = arr1.chunked(2)
val ac2 = arr2.chunked(2)
val aw1 = arr1.withIndex()
val aw2 = arr2.withIndex()
val az1 = arr1.zipWithNext()
val az2 = arr2.zipWithNext()
val ap1 = arr1.partition { it > 15 }
val ap2 = arr2.partition { it == "x" }
val slc1 = arr1.slice(arr1.indices())
val slc2 = arr2.slice(arr2.indices())
assert(as1.size() + as2.size() == 6, "Array.toSet must work")
assert(ac1.size() + ac2.size() == 4, "Array.chunked must work")
assert(aw1.size() + aw2.size() == 6, "Array.withIndex must work")
assert(az1.size() + az2.size() == 4, "Array.zipWithNext must work")
assert(ap1.first.size() + ap2.first.size() == 3, "Array.partition must work")
assert(slc1.size() + slc2.size() == 6, "Array.slice(indices()) must work")
println("OK")
)###",
				"OK\n"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			std::ostringstream captured;
			std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
			bool ran = false;
			try {
				ran = comp.compileAndRun(tc.name, tc.code);
			} catch (...) {
				std::cerr.rdbuf(oldCerr);
				throw;
			}
			std::cerr.rdbuf(oldCerr);

			std::string actualOut = captured.str();
			// Normalize CRLF if any
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "GenericConcreteReturn failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGenericConcreteReturnTypes\n";
		} else {
			std::cerr << "Failed testGenericConcreteReturnTypes\n";
		}
	}

	totalCount += AutolangTests::runAllCompileTimeRules(sharedCompiler, "tests/rule/compile_time", passedCount);
	totalCount += AutolangTests::runAllRuntimeRules(sharedCompiler, "tests/rule/runtime", passedCount);

	auto end = std::chrono::high_resolution_clock::now();
	auto duration =
	    std::chrono::duration_cast<std::chrono::milliseconds>(end - processStart);
	std::cout << '\n' << "Total time : " << duration.count() << " ms" << '\n';

	std::cout << "Test summary: " << passedCount << "/" << totalCount << " passed.\n";

	if (passedCount != totalCount) {
		return 1;
	}

	return 0;
}
