#ifndef AUTOLANG_TEST_SUPPORT_HPP
#define AUTOLANG_TEST_SUPPORT_HPP

#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#include "backend/vm/ANotifier.hpp"
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "shared/Profiler.hpp"
#include <Autolang.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>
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

inline bool runCompileTimeRuleTest(Autolang::ACompiler &compiler,
                                   const std::string &filepath) {
	bool success = false;
	try {
		compiler.setStrictMode(true);
		success = compiler.compile(filepath.c_str(),
		                           Autolang::LibraryConfig(false, true, true));
		compiler.setStrictMode(false);
	} catch (...) {
		compiler.setStrictMode(false);
		compiler.refresh();
		std::cerr << "[Compile Rule] Exception threw during compile: "
		          << filepath << "\n";
		return false;
	}
	bool isExpectedError = !success || compiler.hasError();
	if (!isExpectedError) {
		std::cerr << "[Compile Rule] Expected compile error but it compiled "
		             "successfully: "
		          << filepath << "\n";
	}
	compiler.refresh();
	return isExpectedError;
}

inline bool runRuntimeRuleTest(Autolang::ACompiler &compiler,
                               const std::string &filepath) {
	try {
		bool compiled = compiler.compile(
		    filepath.c_str(), Autolang::LibraryConfig(false, true, true));
		if (!compiled || compiler.hasError()) {
			std::cerr << "[Runtime Rule] Expected compile success but got "
			             "compile error: "
			          << filepath << "\n";
			compiler.refresh();
			return false;
		}

		{
			ScopedCerrSilence silence;
			compiler.run();
		}

		bool hasExc = compiler.hasException();
		if (!hasExc) {
			std::cerr << "[Runtime Rule] Expected runtime exception but none "
			             "occurred: "
			          << filepath << "\n";
		}
		compiler.refresh();
		return hasExc;
	} catch (...) {
		std::cerr << "[Runtime Rule] Exception threw during compile/run: "
		          << filepath << "\n";
		compiler.refresh();
		return false;
	}
}

inline size_t runAllCompileTimeRules(Autolang::ACompiler &compiler,
                                     const std::string &dirPath,
                                     size_t &passedCount) {
	size_t total = 0;
	if (!std::filesystem::exists(dirPath))
		return 0;
	for (const auto &entry : std::filesystem::directory_iterator(dirPath)) {
		if (entry.is_regular_file() && entry.path().extension() == ".atl") {
			total++;
			bool passed =
			    runCompileTimeRuleTest(compiler, entry.path().string());
			if (passed) {
				std::cout << "Passed [CompileTime] "
				          << entry.path().filename().string() << '\n';
				passedCount++;
			} else {
				std::cerr << "Failed [CompileTime] "
				          << entry.path().filename().string() << '\n';
			}
		}
	}
	return total;
}

inline size_t runAllRuntimeRules(Autolang::ACompiler &compiler,
                                 const std::string &dirPath,
                                 size_t &passedCount) {
	size_t total = 0;
	if (!std::filesystem::exists(dirPath))
		return 0;
	for (const auto &entry : std::filesystem::directory_iterator(dirPath)) {
		if (entry.is_regular_file() && entry.path().extension() == ".atl") {
			total++;
			bool passed = runRuntimeRuleTest(compiler, entry.path().string());
			if (passed) {
				std::cout << "Passed [Runtime] "
				          << entry.path().filename().string() << '\n';
				passedCount++;
			} else {
				std::cerr << "Failed [Runtime] "
				          << entry.path().filename().string() << '\n';
			}
		}
	}
	return total;
}

void runCompilerTests(size_t &totalCount, size_t &passedCount);
void runVmTests(size_t &totalCount, size_t &passedCount);
void runLibraryTests(size_t &totalCount, size_t &passedCount);
void runBindingTests(size_t &totalCount, size_t &passedCount);
void runIntelligenceTests(size_t &totalCount, size_t &passedCount);
void runRegressionTests(size_t &totalCount, size_t &passedCount);
void runRuntimeIntelligenceTests(size_t &totalCount, size_t &passedCount);
void runAiIntegrationTests(size_t &totalCount, size_t &passedCount);
void runToolingTests(size_t &totalCount, size_t &passedCount);
void runCompiledProgramTests(size_t &totalCount, size_t &passedCount);

} // namespace AutolangTests

#endif
