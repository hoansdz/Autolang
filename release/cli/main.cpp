#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <Autolang.hpp>
#include "backend/vm/ANotifier.hpp"
#include "tooling/CodeActions.hpp"
#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"

#ifdef _WIN32

#include <windows.h>
#include <psapi.h>

void printMemoryUsage() {
	PROCESS_MEMORY_COUNTERS info;

	GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info));

	std::cout << "RAM used: " << info.WorkingSetSize / 1024 / 1024 << " MB\n";

	std::cout << "Peak RAM: " << info.PeakWorkingSetSize / 1024 / 1024 << " MB\n";
}

#endif

bool isAbsolute(const std::string &path) {
#ifdef _WIN32
	return path.size() > 1 && path[1] == ':'; // D:/...
#else
	return !path.empty() && path[0] == '/';
#endif
}

std::string normalizePath(const char *input) {
	std::string path = input;

	if (path.rfind("./", 0) == 0 || path.rfind("../", 0) == 0) {
		return path;
	}

	if (isAbsolute(path)) {
		return path;
	}

	return "./" + path;
}

static bool readFileContent(const std::string &path, std::string &out) {
	std::ifstream in(path, std::ios::binary);
	if (!in) return false;
	std::ostringstream ss;
	ss << in.rdbuf();
	out = ss.str();
	return true;
}

static bool writeFileContent(const std::string &path, const std::string &data) {
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out) return false;
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	return out.good();
}

static int runFormatCommand(int argc, char *argv[]) {
	bool checkMode = false;
	bool writeMode = false;
	Autolang::Tooling::FormatOptions opts;
	std::string filePath;

	for (int i = 2; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--check") {
			checkMode = true;
		} else if (arg == "--write") {
			writeMode = true;
		} else if (arg == "--tabs") {
			opts.useTabs = true;
		} else if (arg == "--indent" && i + 1 < argc) {
			opts.indentSize = static_cast<uint32_t>(std::stoul(argv[++i]));
		} else if (arg == "--line-width" && i + 1 < argc) {
			opts.lineWidth = static_cast<uint32_t>(std::stoul(argv[++i]));
		} else {
			filePath = arg;
		}
	}

	if (filePath.empty()) {
		std::cerr << "Usage: autolang format [--check|--write] [--indent N] [--tabs] [--line-width N] <file.atl>\n";
		return 1;
	}

	std::string content;
	if (!readFileContent(filePath, content)) {
		std::cerr << "Cannot open file: " << filePath << "\n";
		return 1;
	}

	auto result = Autolang::Tooling::formatSource(content, opts);
	if (checkMode) {
		if (result.changed) {
			std::cerr << "Needs formatting: " << filePath << "\n";
			return 1;
		}
		return 0;
	}
	if (writeMode) {
		if (result.changed && !writeFileContent(filePath, result.formatted)) {
			std::cerr << "Cannot write file: " << filePath << "\n";
			return 1;
		}
		return 0;
	}
	std::cout << result.formatted;
	return 0;
}

static int runLintCommand(int argc, char *argv[]) {
	bool jsonOutput = false;
	std::string filePath;
	for (int i = 2; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--json") {
			jsonOutput = true;
		} else {
			filePath = arg;
		}
	}
	if (filePath.empty()) {
		std::cerr << "Usage: autolang lint [--json] <file.atl>\n";
		return 1;
	}
	std::string content;
	if (!readFileContent(filePath, content)) {
		std::cerr << "Cannot open file: " << filePath << "\n";
		return 1;
	}

	Autolang::ACompiler compiler;
	auto issues = Autolang::Tooling::lintSource(compiler, filePath, content);
	if (jsonOutput) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &d : issues) arr.push_back(Autolang::Tooling::lintDiagnosticToJson(d));
		std::cout << arr.dump(2) << "\n";
		return 0;
	}
	for (const auto &d : issues) {
		std::cout << d.file << ":" << d.range.line << ":" << d.range.col
		          << " [" << d.severity << "] " << d.ruleCode << ": " << d.message << "\n";
	}
	return 0;
}

static int countBraceDelta(const std::string &line) {
	int delta = 0;
	bool inString = false;
	for (size_t i = 0; i < line.size(); ++i) {
		char c = line[i];
		if (c == '\\' && inString) {
			++i;
			continue;
		}
		if (c == '"') inString = !inString;
		else if (!inString) {
			if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') break;
			if (c == '{') ++delta;
			else if (c == '}') --delta;
		}
	}
	return delta;
}

static int runReplCommand() {
	std::cout << "AutoLang REPL (type :help for commands, :exit to quit)\n";
	std::cout << "Note: declarations are analyzed per snippet without replaying past side effects.\n";
	Autolang::ACompiler compiler;
	std::string pending;
	int braceDepth = 0;
	std::string lastAnalyzedSource;

	while (true) {
		std::cout << (braceDepth > 0 ? "... " : "atl> ") << std::flush;
		std::string line;
		if (!std::getline(std::cin, line)) {
			break;
		}
		if (braceDepth == 0) {
			if (line == ":exit" || line == ":quit") break;
			if (line == ":help") {
				std::cout << "Commands:\n"
				          << "  :help            Show this help\n"
				          << "  :reset           Reset REPL session state\n"
				          << "  :type <expr>     Inspect inferred type of an expression\n"
				          << "  :symbols         Show symbols from the last analyzed snippet\n"
				          << "  :exit            Exit REPL\n";
				continue;
			}
			if (line == ":reset") {
				pending.clear();
				braceDepth = 0;
				lastAnalyzedSource.clear();
				compiler.disposeAnalysis(0);
				compiler.refresh();
				std::cout << "Session reset.\n";
				continue;
			}
			if (line == ":symbols") {
				if (lastAnalyzedSource.empty()) {
					std::cout << "(no snippet analyzed yet)\n";
					continue;
				}
				auto syms = compiler.getScriptSymbols(lastAnalyzedSource, "repl.atl");
				if (syms.has_value()) {
					for (const auto &c : syms->classes) std::cout << "class " << c.name << "\n";
					for (const auto &f : syms->functions) std::cout << "fun " << f.name << "\n";
					for (const auto &g : syms->globals) std::cout << "var " << g.name << "\n";
				}
				continue;
			}
			if (line.rfind(":type ", 0) == 0) {
				std::string expr = line.substr(6);
				std::string probe = "val __repl_expr = " + expr;
				auto t = compiler.typeOf(probe, 1, 5);
				if (t.has_value()) {
					std::cout << Autolang::formatTypeMeta(*t) << "\n";
				} else {
					std::cout << "Unable to determine type.\n";
				}
				continue;
			}
			if (line.empty()) continue;
		}

		pending += line;
		pending += '\n';
		braceDepth += countBraceDelta(line);
		if (braceDepth > 0) continue;
		if (braceDepth < 0) braceDepth = 0;

		lastAnalyzedSource = pending;
		// Evaluate snippet once without replaying any previous statement/side effect.
		bool ok = compiler.compileAndRun("repl.atl", pending.c_str());
		if (!ok) {
			for (const auto &d : compiler.parserContext.diagnostics) {
				std::cerr << d.file << ":" << d.line << ":" << d.col << ": " << d.message << "\n";
			}
			if (compiler.hasException()) {
				std::cerr << compiler.exceptionMessage << "\n";
			}
		}
		pending.clear();
	}
	return 0;
}

int main(int argc, char *argv[]) {
	if (argc >= 2) {
		std::string cmd = argv[1];
		if (cmd == "format") return runFormatCommand(argc, argv);
		if (cmd == "lint") return runLintCommand(argc, argv);
		if (cmd == "repl") return runReplCommand();
		if (cmd == "--help" || cmd == "-h") {
			std::cout << "Usage:\n"
			          << "  autolang <file.atl>\n"
			          << "  autolang format [--check|--write] [--indent N] [--tabs] [--line-width N] <file.atl>\n"
			          << "  autolang lint [--json] <file.atl>\n"
			          << "  autolang repl\n";
			return 0;
		}
	}

	auto start = std::chrono::high_resolution_clock::now();
	try {
		try {
			if (argc < 2) {
				std::cout << "Usage: atl <file.atl>\n";
				return 0;
			}
			std::string file = normalizePath(argv[1]);
			Autolang::ACompiler compiler;
			if (!compiler.compile(file.c_str())) {
				return 0;
			}
			compiler.run();
		} catch (const std::logic_error &err) {
			std::cerr << err.what();
		}
	} catch (const std::exception &e) {
		std::cerr << e.what() << '\n';
	}
	auto end = std::chrono::high_resolution_clock::now();
	auto duration =
	    std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
	std::cout << '\n'
	          << "Total time (Compiler time + runtime) : " << duration.count()
	          << " ms" << '\n';
#ifdef _WIN32
	printMemoryUsage();
#endif
}
