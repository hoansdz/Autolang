#define AUTOLANG_LIMIT_OPCODE
// #define NO_INCLUDE_LIBS_HTTP
#include <Autolang.hpp>
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/Profiler.hpp"
#include "host_call.hpp"
#include <unordered_set>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
#include <vector>

namespace AutolangTests {

struct ScopedCerrSilence {
	std::streambuf *oldCerr;
	std::ostringstream nullStream;
	ScopedCerrSilence() : oldCerr(std::cerr.rdbuf(nullStream.rdbuf())) {}
	~ScopedCerrSilence() { std::cerr.rdbuf(oldCerr); }
	ScopedCerrSilence(const ScopedCerrSilence &) = delete;
	ScopedCerrSilence &operator=(const ScopedCerrSilence &) = delete;
};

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

		{
			ScopedCerrSilence silence;
			compiler.run();
		}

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
		std::cerr.flush();
		std::cout.flush();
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
		{
			AutolangTests::ScopedCerrSilence silence;
			timeoutCompiler.runSource("while (true) {}");
		}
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

		compiler.setOnError([](std::string_view) {});
		for (const auto &code : invalidScopeCodes) {
			compiler.refresh();
			bool comp = compiler.compile("test_invalid_scope.al", code.c_str());
			if (comp && !compiler.hasError()) {
				ok = false;
				std::cerr << "Expected compile error for non-function scope argument but got success: " << code << "\n";
			}
		}
		compiler.setOnError(nullptr);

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
			bool crashRes = false;
			{
				AutolangTests::ScopedCerrSilence silence;
				crashRes = comp.compileAndRun("test_crash.al", crashCode);
			}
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
assert("${g}".length > 0, "function string interpolation")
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
			if (!tMap21.has_value() || (tMap21->name != "Array" && tMap21->name != "List")) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 21) expected Array/List, got "
				          << (tMap21.has_value() ? tMap21->name : "null") << "\n";
			}
			auto tMap20 = comp.typeOf("listOf(1).map { it }", 1, 20);
			if (!tMap20.has_value() || (tMap20->name != "Array" && tMap20->name != "List")) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 20) expected Array/List, got "
				          << (tMap20.has_value() ? tMap20->name : "null") << "\n";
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

		// Ca nghiệm thu: x?.f == giá trị khác null thì x khác null; vế kia có thể null thì không
		{
			struct SafeAccessCase {
				const char *cond;
				bool nullable;
			};
			const SafeAccessCase cases[] = {
			    {"p?.n == 3", false},   {"3 == p?.n", false},
			    {"p?.n != null", false}, {"p?.n == k", false},
			    {"p?.n == m", true},     {"p?.n != 3", true},
			    {"p?.n == null", true},  {"p?.n == 3 || k == 1", true},
			};
			for (const auto &item : cases) {
				std::string code =
				    std::string("class P(val n: Int)\nfun f(p: P?, k: Int, m: Int?) {\n if (") +
				    item.cond + ") {\n  val z = p\n }\n}\n";
				auto t = comp.typeOf(code.c_str(), 4, 11);
				if (!t.has_value() || t->name != "P" || t->nullable != item.nullable) {
					ok = false;
					std::cerr << "P13c: wrong smart cast after '" << item.cond << "'\n";
				}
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

	// Global `val n = c ?: ...` where `c` has no type (its initializer failed):
	// the assignment used to be optimized twice and segfault. Must fail cleanly.
	{
		totalCount++;
		bool ok = true;
		const char *bad[] = {
			"val c = undefinedFn(1)\nval n = c ?: 1\n",
			"val c = undefinedFn(1)\nval n = c ?: \"\"\nprintln(n)\n",
			"val c = undefinedFn(1)\nval d = c\nval n = d ?: 1\n",
		};
		for (const char *code : bad) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto res = comp.checkScript(code);
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisUntypedGlobal: expected compile error for: " << code << "\n";
			}
		}
		// Valid globals with `?:` still compile and infer their type
		const char *good[] = {
			"val c: Int? = null\nval n = c ?: 1\nprintln(n + 1)\n",
			"val c: String? = \"a\"\nval n = c ?: \"b\"\nprintln(n.length())\n",
		};
		for (const char *code : good) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto res = comp.checkScript(code);
			if (!res.ok) {
				ok = false;
				std::cerr << "ElvisUntypedGlobal: expected success for: " << code << "\n";
			}
		}
		// getCompletions repairs `c.x ?: 1` into `c ?: 1` and compiles it
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			comp.checkScript("val c = undefinedFn(1)\nval n = c.x ?: 1\n", "input.al");
			(void)comp.getCompletions("input.al", 2, 11);
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testElvisUntypedGlobalNoCrash\n";
		} else {
			std::cerr << "Failed testElvisUntypedGlobalNoCrash\n";
		}
	}

	// Unknown function called through a class or an object: suggestions list
	// only what that access can reach. No constructor (`Repo.Repo` is not
	// callable), and no instance members after `Repo.` (static access).
	{
		totalCount++;
		bool ok = true;
		const char *decls =
		    "class Repo {\n"
		    "    val label: String = \"r\"\n"
		    "    static fun listItems(): Array<Int> { return [1] }\n"
		    "    static fun searchItems(q: String): Array<Int> { return [2] }\n"
		    "    fun getItem(id: Int): Int { return id }\n"
		    "}\n";
		struct Case {
			const char *call;
			const char *mustHave;
			const char *mustNot[3];
		};
		const Case cases[] = {
		    {"val x = Repo.getItems(1)\n", "listItems", {"Repo", "getItem", "label"}},
		    {"val x = Repo?.getItems(1)\n", "listItems", {"Repo", "getItem", "label"}},
		    {"val r = Repo()\nval x = r.getItems(1)\n", "getItem", {"Repo", nullptr, nullptr}},
		};
		for (const Case &c : cases) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			std::string code = std::string(decls) + c.call;
			auto res = comp.checkScript(code);
			const Autolang::Diagnostic *hit = nullptr;
			for (const auto &d : res.diagnostics)
				if (d.code == "OVERLOAD_NOT_FOUND") hit = &d;
			if (!hit) {
				ok = false;
				std::cerr << "MemberSuggest: no OVERLOAD_NOT_FOUND for: " << c.call << "\n";
				continue;
			}
			const auto &s = hit->suggestions;
			if (std::find(s.begin(), s.end(), c.mustHave) == s.end()) {
				ok = false;
				std::cerr << "MemberSuggest: missing '" << c.mustHave << "' for: " << c.call << "\n";
			}
			for (const char *bad : c.mustNot) {
				if (bad && std::find(s.begin(), s.end(), bad) != s.end()) {
					ok = false;
					std::cerr << "MemberSuggest: unexpected '" << bad << "' for: " << c.call << "\n";
				}
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testMemberCallSuggestionsReachable\n";
		} else {
			std::cerr << "Failed testMemberCallSuggestionsReachable\n";
		}
	}

	// Locals declared inside a `when` branch are in scope there (scopeAt and
	// completions), the same as inside an `if` branch; a local of one branch is
	// not visible in another.
	{
		totalCount++;
		bool ok = true;
		const std::string decls =
		    "class P { val id: String = \"a\"; val keeperId: String = \"k\" }\n"
		    "val n = 1\n";
		auto hasName = [](const std::vector<Autolang::VarMeta> &vars, const char *name) {
			for (const auto &v : vars)
				if (v.name == name)
					return true;
			return false;
		};
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			const std::string code = decls +
			                         "when {\n"
			                         "    n == 0 -> {\n"
			                         "        val t: P? = P()\n"
			                         "        println(t)\n"
			                         "    }\n"
			                         "    else -> {\n"
			                         "        val u = P()\n"
			                         "        println(u)\n"
			                         "    }\n"
			                         "}\n";
			auto inFirst = comp.scopeAt(code, 6, 9);
			auto inElse = comp.scopeAt(code, 10, 9);
			if (!hasName(inFirst, "t") || !hasName(inElse, "u") || hasName(inElse, "t")) {
				ok = false;
				std::cerr << "WhenBranchScope: scopeAt t(first)=" << hasName(inFirst, "t")
				          << " u(else)=" << hasName(inElse, "u") << " t(else)=" << hasName(inElse, "t") << "\n";
			}
		}
		{
			// Unknown member followed by `?:`: completions repair the line and
			// must still find the type of the branch local `t`
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			const std::string code = decls +
			                         "when {\n"
			                         "    n == 0 -> {\n"
			                         "        val t: P? = P()\n"
			                         "        val z = t?.penId ?: \"\"\n";
			comp.analyze("input.al", code);
			auto items = comp.getCompletions("input.al", 6, 20);
			bool hasKeeper = false;
			for (const auto &it : items)
				if (it.label == "keeperId")
					hasKeeper = true;
			if (!hasKeeper) {
				ok = false;
				std::cerr << "WhenBranchScope: completions after `t?.` in a when branch miss keeperId ("
				          << items.size() << " items)\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testWhenBranchScope\n";
		} else {
			std::cerr << "Failed testWhenBranchScope\n";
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

	{
		totalCount++;
		bool ok = true;
		struct OwnershipCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		std::vector<OwnershipCase> cases = {
			{
				"bug1_map_entries_sorted_by",
				R"###(
val m = mutableMapOf<Int, Int>()
m[4] = 1
m[2] = 0
val o = m.entries.sortedBy { it.value }
println(o[0].key)
println(o[0].value)
println(o[1].key)
)###",
				"2\n0\n4\n"
			},
			{
				"bug1_map_entries_sorted_by_looped",
				R"###(
for (k in 0..1) {
    val m = mutableMapOf<Int, Int>()
    m[4] = 1
    m[2] = 0
    val o = m.entries.sortedBy { it.value }
    println(o[0].key)
    println(o[0].value)
    println(o[1].key)
}
)###",
				"2\n0\n4\n2\n0\n4\n"
			},
			{
				"bug1_map_string_int_sorted_by",
				R"###(
val m = mutableMapOf<String, Int>()
m["b"] = 2
m["a"] = 1
m["c"] = 0
val o = m.entries.sortedBy { it.value }
println("${o[0].key}:${o[0].value}")
println("${o[1].key}:${o[1].value}")
println("${o[2].key}:${o[2].value}")
)###",
				"c:0\na:1\nb:2\n"
			},
			{
				"bug2_grid_indices_clear_add_all_2iter",
				R"###(
val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]
for (s in 1..2) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in 0..2) {
            nextRow.add("q")
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("grid ${grid.size()} ${grid[0].size()}")
}
)###",
				"grid 2 3\ngrid 2 3\n"
			},
			{
				"bug2_grid_indices_clear_add_all_3iter",
				R"###(
val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]
for (s in 1..3) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in 0..2) {
            nextRow.add("q${s}_${r}_${c}")
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("grid ${grid.size()} ${grid[0].size()} ${grid[1].size()} ${grid[0][0]} ${grid[1][2]}")
}
)###",
				"grid 2 3 3 q1_0_0 q1_1_2\ngrid 2 3 3 q2_0_0 q2_1_2\ngrid 2 3 3 q3_0_0 q3_1_2\n"
			},
			{
				"bug2_grid_indices_with_inner_func_call",
				R"###(
fun nextState(cell: String, r: Int, c: Int, g: Array<Array<String>>): String {
    var count = 0
    for (dr in -1..1) {
        for (dc in -1..1) {
            if (dr == 0 && dc == 0) continue
            val nr = r + dr
            val nc = c + dc
            if (nr >= 0 && nr < g.size() && nc >= 0 && nc < g[0].size()) {
                if (g[nr][nc] == "#") {
                    count++
                }
            }
        }
    }
    if (cell == "#") {
        if (count == 2 || count == 3) return "#"
        return "."
    }
    if (count == 3) return "#"
    return "."
}

val grid: Array<Array<String>> = [
    [".", "#", "."],
    [".", "#", "."],
    [".", "#", "."]
]
for (s in 1..3) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in grid[r].indices) {
            nextRow.add(nextState(grid[r][c], r, c, grid))
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("${grid.size()}x${grid[0].size()}:${grid[0].joinToString("")}|${grid[1].joinToString("")}|${grid[2].joinToString("")}")
}
)###",
				"3x3:...|###|...\n3x3:.#.|.#.|.#.\n3x3:...|###|...\n"
			},
			{
				"array_ownership_other_methods_and_for_iterables",
				R"###(
val m = mutableMapOf<String, Int>()
m["x"] = 10
m["y"] = 20
val sd = m.entries.sortedByDescending { it.value }
println("${sd[0].key}:${sd[0].value}|${sd[1].key}:${sd[1].value}")

val sw = m.entries.sortedWith { a, b -> a.value - b.value }
println("${sw[0].key}:${sw[1].key}")

val pairs = [Pair("p", 1), Pair("q", 2)]
val uz = pairs.unzip()
println("${uz.first.joinToString(",")}|${uz.second.joinToString(",")}")

val zt = ["a", "b"].zip([1, 2]) { a, b -> "$a$b" }
val zwn = ["a", "b", "c"].zipWithNext { a, b -> "$a-$b" }
val fmi = ["x", "y"].flatMapIndexed { idx, v -> ["$idx:$v"] }
val bs = ["a", "b", "c", "d"].binarySearch("c")
println("${zt.joinToString(",")}|${zwn.joinToString(",")}|${fmi.joinToString(",")}|$bs")

val words = ["a", "b", "c", "d"]
words.removeAll(["b", "d"])
val keep = ["a", "c"]
words.retainAll(["a"])
println("${words.joinToString(",")}|${keep.containsAll(["a"])}")

val st = setOf("s1", "s2")
var acc = 0
for (iter in 1..3) {
    val g: Array<Array<String>> = [["u", "v"]]
    for (idx in g.indices) { acc += idx + 1 }
    for (k in m.keys) { acc += k.length }
    for (v in m.values) { acc += v }
    for (e in m.entries) { acc += e.value }
    for (entry in m) { acc += entry.value }
    for (f in words.filter { it == "a" }) { acc += f.length }
    for (mp in words.map { it + "!" }) { acc += mp.length }
    for (sl in st.toList()) { acc += sl.length }
}
println("acc=$acc")
)###",
				"y:20|x:10\nx:y\np,q|1,2\na1,b2|a-b,b-c|0:x,1:y|2\na|1\nacc=300\n"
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
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "VmOwnership failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testVmOwnershipBugs\n";
		} else {
			std::cerr << "Failed testVmOwnershipBugs\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct MemberIndexCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		std::vector<MemberIndexCase> cases = {
			{
				"map_entry_value_index",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
for (e in m.entries) {
    val v = e.value
    println(v[0])
    println(e.value[1])
}
)###",
				"x\ny\n"
			},
			{
				"map_entry_key_array_index",
				R"###(
val m = mutableMapOf<Array<Int>, String>()
m[[10, 20]] = "ok"
for (e in m.entries) {
    println(e.key[0])
    println(e.key[1])
}
)###",
				"10\n20\n"
			},
			{
				"pair_first_second_index",
				R"###(
val p = Pair<Array<Int>, Array<Int>>([10, 20], [30, 40])
println(p.first[0])
println(p.second[1])
)###",
				"10\n40\n"
			},
			{
				"generic_box_item_index",
				R"###(
class Box<T>(val item: T) {}
val b = Box<Array<String>>(["hello", "world"])
println(b.item[0])
println(b.item[1])
val b2 = Box([100, 200])
println(b2.item[1])
)###",
				"hello\nworld\n200\n"
			},
			{
				"chained_member_index",
				R"###(
class C(val c: Array<Int>) {}
class B(val b: C) {}
val a = B(C([7, 8, 9]))
println(a.b.c[0])
println(a.b.c[2])
)###",
				"7\n9\n"
			},
			{
				"member_index_assignment",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
for (e in m.entries) {
    e.value[1] = "z"
    println(e.value[0])
    println(e.value[1])
}
val arr = m[1]
if (arr != null) {
    println(arr[1])
}
class Box<T>(val item: T) {}
val box = Box<Array<Int>>([10, 20])
box.item[0] += 5
println(box.item[0])
)###",
				"x\nz\nz\n15\n"
			},
			{
				"member_index_method_call",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["hello", "world!"]
for (e in m.entries) {
    println(e.value[0].length())
    println(e.value[1].length())
}
)###",
				"5\n6\n"
			},
			{
				"map_entries_chained_index",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
println(m.entries[0].value[1])
)###",
				"y\n"
			},
			{
				"member_index_nested_and_this",
				R"###(
class MatrixBox(val grid: Array<Array<Int>>, val arr: Array<String>) {
    fun secondArr(): String {
        return this.arr[1]
    }
}
val b = MatrixBox([[1, 2], [3, 4]], ["p", "q"])
println(b.grid[0][1])
b.grid[0][1] = 99
println(b.grid[0][1])
println(b.secondArr())
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["a", "b"]
for (e in m.entries) {
    println("${e.value[0]}:${e.value[1]}")
}
)###",
				"2\n99\nq\na:b\n"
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
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "MemberIndex failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testMemberIndex\n";
		} else {
			std::cerr << "Failed testMemberIndex\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct IndexIncDecCase {
			const char *name;
			const char *code;
			const char *expectedOut;
			bool expectCompileError;
			const char *expectedErrSubstr;
		};
		std::vector<IndexIncDecCase> cases = {
			{
				"repro_bug_cells",
				R"###(
var cells: Array<Int> = [1, 2, 3]
cells[1]++
println(cells)
cells[1] += 1
println(cells)
var i = 0
cells[i]--
println(cells)
)###",
				"[1, 3, 3]\n[1, 4, 3]\n[0, 4, 3]\n",
				false,
				nullptr
			},
			{
				"statement_prefix_and_postfix_consecutive_lines",
				R"###(
var a: Array<Int> = [10, 20, 30]
var i = 1
a[i]++
println(a)
a[i]--
println(a)
++a[i]
println(a)
--a[i]
println(a)
++a[0]
--a[2]
println(a)
)###",
				"[10, 21, 30]\n[10, 20, 30]\n[10, 21, 30]\n[10, 20, 30]\n[11, 20, 29]\n",
				false,
				nullptr
			},
			{
				"expression_values_old_and_new",
				R"###(
var a: Array<Int> = [10, 20, 30]
val x = a[0]++
val y = ++a[0]
val u = a[1]--
val v = --a[1]
println("$x $y $u $v")
println(a)
val z = a[0]++ + ++a[0]
println(z)
println(a[0]++)
println(++a[0])
println(a)
)###",
				"10 12 20 18\n[12, 18, 30]\n26\n14\n16\n[16, 18, 30]\n",
				false,
				nullptr
			},
			{
				"member_and_method_index_incdec",
				R"###(
class Box(var arr: Array<Int>, var cells: Array<Int>) {
    fun step(): Unit {
        cells[1]++
        this.arr[1]++
        ++cells[0]
        --this.arr[2]
        println("${cells[0]} ${cells[1]} ${this.arr[1]} ${this.arr[2]}")
    }
}
val obj = Box([5, 10, 15], [1, 2, 3])
obj.arr[1]++
++obj.arr[1]
println(obj.arr)
obj.step()
println(obj.arr)
println(obj.cells)
)###",
				"[5, 12, 15]\n2 3 13 14\n[5, 13, 14]\n[2, 3, 3]\n",
				false,
				nullptr
			},
			{
				"nested_2d_array_incdec",
				R"###(
var grid: Array<Array<Int>> = [[1, 2], [3, 4]]
grid[0][1]++
println(grid[0][1])
val prev = grid[0][1]++
val next = ++grid[0][1]
grid[1][0]--
--grid[1][0]
println("$prev $next ${grid[0]} ${grid[1]}")
)###",
				"3\n3 5 [1, 5] [1, 4]\n",
				false,
				nullptr
			},
			{
				"side_effect_single_evaluation",
				R"###(
var arrHits = 0
var idxHits = 0
val data: Array<Int> = [100, 200, 300]
fun getArr(): Array<Int> {
    arrHits++
    return data
}
fun getIdx(): Int {
    idxHits++
    return 1
}
getArr()[getIdx()]++
val oldV = getArr()[getIdx()]++
val newV = ++getArr()[getIdx()]
var k = 0
data[k++]++
println("$arrHits $idxHits $oldV $newV $k $data")
)###",
				"3 3 201 203 1 [101, 203, 300]\n",
				false,
				nullptr
			},
			{
				"loop_1000_rounds_sum",
				R"###(
var a: Array<Int> = [0, 0, 0, 0]
for (r in 0..<1000) {
    a[r % 4]++
}
var sum = 0
for (v in a) {
    sum += v
}
println("$sum $a")
)###",
				"1000 [250, 250, 250, 250]\n",
				false,
				nullptr
			},
			{
				"float_array_incdec",
				R"###(
var f: Array<Float> = [1.5, 2.5]
f[0]++
++f[0]
f[1]--
--f[1]
println(f)
val oldF = f[0]++
val newF = ++f[0]
println(oldF)
println(newF)
println(f)
)###",
				"[3.5, 0.5]\n3.500000\n5.500000\n[5.5, 0.5]\n",
				false,
				nullptr
			},
			{
				"mutable_map_force_non_null_incdec",
				R"###(
val m = mutableMapOf<String, Int>()
m["k"] = 10
val snap = m["k"]!
m["k"]!++
println("${snap} ${m["k"]!}")
val oldV = m["k"]!++
val newV = ++m["k"]!
m["k"]!--
--m["k"]!
println("$oldV $newV ${m["k"]!}")
)###",
				"10 11\n11 13 11\n",
				false,
				nullptr
			},
			{
				"mutable_map_nullable_rejected",
				R"###(
val m = mutableMapOf<String, Int>()
m["k"] = 10
m["k"]++
)###",
				"",
				true,
				"nullable"
			},
			{
				"plain_vars_and_fields_incdec",
				R"###(
var g = 5
class Counter(var count: Int) {
    fun bump(): Unit {
        this.count++
        ++this.count
        println(this.count)
    }
}
var x = 1
x++
++x
x--
println("$g $x")
g++
--g
val c = Counter(10)
c.count++
c.bump()
val oldC = c.count--
val newC = --c.count
println("$g $oldC $newC ${c.count}")
)###",
				"5 2\n13\n5 13 11 11\n",
				false,
				nullptr
			},
			{
				"closure_capture_indexed_incdec",
				R"###(
var a: Array<Int> = [1, 2, 3]
val fn = {
    a[0]++
    ++a[1]
    a[2]--
}
fn()
fn()
println(a)
)###",
				"[3, 4, 1]\n",
				false,
				nullptr
			},
			{
				"non_writable_index_rejected",
				R"###(
val s = "abc"
s[0]++
)###",
				"",
				true,
				nullptr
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
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (tc.expectCompileError) {
				std::string lowErrs = errs;
				std::transform(lowErrs.begin(), lowErrs.end(), lowErrs.begin(), ::tolower);
				bool hasSub = !tc.expectedErrSubstr || (lowErrs.find(tc.expectedErrSubstr) != std::string::npos);
				if (ran || !comp.hasError() || !hasSub) {
					ok = false;
					std::cerr << "IndexIncDec expected compile error failed [" << tc.name << "]:\n"
					          << "  ran: " << ran << ", hasError: " << comp.hasError() << "\n"
					          << "  errs: " << errs << "\n";
				}
			} else {
				if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
					ok = false;
					std::cerr << "IndexIncDec failed [" << tc.name << "]:\n"
					          << "  errs: " << errs << "\n"
					          << "  expected: " << tc.expectedOut << "\n"
					          << "  actual:   " << actualOut << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testIndexIncDec\n";
		} else {
			std::cerr << "Failed testIndexIncDec\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		struct ElvisCase {
			const char *name;
			const char *code;
			const char *expectedOut;
			bool expectCompileError;
			const char *expectedErrSubstr;
		};

		std::vector<ElvisCase> cases = {
			{
				"elvis_inferred_for_nonnull",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
)###",
				"a\n",
				false,
				nullptr
			},
			{
				"elvis_inferred_for_null",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = null
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
println(its.size)
)###",
				"0\n",
				false,
				nullptr
			},
			{
				"elvis_annotated_array",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
fun getNullBag(): Bag? = null
val bag = getBag("b")
val its: Array<It> = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
val emptyIts: Array<It> = getNullBag()?.items ?: []
println(emptyIts.size)
)###",
				"a\n0\n",
				false,
				nullptr
			},
			{
				"elvis_direct_for_loop",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(ok: Bool): Bag? = if (ok) Bag([It("a", "x")]) else null
for (item in getBag(true)?.items ?: []) {
    println(item.pid)
}
var count = 0
for (item in getBag(false)?.items ?: []) {
    count++
}
println(count)
)###",
				"a\n0\n",
				false,
				nullptr
			},
			{
				"elvis_foreach_and_index",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
its.forEach { println(it.pid) }
println(its[0].pid)
fun takeIts(arr: Array<It>): Int = arr.size
println(takeIts(bag?.items ?: []))
)###",
				"a\na\n1\n",
				false,
				nullptr
			},
			{
				"elvis_zero_arg_intrinsics",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>, val tags: Set<It>, val byId: Map<String, It>)
fun getBag(ok: Bool): Bag? = if (ok) Bag([It("a", "x")], setOf(It("s", "y")), mapOf("k" to It("m", "z"))) else null
val l1 = getBag(true)?.items ?: listOf()
val l2 = getBag(true)?.items ?: mutableListOf()
val l3 = getBag(true)?.items ?: emptyList()
val l4 = getBag(true)?.items ?: listOfNotNull()
val s1 = getBag(true)?.tags ?: setOf()
val m1 = getBag(true)?.byId ?: mapOf()
val lEmpty = getBag(false)?.items ?: listOf()
val sEmpty = getBag(false)?.tags ?: setOf()
val mEmpty = getBag(false)?.byId ?: mapOf()
println("${l1[0].pid} ${l2[0].pid} ${l3[0].pid} ${l4[0].pid}")
for (it in s1) { println(it.pid) }
println("${m1["k"]!.pid} ${lEmpty.size} ${sEmpty.size} ${mEmpty.size}")
)###",
				"a a a a\ns\nm 0 0 0\n",
				false,
				nullptr
			},
			{
				"elvis_double_qmark_alias",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?? []
for (item in its) {
    println(item.pid)
}
)###",
				"a\n",
				false,
				nullptr
			},
			{
				"elvis_target_precedence_return_and_chained",
				R"###(
class Base(val pid: String)
class Sub extends Base {
    constructor(pid: String) {
        super(pid)
    }
}
fun getSubs(ok: Bool): Array<Sub>? = if (ok) [Sub("sub1")] else null
val xs: Array<Base> = getSubs(true) ?: []
val xsEmpty: Array<Base> = getSubs(false) ?: []
xsEmpty.add(Base("b"))
fun getItems(ok: Bool): Array<Base> = getSubs(ok) ?: []
fun countBases(arr: Array<Base>): Int = arr.size
val chained = getSubs(false) ?: getSubs(true) ?: []
println("${xs[0].pid} ${xsEmpty[0].pid} ${getItems(true)[0].pid} ${getItems(false).size} ${countBases(getItems(false))} ${chained[0].pid}")
)###",
				"sub1 b sub1 0 0 sub1\n",
				false,
				nullptr
			},
			{
				"elvis_non_empty_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its: Array<It> = bag?.items ?: [1]
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_non_empty_inferred_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: [1]
for (item in its) {
    println(item.pid)
}
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_missing_member_nope_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.nope)
}
)###",
				"",
				true,
				"cannot find member name 'nope' in class 'it'"
			},
			{
				"elvis_non_collection_left_no_target_error",
				R"###(
val x: Int? = null
val y = x ?: []
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_typed_empty_intrinsic_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its: Array<It> = bag?.items ?: listOf<String>()
)###",
				"",
				true,
				"must be of compatible types"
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
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (tc.expectCompileError) {
				std::string lowErrs = errs;
				std::transform(lowErrs.begin(), lowErrs.end(), lowErrs.begin(), ::tolower);
				bool hasSub = !tc.expectedErrSubstr || (lowErrs.find(tc.expectedErrSubstr) != std::string::npos);
				if (ran || !comp.hasError() || !hasSub) {
					ok = false;
					std::cerr << "ElvisEmpty expected compile error failed [" << tc.name << "]:\n"
					          << "  ran: " << ran << ", hasError: " << comp.hasError() << "\n"
					          << "  errs: " << errs << "\n";
				}
			} else {
				if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
					ok = false;
					std::cerr << "ElvisEmpty failed [" << tc.name << "]:\n"
					          << "  errs: " << errs << "\n"
					          << "  expected: " << tc.expectedOut << "\n"
					          << "  actual:   " << actualOut << "\n";
				}
			}
		}

		// P13 checkScript & typeOf checks for Elvis empty collection
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});

			const std::string validCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its = bag?.items ?: []\n"
			    "its\n";
			auto chkOk = comp.checkScript(validCode);
			if (!chkOk.ok || !chkOk.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript valid failed\n";
			}

			// typeOf on `its` at line 6: `its` ends at col 3 (query col 4)
			auto tVar = comp.typeOf(validCode, 6, 4);
			if (!tVar.has_value() || tVar->name != "Array" || tVar->nullable ||
			    tVar->inputs.size() != 1 || tVar->inputs[0].name != "It" || tVar->inputs[0].nullable) {
				ok = false;
				std::cerr << "ElvisEmpty P13 typeOf(its) expected Array<It>, got "
				          << (tVar.has_value() ? tVar->name : "<null>") << "\n";
			}

			// typeOf on `bag?.items ?: []` at line 5: `val its = bag?.items ?: []` ends at col 25 (query col 26)
			auto tExpr = comp.typeOf(validCode, 5, 26);
			if (!tExpr.has_value() || tExpr->name != "Array" || tExpr->nullable ||
			    tExpr->inputs.size() != 1 || tExpr->inputs[0].name != "It" || tExpr->inputs[0].nullable) {
				ok = false;
				std::cerr << "ElvisEmpty P13 typeOf(elvis expr) expected Array<It>, got "
				          << (tExpr.has_value() ? tExpr->name : "<null>") << "\n";
			}

			// Negative checkScript: `item.nope` -> col points at `nope` and message mentions 'It', not 'Any'
			const std::string badMemberCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its = bag?.items ?: []\n"
			    "for (item in its) {\n"
			    "    println(item.nope)\n"
			    "}\n";
			auto chkBad = comp.checkScript(badMemberCode);
			if (chkBad.ok || chkBad.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript item.nope expected failure\n";
			} else {
				const auto &d = chkBad.diagnostics[0];
				if (d.line != 7 || d.col != 18 || d.endCol != 22 ||
				    d.message.find("'nope'") == std::string::npos ||
				    d.message.find("'It'") == std::string::npos ||
				    d.message.find("'Any'") != std::string::npos) {
					ok = false;
					std::cerr << "ElvisEmpty P13 checkScript item.nope diagnostic mismatch: line="
					          << d.line << " col=" << d.col << " msg=" << d.message << "\n";
				}
			}

			// Negative checkScript: `val its: Array<It> = bag?.items ?: [1]`
			const std::string badElemCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its: Array<It> = bag?.items ?: [1]\n";
			auto chkMismatch = comp.checkScript(badElemCode);
			if (chkMismatch.ok || chkMismatch.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript ?: [1] expected failure\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testElvisEmptyCollection\n";
		} else {
			std::cerr << "Failed testElvisEmptyCollection\n";
		}
	}

	// Missing-return function body: P13 typeOf / scopeAt / getScriptSymbols / checkScript
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const std::string missingRetCode =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun test(bag: Bag?): Int {\n"
		    "\n"
		    "val _adaai_p13_v = bag?.items ?: []\n"
		    "\n"
		    "}\n";

		// 1. typeOf on local val and on Elvis expression inside missing-return body
		auto tLocal = comp.typeOf(missingRetCode, 5, 17);
		if (!tLocal.has_value() || tLocal->name != "Array" || tLocal->nullable ||
		    tLocal->inputs.size() != 1 || tLocal->inputs[0].name != "It" || tLocal->inputs[0].nullable) {
			ok = false;
			std::cerr << "MissingReturn typeOf(5, 17) expected Array<It>, got "
			          << (tLocal.has_value() ? tLocal->name : "<null>") << "\n";
		}

		auto tElvis = comp.typeOf(missingRetCode, 5, 37);
		if (!tElvis.has_value() || tElvis->name != "Array" || tElvis->nullable ||
		    tElvis->inputs.size() != 1 || tElvis->inputs[0].name != "It" || tElvis->inputs[0].nullable) {
			ok = false;
			std::cerr << "MissingReturn typeOf(5, 37) expected Array<It>, got "
			          << (tElvis.has_value() ? tElvis->name : "<null>") << "\n";
		}

		// 2. scopeAt and getScriptSymbols inside/on missing-return script
		auto sc = comp.scopeAt(missingRetCode, 6, 1);
		bool foundBagParam = false;
		bool foundLocalV = false;
		for (const auto &v : sc) {
			if (v.name == "bag" && v.type.name == "Bag" && v.type.nullable) {
				foundBagParam = true;
			}
			if (v.name == "_adaai_p13_v" && v.type.name == "Array" && !v.type.nullable &&
			    v.type.inputs.size() == 1 && v.type.inputs[0].name == "It") {
				foundLocalV = true;
			}
		}
		if (!foundBagParam || !foundLocalV) {
			ok = false;
			std::cerr << "MissingReturn scopeAt missing expected vars (bag=" << foundBagParam
			          << ", _adaai_p13_v=" << foundLocalV << ")\n";
		}

		auto syms = comp.getScriptSymbols(missingRetCode);
		if (!syms.has_value()) {
			ok = false;
			std::cerr << "MissingReturn getScriptSymbols returned null\n";
		} else {
			bool foundIt = false, foundBag = false, foundTest = false;
			for (const auto &c : syms->classes) {
				if (c.name == "It") foundIt = true;
				if (c.name == "Bag") foundBag = true;
			}
			for (const auto &f : syms->functions) {
				if (f.name == "test") foundTest = true;
			}
			if (!foundIt || !foundBag || !foundTest) {
				ok = false;
				std::cerr << "MissingReturn getScriptSymbols missing symbols\n";
			}
		}

		// 3. checkScript still reports missing return unchanged
		auto chkMissingOnly = comp.checkScript(missingRetCode);
		if (chkMissingOnly.ok || chkMissingOnly.diagnostics.size() != 1) {
			ok = false;
			std::cerr << "MissingReturn checkScript expected 1 diagnostic, got "
			          << chkMissingOnly.diagnostics.size() << "\n";
		} else {
			const auto &d = chkMissingOnly.diagnostics[0];
			if (d.line != 3 || d.col != 1 || d.code != "SYNTAX" ||
			    d.message != "Function test is missing a return statement") {
				ok = false;
				std::cerr << "MissingReturn checkScript diagnostic mismatch: line=" << d.line
				          << " col=" << d.col << " code=" << d.code << " msg=" << d.message << "\n";
			}
		}

		// 4. Loop variable & smart cast inside missing-return body
		const std::string loopCode =
		    "data class It(val pid: String)\n"
		    "fun test(its: Array<It>): Int {\n"
		    "    for (item in its) {\n"
		    "        val e = item\n"
		    "    }\n"
		    "}\n";
		auto tLoopDecl = comp.typeOf(loopCode, 3, 14);
		auto tLoopUse = comp.typeOf(loopCode, 4, 21);
		if (!tLoopDecl.has_value() || tLoopDecl->name != "It" || tLoopDecl->nullable ||
		    !tLoopUse.has_value() || tLoopUse->name != "It" || tLoopUse->nullable) {
			ok = false;
			std::cerr << "MissingReturn loop variable typeOf failed\n";
		}

		const std::string smartCastCode =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun test(bag: Bag?): Int {\n"
		    "    if (bag != null) {\n"
		    "        val items = bag.items\n"
		    "    }\n"
		    "}\n";
		auto tSmartItems = comp.typeOf(smartCastCode, 5, 18);
		auto tSmartBag = comp.typeOf(smartCastCode, 5, 24);
		if (!tSmartItems.has_value() || tSmartItems->name != "Array" ||
		    tSmartItems->inputs.size() != 1 || tSmartItems->inputs[0].name != "It" ||
		    !tSmartBag.has_value() || tSmartBag->name != "Bag" || tSmartBag->nullable) {
			ok = false;
			std::cerr << "MissingReturn smart cast typeOf failed\n";
		}

		// 5. checkScript reports BOTH missing return AND body diagnostic (Elvis mismatch)
		const std::string elvisErrMissingRet =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun get(bag: Bag?): Array<It> {\n"
		    "    val x: Array<It> = bag?.items ?: 5\n"
		    "}\n";
		const std::string elvisErrUnit =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun get(bag: Bag?) {\n"
		    "    val x: Array<It> = bag?.items ?: 5\n"
		    "}\n";
		auto chkElvisMissing = comp.checkScript(elvisErrMissingRet);
		auto chkElvisUnit = comp.checkScript(elvisErrUnit);
		if (chkElvisMissing.ok || chkElvisUnit.ok ||
		    chkElvisUnit.diagnostics.size() != 1 ||
		    chkElvisMissing.diagnostics.size() != 2) {
			ok = false;
			std::cerr << "MissingReturn + Elvis error count mismatch: missing="
			          << chkElvisMissing.diagnostics.size()
			          << " unit=" << chkElvisUnit.diagnostics.size() << "\n";
		} else {
			const auto &d0 = chkElvisMissing.diagnostics[0];
			const auto &d1 = chkElvisMissing.diagnostics[1];
			const auto &du = chkElvisUnit.diagnostics[0];
			if (d0.line != 3 || d0.col != 1 || d0.code != "SYNTAX" ||
			    d0.message != "Function get is missing a return statement" ||
			    d1.line != du.line || d1.col != du.col ||
			    d1.endLine != du.endLine || d1.endCol != du.endCol ||
			    d1.code != du.code || d1.message != du.message) {
				ok = false;
				std::cerr << "MissingReturn + Elvis diagnostics mismatch\n";
			}
		}

		// 6. checkScript reports BOTH missing return AND body diagnostic (type mismatch)
		const std::string assignErrMissingRet =
		    "fun get(): Int {\n"
		    "    val y: Int = \"a\"\n"
		    "}\n";
		const std::string assignErrUnit =
		    "fun get() {\n"
		    "    val y: Int = \"a\"\n"
		    "}\n";
		auto chkAssignMissing = comp.checkScript(assignErrMissingRet);
		auto chkAssignUnit = comp.checkScript(assignErrUnit);
		if (chkAssignMissing.ok || chkAssignUnit.ok ||
		    chkAssignUnit.diagnostics.size() != 1 ||
		    chkAssignMissing.diagnostics.size() != 2) {
			ok = false;
			std::cerr << "MissingReturn + Int=String error count mismatch: missing="
			          << chkAssignMissing.diagnostics.size()
			          << " unit=" << chkAssignUnit.diagnostics.size() << "\n";
		} else {
			const auto &d0 = chkAssignMissing.diagnostics[0];
			const auto &d1 = chkAssignMissing.diagnostics[1];
			const auto &du = chkAssignUnit.diagnostics[0];
			if (d0.line != 1 || d0.col != 1 || d0.code != "SYNTAX" ||
			    d0.message != "Function get is missing a return statement" ||
			    d1.line != du.line || d1.col != du.col ||
			    d1.endLine != du.endLine || d1.endCol != du.endCol ||
			    d1.code != du.code || d1.message != du.message) {
				ok = false;
				std::cerr << "MissingReturn + Int=String diagnostics mismatch\n";
			}
		}

		// getScriptSymbols still returns null when body has a real semantic error
		if (comp.getScriptSymbols(assignErrMissingRet).has_value()) {
			ok = false;
			std::cerr << "MissingReturn + body error getScriptSymbols expected null\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testTypeOfMissingReturn\n";
		} else {
			std::cerr << "Failed testTypeOfMissingReturn\n";
		}
	}

	// Extra bug: string template as a `when (subject)` branch condition
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const std::string whenCode =
		    "val s = \"ab\"\n"
		    "val q = \"a\"\n"
		    "val r = when (s) {\n"
		    "    \"${q}b\" -> 1\n"
		    "    else -> 2\n"
		    "}\n"
		    "val s2 = \"xy\"\n"
		    "val r2 = when (s2) {\n"
		    "    \"${q}b\" -> 1\n"
		    "    \"${q}c\", \"x${\"y\"}\" -> 3\n"
		    "    else -> 2\n"
		    "}\n"
		    "val n = 3\n"
		    "val r3 = when (n) {\n"
		    "    1 + 2 -> 10\n"
		    "    else -> 20\n"
		    "}\n"
		    "println(\"${r} ${r2} ${r3}\")\n";

		auto chk = comp.checkScript(whenCode);
		if (!chk.ok || !chk.diagnostics.empty()) {
			ok = false;
			std::cerr << "WhenTemplate checkScript failed\n";
			for (const auto &d : chk.diagnostics) {
				std::cerr << "  " << d.line << ":" << d.col << " " << d.message << "\n";
			}
		}

		comp.refresh();
		std::ostringstream captured;
		std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
		bool ran = comp.compileAndRun("when_template.al", whenCode.c_str());
		std::cerr.rdbuf(oldCerr);
		std::string actualOut = captured.str();
		actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
		if (!ran || comp.hasError() || comp.hasException() || actualOut != "1 3 10\n") {
			ok = false;
			std::cerr << "WhenTemplate run failed: ran=" << ran << " out=" << actualOut << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testWhenTemplateCondition\n";
		} else {
			std::cerr << "Failed testWhenTemplateCondition\n";
		}
	}

	// Class name used as a bare value expression must fail at compile time (never stack-underflow "Floor")
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::vector<std::string> errors;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });
		comp.setShowWarnings(false);

		struct InvalidClassValCase {
			const char *name;
			const char *code;
			uint32_t expectedLine;
			uint32_t expectedCol;
			const char *expectedClass;
		};

		const std::vector<InvalidClassValCase> invalidCases = {
		    {"user_class_val", "class Patron(val id: String)\nval p = Patron\nprintln(\"after\")", 2, 9, "Patron"},
		    {"builtin_math_val", "val m = Math\nprintln(\"after\")", 1, 9, "Math"},
		    {"array_literal", "class Patron(val id: String)\nval a = [Patron]\nprintln(\"after\")", 2, 10, "Patron"},
		    {"return_stmt", "class Patron(val id: String)\nfun f(): Any { return Patron }\nf()", 2, 23, "Patron"},
		    {"lambda_body", "class Patron(val id: String)\nval f = { Patron }", 2, 11, "Patron"},
		    {"call_arg", "class Patron(val id: String)\nprintln(Patron)", 2, 9, "Patron"},
		    {"pair_operand", "class Patron(val id: String)\nval p = Patron to 1", 2, 9, "Patron"},
		    {"scope_fun", "class Patron(val id: String)\nPatron.let { 1 }", 2, 1, "Patron"},
		};

		for (const auto &tc : invalidCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.size() != 1) {
				ok = false;
				std::cerr << "ClassAsValue checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			} else {
				const auto &d = chk.diagnostics[0];
				if (d.line != tc.expectedLine || d.col != tc.expectedCol ||
				    d.message.find(tc.expectedClass) == std::string::npos ||
				    d.message.find("cannot be used as a value") == std::string::npos) {
					ok = false;
					std::cerr << "ClassAsValue diag mismatch for " << tc.name
					          << ": line=" << d.line << " col=" << d.col
					          << " msg=" << d.message << "\n";
				}
			}

			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("class_as_value.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "ClassAsValue compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException()
				          << " exc=" << comp.getException() << "\n";
			}
			if (errors.empty() || errors[0].find("cannot be used as a value") == std::string::npos) {
				ok = false;
				std::cerr << "ClassAsValue compileAndRun missing readable error for " << tc.name << "\n";
			}
		}

		// Valid class usages must still compile and run
		const char *validCode = R"###(
class Patron(val id: String)
class C {
    static fun f(): Int = 42
}
val floored = Math.floor(1.5)
val staticVal = C.f()
val p = Patron("a")
val x: Any = p
val isPatron = x is Patron
val asPatron = x as Patron
val arr: Array<Patron> = []
arr.push(p)
assert(floored == 1.0, "Math.floor(1.5)")
assert(staticVal == 42, "C.f()")
assert(p.id == "a", "Patron ctor")
assert(isPatron, "x is Patron")
assert(asPatron.id == "a", "x as Patron")
assert(arr.size() == 1 && arr[0].id == "a", "Array<Patron>")
)###";
		comp.refresh();
		errors.clear();
		auto validChk = comp.checkScript(validCode);
		if (!validChk.ok || !validChk.diagnostics.empty()) {
			ok = false;
			std::cerr << "ClassAsValue valid checkScript failed\n";
		}
		comp.refresh();
		errors.clear();
		bool validRan = comp.compileAndRun("class_as_value_valid.al", validCode);
		if (!validRan || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "ClassAsValue valid run failed\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testClassAsValueRejected\n";
		} else {
			std::cerr << "Failed testClassAsValueRejected\n";
		}
	}

	// Unit expression in Void/statement/return positions & rejection in value positions
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::vector<std::string> errors;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });
		comp.setShowWarnings(false);

		struct ValidUnitCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};

		const std::vector<ValidUnitCase> validUnitCases = {
		    {"when_else_unit",
		     "val ch = 1\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln(\"ok\")",
		     "1\nok\n"},
		    {"when_else_unit_taken",
		     "val ch = 3\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_branch_1_unit",
		     "val ch = 1\nwhen (ch) {\n    1 -> Unit\n    else -> println(2)\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_fn",
		     "fun f(x: Int) {\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_block",
		     "if (true) {\n    val ch = 2\n    when (ch) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_lambda",
		     "val f: (Int) -> Unit = { x ->\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_inferred_lambda",
		     "val f = { x: Int ->\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"if_else_stmt_unit",
		     "val c = true\nif (c) Unit else println(1)\nprintln(\"ok\")",
		     "ok\n"},
		    {"if_block_stmt_unit",
		     "val c = true\nif (c) { Unit }\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_implicit",
		     "fun f() {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_declared_unit",
		     "fun f(): Unit {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_declared_void",
		     "fun f(): Void {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"expr_fn_unit",
		     "fun f() = Unit\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_unit_typed",
		     "val g: () -> Unit = { Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_unit_inferred",
		     "val g = { Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_return_unit",
		     "val g: () -> Unit = { return Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		};

		for (const auto &tc : validUnitCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (!chk.ok || !chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unit valid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}

			comp.refresh();
			errors.clear();
			std::ostringstream oss;
			auto *oldBuf = std::cerr.rdbuf(oss.rdbuf());
			bool ran = comp.compileAndRun("unit_valid.al", tc.code);
			std::cerr.rdbuf(oldBuf);
			std::string actualOut = oss.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "Unit valid run failed for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " exc=" << comp.getException() << "\n";
			} else if (actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "Unit valid output mismatch for " << tc.name
				          << ": got=[" << actualOut << "] expected=[" << tc.expectedOut << "]\n";
			}
		}

		struct InvalidUnitCase {
			const char *name;
			const char *code;
		};
		const std::vector<InvalidUnitCase> invalidUnitCases = {
		    {"val_unit", "val u = Unit\nprintln(u)"},
		    {"any_unit", "val x: Any = Unit"},
		    {"println_unit", "println(Unit)"},
		    {"array_unit", "val a = [Unit]"},
		    {"return_unit_any", "fun f(): Any { return Unit }\nprintln(f())"},
		    {"return_unit_int", "fun f(): Int { return Unit }"},
		    {"unit_let", "Unit.let { 1 }"},
		    {"lambda_any_return_unit", "val g: () -> Any = { return Unit }"},
		    {"void_class_as_val", "val v = Void"},
		};
		for (const auto &tc : invalidUnitCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.size() != 1) {
				ok = false;
				std::cerr << "Unit invalid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}
			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("unit_invalid.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException() || errors.empty()) {
				ok = false;
				std::cerr << "Unit invalid compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnitExpressionAndRejection\n";
		} else {
			std::cerr << "Failed testUnitExpressionAndRejection\n";
		}
	}

	// Throw-expression in value positions vs real Void rejection
	{
		totalCount++;
		bool ok = true;
		std::vector<std::string> errors;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });

		struct ThrowValidCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		const std::vector<ThrowValidCase> validThrowCases = {
		    {"throw_any_expr_body",
		     "fun h(): Any = throw Exception(\"a\")\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n"
		     "println(\"ok\")\n",
		     "caught\nok\n"},
		    {"throw_any_return",
		     "fun h(): Any {\n"
		     "    return throw Exception(\"a\")\n"
		     "}\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n"
		     "println(\"ok\")\n",
		     "caught\nok\n"},
		    {"throw_try_any_expr_body",
		     "fun h(): Any = try { throw Exception(\"a\") } catch (e: Exception) { throw Exception(\"b\") }\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_elvis",
		     "val s: String? = null\n"
		     "try {\n"
		     "    val t = s ?: throw Exception(\"x\")\n"
		     "    println(t)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_elvis_if",
		     "val x: Int? = null\n"
		     "try {\n"
		     "    val t: Int = x ?: if (true) throw Exception(\"x\") else throw Exception(\"y\")\n"
		     "    println(t)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_call_arg_any",
		     "fun f(x: Any) { println(x) }\n"
		     "try {\n"
		     "    f(throw Exception(\"a\"))\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_closure_return_any",
		     "val f: () -> Any = { return throw Exception(\"a\") }\n"
		     "try {\n"
		     "    f()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_closure_return_int",
		     "val f: () -> Int = { return throw Exception(\"a\") }\n"
		     "try {\n"
		     "    println(f())\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_pair",
		     "try {\n"
		     "    val p = 1 to throw Exception(\"a\")\n"
		     "    println(p)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_array",
		     "try {\n"
		     "    val a = [throw Exception(\"a\")]\n"
		     "    println(a)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_array_typed_any",
		     "try {\n"
		     "    val a: Array<Any> = [throw Exception(\"a\")]\n"
		     "    println(a)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_set",
		     "try {\n"
		     "    val s: Set<Any> = setOf(throw Exception(\"a\"))\n"
		     "    println(s)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_map",
		     "try {\n"
		     "    val m: Map<Any, Any> = mapOf(1 to throw Exception(\"a\"))\n"
		     "    println(m)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_implicit_conv",
		     "class Box {\n"
		     "    val v: Any = 0\n"
		     "    @implicit constructor(v: Any) { this.v = v }\n"
		     "}\n"
		     "fun g(b: Box) { println(b.v) }\n"
		     "try {\n"
		     "    g(throw Exception(\"a\"))\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_implicit_conv_return",
		     "class Box {\n"
		     "    val v: Any = 0\n"
		     "    @implicit constructor(v: Any) { this.v = v }\n"
		     "}\n"
		     "fun g(): Box = throw Exception(\"a\")\n"
		     "try {\n"
		     "    println(g().v)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		};

		for (const auto &tc : validThrowCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (!chk.ok || !chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Throw valid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}

			comp.refresh();
			errors.clear();
			std::ostringstream oss;
			auto *oldBuf = std::cerr.rdbuf(oss.rdbuf());
			bool ran = comp.compileAndRun("throw_valid.al", tc.code);
			std::cerr.rdbuf(oldBuf);
			std::string actualOut = oss.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "Throw valid run failed for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " exc=" << comp.getException() << "\n";
			} else if (actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "Throw valid output mismatch for " << tc.name
				          << ": got=[" << actualOut << "] expected=[" << tc.expectedOut << "]\n";
			}
		}

		struct ThrowRejectedCase {
			const char *name;
			const char *code;
		};
		const std::vector<ThrowRejectedCase> rejectedCases = {
		    {"return_q_any", "fun q() {}\nfun p(): Any {\n    return q()\n}\nprintln(p())\n"},
		    {"throw_int_expr_body", "fun h(): Int = throw Exception(\"a\")\n"},
		    {"throw_int_return", "fun h(): Int {\n    return throw Exception(\"a\")\n}\n"},
		    {"call_q_any", "fun q() {}\nfun f(x: Any) { println(x) }\nf(q())\n"},
		    {"pair_q", "fun q() {}\nval p = 1 to q()\n"},
		    {"array_q", "fun q() {}\nval a = [q()]\n"},
		    {"set_q", "fun q() {}\nval s = setOf(q())\n"},
		    {"map_q", "fun q() {}\nval m = mapOf(1 to q())\n"},
		    {"elvis_q", "fun q() {}\nval x: Int? = null\nval t = x ?: q()\n"},
		    {"closure_q_any", "fun q() {}\nval g: () -> Any = { return q() }\n"},
		};
		for (const auto &tc : rejectedCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Throw/Void reject checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}
			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("throw_reject.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException() || errors.empty()) {
				ok = false;
				std::cerr << "Throw/Void reject compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testThrowExpressionAndVoidRejection\n";
		} else {
			std::cerr << "Failed testThrowExpressionAndVoidRejection\n";
		}
	}

	// Unicode case mapping (toLowerCase / toUpperCase / ignoreCase / capitalize)
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) {
			ok = false;
			std::cerr << "UnicodeCase error: " << msg << "\n";
		});

		std::string script =
		    u8"val s1 = \"L\u1EA8U \u00C1o \u0110\u01AF\u1EDCNG\"\n"
		    u8"val s2 = \"l\u1EA9u \u00E1o\"\n"
		    u8"assert(s1.toLowerCase() == \"l\u1EA9u \u00E1o \u0111\u01B0\u1EDDng\", \"Vietnamese toLowerCase\")\n"
		    u8"assert(s2.toUpperCase() == \"L\u1EA8U \u00C1O\", \"Vietnamese toUpperCase\")\n"
		    u8"assert(\"\u0110\u0102NG K\u00DD\".toLowerCase() == \"\u0111\u0103ng k\u00FD\", \"D-stroke toLowerCase\")\n"
		    u8"assert(\"\u0111\u0103ng k\u00FD\".toUpperCase() == \"\u0110\u0102NG K\u00DD\", \"d-stroke toUpperCase\")\n"
		    u8"assert(\"\u03A3\u039F\u03A6\u0399\u0391\".toLowerCase() == \"\u03C3\u03BF\u03C6\u03B9\u03B1\", \"Greek simple toLowerCase\")\n"
		    u8"assert(\"\u03C3\u03BF\u03C6\u03AF\u03B1\".toUpperCase() == \"\u03A3\u039F\u03A6\u038A\u0391\", \"Greek toUpperCase\")\n"
		    u8"assert(\"\u041F\u0440\u0438\u0432\u0435\u0442\".toUpperCase() == \"\u041F\u0420\u0418\u0412\u0415\u0422\", \"Cyrillic toUpperCase\")\n"
		    u8"assert(\"\u041F\u0420\u0418\u0412\u0415\u0422\".toLowerCase() == \"\u043F\u0440\u0438\u0432\u0435\u0442\", \"Cyrillic toLowerCase\")\n"
		    u8"assert(\"Hello, World! 123\".toLowerCase() == \"hello, world! 123\", \"ASCII lower\")\n"
		    u8"assert(\"Hello, World! 123\".toUpperCase() == \"HELLO, WORLD! 123\", \"ASCII upper\")\n"
		    u8"assert(\"\U0001F525 L\u1EA8U 99 \u2764\uFE0F\".toLowerCase() == \"\U0001F525 l\u1EA9u 99 \u2764\uFE0F\", \"Emoji and digits untouched lower\")\n"
		    u8"assert(\"\U0001F525 l\u1EA9u 99 \u2764\uFE0F\".toUpperCase() == \"\U0001F525 L\u1EA8U 99 \u2764\uFE0F\", \"Emoji and digits untouched upper\")\n"
		    u8"assert(s1.toLowerCase().contains(\"\u0111\u01B0\u1EDDng\".toLowerCase()), \"contains after toLowerCase\")\n"
		    u8"assert(s1.contains(\"\u0111\u01B0\u1EDDng\", true), \"contains ignoreCase\")\n"
		    u8"assert(s1.startsWith(\"l\u1EA9u\", 0, true), \"startsWith ignoreCase\")\n"
		    u8"assert(s1.endsWith(\"\u0111\u01B0\u1EDDng\", true), \"endsWith ignoreCase\")\n"
		    u8"assert(\"\u0111\u0103ng k\u00FD\".capitalize() == \"\u0110\u0103ng k\u00FD\", \"capitalize Vietnamese\")\n"
		    u8"assert(\"\u0110\u0103ng k\u00FD\".decapitalize() == \"\u0111\u0103ng k\u00FD\", \"decapitalize Vietnamese\")\n";

		bool ran = comp.compileAndRun("unicode_case.al", script.c_str());
		if (!ran || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "UnicodeCase failed: ran=" << ran
			          << " hasError=" << comp.hasError()
			          << " exc=" << comp.getException() << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnicodeCase\n";
		} else {
			std::cerr << "Failed testUnicodeCase\n";
		}
	}

	// Audit fixes regression tests (stack chunk crossing, FunctionObject native calls, AObjectEqualable, memory leaks, mixed array storage)
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) {
			ok = false;
			std::cerr << "AuditRegression error: " << msg << "\n";
		});

		ANativeMap probeNatives;
		probeNatives["sum6"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **args, size_t argSize) -> Autolang::AObject * {
			if (argSize != 6) {
				notifier.throwException("sum6 expected 6 args");
				return nullptr;
			}
			int64_t total = 0;
			for (size_t idx = 0; idx < 6; ++idx) {
				total += args[idx]->i;
			}
			return notifier.createInt(total);
		};
		probeNatives["make_boxed_ints"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **, size_t) -> Autolang::AObject * {
			ClassId retId = notifier.callFrame->func->returnId;
			Autolang::AObject *arr = notifier.createArray(retId, Autolang::DefaultClass::anyClassId);
			notifier.arrayAdd(arr, notifier.createInt(10));
			notifier.arrayAdd(arr, notifier.createInt(20));
			notifier.arrayAdd(arr, notifier.createInt(30));
			return arr;
		};
		probeNatives["fail_if_neg"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **args, size_t) -> Autolang::AObject * {
			int64_t v = args[0]->i;
			if (v < 0) {
				notifier.throwException("neg:" + std::to_string(v));
				return nullptr;
			}
			return notifier.createInt(v * 2);
		};
		probeNatives["managed_mem"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **, size_t) -> Autolang::AObject * {
			return notifier.createInt(static_cast<int64_t>(notifier.getCurrentManagedMemory()));
		};

		comp.registerBuiltInLibrary(
		    "audit_probe",
		    R"###(
@native("sum6") fun sum6(a: Int, b: Int, c: Int, d: Int, e: Int, f: Int): Int
@native("make_boxed_ints") fun make_boxed_ints(): Array<Int>
@native("fail_if_neg") fun fail_if_neg(x: Int): Int
@native("managed_mem") fun managed_mem(): Int
)###",
		    Autolang::LibraryConfig(true),
		    probeNatives);

		const char *script = R"###(
class BigDto(val a: Int, val b: Int, val c: Int, val d: Int, val e: Int, val f: Int)

// 1. Cross 256-slot StackAllocator chunk boundary with native & data_constructor
fun deepCross(n: Int): Int {
    val v0 = n
    val v1 = n + 1
    val v2 = n + 2
    val v3 = n + 3
    val v4 = n + 4
    val v5 = n + 5
    val v6 = n + 6
    val v7 = n + 7
    val v8 = n + 8
    val v9 = n + 9
    val s = sum6(v0, v1, v2, v3, v4, v5)
    assert(s == 6 * n + 15, "sum6 across stack chunk")
    val dto = BigDto(v0, v1, v2, v3, v4, v5)
    assert(dto.a + dto.b + dto.c + dto.d + dto.e + dto.f == 6 * n + 15, "BigDto across stack chunk")
    if (n <= 0) {
        return v6 + v7 + v8 + v9
    }
    return s + deepCross(n - 1)
}
val totalCross = deepCross(45)
assert(totalCross > 0, "deepCross completed")

// 2. FunctionObject calling native functions (success + exception)
val fn: (Int) -> Int = ::fail_if_neg
assert(fn(7) == 14, "native FunctionObject call")
var caught = ""
try {
    fn(-5)
    assert(false, "should throw from native FunctionObject")
} catch (e: Exception) {
    caught = e.message
}
assert(caught == "neg:-5", "native FunctionObject exception caught")
val sumFn = ::sum6
assert(sumFn(1, 2, 3, 4, 5, 6) == 21, "sum6 via FunctionObject")

// 3. AObjectEqualable on Set<Any> & Map<Any, Int>
val s1 = "ab" + "cd"
val s2 = "a" + "bcd"
val setAny: Set<Any> = setOf<Any>(s1)
assert(setAny.contains(s2), "Set<Any> string value equality")
setAny.add(s2)
assert(setAny.size() == 1, "Set<Any> deduplicates equal dynamic strings")

val d1 = BigDto(1, 2, 3, 4, 5, 6)
val d2 = BigDto(1, 2, 3, 4, 5, 6)
val mAny = mutableMapOf<Any, Int>()
mAny[d1] = 100
mAny[d2] = 200
assert(mAny.size() == 2, "Map<Any, Int> keeps distinct instances")
assert(mAny[d1] == 100 && mAny[d2] == 200, "Map<Any, Int> lookup distinct instances")

// 4. Memory leak checks for pop/removeAt/shift/range/array minus
fun testCycle(mode: Int) {
    var i = 0
    while (i < 20) {
        if (mode == 0) {
            val arr: Array<String> = []
            var j = 0
            while (j < 10) {
                arr.add("item_" + i + "_" + j)
                j = j + 1
            }
        } else if (mode == 1) {
            val arr: Array<String> = ["a", "b", "c", "d", "e", "f"]
            val p1 = arr.pop()
            assert(p1 != null, "p1")
            arr.pop()
            val r1 = arr.removeAt(0)
            assert(r1 != null, "r1")
            arr.removeAt(0)
            val s1 = arr.shift()
            assert(s1 != null, "s1")
            arr.shift()
        } else if (mode == 2) {
            val r = range(0, 100)
            assert(r.size() == 100, "range size")
        } else {
            val a: Array<Int> = [1, 2, 3, 4, 5]
            val diff = a - [2, 4]
            assert(diff.size() == 3, "minus size")
        }
        i = i + 1
    }
}
var mMode = 0
while (mMode < 4) {
    testCycle(mMode)
    val m0 = managed_mem()
    testCycle(mMode)
    val m1 = managed_mem()
    testCycle(mMode)
    val m2 = managed_mem()
    assert((m2 - m1) == (m1 - m0), "managed memory leak in mode " + mMode + ": " + m0 + " -> " + m1 + " -> " + m2)
    mMode = mMode + 1
}

// 5. Mixed unboxed/boxed array plus & minus
val boxed = make_boxed_ints()
val unboxed: Array<Int> = [1, 20, 40]
val c1 = unboxed + boxed
assert(c1.size() == 6 && c1[0] == 1 && c1[3] == 10 && c1[5] == 30, "unboxed + boxed")
val c2 = boxed + unboxed
assert(c2.size() == 6 && c2[0] == 10 && c2[3] == 1 && c2[5] == 40, "boxed + unboxed")
val diffUnboxed = unboxed - boxed
assert(diffUnboxed.size() == 2 && diffUnboxed[0] == 1 && diffUnboxed[1] == 40, "unboxed - boxed")
val diffBoxed = boxed - unboxed
assert(diffBoxed.size() == 2 && diffBoxed[0] == 10 && diffBoxed[1] == 30, "boxed - unboxed")
)###";

		bool ran = comp.compileAndRun("audit_regression.al", script);
		if (!ran || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "AuditRegression failed: ran=" << ran
			          << " hasError=" << comp.hasError()
			          << " exc=" << comp.getException() << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testAuditFixesRegression\n";
		} else {
			std::cerr << "Failed testAuditFixesRegression\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. CRLF + Vietnamese identifier: must NOT drop UTF-8 bytes and report "Unknown token nL"
		{
			std::string src = "val x = 1\r\nval bi\xE1\xBA\xBFnL\xE1\xBB\x97i = 2";
			auto res = comp.checkScript(src, "unicode_vn.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 1 failed: expected diagnostic error\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.message.find("nL") != std::string::npos) {
					ok = false;
					std::cerr << "Unicode test 1 failed: split UTF-8 identifier into '" << d.message << "'\n";
				}
				if (d.line != 2 || d.col != 7 || d.endCol != 8) {
					ok = false;
					std::cerr << "Unicode test 1 failed: wrong span line=" << d.line
					          << " col=" << d.col << " endCol=" << d.endCol
					          << " msg=" << d.message << "\n";
				}
				if (d.file != "unicode_vn.atl") {
					ok = false;
					std::cerr << "Unicode test 1 failed: wrong file=" << d.file << "\n";
				}
			}
		}

		// 2. Emoji outside BMP (4 UTF-8 bytes = 1 code point)
		{
			Autolang::ACompiler emojiComp;
			std::string src = "val \xF0\x9F\x9A\x80 = 1";
			auto res = emojiComp.checkScript(src, "emoji.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 2 failed: expected diagnostic error for emoji\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.line != 1 || d.col != 5 || d.endCol != 6) {
					ok = false;
					std::cerr << "Unicode test 2 failed: wrong emoji span line=" << d.line
					          << " col=" << d.col << " endCol=" << d.endCol
					          << " msg=" << d.message << " file=" << d.file
					          << " srcLen=" << src.size() << "\n";
				}
			}
		}

		// 3. Combining character (e + U+0301)
		{
			std::string src = "val e\xCC\x81 = 1";
			auto res = comp.checkScript(src, "combining.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 3 failed: expected diagnostic error for combining char\n";
			}
		}

		// 4. Tab + LF + lexical error at EOF
		{
			std::string src = "val a = 1\n\tval b = \xC3\xA9";
			auto res = comp.checkScript(src, "eof.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 4 failed: expected diagnostic error at EOF\n";
			} else if (res.diagnostics[0].line != 2) {
				ok = false;
				std::cerr << "Unicode test 4 failed: expected line 2, got " << res.diagnostics[0].line << "\n";
			}
		}

		// 5. Multiple lexical errors on the same line
		{
			std::string src = "val a = \xC3\xA9 \xC3\xA0";
			auto res = comp.checkScript(src, "multi_err.atl");
			if (res.diagnostics.size() < 2) {
				ok = false;
				std::cerr << "Unicode test 5 failed: expected >= 2 diagnostics on same line, got "
				          << res.diagnostics.size() << "\n";
			}
		}

		// 6. Multiline raw string with Vietnamese and emoji should compile cleanly
		{
			std::string src = "val s = \"\"\"Xin ch\xC3\xA0o\nTh\xE1\xBA\xBF gi\xE1\xBB\x9Bi \xF0\x9F\x9A\x80\"\"\"";
			auto res = comp.checkScript(src, "raw_unicode.atl");
			if (!res.ok) {
				ok = false;
				std::cerr << "Unicode test 6 failed: raw multiline unicode string should succeed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnicodeLexicalDiagnostics\n";
		} else {
			std::cerr << "Failed testUnicodeLexicalDiagnostics\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Source ranges, Symbol Identity, Type Resolution at usage site, Definition
		{
			std::string code =
				"fun calculateTotal(price: Int, quantity: Int): Int {\n"
				"    return price * quantity\n"
				"}\n"
				"val msg = \"Hello\"\n"
				"println(msg)\n"
				"val total = calculateTotal(100, 2)\n";
			auto snap = comp.analyze("main.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 1 failed: analyze() failed\n";
			} else {
				// Symbol metadata & range
				if (snap->symbols.functions.empty() || snap->symbols.globals.empty()) {
					ok = false;
					std::cerr << "LI test 1 failed: missing symbols\n";
				} else {
					const auto &fn = snap->symbols.functions[0];
					if (fn.symbolId.empty() || fn.symbolId.find("0x") != std::string::npos) {
						ok = false;
						std::cerr << "LI test 1 failed: invalid symbolId=" << fn.symbolId << "\n";
					}
					if (!fn.selectionRange.has_value() || fn.selectionRange->line != 1 || fn.selectionRange->col != 5) {
						ok = false;
						std::cerr << "LI test 1 failed: wrong function selectionRange\n";
					}
				}

				// typeAt inside usage identifier `msg` on line 5 (`println(msg)` -> cols 9..11)
				auto tMsg = comp.getTypeAtPosition("main.atl", 5, 10);
				if (!tMsg.has_value() || tMsg->name != "String") {
					ok = false;
					std::cerr << "LI test 1 failed: getTypeAtPosition(msg) expected String, got "
					          << (tMsg.has_value() ? tMsg->name : "null") << "\n";
				}

				// Legacy typeOf inside usage identifier `msg`
				auto tLegacy = comp.typeOf(code, 5, 10);
				if (!tLegacy.has_value() || tLegacy->name != "String") {
					ok = false;
					std::cerr << "LI test 1 failed: typeOf(msg) expected String, got "
					          << (tLegacy.has_value() ? tLegacy->name : "null") << "\n";
				}

				// Re-analyze for definition & references queries
				snap = comp.analyze("main.atl", code);

				// Go to Definition on `calculateTotal` call (line 6, col 15)
				auto defFn = comp.getDefinitionAtPosition("main.atl", 6, 15);
				if (!defFn.has_value() || defFn->name != "calculateTotal" || defFn->isBuiltin ||
				    !defFn->selectionRange.has_value() || defFn->selectionRange->line != 1) {
					ok = false;
					std::cerr << "LI test 1 failed: getDefinitionAtPosition(calculateTotal) wrong\n";
				}

				// Go to Definition on built-in `println` (line 5, col 3)
				auto defBuiltin = comp.getDefinitionAtPosition("main.atl", 5, 3);
				if (!defBuiltin.has_value() || !defBuiltin->isBuiltin) {
					ok = false;
					std::cerr << "LI test 1 failed: getDefinitionAtPosition(println) expected builtin\n";
				}

				// PrepareRename & Rename rejection for builtin and reserved keyword
				auto prepBuiltin = comp.prepareRename("main.atl", 5, 3);
				if (prepBuiltin.canRename) {
					ok = false;
					std::cerr << "LI test 1 failed: should not allow renaming builtin\n";
				}
				auto renKw = comp.getRenameEdits("main.atl", 6, 15, "fun");
				if (renKw.ok) {
					ok = false;
					std::cerr << "LI test 1 failed: should reject reserved keyword rename\n";
				}
				auto renOk = comp.getRenameEdits("main.atl", 6, 15, "computeTotal");
				if (!renOk.ok || renOk.edits.size() < 2) {
					ok = false;
					std::cerr << "LI test 1 failed: expected valid rename edits (>=2), got ok="
					          << renOk.ok << " count=" << renOk.edits.size() << "\n";
				}

				// Signature Help on `calculateTotal(100, )`
				auto sigHelp = comp.getSignatureHelp("main.atl", 6, 33);
				if (sigHelp.signatures.empty() || sigHelp.activeParameter != 1) {
					ok = false;
					std::cerr << "LI test 1 failed: signatureHelp expected activeParameter=1, got sigs="
					          << sigHelp.signatures.size() << " activeParam=" << sigHelp.activeParameter << "\n";
				}
			}
		}

		// 2. Find All References must distinguish User.name from Product.name & ignore comments/strings
		{
			std::string code =
				"class User {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"class Product {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"// user.name in comment\n"
				"val u = User()\n"
				"u.name = \"Alice\"\n"
				"val p = Product()\n"
				"p.name = \"Book\"\n"
				"val s = \"u.name\"\n"
				"println(u.name)\n";
			auto snap = comp.analyze("refs.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 2 failed: analyze(refs.atl) failed\n";
			} else {
				auto refsAll = comp.findReferences("refs.atl", 9, 4, true);
				auto refsNoDecl = comp.findReferences("refs.atl", 9, 4, false);
				if (refsAll.size() != 3 || refsNoDecl.size() != 2) {
					ok = false;
					std::cerr << "LI test 2 failed: User.name refs expected 3/2, got "
					          << refsAll.size() << "/" << refsNoDecl.size() << "\n";
					for (const auto &r : refsAll) {
						std::cerr << "  ref line=" << r.range.line << " col=" << r.range.col
						          << "-" << r.range.endCol << " kind=" << r.kind << "\n";
					}
				}
				// Ensure none of the refs point to Product.name (lines 5 or 11) or comment (line 7) or string (line 12)
				for (const auto &r : refsAll) {
					if (r.range.line == 5 || r.range.line == 7 || r.range.line == 11 || r.range.line == 12) {
						ok = false;
						std::cerr << "LI test 2 failed: unexpected ref on line " << r.range.line << "\n";
					}
				}

				// Member completion after `u.`
				auto compItems = comp.getCompletions("refs.atl", 13, 11);
				bool foundName = false;
				for (const auto &ci : compItems) {
					if (ci.label == "name" && ci.kind == "property") foundName = true;
				}
				if (!foundName) {
					ok = false;
					std::cerr << "LI test 2 failed: expected 'name' property completion for User\n";
				}
			}
		}

		// 3. Multi-file analyzeProject & DisposeAnalysis lifecycle
		{
			std::map<std::string, std::string> files;
			files["math_utils.atl"] =
				"fun addPair(a: Int, b: Int): Int {\n"
				"    return a + b\n"
				"}\n";
			files["main.atl"] =
				"@import(\"math_utils.atl\")\n"
				"val r = addPair(2, 3)\n";
			auto snap = comp.analyzeProject("main.atl", files);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 3 failed: analyzeProject failed\n";
			} else {
				auto def = comp.getDefinitionAtPosition("main.atl", 2, 10);
				if (!def.has_value() || def->name != "addPair" || def->module != "math_utils.atl") {
					ok = false;
					std::cerr << "LI test 3 failed: cross-module definition failed, module="
					          << (def.has_value() ? def->module : "null") << "\n";
				}
			}
			// Dispose snapshot and verify safe behavior
			if (comp.lastAnalysis) {
				comp.lastAnalysis->dispose();
				comp.lastAnalysis.reset();
			}
			if (comp.getDefinitionAtPosition("main.atl", 2, 10).has_value() ||
			    !comp.findReferences("main.atl", 2, 10, true).empty()) {
				ok = false;
				std::cerr << "LI test 3 failed: stale data returned after dispose\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligence\n";
		} else {
			std::cerr << "Failed testLanguageIntelligence\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		struct DetailCase {
			const char *code;
			const char *suggestion;
			const char *expectedType;
			const char *actualType;
		};
		const DetailCase cases[] = {
			// Unknown variable, function, member, method, class
			{"val total = 1\nprintln(totl)\n", "total", "", ""},
			{"fun f(count: Int): Int {\n    return cout\n}\n", "count", "", ""},
			{"fun compute(a: Int): Int {\n    return a\n}\nval r = compte(1)\n", "compute", "", ""},
			{"class User(val name: String) {}\nval u = User(\"a\")\nprintln(u.nme)\n", "name", "", ""},
			{"class User(val name: String) {\n    fun greet(): Int { return 1 }\n}\nval u = User(\"a\")\nu.gret()\n", "greet", "", ""},
			{"class Person(val name: String) {}\nval p: Persn? = null\n", "Person", "", ""},
			// Type mismatch
			{"val a: Int = \"x\"\n", "", "Int", "String"},
			{"fun f(): Int {\n    return \"x\"\n}\n", "", "Int", "String"},
			{"val b: Bool = 1\n", "", "Bool", "Int"},
			// The name is right, only the arguments are wrong
			{"fun f(a: Int): Int {\n    return a\n}\nf(\"x\", 1)\n", "", "", ""},
			// Variables declared later cannot be used yet
			{"println(totl)\nval total = 1\n", "", "", ""},
		};
		for (const auto &c : cases) {
			auto result = comp.checkScript(c.code);
			if (result.ok || result.diagnostics.empty()) {
				ok = false;
				std::cerr << "Diagnostic details: expected an error in\n" << c.code;
				continue;
			}
			const auto &d = result.diagnostics.front();
			std::string first = d.suggestions.empty() ? "" : d.suggestions.front();
			bool laterDeclared = std::string(c.code).find("println(totl)") == 0;
			bool nameOk = laterDeclared
			                  ? std::find(d.suggestions.begin(), d.suggestions.end(), "total") == d.suggestions.end()
			                  : first == c.suggestion;
			if (!nameOk || d.expectedType != c.expectedType || d.actualType != c.actualType) {
				ok = false;
				std::cerr << "Diagnostic details failed: '" << first << "' '" << d.expectedType << "' '"
				          << d.actualType << "' message=" << d.message << " in\n" << c.code;
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testDiagnosticDetails\n";
		} else {
			std::cerr << "Failed testDiagnosticDetails\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		struct NameCase {
			const char *code;
			uint32_t line;
			uint32_t col;
			const char *name;
			bool visible;
		};
		const NameCase cases[] = {
			// Variables of a block at the top level
			{"for (kk in 1..3) {\n    println(kk)\n}\n", 2, 13, "kk", true},
			{"for (kk in 1..3) {\n    println(kkz)\n}\n", 2, 13, "kk", true},
			{"var i = 0\nwhile (i < 3) {\n    val inner = i\n    println(inner)\n    i = i + 1\n}\n", 4, 13, "inner", true},
			{"if (true) {\n    val inner = 1\n    println(inner)\n}\nprintln(1)\n", 3, 13, "inner", true},
			{"if (true) {\n    val inner = 1\n    println(inner)\n}\nprintln(1)\n", 5, 9, "inner", false},
			// Parameters of a function written with '='
			{"fun f(kk: Int): Int = kk\nprintln(1)\n", 1, 23, "kk", true},
			{"fun f(kk: Int): Int = kk\nprintln(1)\n", 2, 9, "kk", false},
			{"class A {\n    fun f(kk: Int): Int = kk + 1\n}\n", 2, 27, "kk", true},
			// Compiler functions and typealiases
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "mapOf", true},
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "arrayListOf", true},
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "Num", true},
		};
		for (const auto &c : cases) {
			auto snap = comp.analyze("names.atl", c.code);
			auto items = snap ? snap->getCompletions("names.atl", c.line, c.col) : std::vector<Autolang::CompletionItem>{};
			auto count = std::count_if(items.begin(), items.end(), [&](const auto &item) { return item.label == c.name; });
			if (count != (c.visible ? 1 : 0)) {
				ok = false;
				std::cerr << "Visible names failed: '" << c.name << "' listed " << count << " times at "
				          << c.line << ":" << c.col << " in\n" << c.code;
			}
		}
		// A wrong member function name is reported at the name, not at its receiver
		auto wrong = comp.checkScript("val s = \"a\"\nprintln(s.lengthzq())\n");
		if (wrong.diagnostics.empty() || wrong.diagnostics.front().line != 2 || wrong.diagnostics.front().col != 11) {
			ok = false;
			std::cerr << "Visible names failed: wrong position of an unknown member function\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testVisibleNames\n";
		} else {
			std::cerr << "Failed testVisibleNames\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const std::vector<std::string> cutOff = {
			"fun f(): Int {\n    return 1\n",
			"val x = 3\nif (x > 1) {\n    println(x)\n",
			"class A {\n    val x = 1\n",
			"println([1, 2, 3]",
		};
		for (bool strict : {false, true}) {
			Autolang::ACompiler comp;
			comp.setStrictMode(strict);
			for (const auto &code : cutOff) {
				bool codeOk = true;
				Autolang::ReflectionEngine::collectDiagnostics(comp, code, "input.al", codeOk);
				if (codeOk) {
					ok = false;
					std::cerr << "Missing closing bracket was accepted (strictMode=" << strict << "):\n" << code << "\n";
				}
			}
		}
		// The exact syntax error comes first, a lone missing bracket points at the open one
		struct Position { const char *code; uint32_t line; uint32_t col; };
		for (const Position &c : {Position{"fun f( {}\n", 1, 8}, Position{"val x = 3\nprintln((x + 2)", 2, 8}}) {
			Autolang::ACompiler comp;
			bool codeOk = true;
			auto result = Autolang::ReflectionEngine::collectDiagnostics(comp, c.code, "input.al", codeOk);
			if (codeOk || result.empty() || result.front().line != c.line ||
			    result.front().col != c.col) {
				ok = false;
				std::cerr << "Missing closing bracket has a wrong position:\n" << c.code << "\n";
				for (const auto &d : result)
					std::cerr << "  " << d.line << ":" << d.col << " " << d.message << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testMissingClosingBracket\n";
		} else {
			std::cerr << "Failed testMissingClosingBracket\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Scope shadowing: global `x` vs local `x` in two functions must have distinct symbolIds & references
		{
			std::string code =
				"val x: Int = 1\n"
				"fun foo(x: Int): Int {\n"
				"    return x + 1\n"
				"}\n"
				"fun bar(): Int {\n"
				"    val x: Int = 2\n"
				"    return x * 3\n"
				"}\n"
				"println(x)\n";
			auto snap = comp.analyze("shadow.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 1 failed: analyze(shadow.atl) failed\n";
			} else {
				auto refsGlobalX = comp.findReferences("shadow.atl", 9, 9, true);
				auto refsFooParamX = comp.findReferences("shadow.atl", 3, 12, true);
				auto refsBarLocalX = comp.findReferences("shadow.atl", 7, 12, true);
				if (refsGlobalX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: global x refs expected 2, got " << refsGlobalX.size() << "\n";
				}
				if (refsFooParamX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: foo param x refs expected 2, got " << refsFooParamX.size() << "\n";
				}
				if (refsBarLocalX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: bar local x refs expected 2, got " << refsBarLocalX.size() << "\n";
				}
				if (!refsGlobalX.empty() && !refsFooParamX.empty() && !refsBarLocalX.empty()) {
					if (refsGlobalX[0].symbolId == refsFooParamX[0].symbolId ||
					    refsGlobalX[0].symbolId == refsBarLocalX[0].symbolId ||
					    refsFooParamX[0].symbolId == refsBarLocalX[0].symbolId) {
						ok = false;
						std::cerr << "LI-Ext test 1 failed: shadowed variables share the same symbolId\n";
					}
				}
			}
		}

		// 2. Function overloads: definition & references distinguish 1-arg vs 2-arg overloads
		{
			std::string code =
				"fun compute(a: Int): Int {\n"
				"    return a * 2\n"
				"}\n"
				"fun compute(a: Int, b: Int): Int {\n"
				"    return a + b\n"
				"}\n"
				"val r1 = compute(5)\n"
				"val r2 = compute(5, 6)\n";
			auto snap = comp.analyze("overload.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 2 failed: analyze(overload.atl) failed\n";
			} else {
				auto def1 = comp.getDefinitionAtPosition("overload.atl", 7, 12);
				auto def2 = comp.getDefinitionAtPosition("overload.atl", 8, 12);
				if (!def1.has_value() || !def2.has_value() || def1->symbolId == def2->symbolId) {
					ok = false;
					std::cerr << "LI-Ext test 2 failed: overloads did not resolve to distinct symbols\n";
				} else {
					if (!def1->selectionRange.has_value() || def1->selectionRange->line != 1 ||
					    !def2->selectionRange.has_value() || def2->selectionRange->line != 4) {
						ok = false;
						std::cerr << "LI-Ext test 2 failed: overload definitions pointed to wrong lines\n";
					}
				}
				auto refs1 = comp.findReferences("overload.atl", 7, 12, true);
				auto refs2 = comp.findReferences("overload.atl", 8, 12, true);
				if (refs1.size() != 2 || refs2.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 2 failed: overload refs expected 2/2, got "
					          << refs1.size() << "/" << refs2.size() << "\n";
				}
			}
		}

		// 3. Array element type, property access type, method call definition, inheritance
		{
			std::string code =
				"class Animal {\n"
				"    var species: String = \"unknown\"\n"
				"    constructor() {}\n"
				"    fun describe(): String {\n"
				"        return species\n"
				"    }\n"
				"}\n"
				"class Dog extends Animal {\n"
				"    var name: String = \"Rex\"\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n"
				"val items = [10, 20, 30]\n"
				"val first = items[0]\n"
				"val d = Dog()\n"
				"println(d.name)\n"
				"val desc = d.describe()\n";
			auto snap = comp.analyze("oop.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 3 failed: analyze(oop.atl) failed\n";
				if (snap) {
					for (const auto &d : snap->diagnostics) {
						std::cerr << "  diag " << d.line << ":" << d.col << " " << d.message << "\n";
					}
				}
			} else {
				auto tItems = comp.getTypeAtPosition("oop.atl", 15, 16);
				if (!tItems.has_value() || tItems->name != "Array") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: items expected Array, got "
					          << (tItems.has_value() ? tItems->name : "null") << "\n";
				}
				auto tElem = comp.getTypeAtPosition("oop.atl", 15, 20);
				if (!tElem.has_value() || tElem->name != "Int") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: items[0] expected Int, got "
					          << (tElem.has_value() ? tElem->name : "null") << "\n";
				}
				auto tDog = comp.getTypeAtPosition("oop.atl", 17, 9);
				if (!tDog.has_value() || tDog->name != "Dog") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: d expected Dog, got "
					          << (tDog.has_value() ? tDog->name : "null") << "\n";
				}
				auto tName = comp.getTypeAtPosition("oop.atl", 17, 12);
				if (!tName.has_value() || tName->name != "String") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: d.name expected String, got "
					          << (tName.has_value() ? tName->name : "null") << "\n";
				}
				auto defMethod = comp.getDefinitionAtPosition("oop.atl", 18, 15);
				if (!defMethod.has_value() || defMethod->name != "describe" || defMethod->isBuiltin) {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: inherited method definition wrong\n";
				}
			}
		}

		// 4. Rename validation: invalid identifier, empty name, top-level duplicate collision
		{
			std::string code =
				"val alpha = 1\n"
				"val beta = 2\n"
				"class Box {\n"
				"    var value: Int = 0\n"
				"}\n"
				"println(alpha + beta)\n";
			auto snap = comp.analyze("rename.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 4 failed: analyze(rename.atl) failed\n";
			} else {
				auto rInvalid = comp.getRenameEdits("rename.atl", 6, 10, "123bad");
				auto rEmpty = comp.getRenameEdits("rename.atl", 6, 10, "");
				auto rCollision = comp.getRenameEdits("rename.atl", 6, 10, "beta");
				if (rInvalid.ok || rEmpty.ok || rCollision.ok) {
					ok = false;
					std::cerr << "LI-Ext test 4 failed: expected rename rejections (invalid="
					          << rInvalid.ok << ", empty=" << rEmpty.ok
					          << ", collision=" << rCollision.ok << ")\n";
				}
				auto rValid = comp.getRenameEdits("rename.atl", 6, 10, "gamma");
				if (!rValid.ok || rValid.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 4 failed: valid rename expected 2 edits, got ok="
					          << rValid.ok << " count=" << rValid.edits.size() << "\n";
				}
			}
		}

		// 5. Scope completion filtering & Signature Help activeParameter=0/1/2 + outside call
		{
			std::string code =
				"fun formatUser(name: String, age: Int, active: Bool): String {\n"
				"    return name\n"
				"}\n"
				"val userCount = 10\n"
				"val userLabel = \"ok\"\n"
				"val s = formatUser(\"A\", 20, true)\n";
			auto snap = comp.analyze("complete.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 5 failed: analyze(complete.atl) failed\n";
			} else {
				auto items = comp.getCompletions("complete.atl", 6, 9);
				bool hasUserCount = false, hasUserLabel = false;
				for (const auto &ci : items) {
					if (ci.label == "userCount") hasUserCount = true;
					if (ci.label == "userLabel") hasUserLabel = true;
				}
				if (!hasUserCount || !hasUserLabel) {
					ok = false;
					std::cerr << "LI-Ext test 5 failed: scope completions missing globals\n";
				}
				auto sig0 = comp.getSignatureHelp("complete.atl", 6, 20);
				auto sig1 = comp.getSignatureHelp("complete.atl", 6, 25);
				auto sig2 = comp.getSignatureHelp("complete.atl", 6, 29);
				auto sigOut = comp.getSignatureHelp("complete.atl", 6, 5);
				if (sig0.signatures.empty() || sig0.activeParameter != 0 ||
				    sig1.activeParameter != 1 || sig2.activeParameter != 2 ||
				    !sigOut.signatures.empty()) {
					ok = false;
					std::cerr << "LI-Ext test 5 failed: signatureHelp activeParam mismatch ("
					          << sig0.activeParameter << "," << sig1.activeParameter << ","
					          << sig2.activeParameter << ", out=" << sigOut.signatures.size() << ")\n";
				}
			}
		}

		// 6. Incomplete source must not crash, and re-analyze clears stale symbols
		{
			auto snapBad = comp.analyze("broken.atl", "fun incomplete(a: Int {\n    val y = a +\n");
			if (!snapBad || snapBad->ok) {
				ok = false;
				std::cerr << "LI-Ext test 6 failed: incomplete source should report ok=false\n";
			}

			// Re-analyze same path with completely different symbols
			auto snapNew = comp.analyze("broken.atl", "val freshSymbol = 42\nprintln(freshSymbol)\n");
			if (!snapNew || !snapNew->ok) {
				ok = false;
				std::cerr << "LI-Ext test 6 failed: re-analyze valid source failed\n";
			} else {
				bool foundOld = false, foundNew = false;
				for (const auto &g : snapNew->symbols.globals) {
					if (g.name == "y") foundOld = true;
					if (g.name == "freshSymbol") foundNew = true;
				}
				if (foundOld || !foundNew) {
					ok = false;
					std::cerr << "LI-Ext test 6 failed: stale symbol or missing fresh symbol\n";
				}
			}
		}

		// 7. Multiple independent compiler instances must not cross-contaminate snapshots
		{
			Autolang::ACompiler compA;
			Autolang::ACompiler compB;
			compA.analyze("a.atl", "val onlyInA = 1\n");
			compB.analyze("b.atl", "val onlyInB = 2\n");
			auto defA = compA.getDefinitionAtPosition("a.atl", 1, 6);
			auto defB = compB.getDefinitionAtPosition("b.atl", 1, 6);
			if (!defA.has_value() || defA->name != "onlyInA" ||
			    !defB.has_value() || defB->name != "onlyInB") {
				ok = false;
				std::cerr << "LI-Ext test 7 failed: independent compiler instances mixed state\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceExtended\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceExtended\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Signature help: comma inside string literal must NOT bump activeParameter
		{
			std::string code =
				"fun greet(msg: String, count: Int): String {\n"
				"    return msg\n"
				"}\n"
				"val r = greet(\"a, b, c\", 2)\n";
			auto snap = comp.analyze("sig_edge.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 1 failed: analyze(sig_edge.atl) failed\n";
			} else {
				// Cursor at `2` (col 26): after comma outside string -> activeParameter must be 1
				auto sig = comp.getSignatureHelp("sig_edge.atl", 4, 26);
				if (sig.signatures.empty() || sig.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Edge test 1 failed: expected activeParameter=1 with commas in string, got "
					          << sig.activeParameter << "\n";
				}
			}
		}

		// 2. Signature help: nested call `outer(inner(1, 2), )` must resolve `outer` with activeParameter=1
		{
			std::string code =
				"fun inner(a: Int, b: Int): Int { return a + b }\n"
				"fun outer(x: Int, y: Int): Int { return x * y }\n"
				"val z = outer(inner(1, 2), 3)\n";
			auto snap = comp.analyze("sig_nested.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 2 failed: analyze(sig_nested.atl) failed\n";
			} else {
				auto sig = comp.getSignatureHelp("sig_nested.atl", 3, 28);
				if (sig.signatures.empty() || sig.signatures[0].label.find("outer(") != 0 || sig.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Edge test 2 failed: expected outer activeParameter=1, got label="
					          << (sig.signatures.empty() ? "none" : sig.signatures[0].label)
					          << " activeParam=" << sig.activeParameter << "\n";
				}
			}
		}

		// 3. Unicode string BEFORE identifier on same line (code-point column alignment)
		{
			std::string code =
				"val label = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"\n"
				"val target = 42\n"
				"val s = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; println(target)\n";
			auto snap = comp.analyze("uni_col.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 3 failed: analyze(uni_col.atl) failed\n";
			} else {
				// Line 3 in code points:
				// `val s = "Xin chào 🚀"; println(target)`
				// 1..8=`val s = `, 9..20=`"Xin chào 🚀"`, 21..22=`; `, 23..30=`println(`, 31..36=`target`
				auto defTarget = comp.getDefinitionAtPosition("uni_col.atl", 3, 33);
				if (!defTarget.has_value() || defTarget->name != "target") {
					ok = false;
					std::cerr << "LI-Edge test 3 failed: definitionAt after unicode string failed, got "
					          << (defTarget.has_value() ? defTarget->name : "null") << "\n";
				}
				auto tTarget = comp.getTypeAtPosition("uni_col.atl", 3, 33);
				if (!tTarget.has_value() || tTarget->name != "Int") {
					ok = false;
					std::cerr << "LI-Edge test 3 failed: typeAt after unicode string expected Int, got "
					          << (tTarget.has_value() ? tTarget->name : "null") << "\n";
				}
			}
		}

		// 4. Rename class property must NOT touch same-named property in another class, and class collision rejected
		{
			std::string code =
				"class User {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"class Product {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"val u = User()\n"
				"val p = Product()\n"
				"u.name = \"A\"\n"
				"p.name = \"B\"\n";
			auto snap = comp.analyze("ren_prop.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 4 failed: analyze(ren_prop.atl) failed\n";
			} else {
				auto renProp = comp.getRenameEdits("ren_prop.atl", 9, 4, "fullName");
				if (!renProp.ok || renProp.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Edge test 4 failed: User.name rename expected 2 edits, got ok="
					          << renProp.ok << " count=" << renProp.edits.size() << "\n";
				} else {
					for (const auto &e : renProp.edits) {
						if (e.range.line == 5 || e.range.line == 10) {
							ok = false;
							std::cerr << "LI-Edge test 4 failed: rename leaked into Product.name on line "
							          << e.range.line << "\n";
						}
					}
				}
			}
		}

		// 5. Nullable type resolution
		{
			std::string code =
				"val maybeName: String? = null\n"
				"println(maybeName)\n";
			auto snap = comp.analyze("nullable.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 5 failed: analyze(nullable.atl) failed\n";
			} else {
				auto tNullable = comp.getTypeAtPosition("nullable.atl", 2, 12);
				if (!tNullable.has_value() || tNullable->name != "String" || !tNullable->nullable) {
					ok = false;
					std::cerr << "LI-Edge test 5 failed: expected String?, got "
					          << (tNullable.has_value() ? (tNullable->name + (tNullable->nullable ? "?" : "")) : "null")
					          << "\n";
				}
			}
		}

		// 6. Dispose then re-analyze on the same compiler instance must work cleanly
		{
			if (comp.lastAnalysis) {
				comp.lastAnalysis->dispose();
				comp.lastAnalysis.reset();
			}
			auto snapAgain = comp.analyze("after_dispose.atl", "val reborn = 99\nprintln(reborn)\n");
			if (!snapAgain || !snapAgain->ok) {
				ok = false;
				std::cerr << "LI-Edge test 6 failed: re-analyze after dispose failed\n";
			} else {
				auto defReborn = comp.getDefinitionAtPosition("after_dispose.atl", 2, 10);
				if (!defReborn.has_value() || defReborn->name != "reborn") {
					ok = false;
					std::cerr << "LI-Edge test 6 failed: definitionAt after dispose+analyze failed\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceEdgeCases\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceEdgeCases\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		// 1. Default getEnableGC() == false and ACompilerConfig enableGC = true
		{
			Autolang::ACompiler defaultComp;
			if (defaultComp.getEnableGC() != false) {
				ok = false;
				std::cerr << "GC test 1: expected default getEnableGC() == false\n";
			}
			Autolang::ACompilerConfig gcCfg;
			gcCfg.enableGC = true;
			Autolang::ACompiler cfgComp(gcCfg);
			if (cfgComp.getEnableGC() != true) {
				ok = false;
				std::cerr << "GC test 1: expected config enableGC == true\n";
			}
		}

		auto runWithLimit = [](const char *src, size_t limitBytes, bool enableGC,
		                       std::string &outException) -> bool {
			Autolang::ACompiler comp;
			comp.setMaxManagedMemory(limitBytes);
			comp.setLimitOpcodeCount(5000000);
			comp.setEnableGC(enableGC);
			if (!comp.compileSource(src, "gc_test.al")) {
				outException = "COMPILE_ERROR: " + comp.getLastError();
				return false;
			}
			comp.run();
			if (comp.hasException()) {
				outException = comp.getException();
				return false;
			}
			return true;
		};

		// 2. Cyclic class objects with string payloads
		const char *classCycleSrc = R"###(
class Node {
	var next: Node? = null
	var payload: String = ""
	constructor(p: String) {
		this.payload = p
	}
}
val big = "x" * 256
var i = 0
while (i < 400) {
	val a = Node(big + i.toString())
	val b = Node(big + i.toString())
	a.next = b
	b.next = a
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(classCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 2 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(classCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 2 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 3. Cyclic closures capturing a mutable boxed variable
		const char *closureCycleSrc = R"###(
fun makeCycle(s: String) {
	var f: (() -> Unit)? = null
	val payload = s
	f = {
		val keep = payload
		if (false && f != null) {
			f()
		}
	}
}
val big = "c" * 256
var i = 0
while (i < 350) {
	makeCycle(big + i.toString())
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(closureCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 3 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(closureCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 3 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 4. Cyclic Array<Any>, Map<String, Any>, and Set<Any>
		const char *containerCycleSrc = R"###(
val big = "z" * 256
var i = 0
while (i < 250) {
	val arr: Array<Any> = []
	arr.add(big + i.toString())
	arr.add(arr)

	val m: Map<String, Any> = Map()
	m["data"] = big + i.toString()
	m["self"] = m

	val s: Set<Any> = Set()
	s.add(big + i.toString())
	s.add(s)

	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(containerCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 4 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(containerCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 4 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 5. Live cycles and shared live objects referenced by garbage cycles
		const char *liveSafetySrc = R"###(
class Box {
	var next: Box? = null
	var shared: Box? = null
	var tag: String = ""
	constructor(t: String) {
		this.tag = t
	}
}
val sharedLive = Box("shared_ok")
val liveA = Box("liveA")
val liveB = Box("liveB")
liveA.next = liveB
liveB.next = liveA
liveA.shared = sharedLive

val big = "s" * 256
var i = 0
while (i < 400) {
	val g1 = Box(big + i.toString())
	val g2 = Box(big + i.toString())
	g1.next = g2
	g2.next = g1
	g1.shared = sharedLive
	i = i + 1
}
assert(liveA.tag == "liveA")
assert(liveB.tag == "liveB")
assert(liveA.next!!.tag == "liveB")
assert(liveB.next!!.tag == "liveA")
assert(sharedLive.tag == "shared_ok")
assert(liveA.shared!!.tag == "shared_ok")
)###";
		{
			Autolang::ACompiler comp;
			comp.setMaxManagedMemory(64 * 1024);
			comp.setLimitOpcodeCount(5000000);
			comp.setEnableGC(true);
			if (!comp.compileSource(liveSafetySrc, "gc_live.al")) {
				ok = false;
				std::cerr << "GC test 5 compile failed: " << comp.getLastError() << "\n";
			} else {
				comp.run();
				if (comp.hasException()) {
					ok = false;
					std::cerr << "GC test 5 runtime failed: " << comp.getException() << "\n";
				}
				comp.vm.restart();
			}
		}

		// 6. GC triggered inside Array.map preserves unretained result array
		const char *mapCallbackSrc = R"###(
class Trash {
	var next: Trash? = null
	var p: String = ""
	constructor(s: String) {
		this.p = s
	}
}
val big = "m" * 256
val nums: Array<Int> = []
var k = 0
while (k < 200) {
	nums.add(k)
	k = k + 1
}
val mapped = nums.map { n: Int ->
	val t1 = Trash(big + n.toString())
	val t2 = Trash(big + n.toString())
	t1.next = t2
	t2.next = t1
	n * 2
}
assert(mapped.size() == 200)
assert(mapped[0] == 0)
assert(mapped[100] == 200)
assert(mapped[199] == 398)
)###";
		{
			std::string exc;
			bool ranOn = runWithLimit(mapCallbackSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 6 (Array.map callback): failed with exc=" << exc << "\n";
			}
		}

		// 7a. Genuine OOM with live non-cyclic data
		const char *oomLiveSrc = R"###(
val keep: Array<String> = []
val chunk = "o" * 1024
var i = 0
while (i < 200) {
	keep.add(chunk + i.toString())
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ran = runWithLimit(oomLiveSrc, 64 * 1024, true, exc);
			if (ran || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 7a (genuine OOM): expected Memory limit exceeded, got ran="
				          << ran << " exc=" << exc << "\n";
			}
		}

		// 7b. Near-ceiling thrashing guard (>95% live data + tiny cyclic garbage)
		const char *thrashSrc = R"###(
class Tiny {
	var next: Tiny? = null
}
val chunk = "t" * 1024
val live: Array<String> = []
var i = 0
while (i < 60) {
	live.add(chunk + i.toString())
	i = i + 1
}
var j = 0
while (j < 5000) {
	val a = Tiny()
	val b = Tiny()
	a.next = b
	b.next = a
	j = j + 1
}
)###";
		{
			std::string exc;
			bool ran = runWithLimit(thrashSrc, 64 * 1024, true, exc);
			if (ran || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 7b (thrashing guard): expected Memory limit exceeded, got ran="
				          << ran << " exc=" << exc << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testOnThresholdGC\n";
		} else {
			std::cerr << "Failed testOnThresholdGC\n";
		}
	}

	// -------------------------------------------------------------
	// HostObject / @go_object / @host_object core support test
	// -------------------------------------------------------------
	{
		totalCount++;
		bool ok = true;
		static int s_hostReleased = 0;
		s_hostReleased = 0;

		// 1. Contextual keyword: go_object and host_object allowed as identifiers
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compileAndRun(
			    "ctx_kw.atl",
			    "val go_object = 10\nval host_object = 20\nassert(go_object + host_object == 30)\n");
			if (!res || c->hasError() || c->hasException()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: contextual keyword failed\n";
			}
		}

		// 2. Reject member variables in @go_object and @host_object classes
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compile("go_member_err.atl", "@go_object\nclass BadGo { var x: Int = 1 }\n");
			if (res || !c->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for @go_object member\n";
			}
			auto c2 = std::make_unique<Autolang::ACompiler>();
			bool res2 = c2->compile("host_member_err.atl", "@host_object\nclass BadHost { val y: String = \"\" }\n");
			if (res2 || !c2->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for @host_object member\n";
			}
		}

		// 3. Reject direct construction (CLASS_NO_CONSTRUCTOR)
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compile("go_ctor_err.atl", "@go_object\nclass NoCtor {}\nval x = NoCtor()\n");
			if (res || !c->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for direct @go_object constructor\n";
			}
		}

		// 4. Lifecycle: hostObjectRelease called exactly once on release/refresh
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			c->vm.data.manager.hostObjectRelease = [](uintptr_t h) {
				if (h == 1001 || h == 1002) {
					s_hostReleased++;
				}
			};
			ANativeMap nativeMap;
			nativeMap["make_h"] = Autolang::ANativeFunctionData(
			    static_cast<ANativeFunction>([](NativeFuncInData) -> Autolang::AObject * {
				    uintptr_t h = static_cast<uintptr_t>(args[0]->i);
				    return notifier.getHostObject(notifier.callFrame->func->returnId, h);
			    }));
			nativeMap["get_h"] = Autolang::ANativeFunctionData(
			    static_cast<ANativeFunction>([](NativeFuncInData) -> Autolang::AObject * {
				    return notifier.createInt(static_cast<int64_t>(args[0]->hostHandle));
			    }));
			c->registerBuiltInLibrary(
			    "host_test",
			    "@go_object\nclass Handle {\n@native(\"make_h\")\nstatic fun make(id: Int): Handle\n@native(\"get_h\")\nfun getId(): Int\n}\n",
			    Autolang::LibraryConfig(true, false, false),
			    nativeMap);
			bool res = c->compileAndRun(
			    "host_life.atl",
			    "val a = Handle.make(1001)\n"
			    "val b = Handle.make(1002)\n"
			    "assert(a.getId() == 1001)\n"
			    "assert(b.getId() == 1002)\n");
			if (!res || c->hasError() || c->hasException()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: runtime handle test failed\n";
			}
			c->refresh();
			if (s_hostReleased != 2) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected 2 releases, got " << s_hostReleased << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGoObjectAndHostObjectAnnotation\n";
		} else {
			std::cerr << "Failed testGoObjectAndHostObjectAnnotation\n";
		}
	}

	// ==================== Khối when rỗng ở cuối lambda ====================
	{
		totalCount++;
		bool ok = true;
		struct Case {
			const char *name;
			const char *code;
			bool valid;
		};
		const Case cases[] = {
		    {"forEach when(it)", "val xs = [1, 2]\nxs.forEach { when (it) {\n} }\nassert(xs.size() == 2)\n", true},
		    {"forEach when", "val xs = [1, 2]\nxs.forEach { when {\n} }\nassert(xs.size() == 2)\n", true},
		    {"lambda variable", "val f = { x: Int -> when (x) {\n} }\nf(1)\n", true},
		    {"nested lambda", "val xs = [1]\nxs.forEach { xs.forEach { when (it) {\n} } }\n", true},
		    {"class method", "class A {\nfun go(xs: Array<Int>) {\nxs.forEach { when (it) {\n} }\n}\n}\nA().go([1, 2])\n", true},
		    {"plain statement", "val x = 1\nwhen (x) {\n}\nassert(x == 1)\n", true},
		};
		for (const auto &c : cases) {
			Autolang::ACompiler checker;
			checker.setOnError([](std::string_view) {});
			auto res = checker.checkScript(c.code);
			if (res.ok != c.valid) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] check " << c.name << ": "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
				continue;
			}
			Autolang::ACompiler runner;
			runner.setOnError([](std::string_view) {});
			if (runner.compileAndRun("empty_when.atl", c.code) != c.valid || runner.hasException()) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] run " << c.name << "\n";
			}
		}
		// Chỗ cần giá trị: không được sập, kết quả giống lambda rỗng hoặc có chẩn đoán
		for (const char *code : {"val y = [1].map { when (it) {\n} }\n",
		                         "val g = { x: Int -> Int when (x) {\n} }\n",
		                         "fun f(x: Int): Int {\nreturn when (x) {\n}\n}\n",
		                         "val f = { x: Int -> return when (x) {\n} }\n"}) {
			Autolang::ACompiler checker;
			checker.setOnError([](std::string_view) {});
			auto res = checker.checkScript(code);
			if (!res.ok && res.diagnostics.empty()) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] no diagnostic for: " << code << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testEmptyWhenInLambda\n";
		} else {
			std::cerr << "Failed testEmptyWhenInLambda\n";
		}
	}

	// ==================== checkPartialScript ====================
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		auto fail = [&](const std::string &what, const std::string &code) {
			ok = false;
			std::cerr << "FAIL [testCheckPartialScript] " << what << ": " << code << "\n";
		};

		struct Structure {
			const char *code;
			const char *state;
			const char *reason;
			std::vector<std::pair<uint32_t, uint32_t>> open;   // {line, col}
			std::vector<std::pair<uint32_t, uint32_t>> closed; // {line, endLine}
		};
		const std::vector<Structure> structures = {
		    {"", "checked", "", {}, {}},
		    {"val a = 1", "checked", "", {}, {}},
		    {"println(1", "incomplete", "paren", {}, {}},
		    {"println(1\n", "incomplete", "paren", {}, {}},
		    {"val a = [1,\n", "incomplete", "bracket", {}, {}},
		    {"val a = [(1,\n", "incomplete", "paren", {}, {}},
		    {"val s = \"ab", "incomplete", "string", {}, {}},
		    {"val s = \"ab\\", "incomplete", "string", {}, {}},
		    {"val s = \"ab$", "incomplete", "string", {}, {}},
		    {"val s = \"${1}", "incomplete", "string", {}, {}},
		    {"val s = \"ab\n", "checked", "", {}, {}},
		    {"val c = 'a", "incomplete", "string", {}, {}},
		    {"val s = \"\"\"ab\n", "incomplete", "string", {}, {}},
		    {"val s = \"\"\"ab\n{ ( [\n", "incomplete", "string", {}, {}},
		    {"val s = \"a ${1 + ", "incomplete", "template", {}, {}},
		    {"val s = \"a ${foo(1", "incomplete", "paren", {}, {}},
		    {"val s = \"a ${\"b", "incomplete", "string", {}, {}},
		    {"val a = 1 /* x {\n", "incomplete", "comment", {}, {}},
		    {"foo(\"abc", "incomplete", "string", {}, {}},
		    {"foo(xs.map {\n", "incomplete", "paren", {{1, 12}}, {}},
		    {"val m = {\"k\": 1}\nval s = \"a{b}(${m[\"k\"]})\"\n", "checked", "", {}, {{1, 1}}},
		    {"val s = \"\"\"{ (\"\"\" // } ) {\n/* { ( */\n", "checked", "", {}, {}},
		    {"val s = \"${[1].map { it }}\"\n", "checked", "", {}, {}},
		    {"fun f(): Int {\n", "checked", "", {{1, 14}}, {}},
		    {"class A {\nfun f() {\nif (true) {\n}\n", "checked", "", {{1, 9}, {2, 9}}, {{3, 4}}},
		    {"val \xC4\x91\xE1\xBA\xA7y = \"\xF0\x9F\x98\x80\"; if (true) {\r\n", "checked", "", {{1, 26}}, {}},
		    {"if (true) {\n}}\n", "checked", "", {}, {{1, 2}}},
		    {"if (true) {\n)\n", "checked", "", {{1, 11}}, {}},
		    {"foo(1]\n", "incomplete", "paren", {}, {}},
		    {"if (true) { foo(1 }\n", "checked", "", {}, {{1, 1}}},
		};
		for (const auto &s : structures) {
			auto r = comp.checkPartialScript(s.code);
			if (r.state != s.state || r.reason != s.reason) {
				fail("state " + r.state + "/" + r.reason, s.code);
			}
			std::vector<std::pair<uint32_t, uint32_t>> open, closed;
			for (const auto &b : r.openBlocks) open.push_back({b.line, b.col});
			for (const auto &b : r.closedBlocks) closed.push_back({b.line, b.endLine});
			if (open != s.open) fail("openBlocks (first col " + std::to_string(open.empty() ? 0 : open[0].second) + ")", s.code);
			if (closed != s.closed) fail("closedBlocks", s.code);
			if (r.state == "incomplete" && (!r.ok || !r.diagnostics.empty())) fail("incomplete must have no diagnostics", s.code);
		}

		struct Verdict {
			const char *code;
			bool ok;
			uint32_t errorLine; // dòng lỗi không provisional đầu tiên, 0 nếu không có
		};
		const std::vector<Verdict> verdicts = {
		    {"fun f(): Int {\n", true, 0},
		    {"fun f(): Int {\nval a = 1\n", true, 0},
		    {"fun f(): Int {\nval a: Int = \"x\"\n", false, 2},
		    {"val xs = [1]\nxs.forEach {\n", true, 0},
		    {"val x = 1\nwhen (x) {\n", true, 0},
		    {"val x = 1\nif (x == 1) {\nprintln(x)\n}\nelse {\n", true, 0},
		    {"class A {\nfun f(): Int {\n", true, 0},
		    {"val s = \"\xC4\x91\xE1\xBA\xA7y \xF0\x9F\x98\x80\"\r\nval a: Int = \"x\"\r\n", false, 2},
		    {"val s = \"ab\n", false, 1},
		    {"}\n", false, 1},
		};
		for (const auto &v : verdicts) {
			auto r = comp.checkPartialScript(v.code);
			uint32_t line = 0;
			for (const auto &d : r.diagnostics) {
				if (d.severity == "error" && !d.provisional) {
					line = d.line;
					break;
				}
			}
			if (r.ok != v.ok || line != v.errorLine) {
				fail("verdict line " + std::to_string(line), v.code);
			}
		}

		// Câu cuối còn viết tiếp được ở dòng sau: chưa kết luận
		for (const char *code : {
		         "val x =\n", "val x = 1 +\n", "val b = true &&\n",
		         "fun f(a: Int): Int =\n", "fun f(): Int\n",
		         "val a = 3\nval s = if (a > 5) {\n1\n}\n",
		         "try {\nprintln(1)\n}\n", "val a = 3\nif (a > 1)\n"}) {
			auto r = comp.checkPartialScript(code);
			if (!r.ok || r.state != "incomplete" || r.reason != "statement" || !r.diagnostics.empty()) {
				fail("unfinished statement " + r.state, code);
			}
		}

		// Mọi tiền tố theo dòng: chẩn đoán giống checkScript của mã đã đóng khối
		const std::string program =
		    "class Order(val id: Int, val total: Float) {\n"
		    "\tfun label(): String {\n"
		    "\t\tif (total > 10.0) {\n"
		    "\t\t\treturn \"#${id} (${total})\"\n"
		    "\t\t} else {\n"
		    "\t\t\tval small = \"nh\xE1\xBB\x8F {\"\n"
		    "\t\t}\n"
		    "\t\treturn \"#${id}\"\n"
		    "\t}\n"
		    "}\n"
		    "val orders = [Order(1, 5.0), Order(2, 20.0)]\n"
		    "var n = 0\n"
		    "orders.forEach {\n"
		    "\twhen (it.id) {\n"
		    "\t\t1 -> n = n + 1\n"
		    "\t\telse -> n = n + 2\n"
		    "\t}\n"
		    "}\n"
		    "assert(n == 3)\n";
		Autolang::ACompiler plain;
		plain.setOnError([](std::string_view) {});
		if (!plain.checkScript(program).ok) fail("sample program must be valid", program);
		for (size_t end = program.find('\n'); end != std::string::npos; end = program.find('\n', end + 1)) {
			std::string prefix = program.substr(0, end + 1);
			auto r = comp.checkPartialScript(prefix);
			if (!r.ok) fail("valid prefix rejected", prefix);
			if (r.state != "checked") continue;
			std::string closedText = prefix;
			for (size_t k = 0; k < r.openBlocks.size(); ++k) closedText += "}\n";
			auto expected = plain.checkScript(closedText);
			bool same = expected.diagnostics.size() == r.diagnostics.size();
			for (size_t k = 0; same && k < r.diagnostics.size(); ++k) {
				same = expected.diagnostics[k].line == r.diagnostics[k].line &&
				       expected.diagnostics[k].col == r.diagnostics[k].col &&
				       expected.diagnostics[k].message == r.diagnostics[k].message;
			}
			if (!same) fail("diagnostics differ from checkScript", prefix);
		}

		// Gọi xen kẽ nhiều lần không ảnh hưởng nhau, sau đó vẫn chạy bình thường
		for (int k = 0; k < 50; ++k) {
			if (comp.checkPartialScript("val a: Int = \"x\"\n").ok) fail("repeated bad", std::to_string(k));
			if (!comp.checkPartialScript("fun f(): Int {\n").ok) fail("repeated good", std::to_string(k));
			comp.checkPartialScript("println(\"a ${");
		}
		if (!comp.checkScript(program).ok) fail("checkScript after partial", program);
		comp.checkPartialScript("foo(");
		if (!comp.compileAndRun("after_partial.atl", program.c_str()) || comp.hasException()) fail("run after partial", program);

		Autolang::ACompiler tools;
		tools.setOnError([](std::string_view) {});
		tools.registerBuiltInLibrary("shop_partial", "class Shop {\nstatic fun price(id: Int): Int {\nreturn id * 2\n}\n}\n",
		                             Autolang::LibraryConfig(true, false, false), ANativeMap());
		if (!tools.checkPartialScript("if (Shop.price(1) == 2) {\n").ok) fail("registered library", "Shop.price(1)");
		if (tools.checkPartialScript("if (true) {\nShop.price(\"x\")\n").ok) fail("registered library error", "Shop.price(\"x\")");

		if (ok) {
			passedCount++;
			std::cout << "Passed testCheckPartialScript\n";
		} else {
			std::cerr << "Failed testCheckPartialScript\n";
		}
	}

	// ==================== String table after refresh ====================
	{
		totalCount++;
		bool ok = true;
		auto fail = [&](const char *what) {
			ok = false;
			std::cerr << "FAIL [testStringTableRewind] " << what << "\n";
		};
		StringArena arena;
		uint32_t first = arena.push_back("first");
		auto mark = arena.mark();
		for (int round = 0; round < 3; ++round) {
			std::vector<uint32_t> ids;
			for (int k = 0; k < 3000; ++k) ids.push_back(arena.push_back("item " + std::to_string(k)));
			uint32_t large = arena.push_back(std::string(20000, 'z'));
			for (int k = 0; k < 3000; ++k) {
				if (std::string(arena.get(ids[k])) != "item " + std::to_string(k)) { fail("text after rewind"); break; }
			}
			if (std::string(arena.get(large)) != std::string(20000, 'z')) fail("large text");
			arena.rewind(mark);
			if (arena.pageCount() > 2) fail("pages kept after rewind");
			if (std::string(arena.get(first)) != "first") fail("text before mark");
		}
		StringArena empty;
		auto start = empty.mark();
		empty.push_back("a");
		empty.rewind(start);
		if (std::string(empty.get(empty.push_back("b"))) != "b") fail("rewind to empty");

		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.checkScript("val warm = 1\n");
		comp.refresh();
		size_t names = comp.parserContext.lexerString.size();
		size_t pages = comp.parserContext.stringArena.pageCount();
		for (int k = 0; k < 60; ++k) {
			std::string name = "name_" + std::to_string(k) + std::string(400, 'n');
			if (!comp.checkScript("val " + name + " = 1\nprintln(" + name + ")\n").ok) fail("valid script rejected");
			comp.checkPartialScript("val part_" + name + " = (");
			comp.refresh();
		}
		if (comp.parserContext.lexerString.size() != names) fail("names kept after refresh");
		if (comp.parserContext.lexerStringMap.size() != names) fail("name map differs from names");
		if (comp.parserContext.stringArena.pageCount() > pages + 1) fail("arena grows after refresh");

		if (ok) {
			passedCount++;
			std::cout << "Passed testStringTableRewind\n";
		} else {
			std::cerr << "Failed testStringTableRewind\n";
		}
	}

	// ==================== 'this' before super(...) finishes ====================
	{
		totalCount++;
		bool ok = true;
		auto check = [&](const std::string &argument, uint32_t col) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto result = comp.checkScript(
			    "class P(val n: Int) {\n"
			    "  fun up(): Int { return n }\n"
			    "}\n"
			    "fun h(f: (Int) -> Int): Int { return f(1) }\n"
			    "class R extends P {\n"
			    "  val k = 7\n"
			    "  static fun g(): Int { return 9 }\n"
			    "  constructor(nn: Int) {\n"
			    "    super(" + argument + ")\n"
			    "  }\n"
			    "}\n");
			bool good = col == 0 ? result.ok
			                     : !result.ok && !result.diagnostics.empty() &&
			                           result.diagnostics[0].line == 9 &&
			                           result.diagnostics[0].col == col;
			if (!good) {
				ok = false;
				std::cerr << "FAIL [testThisBeforeSuper] " << argument << "\n";
			}
		};
		for (const char *argument : {"nn", "k", "this.k + nn", "g()", "h({ x -> x + k + nn })"})
			check(argument, 0);
		check("n", 11);
		check("up()", 11);
		check("nn + n", 16);
		check("h({ x -> x + n })", 24);
		if (ok) {
			passedCount++;
			std::cout << "Passed testThisBeforeSuper\n";
		} else {
			std::cerr << "Failed testThisBeforeSuper\n";
		}
	}

	// ==================== checkOnly library ====================
	{
		totalCount++;
		bool ok = true;
		const char *source = "@native(\"shop_price\")\nfun shopPrice(id: Int): Int\n"
		                     "class Cart {\n@native(\"cart_add\")\nstatic fun add(name: String, count: Int = 1): Bool\n@native(\"cart_total\")\nfun total(): Int\n}\n";
		auto fail = [&](const char *what) {
			ok = false;
			std::cerr << "FAIL [testCheckOnlyLibrary] " << what << "\n";
		};
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.registerBuiltInLibrary("shop_check", source, Autolang::LibraryConfig(true, false, false, true), ANativeMap());
		if (!comp.checkScript("val p: Int = shopPrice(1)\nCart.add(\"a\", p)\nCart.add(\"b\")\n").ok) fail("valid calls");
		auto wrong = comp.checkScript("val a = 1\nshopPrice(\"x\")\n");
		if (wrong.ok || wrong.diagnostics.empty() || wrong.diagnostics[0].line != 2) fail("wrong argument");
		if (comp.compileAndRun("check_only.atl", "shopPrice(1)\n") || !comp.hasException()) fail("calling must throw");
		if (!comp.compileAndRun("check_only.atl", "try {\nshopPrice(1)\nassert(false)\n} catch (e) {\n}\n") || comp.hasException()) fail("exception can be caught");
		if (!comp.checkScript("shopPrice(1)\n").ok) fail("check after run");
		// Gợi ý trong mã viết dở cũng phải thấy thư viện chỉ để kiểm
		comp.analyze("li_only.atl", "val c = Cart()\nc.");
		bool hasTotal = false;
		for (const auto &item : comp.getCompletions("li_only.atl", 2, 3)) hasTotal = hasTotal || item.label == "total";
		if (!hasTotal) fail("completion in unfinished code");
		// Lần phân tích sau trên cùng compiler vẫn phải thấy thư viện đó
		Autolang::ACompiler again;
		again.setOnError([](std::string_view) {});
		again.registerBuiltInLibrary("shop_check", source, Autolang::LibraryConfig(true, false, false, true), ANativeMap());
		again.autoImportMap["std/date"] = again.builtInLibraries[again.builtInLibrariesMap["std/date"]].get();
		auto completes = [&](const char *code, const char *label) {
			again.analyze("li_again.atl", code);
			for (const auto &item : again.getCompletions("li_again.atl", 2, 3))
				if (item.label == label) return true;
			return false;
		};
		for (int round = 0; round < 3; ++round) {
			if (!completes("val c = Cart()\nc.\n", "total")) fail("completion after an earlier analysis");
			if (!completes("val d = Date.now()\nd.\n", "getYear")) fail("completion with an auto imported standard library");
		}
		comp.analyze("li_only.atl", "Cart.add(\n\"a\",\n");
		auto help = comp.getSignatureHelp("li_only.atl", 2, 5);
		if (help.signatures.size() != 1 || help.activeParameter != 1) fail("signature help over several lines");

		// Không bật cờ thì vẫn báo thiếu hàm chủ như cũ
		Autolang::ACompiler strict;
		strict.setOnError([](std::string_view) {});
		strict.registerBuiltInLibrary("shop_strict", source, Autolang::LibraryConfig(true, false, false), ANativeMap());
		auto missing = strict.checkScript("val a = 1\n");
		if (missing.ok || missing.diagnostics.empty() ||
		    missing.diagnostics[0].message.find("shop_price") == std::string::npos) fail("missing native is reported");

		// Có hàm chủ thật thì dùng hàm đó
		ANativeMap natives;
		natives["shop_price"] = Autolang::ANativeFunctionData(ANativeLambdaFunction(
		    [](NativeFuncInData) -> Autolang::AObject * { return notifier.createInt(7); }));
		Autolang::ACompiler mixed;
		mixed.setOnError([](std::string_view) {});
		mixed.registerBuiltInLibrary("shop_mixed", source, Autolang::LibraryConfig(true, false, false, true), natives);
		if (!mixed.compileAndRun("mixed.atl", "assert(shopPrice(1) == 7)\n") || mixed.hasException()) fail("real native is used");

		if (ok) {
			passedCount++;
			std::cout << "Passed testCheckOnlyLibrary\n";
		} else {
			std::cerr << "Failed testCheckOnlyLibrary\n";
		}
	}

	// ==================== Error positions ====================
	{
		totalCount++;
		bool ok = true;
		struct PositionCase {
			const char *code;
			uint32_t line, col;
		};
		// An error points at the token that caused it, not at the start of its line
		const std::vector<PositionCase> cases = {
		    {"val a = 1\nprintln(\"váy \"SV01\"\")", 2, 15},
		    {"val a = 1\nval b = a +* 2", 2, 12},
		    {"val a = 1\nval b = \"abc", 2, 9},
		    {"val a = 1 /* abc", 1, 11},
		    {"val a = 1\nprintln(a a)", 2, 11},
		    {"val a = 1\ntry { println(a) }", 2, 1},
		    {"val a = 1\nval s = when (a) {\n    1 -> 2\n}", 2, 9},
		    {"class A {}\nclass A {}", 2, 7},
		    {"val a: Int? = null\nval b = 2\nprintln(b * a)", 3, 13},
		    {"val a: Int? = null\nval b = 2\nprintln(a * b)", 3, 9},
		    {"val a: Int? = null\nval b: Int = a", 2, 14},
		};
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		for (const auto &c : cases) {
			auto res = comp.checkScript(c.code);
			if (!res.ok && !res.diagnostics.empty() && res.diagnostics[0].line == c.line && res.diagnostics[0].col == c.col) continue;
			ok = false;
			std::cerr << "Error position: expected " << c.line << ":" << c.col;
			if (!res.diagnostics.empty())
				std::cerr << ", got " << res.diagnostics[0].line << ":" << res.diagnostics[0].col << " " << res.diagnostics[0].message;
			std::cerr << "\n" << c.code << "\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testErrorPositions\n";
		} else {
			std::cerr << "Failed testErrorPositions\n";
		}
	}

	AutolangHostCallTests::run(totalCount, passedCount);

	// ==================== Line of a throw that ends a block ====================
	{
		totalCount++;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.compileAndRun("main.al", "fun check(n: Int): Int {\n    if (n > 1) {\n        throw Exception(\"too big\")\n    }\n    return n\n}\ncheck(5)\n");
		const auto &info = comp.getExceptionInfo();
		if (info && info->line == 3 && info->stackTrace.size() == 2 && info->stackTrace[1].line == 7) {
			passedCount++;
			std::cout << "Passed testThrowLineAtBlockEnd\n";
		} else {
			std::cerr << "Failed testThrowLineAtBlockEnd: line " << (info ? info->line : 0) << "\n";
		}
	}

	// ==================== Parallel checks ====================
	{
		totalCount++;
		const std::vector<std::string> programs = {
		    "class A(var n: Int) {\nfun f(): Int {\nreturn n\n}\n}\nval xs = [A(1), A(2)]\nxs[0].n += 2\nprintln(xs[1].f())\n",
		    "val m = {\"a\": [1, 2]}\nval s = \"x ${m[\"a\"]}\"\nprintln(s.missing)\n",
		    "fun g(x: Int?): Int {\nif (x == null) {\nreturn 0\n}\nreturn x + 1\n}\nval b: String = g(1)\n",
		    "val xs = [3, 1, 2]\nvar t = 0\nxs.forEach { t += it }\nval ys = xs.map { it * 2 }\nif (true && ys.size() > 1) {\n",
		    "val a = [[1, 2], [3]]\nfun k(): Int {\nreturn 0\n}\na[k()][0]++\na[k()][k()] += 5\nundefinedCall(a)\n",
		    "import \"std/json\"\nval f = { x: Int -> when (x) {\n1 -> \"a\"\nelse -> \"b\"\n} }\nprintln(f(1))\nval z = \"open",
		};
		auto describe = [](Autolang::ACompiler &comp, const std::string &code) {
			std::ostringstream out;
			auto res = comp.checkScript(code);
			out << res.ok;
			for (const auto &d : res.diagnostics) out << "|" << d.line << ":" << d.col << "-" << d.endLine << ":" << d.endCol << d.severity << d.message;
			auto partial = comp.checkPartialScript(code);
			out << "#" << partial.state << partial.reason << partial.ok << partial.openBlocks.size() << "," << partial.closedBlocks.size();
			for (const auto &d : partial.diagnostics) out << "|" << d.line << ":" << d.col << d.message << d.provisional;
			return out.str();
		};
		std::vector<std::string> expected;
		for (const auto &code : programs) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			expected.push_back(describe(comp, code));
		}
		std::vector<std::string> failures(4);
		std::vector<std::thread> threads;
		for (size_t t = 0; t < failures.size(); ++t) {
			threads.emplace_back([&, t] {
				// Vừa dùng lại một trình biên dịch vừa tạo mới trong lúc luồng khác đang kiểm
				Autolang::ACompiler shared;
				shared.setOnError([](std::string_view) {});
				for (size_t round = 0; round < 25; ++round) {
					size_t k = (t + round) % programs.size();
					std::string actual;
					if (round % 5 == 4) {
						Autolang::ACompiler fresh;
						fresh.setOnError([](std::string_view) {});
						actual = describe(fresh, programs[k]);
					} else {
						actual = describe(shared, programs[k]);
					}
					if (actual != expected[k]) failures[t] = programs[k] + "\n=> " + actual + "\nexpected " + expected[k];
				}
			});
		}
		for (auto &thread : threads) thread.join();
		bool ok = true;
		for (const auto &failure : failures) {
			if (!failure.empty()) {
				ok = false;
				std::cerr << "FAIL [testParallelChecks] " << failure << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testParallelChecks\n";
		} else {
			std::cerr << "Failed testParallelChecks\n";
		}
	}

	// ==================== Language Intelligence Bug Fixes (A1-F) ====================
	{
		totalCount++;
		bool ok = true;

		auto applyEdits = [](const std::string &src, const std::vector<Autolang::TextEdit> &edits) -> std::string {
			auto lineColToByte = [](const std::string &s, uint32_t line, uint32_t col) -> size_t {
				uint32_t curLine = 1;
				size_t i = 0;
				while (i < s.size() && curLine < line) {
					if (s[i] == '\n') ++curLine;
					++i;
				}
				uint32_t curCol = 1;
				while (i < s.size() && s[i] != '\n' && curCol < col) {
					unsigned char u = static_cast<unsigned char>(s[i]);
					if ((u & 0xC0) != 0x80) ++curCol;
					++i;
					while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
				}
				return i;
			};
			struct ByteEdit {
				size_t start;
				size_t end;
				std::string text;
			};
			std::vector<ByteEdit> bEdits;
			bEdits.reserve(edits.size());
			for (const auto &e : edits) {
				bEdits.push_back({
					lineColToByte(src, e.range.line, e.range.col),
					lineColToByte(src, e.range.endLine, e.range.endCol),
					e.newText
				});
			}
			std::sort(bEdits.begin(), bEdits.end(), [](const ByteEdit &a, const ByteEdit &b) {
				return (a.start != b.start) ? (a.start > b.start) : (a.end > b.end);
			});
			std::string out = src;
			for (const auto &be : bEdits) {
				if (be.start <= be.end && be.end <= out.size()) {
					out.replace(be.start, be.end - be.start, be.text);
				}
			}
			return out;
		};

		auto runCaptured = [](Autolang::ACompiler &c, const std::string &code, std::string &out) -> bool {
			c.refresh();
			std::ostringstream oss;
			auto *oldCerr = std::cerr.rdbuf(oss.rdbuf());
			bool ran = c.compileAndRun("li_run.al", code.c_str());
			std::cerr.rdbuf(oldCerr);
			out = oss.str();
			out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
			return ran && !c.hasError() && !c.hasException();
		};

		auto hasLabel = [](const std::vector<Autolang::CompletionItem> &items, const std::string &label) -> bool {
			for (const auto &it : items) {
				if (it.label == label) return true;
			}
			return false;
		};

		auto findLabel = [](const std::vector<Autolang::CompletionItem> &items, const std::string &label) -> const Autolang::CompletionItem * {
			for (const auto &it : items) {
				if (it.label == label) return &it;
			}
			return nullptr;
		};

		// A1: Class & data class rename from constructor call and from declaration
		{
			Autolang::ACompiler comp;
			std::string code =
				"class K {\n"
				" fun f(): Int { return 1 }\n"
				"}\n"
				"val k = K()\n"
				"println(k.f())\n";
			std::string beforeOut;
			if (!runCaptured(comp, code, beforeOut)) {
				ok = false;
				std::cerr << "LI-Fix A1: baseline run failed\n";
			}
			auto snap = comp.analyze("a1.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A1: analyze failed\n";
			} else {
				auto rFromCtor = snap->getRenameEdits("a1.al", 4, 9, "K2");
				auto rFromDecl = snap->getRenameEdits("a1.al", 1, 7, "K2");
				if (!rFromCtor.ok || rFromCtor.edits.size() != 2 ||
				    !rFromDecl.ok || rFromDecl.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A1: rename failed ctor(ok=" << rFromCtor.ok << ",n=" << rFromCtor.edits.size()
					          << ",r=" << rFromCtor.reason << ") decl(ok=" << rFromDecl.ok << ",n=" << rFromDecl.edits.size()
					          << ",r=" << rFromDecl.reason << ")\n";
				} else {
					std::string edited = applyEdits(code, rFromCtor.edits);
					if (edited.find("class K2") == std::string::npos || edited.find("K2()") == std::string::npos ||
					    edited.find("K2lass") != std::string::npos) {
						ok = false;
						std::cerr << "LI-Fix A1: wrong edited text:\n" << edited << "\n";
					}
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A1: edited code check/run mismatch: chk=" << chk.ok
						          << " out=[" << afterOut << "] expected=[" << beforeOut << "]\n";
					}
				}
			}

			// Data class + Vietnamese & emoji before symbol on same line
			std::string codeData =
				"class P(val x: Int, val y: Int)\n"
				"val msg = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val p = P(1, 2)\n"
				"println(p.x + p.y)\n";
			std::string dataBefore;
			runCaptured(comp, codeData, dataBefore);
			auto snapData = comp.analyze("a1_data.al", codeData);
			// Line 2 in code points:
			// `val msg = "Xin chào 🚀"; val p = P(1, 2)`
			// 1..10=`val msg = `, 11..22=`"Xin chào 🚀"`, 23..32=`; val p = `, 33=`P`
			if (!snapData || !snapData->ok) {
				ok = false;
				std::cerr << "LI-Fix A1 data: analyze failed\n";
			} else {
				auto r1 = snapData->getRenameEdits("a1_data.al", 1, 7, "Point");
				auto r2 = snapData->getRenameEdits("a1_data.al", 2, 33, "Point");
				if (!r1.ok || !r2.ok || r1.edits.size() != 2 || r2.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A1 data: rename failed r1=(" << r1.ok << "," << r1.edits.size()
					          << "," << r1.reason << ") r2=(" << r2.ok << "," << r2.edits.size()
					          << "," << r2.reason << ")\n";
				} else {
					std::string edited = applyEdits(codeData, r2.edits);
					auto chk = comp.checkScript(edited);
					std::string dataAfter;
					if (!chk.ok || !runCaptured(comp, edited, dataAfter) || dataAfter != dataBefore) {
						ok = false;
						std::cerr << "LI-Fix A1 data: check/run mismatch\n";
					}
				}
			}
		}

		// A2: Class rename covers TypeReferences (param, return, val x: T, Array<T>, T?, extends, is, as, static receiver)
		{
			Autolang::ACompiler comp;
			std::string code =
				"class Base {\n"
				"    static fun tag(): String { return \"ok\" }\n"
				"    constructor() {}\n"
				"}\n"
				"class Sub extends Base {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n"
				"fun useBase(a: Base, arr: Array<Base>, opt: Base?): Base {\n"
				"    val local: Base = a\n"
				"    val check = local is Base\n"
				"    val cast = (local as Any) as Base\n"
				"    println(Base.tag())\n"
				"    if (check) return cast\n"
				"    return local\n"
				"}\n"
				"val b: Base = Base()\n"
				"val res = useBase(b, [b], b)\n"
				"println(res is Base)\n";
			std::string beforeOut;
			if (!runCaptured(comp, code, beforeOut)) {
				ok = false;
				std::cerr << "LI-Fix A2: baseline run failed\n";
			}
			auto snap = comp.analyze("a2.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A2: analyze failed\n";
			} else {
				auto refs = snap->findReferences("a2.al", 1, 7, true);
				bool hasTypeRef = false;
				for (const auto &r : refs) {
					if (r.kind == "type_reference") hasTypeRef = true;
				}
				if (!hasTypeRef) {
					ok = false;
					std::cerr << "LI-Fix A2: expected RefKind::TypeReference entries\n";
				}
				auto ren = snap->getRenameEdits("a2.al", 1, 7, "Base2");
				if (!ren.ok) {
					ok = false;
					std::cerr << "LI-Fix A2: rename refused: " << ren.reason << "\n";
				} else {
					std::string edited = applyEdits(code, ren.edits);
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A2: edited code failed chk=" << chk.ok
						          << " out=[" << afterOut << "] expected=[" << beforeOut << "]\n"
						          << "Edited:\n" << edited << "\n";
						for (const auto &d : chk.diagnostics) {
							std::cerr << "  diag " << d.line << ":" << d.col << " " << d.message << "\n";
						}
					}
				}
			}
		}

		// A3: String interpolation "${x}abc" rename (plus Vietnamese & emoji on same line)
		{
			Autolang::ACompiler comp;
			std::string code =
				"val x = 7\n"
				"println(\"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80 ${x}abc\")\n";
			std::string beforeOut;
			runCaptured(comp, code, beforeOut);
			auto snap = comp.analyze("a3.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A3: analyze failed\n";
			} else {
				auto ren = snap->getRenameEdits("a3.al", 1, 5, "n");
				if (!ren.ok || ren.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A3: rename failed ok=" << ren.ok << " n=" << ren.edits.size()
					          << " r=" << ren.reason << "\n";
				} else {
					std::string edited = applyEdits(code, ren.edits);
					if (edited.find("${n}abc") == std::string::npos || edited.find("$nabc") != std::string::npos) {
						ok = false;
						std::cerr << "LI-Fix A3: wrong edited text: " << edited << "\n";
					}
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A3: edited code failed\n";
					}
				}
			}
		}

		// A4: Scope-aware rename conflict detection
		{
			Autolang::ACompiler comp;
			// Local colliding with parameter
			std::string code1 =
				"fun f(a: Int): Int {\n"
				"  val t = a + 1\n"
				"  return t * a\n"
				"}\n"
				"println(f(3))\n";
			auto snap1 = comp.analyze("a4_1.al", code1);
			auto r1 = snap1 ? snap1->getRenameEdits("a4_1.al", 2, 7, "a") : Autolang::RenameResult{};
			if (r1.ok) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming local t to parameter a should be refused\n";
			}

			// Global captured by local y
			std::string code2 =
				"val x = 1\n"
				"fun g(): Int {\n"
				"  val y = 2\n"
				"  return x + y\n"
				"}\n"
				"println(g())\n";
			auto snap2 = comp.analyze("a4_2.al", code2);
			auto r2 = snap2 ? snap2->getRenameEdits("a4_2.al", 1, 5, "y") : Autolang::RenameResult{};
			if (r2.ok) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming global x to captured local y should be refused\n";
			}

			// Unrelated functions using same local name MUST stay renameable
			std::string code3 =
				"fun f1(): Int {\n"
				"  val t = 1\n"
				"  return t\n"
				"}\n"
				"fun f2(): Int {\n"
				"  val z = 2\n"
				"  return z\n"
				"}\n"
				"println(f1() + f2())\n";
			auto snap3 = comp.analyze("a4_3.al", code3);
			std::string out3Before;
			runCaptured(comp, code3, out3Before);
			auto r3 = snap3 ? snap3->getRenameEdits("a4_3.al", 2, 7, "z") : Autolang::RenameResult{};
			if (!r3.ok || r3.edits.size() != 2) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming unrelated local t to z should succeed: " << r3.reason << "\n";
			} else {
				std::string edited = applyEdits(code3, r3.edits);
				auto chk = comp.checkScript(edited);
				std::string out3After;
				if (!chk.ok || !runCaptured(comp, edited, out3After) || out3After != out3Before) {
					ok = false;
					std::cerr << "LI-Fix A4: unrelated rename edited run mismatch\n";
				}
			}
		}

		// B: Completion while typing (incomplete code recovery) + registered library + no diagnostics mutation
		{
			Autolang::ACompiler comp;
			ANativeMap shopNatives;
			shopNatives["shop_get_order"] = +[](Autolang::ANotifier &n, Autolang::AObject **, size_t) -> Autolang::AObject * {
				return n.createString("order");
			};
			comp.registerBuiltInLibrary(
				"shop_lib",
				"class Shop {\n"
				"  @description(\"Fetch order by code\")\n"
				"  @native(\"shop_get_order\")\n"
				"  static fun getOrder(code: String, includeItems: Bool): String\n"
				"}\n",
				Autolang::LibraryConfig(true),
				shopNatives);

			struct CompCase {
				const char *name;
				std::string code;
				uint32_t line;
				uint32_t col;
				const char *expectedMember;
			};
			std::vector<CompCase> cases = {
				{"s_dot", "val s = \"abc\"\ns.\n", 2, 3, "length"},
				{"println_s_dot", "val s = \"abc\"\nprintln(s.\n", 2, 11, "length"},
				{"println_s_dot_paren", "val s = \"abc\"\nprintln(s.)\n", 2, 11, "length"},
				{"s_le", "val s = \"abc\"\nval n = s.le\n", 2, 13, "length"},
				{"s_dot_nextline", "val s = \"abc\"\nval n = s.\nprintln(n)\n", 2, 11, "length"},
				{"return_s_dot", "fun f(s: String): Int {\n  return s.\n}\nprintln(f(\"a\"))\n", 2, 12, "length"},
				{"opt_access", "val obj: String? = \"abc\"\nobj?.\n", 2, 6, "length"},
				{"chained", "val a = \"  hi  \"\na.trim().\n", 2, 10, "length"},
				{"lambda_it", "val arr = [\"a\", \"b\"]\narr.map { it. }\n", 2, 14, "length"},
				{"unicode_before_dot", "val u = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val s = \"abc\"; s.\n", 1, 41, "length"},
				{"registered_lib_unfinished", "Shop.\n", 1, 6, "getOrder"},
			};
			for (const auto &tc : cases) {
				auto snap = comp.analyze("b.al", tc.code);
				if (!snap) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: snap null\n";
					continue;
				}
				size_t diagCountBefore = snap->diagnostics.size();
				auto items = snap->getCompletions("b.al", tc.line, tc.col);
				if (snap->diagnostics.size() != diagCountBefore) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: getCompletions mutated diagnostics\n";
				}
				if (!hasLabel(items, tc.expectedMember)) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: missing '" << tc.expectedMember
					          << "' (got " << items.size() << " items)\n";
				}
			}

			// Unknown receiver must return 0 items (never guess)
			auto snapUnk = comp.analyze("b_unk.al", "unknownVar.\n");
			auto unkItems = snapUnk ? snapUnk->getCompletions("b_unk.al", 1, 12) : std::vector<Autolang::CompletionItem>{};
			if (!unkItems.empty()) {
				ok = false;
				std::cerr << "LI-Fix B: unknown receiver should return 0 items, got " << unkItems.size() << "\n";
			}

			// Compiler must still compile & run cleanly afterwards
			std::string postOut;
			if (!runCaptured(comp, "println(Shop.getOrder(\"A\", true))\n", postOut) || postOut != "order\n") {
				ok = false;
				std::cerr << "LI-Fix B: post-recovery compileAndRun failed: out=[" << postOut << "]\n";
			}
		}

		// C: Static receiver vs instance receiver
		{
			Autolang::ACompiler comp;
			std::string code =
				"class K {\n"
				" static fun dem(a: Int): Int { return a }\n"
				" static fun ten(): String { return \"x\" }\n"
				" fun inst(): Int { return 2 }\n"
				"}\n"
				"println(K.dem(1))\n"
				"val u = K()\n"
				"u.inst()\n";
			auto snap = comp.analyze("c.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix C: analyze failed\n";
			} else {
				// Cursor at `K.¦dem(1)` (line 6, col 11)
				auto staticItems = snap->getCompletions("c.al", 6, 11);
				if (!hasLabel(staticItems, "dem") || !hasLabel(staticItems, "ten") || hasLabel(staticItems, "inst")) {
					ok = false;
					std::cerr << "LI-Fix C: static receiver wrong (dem=" << hasLabel(staticItems, "dem")
					          << " ten=" << hasLabel(staticItems, "ten")
					          << " inst=" << hasLabel(staticItems, "inst") << ")\n";
				}
				// Cursor at `u.¦inst()` (line 8, col 3): no constructor `K`, no static `dem`
				auto instItems = snap->getCompletions("c.al", 8, 3);
				if (!hasLabel(instItems, "inst") || hasLabel(instItems, "K") || hasLabel(instItems, "dem")) {
					ok = false;
					std::cerr << "LI-Fix C: instance receiver wrong (inst=" << hasLabel(instItems, "inst")
					          << " K=" << hasLabel(instItems, "K")
					          << " dem=" << hasLabel(instItems, "dem") << ")\n";
				}
			}
		}

		// D: Scope completion
		{
			Autolang::ACompiler comp;
			std::string code =
				"val a = 1\n"
				"println(a)\n"
				"val sauNay = 2\n"
				"class Box {\n"
				"  var myProp: Int = 10\n"
				"  fun work(mParam: String) {\n"
				"    val localInMethod = 5\n"
				"    for (loopItem in [1, 2]) {\n"
				"      try {\n"
				"        println(localInMethod)\n"
				"      } catch (err: Exception) {\n"
				"        println(err.message)\n"
				"      }\n"
				"    }\n"
				"  }\n"
				"}\n"
				"fun other() {\n"
				"  val secretOther = 99\n"
				"  println(secretOther)\n"
				"}\n";
			auto snap = comp.analyze("d.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix D: analyze failed\n";
			} else {
				// Before `sauNay`: must NOT offer `sauNay`
				auto topItems = snap->getCompletions("d.al", 2, 9);
				if (!hasLabel(topItems, "a") || hasLabel(topItems, "sauNay") || hasLabel(topItems, "secretOther")) {
					ok = false;
					std::cerr << "LI-Fix D: top scope wrong (a=" << hasLabel(topItems, "a")
					          << " sauNay=" << hasLabel(topItems, "sauNay")
					          << " secretOther=" << hasLabel(topItems, "secretOther") << ")\n";
				}
				// Inside catch inside for inside method
				auto innerItems = snap->getCompletions("d.al", 12, 17);
				if (!hasLabel(innerItems, "myProp") || !hasLabel(innerItems, "mParam") ||
				    !hasLabel(innerItems, "localInMethod") || !hasLabel(innerItems, "loopItem") ||
				    !hasLabel(innerItems, "err") || hasLabel(innerItems, "secretOther")) {
					ok = false;
					std::cerr << "LI-Fix D: inner scope missing expected symbols (myProp=" << hasLabel(innerItems, "myProp")
					          << " mParam=" << hasLabel(innerItems, "mParam")
					          << " local=" << hasLabel(innerItems, "localInMethod")
					          << " loop=" << hasLabel(innerItems, "loopItem")
					          << " err=" << hasLabel(innerItems, "err")
					          << " secretOther=" << hasLabel(innerItems, "secretOther") << ")\n";
				}
			}
		}

		// E: Signature help (instance, static, constructor, multi-line, unfinished, brackets, dedup, generics, unicode)
		// F: Definition for static method of registered library
		{
			Autolang::ACompiler comp;
			ANativeMap shopNatives;
			shopNatives["shop_get_order"] = +[](Autolang::ANotifier &n, Autolang::AObject **, size_t) -> Autolang::AObject * {
				return n.createString("order");
			};
			comp.registerBuiltInLibrary(
				"shop_lib",
				"class Shop {\n"
				"  @description(\"Fetch order by code\")\n"
				"  @native(\"shop_get_order\")\n"
				"  static fun getOrder(code: String, includeItems: Bool): String\n"
				"}\n",
				Autolang::LibraryConfig(true),
				shopNatives);

			std::string code =
				"class P(val x: Int, val y: Int)\n"
				"class K {\n"
				"  fun dem(a: Int, b: String): Int { return a }\n"
				"}\n"
				"fun h(a: Array<Int>, n: Int): Int { return n }\n"
				"val k = K()\n"
				"val s = \"hello\"\n"
				"val r1 = k.dem(1, \"x\")\n"
				"val r2 = s.contains(\"a\")\n"
				"val r3 = Shop.getOrder(\"A\", true)\n"
				"val r4 = P(1, 2)\n"
				"val r5 = h([1,2,3], 2)\n"
				"val r6 = h(\n"
				"  [1, 2, 3],\n"
				"  2\n"
				")\n"
				"val u = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val r7 = Shop.getOrder(\"A\", true)\n";
			auto snap = comp.analyze("ef.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix E/F: analyze failed\n";
			} else {
				auto shInst = snap->getSignatureHelp("ef.al", 8, 16);
				auto shStr = snap->getSignatureHelp("ef.al", 9, 21);
				auto shStatic = snap->getSignatureHelp("ef.al", 10, 29);
				auto shCtor = snap->getSignatureHelp("ef.al", 11, 15);
				auto shBracket = snap->getSignatureHelp("ef.al", 12, 21);
				auto shMulti = snap->getSignatureHelp("ef.al", 15, 3);
				// Line 17 code points: `val u = "Xin chào 🚀"; val r7 = Shop.getOrder("A", true)`
				// 1..8=`val u = `, 9..20=`"Xin chào 🚀"`, 21..31=`; val r7 = `, 32..44=`Shop.getOrder`, 45=`(`, 46..48=`"A"`, 49..50=`, `, 51=`t`
				auto shUni = snap->getSignatureHelp("ef.al", 17, 51);

				if (shInst.signatures.empty() || shInst.activeParameter != 0) {
					ok = false;
					std::cerr << "LI-Fix E: instance method k.dem failed\n";
				}
				if (shStr.signatures.empty()) {
					ok = false;
					std::cerr << "LI-Fix E: string method s.contains failed\n";
				}
				if (shStatic.signatures.empty() || shStatic.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: static method Shop.getOrder failed (sigs=" << shStatic.signatures.size()
					          << " active=" << shStatic.activeParameter << ")\n";
				}
				if (shCtor.signatures.empty() || shCtor.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: ctor P(1, 2) failed\n";
				}
				if (shBracket.signatures.size() != 1 || shBracket.activeParameter != 1 ||
				    shBracket.signatures[0].label.find("Array<Int>") == std::string::npos) {
					ok = false;
					std::cerr << "LI-Fix E: h([1,2,3], 2) failed (sigs=" << shBracket.signatures.size()
					          << " active=" << shBracket.activeParameter
					          << " label=" << (shBracket.signatures.empty() ? "" : shBracket.signatures[0].label) << ")\n";
				}
				if (shMulti.signatures.size() != 1 || shMulti.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: multiline h failed\n";
				}
				if (shUni.signatures.empty() || shUni.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: unicode before call failed\n";
				}

				// Completion detail keeps generics for `h` / array var
				auto arrCode = "val nums: Array<Int> = [1, 2]\nnums.\n";
				auto arrSnap = comp.analyze("e_gen.al", arrCode);
				auto arrItems = arrSnap ? arrSnap->getCompletions("e_gen.al", 1, 2) : std::vector<Autolang::CompletionItem>{};
				const auto *numsItem = findLabel(arrItems, "nums");
				if (numsItem && numsItem->detail.find("Array<Int>") == std::string::npos) {
					ok = false;
					std::cerr << "LI-Fix E: completion detail dropped generic: " << numsItem->detail << "\n";
				}

				// F: Definition for Shop.getOrder
				auto defShop = snap->definitionAt("ef.al", 10, 16);
				if (!defShop.has_value() || !defShop->isBuiltin || defShop->name != "getOrder" ||
				    defShop->signature.empty() || defShop->description != "Fetch order by code") {
					ok = false;
					std::cerr << "LI-Fix F: Shop.getOrder definition wrong\n";
				}
			}

			// Unfinished call signature help: `Shop.getOrder(`
			auto snapUnf = comp.analyze("e_unf.al", "Shop.getOrder(\n");
			auto shUnf = snapUnf ? snapUnf->getSignatureHelp("e_unf.al", 1, 15) : Autolang::SignatureHelpResult{};
			if (shUnf.signatures.empty() || shUnf.activeParameter != 0) {
				ok = false;
				std::cerr << "LI-Fix E: unfinished Shop.getOrder( failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceFixesA1toF\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceFixesA1toF\n";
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
