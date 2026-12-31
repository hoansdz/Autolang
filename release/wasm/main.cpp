#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif

#include "backend/vm/ANotifier.hpp"
#include "shared/ANativeFunctionData.hpp"
#include "shared/JSFunction.hpp"
#include <Autolang.hpp>
#include "frontend/reflection/ApiSchemaExporter.hpp"
#include "tooling/CodeActions.hpp"
#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"
#include "frontend/reflection/LanguageIntelligenceJson.hpp"
#include "frontend/reflection/StructuredDiagnostics.hpp"
#include "shared/ProgramJson.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <cstdio>
#include <emscripten/bind.h>
#include <emscripten/emscripten.h>
#include <iostream>
#include <sstream>
#include <string>
#include <third_party/nlohmann/json.hpp>

using namespace emscripten;

static Autolang::ACompilerConfig parseCompilerConfig(const nlohmann::json &j) {
	Autolang::ACompilerConfig cfg;
	if (j.contains("strictMode") && j["strictMode"].is_boolean()) {
		cfg.strictMode = j["strictMode"].get<bool>();
	}
	if (j.contains("showWarnings") && j["showWarnings"].is_boolean()) {
		cfg.showWarnings = j["showWarnings"].get<bool>();
	} else if (j.contains("enableWarnings") && j["enableWarnings"].is_boolean()) {
		cfg.showWarnings = j["enableWarnings"].get<bool>();
	}
	if (j.contains("compatibility") && j["compatibility"].is_object()) {
		const auto &compat = j["compatibility"];
		if (compat.contains("strictMode") && compat["strictMode"].is_boolean()) {
			cfg.strictMode = compat["strictMode"].get<bool>();
		}
		if (compat.contains("allowValReassign") && compat["allowValReassign"].is_boolean()) {
			if (compat["allowValReassign"].get<bool>()) {
				cfg.strictMode = false;
			}
		}
		if (compat.contains("enableKotlinCompat") && compat["enableKotlinCompat"].is_boolean()) {
			cfg.enableKotlinCompat = compat["enableKotlinCompat"].get<bool>();
		}
	}
	cfg.allowImplicitVarDeclaration = !cfg.strictMode;
	if (j.contains("compatibility") && j["compatibility"].is_object()) {
		const auto &compat = j["compatibility"];
		if (compat.contains("allowImplicitVarDeclaration") && compat["allowImplicitVarDeclaration"].is_boolean()) {
			cfg.allowImplicitVarDeclaration = compat["allowImplicitVarDeclaration"].get<bool>();
		}
	}
	if (j.contains("allowImplicitVarDeclaration") && j["allowImplicitVarDeclaration"].is_boolean()) {
		cfg.allowImplicitVarDeclaration = j["allowImplicitVarDeclaration"].get<bool>();
	}
	if (j.contains("enableGC") && j["enableGC"].is_boolean()) {
		cfg.enableGC = j["enableGC"].get<bool>();
	}
	if (j.contains("keepAliveAfterRun") && j["keepAliveAfterRun"].is_boolean()) {
		cfg.keepAliveAfterRun = j["keepAliveAfterRun"].get<bool>();
	}
	if (j.contains("limits") && j["limits"].is_object()) {
		const auto &limits = j["limits"];
		if (limits.contains("enableGC") && limits["enableGC"].is_boolean()) {
			cfg.enableGC = limits["enableGC"].get<bool>();
		}
	}
	if (j.contains("libraries") && j["libraries"].is_object()) {
		const auto &libs = j["libraries"];
#ifndef NO_INCLUDE_LIBS_FILE
		if (libs.contains("file") && libs["file"].is_object()) {
			cfg.addStdFile = libs["file"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_REGEX
		if (libs.contains("regex") && libs["regex"].is_object()) {
			cfg.addStdRegex = libs["regex"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_JSON
		if (libs.contains("json") && libs["json"].is_object()) {
			cfg.addStdJson = libs["json"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
		if (libs.contains("http") && libs["http"].is_object()) {
			cfg.addStdHttp = libs["http"].value("enabled", true);
		}
#endif
		if (libs.contains("math") && libs["math"].is_object()) {
			cfg.addStdMath = libs["math"].value("enabled", true);
		}
		if (libs.contains("bytes") && libs["bytes"].is_object()) {
			cfg.addStdBytes = libs["bytes"].value("enabled", true);
		}
#ifndef NO_INCLUDE_LIBS_DATE
		if (libs.contains("date") && libs["date"].is_object()) {
			cfg.addStdDate = libs["date"].value("enabled", true);
		}
#endif
	}
	return cfg;
}

// Serializer helpers delegated to Autolang::LIJson (single source of truth).
static nlohmann::json typeMetaToJson(const Autolang::TypeMeta &t) {
	return Autolang::LIJson::typeMetaToJson(t);
}

static nlohmann::json varMetaToJson(const Autolang::VarMeta &v) {
	return Autolang::LIJson::varMetaToJson(v);
}

static nlohmann::json functionMetaToJson(const Autolang::FunctionMeta &f) {
	return Autolang::LIJson::functionMetaToJson(f);
}

static nlohmann::json classMetaToJson(const Autolang::ClassMeta &c) {
	return Autolang::LIJson::classMetaToJson(c);
}

static nlohmann::json diagnosticToJson(const Autolang::Diagnostic &d) {
	return Autolang::LIJson::diagnosticToJson(d);
}

class CompilerWrapper {
  public:
	Autolang::ACompiler compiler;
	Autolang::LibraryConfig mainSourceConfig;
	std::stringstream buffer;
#ifndef NO_INCLUDE_LIBS_HTTP
	std::vector<Autolang::AllowRule> pendingDomainRules;
#endif
#ifndef NO_INCLUDE_LIBS_FILE
	std::vector<Autolang::AllowRule> pendingPathRules;
#endif

	CompilerWrapper(std::string configJson = "{}")
	    : CompilerWrapper(parseConfigJsonSafe(configJson)) {}

  private:
	static nlohmann::json parseConfigJsonSafe(const std::string &configJson) {
		nlohmann::json j = nlohmann::json::object();
		if (!configJson.empty()) {
			try {
				j = nlohmann::json::parse(configJson);
			} catch (...) {}
		}
		return j;
	}

  public:
	explicit CompilerWrapper(const nlohmann::json &j)
	    : compiler(parseCompilerConfig(j)) {
		setvbuf(stderr, NULL, _IONBF, 0);
		compiler.vm.hostContext = this;

		// 1. Resource Limits (Defaults: 32MB RAM, 1,000,000 opcodes)
		uint32_t maxOpcodeCount = 1000000;
		size_t maxMemoryBytes = 32 * 1024 * 1024; // 32MB
		uint32_t executionTimeoutMs = 0;
		if (j.contains("limits") && j["limits"].is_object()) {
			const auto &limits = j["limits"];
			if (limits.contains("maxOpcodeCount") && limits["maxOpcodeCount"].is_number()) {
				maxOpcodeCount = limits["maxOpcodeCount"].get<uint32_t>();
			}
			if (limits.contains("maxMemoryBytes") && limits["maxMemoryBytes"].is_number()) {
				maxMemoryBytes = limits["maxMemoryBytes"].get<size_t>();
			}
			if (limits.contains("executionTimeoutMs") && limits["executionTimeoutMs"].is_number()) {
				executionTimeoutMs = limits["executionTimeoutMs"].get<uint32_t>();
			}
			if (limits.contains("collectDetailedMetrics") && limits["collectDetailedMetrics"].is_boolean()) {
				compiler.setCollectDetailedMetrics(limits["collectDetailedMetrics"].get<bool>());
			}
			if (limits.contains("maxNativeCalls") ||
			    limits.contains("nativeFunctionLimits") ||
			    limits.contains("countStandardLibraryNativeCalls")) {
				compiler.setNativeCallLimits(
				    Autolang::RIJson::parseNativeCallLimitConfig(limits));
			}
		}
#ifdef AUTOLANG_LIMIT_OPCODE
		compiler.setLimitOpcodeCount(maxOpcodeCount);
#endif
		compiler.setMaxManagedMemory(maxMemoryBytes);
		compiler.setExecutionTimeoutMs(executionTimeoutMs);

		// 2. Compatibility settings
		bool ignoreForeignImports = true;
		bool allowLateinit = true;
		bool allowNonNullAssertion = true;
		bool enableKotlinCompat = true;
		bool strictMode = false;
		if (j.contains("strictMode") && j["strictMode"].is_boolean()) {
			strictMode = j["strictMode"].get<bool>();
		}
		if (j.contains("compatibility") && j["compatibility"].is_object()) {
			const auto &compat = j["compatibility"];
			if (compat.contains("strictMode") && compat["strictMode"].is_boolean()) {
				strictMode = compat["strictMode"].get<bool>();
			}
			if (compat.contains("allowValReassign") && compat["allowValReassign"].is_boolean()) {
				if (compat["allowValReassign"].get<bool>()) {
					strictMode = false;
				}
			}
			if (compat.contains("ignoreForeignImports") && compat["ignoreForeignImports"].is_boolean()) {
				ignoreForeignImports = compat["ignoreForeignImports"].get<bool>();
			}
			if (compat.contains("allowLateinit") && compat["allowLateinit"].is_boolean()) {
				allowLateinit = compat["allowLateinit"].get<bool>();
			}
			if (compat.contains("allowNonNullAssertion") && compat["allowNonNullAssertion"].is_boolean()) {
				allowNonNullAssertion = compat["allowNonNullAssertion"].get<bool>();
			}
			if (compat.contains("enableKotlinCompat") && compat["enableKotlinCompat"].is_boolean()) {
				enableKotlinCompat = compat["enableKotlinCompat"].get<bool>();
			}
		}
		compiler.setStrictMode(strictMode);
		if (j.contains("compatibility") && j["compatibility"].is_object()) {
			const auto &compat = j["compatibility"];
			if (compat.contains("allowImplicitVarDeclaration") && compat["allowImplicitVarDeclaration"].is_boolean()) {
				compiler.setAllowImplicitVarDeclaration(compat["allowImplicitVarDeclaration"].get<bool>());
			}
		}
		if (j.contains("allowImplicitVarDeclaration") && j["allowImplicitVarDeclaration"].is_boolean()) {
			compiler.setAllowImplicitVarDeclaration(j["allowImplicitVarDeclaration"].get<bool>());
		}
		compiler.setIgnoreForeignImports(ignoreForeignImports);
		compiler.setKotlinCompat(enableKotlinCompat);
		bool showWarnings = false;
		if (j.contains("showWarnings") && j["showWarnings"].is_boolean()) {
			showWarnings = j["showWarnings"].get<bool>();
		} else if (j.contains("enableWarnings") && j["enableWarnings"].is_boolean()) {
			showWarnings = j["enableWarnings"].get<bool>();
		}
		compiler.setShowWarnings(showWarnings);
		mainSourceConfig.allowLateinitKeyword = allowLateinit;
		mainSourceConfig.allowNonNullAssertion = allowNonNullAssertion;

		// 3. Library specific security and autoImport settings
		if (j.contains("libraries") && j["libraries"].is_object()) {
			const auto &libs = j["libraries"];
			auto handleAutoImport = [&](const std::string &libKey, const std::string &stdPath) {
				if (libs.contains(libKey) && libs[libKey].is_object()) {
					const auto &item = libs[libKey];
					if (item.contains("autoImport") && item["autoImport"].is_boolean()) {
						bool autoImport = item["autoImport"].get<bool>();
						if (!autoImport) {
							compiler.autoImportMap.erase(stdPath);
						} else {
							auto it = compiler.builtInLibrariesMap.find(stdPath);
							if (it != compiler.builtInLibrariesMap.end() && it->second < compiler.builtInLibraries.size()) {
								compiler.autoImportMap[stdPath] = compiler.builtInLibraries[it->second].get();
							}
						}
					}
				}
			};

			handleAutoImport("file", "std/file");
			handleAutoImport("http", "std/http");
			handleAutoImport("json", "std/json");
			handleAutoImport("math", "std/math");
			handleAutoImport("regex", "std/regex");
			handleAutoImport("bytes", "std/bytes");
			handleAutoImport("date", "std/date");

#ifndef NO_INCLUDE_LIBS_FILE
			if (libs.contains("file") && libs["file"].is_object()) {
				const auto &f = libs["file"];
				if (f.contains("allowRead") && f["allowRead"].is_boolean()) {
					compiler.setAllowFileRead(f["allowRead"].get<bool>());
				}
				if (f.contains("allowWrite") && f["allowWrite"].is_boolean()) {
					compiler.setAllowFileWrite(f["allowWrite"].get<bool>());
				}
				if (f.contains("allowDelete") && f["allowDelete"].is_boolean()) {
					compiler.setAllowFileDelete(f["allowDelete"].get<bool>());
				}
				if (f.contains("allowedPaths") && f["allowedPaths"].is_array()) {
					std::vector<Autolang::AllowRule> fileRules;
					for (const auto &item : f["allowedPaths"]) {
						if (item.is_string()) {
							fileRules.push_back({Autolang::AllowRuleType::PLAIN_PREFIX, item.get<std::string>()});
						}
					}
					compiler.setAllowedFilePathsRules(fileRules);
				}
			}
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
			if (libs.contains("http") && libs["http"].is_object()) {
				const auto &h = libs["http"];
				if (h.contains("allowedDomains") && h["allowedDomains"].is_array()) {
					std::vector<Autolang::AllowRule> domainRules;
					for (const auto &item : h["allowedDomains"]) {
						if (item.is_string()) {
							domainRules.push_back({Autolang::AllowRuleType::PLAIN_PREFIX, item.get<std::string>()});
						}
					}
					compiler.setAllowedDomainsRules(domainRules);
				}
			}
#endif
		}
	}

	void setOnError(val func) {
		if (!func.as<bool>()) {
			compiler.setOnError(nullptr);
			return;
		}
		compiler.setOnError(new Autolang::FunctionEvent(func));
	}

	void setOnWarning(val func) {
		if (!func.as<bool>()) {
			compiler.setOnWarning(nullptr);
			return;
		}
		compiler.setOnWarning(new Autolang::FunctionEvent(func));
	}

	void registerBuiltInLibrary(std::string name, std::string data,
	                            bool autoImport, bool allowLateinitKeyword,
	                            bool allowNonNullAssertion, val mapFunction,
	                            bool checkOnly) {
		Autolang::LibraryConfig config(autoImport, allowLateinitKeyword,
		                               allowNonNullAssertion, checkOnly);
		if (!mapFunction.as<bool>()) {
			compiler.registerBuiltInLibrary(name.c_str(), data.c_str(), config);
			return;
		}
		val keys = val::global("Object").call<val>("keys", mapFunction);
		int length = keys["length"].as<int>();
		ANativeMap nativeMap;
		nativeMap.reserve(length);
		for (int i = 0; i < length; ++i) {
			std::string key = keys[i].as<std::string>();
			val value = mapFunction[key];

			if (!value.as<bool>()) {
				continue;
			}

			if (value.typeOf().as<std::string>() == "function") {
				nativeMap[key] = new val(value);
			}
		}
		auto lib = compiler.registerBuiltInLibrary(name.c_str(), data.c_str(),
		                                           config, nativeMap);
		lib->flags |= Autolang::LibraryFlags::IS_JS_BRIDGE;
	}

	void setKotlinCompat(bool enable) {
		compiler.setKotlinCompat(enable);
	}

	void setStrictMode(bool enable) {
		compiler.setStrictMode(enable);
	}

	bool getStrictMode() {
		return compiler.getStrictMode();
	}

	void setShowWarnings(bool enable) {
		compiler.setShowWarnings(enable);
	}

	bool getShowWarnings() {
		return compiler.getShowWarnings();
	}

	void setAllowImplicitVarDeclaration(bool enable) {
		compiler.setAllowImplicitVarDeclaration(enable);
	}

	bool getAllowImplicitVarDeclaration() {
		return compiler.getAllowImplicitVarDeclaration();
	}

	void setLimitOpcodeCount(uint32_t count) {
		compiler.setLimitOpcodeCount(count);
	}

	uint32_t getLimitOpcodeCount() { return compiler.getLimitOpcodeCount(); }

	void setMaxManagedMemory(size_t limit) {
		compiler.setMaxManagedMemory(limit);
	}

	size_t getMaxManagedMemory() { return compiler.getMaxManagedMemory(); }

	size_t getCurrentManagedMemory() {
		return compiler.getCurrentManagedMemory();
	}

	void setEnableGC(bool enable) { compiler.setEnableGC(enable); }

	bool getEnableGC() { return compiler.getEnableGC(); }

	size_t collectGarbage() { return compiler.collectGarbage(); }

	void setKeepAliveAfterRun(bool enable) {
		compiler.setKeepAliveAfterRun(enable);
	}

	bool getKeepAliveAfterRun() { return compiler.getKeepAliveAfterRun(); }

	bool isProgramAlive() { return compiler.isProgramAlive(); }

	void releaseProgram() { compiler.releaseProgram(); }

	// Creates the callable JS sees for a function object
	val functionFactory = val::undefined();
	void setFunctionFactory(val factory) { functionFactory = factory; }

	void dropFunction(double handle) {
		compiler.dropFunction(static_cast<Autolang::HostFunctionHandle>(handle));
	}

	bool isFunctionHeld(double handle) {
		return compiler.isFunctionHeld(
		    static_cast<Autolang::HostFunctionHandle>(handle));
	}

	static val exceptionToJs(const Autolang::ExceptionInfo &ex) {
		val obj = val::object();
		obj.set("message", ex.message);
		if (!ex.type.empty()) obj.set("type", ex.type);
		if (!ex.file.empty()) obj.set("file", ex.file);
		if (ex.line > 0) obj.set("line", ex.line);
		if (ex.col > 0) obj.set("col", ex.col);
		val frames = val::array();
		for (size_t i = 0; i < ex.stackTrace.size(); ++i) {
			const auto &sf = ex.stackTrace[i];
			val f = val::object();
			f.set("functionName", sf.functionName);
			if (!sf.file.empty()) f.set("file", sf.file);
			if (sf.line > 0) f.set("line", sf.line);
			if (sf.col > 0) f.set("col", sf.col);
			f.set("native", sf.isNative);
			frames.set(i, f);
		}
		obj.set("stackTrace", frames);
		return obj;
	}

	// {status: "ok", value} | {status: "exception", error, info} | {status: "invalid", error}
	template <typename Invoke> val callFromJs(const val &args, Invoke invoke) {
		val value = val::undefined();
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		Autolang::HostCallResult result;
		try {
			result = invoke(
			    args["length"].as<uint32_t>(),
			    [&](Autolang::ANotifier &notifier, uint32_t index,
			        ClassId expected) -> Autolang::AObject * {
				    return Autolang::jsValueToAObject(notifier, args[index], expected);
			    },
			    [&](Autolang::ANotifier &notifier, Autolang::AObject *returned) {
				    if (returned) {
					    value = Autolang::aobjectToJs(notifier, returned);
				    }
			    });
		} catch (const std::exception &e) {
			result.status = Autolang::HostCallResult::Status::INVALID;
			result.error = e.what();
		}
		std::cerr.rdbuf(old);
		val out = val::object();
		if (result) {
			out.set("status", std::string("ok"));
			out.set("value", value);
			return out;
		}
		const bool threw =
		    result.status == Autolang::HostCallResult::Status::EXCEPTION;
		out.set("status", std::string(threw ? "exception" : "invalid"));
		out.set("error", result.error);
		if (result.info) {
			out.set("info", exceptionToJs(*result.info));
		}
		return out;
	}

	val callFunction(std::string name, val args) {
		return callFromJs(args, [&](uint32_t count, const Autolang::HostArgument &argument,
		                            const Autolang::HostReturn &onReturn) {
			return compiler.callFunction(name, count, argument, onReturn);
		});
	}

	val callFunctionById(uint32_t functionId, val args) {
		return callFromJs(args, [&](uint32_t count, const Autolang::HostArgument &argument,
		                            const Autolang::HostReturn &onReturn) {
			return compiler.callFunctionById(functionId, count, argument, onReturn);
		});
	}

	val callHeldFunction(double handle, val args) {
		return callFromJs(args, [&](uint32_t count, const Autolang::HostArgument &argument,
		                            const Autolang::HostReturn &onReturn) {
			return compiler.callHeldFunction(
			    static_cast<Autolang::HostFunctionHandle>(handle), count, argument,
			    onReturn);
		});
	}

	void setExecutionTimeoutMs(uint32_t ms) {
		compiler.setExecutionTimeoutMs(ms);
	}

	uint32_t getExecutionTimeoutMs() {
		return compiler.getExecutionTimeoutMs();
	}

	// ---- Domain whitelist builder (avoids emscripten::val as parameter) ----
	void clearDomainRules() {
#ifndef NO_INCLUDE_LIBS_HTTP
		pendingDomainRules.clear();
#endif
	}
	void addDomainRule(int type, const std::string &value) {
#ifndef NO_INCLUDE_LIBS_HTTP
		pendingDomainRules.push_back(
		    {type == 0 ? Autolang::AllowRuleType::PLAIN_PREFIX
		               : Autolang::AllowRuleType::REGEX,
		     value});
#endif
	}
	void applyDomainRules() {
#ifndef NO_INCLUDE_LIBS_HTTP
		compiler.setAllowedDomainsRules(pendingDomainRules);
		pendingDomainRules.clear();
#endif
	}

	void setAllowFileRead(bool allow) {
#ifndef NO_INCLUDE_LIBS_FILE
		compiler.setAllowFileRead(allow);
#endif
	}

	void setAllowFileWrite(bool allow) {
#ifndef NO_INCLUDE_LIBS_FILE
		compiler.setAllowFileWrite(allow);
#endif
	}

	void setAllowFileDelete(bool allow) {
#ifndef NO_INCLUDE_LIBS_FILE
		compiler.setAllowFileDelete(allow);
#endif
	}

	// ---- File path whitelist builder (avoids emscripten::val as parameter)
	// ----
	void clearPathRules() {
#ifndef NO_INCLUDE_LIBS_FILE
		pendingPathRules.clear();
#endif
	}
	void addPathRule(int type, const std::string &value) {
#ifndef NO_INCLUDE_LIBS_FILE
		pendingPathRules.push_back({type == 0
		                                ? Autolang::AllowRuleType::PLAIN_PREFIX
		                                : Autolang::AllowRuleType::REGEX,
		                            value});
#endif
	}
	void applyPathRules() {
#ifndef NO_INCLUDE_LIBS_FILE
		compiler.setAllowedFilePathsRules(pendingPathRules);
		pendingPathRules.clear();
#endif
	}

	void setFileBasePath(const std::string &path) {
#ifndef NO_INCLUDE_LIBS_FILE
		compiler.setFileBasePath(path);
#endif
	}

	void setMainSourceConfig(bool allowLateinitKeyword,
	                         bool allowNonNullAssertion) {
		mainSourceConfig.allowLateinitKeyword = allowLateinitKeyword;
		mainSourceConfig.allowNonNullAssertion = allowNonNullAssertion;
	}

	bool compileAndRun(std::string path, std::string data) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			bool result = compiler.compileAndRun(
			    path.c_str(), data.c_str(), mainSourceConfig);
			std::cerr.rdbuf(old);
			return result && !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &e) {
			std::cerr << e.what() << "\n";
		}
		std::cerr.rdbuf(old);
		return false;
	}

	void loadBuiltInFunctions() {
		if (!compiler.loadedBuiltIn) {
			compiler.loadBuiltInFunctions();
		}
	}

	bool compile(std::string path, std::string data) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			bool result =
			    compiler.compile(path.c_str(), data.c_str(), mainSourceConfig);
			std::cerr.rdbuf(old);
			return result;
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return false;
		}
	}

	void refresh() { compiler.refresh(); }

	bool run() {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			compiler.run();
			std::cerr.rdbuf(old);
			return !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return false;
		}
	}

	std::string getOutput() {
		// std::string s = buffer.str();
		// if (!s.empty() && s.back() != '\n') {
		// 	s += '\n';
		// }
		return buffer.str();
	}

	void setOutput(std::string output) {
		buffer.str(output);
		buffer.clear();
	}

	void clearOutput() {
		buffer.str("");
		buffer.clear();
	}

	bool hasCompilerError() { return compiler.hasError(); }

	bool hasException() {
		if (compiler.hasException()) {
			return true;
		}
		if (compiler.vm.callFrames.getSize() == 0) {
			if (compiler.vm.callFrames.objects[0].exception) {
				return true;
			}
			return false;
		}
		return false;
	}

	val getException() {
		const auto &ex = compiler.getExceptionInfo();
		if (ex.has_value()) {
			return exceptionToJs(*ex);
		}
		if (compiler.hasException()) {
			val obj = val::object();
			obj.set("message", std::string(compiler.exceptionMessage));
			return obj;
		}
		if (compiler.vm.callFrames.getSize() == 0) {
			if (compiler.vm.callFrames.objects[0].exception) {
				val obj = val::object();
				auto exception = compiler.exceptionMessage;
				obj.set("message", std::string(exception ? exception : ""));
				return obj;
			}
			return val::null();
		}
		return val::null();
	}

	std::string getDiagnosticsJson() {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &d : compiler.parserContext.diagnostics) {
			arr.push_back(diagnosticToJson(d));
		}
		return arr.dump();
	}

	void clearDiagnostics() {
		compiler.parserContext.diagnostics.clear();
	}

	std::string checkPartialScriptJson(std::string path, std::string code) {
		std::string virtualPath = path.empty() ? "input.al" : path;
		auto res = compiler.checkPartialScript(code, virtualPath);
		nlohmann::json j;
		j["state"] = res.state;
		j["reason"] = res.reason;
		j["ok"] = res.ok;
		nlohmann::json diags = nlohmann::json::array();
		for (const auto &d : res.diagnostics) {
			nlohmann::json item = diagnosticToJson(d);
			item["provisional"] = d.provisional;
			diags.push_back(std::move(item));
		}
		j["diagnostics"] = std::move(diags);
		nlohmann::json open = nlohmann::json::array();
		for (const auto &b : res.openBlocks) {
			open.push_back({{"line", b.line}, {"col", b.col}});
		}
		j["openBlocks"] = std::move(open);
		nlohmann::json closed = nlohmann::json::array();
		for (const auto &b : res.closedBlocks) {
			closed.push_back({{"line", b.line}, {"endLine", b.endLine}});
		}
		j["closedBlocks"] = std::move(closed);
		return j.dump();
	}

	std::string checkScriptJson(std::string path, std::string code) {
		std::string virtualPath = path.empty() ? "input.al" : path;
		auto res = compiler.checkScript(code, virtualPath);
		nlohmann::json j;
		j["ok"] = res.ok;
		nlohmann::json diags = nlohmann::json::array();
		for (const auto &d : res.diagnostics) {
			diags.push_back(diagnosticToJson(d));
		}
		j["diagnostics"] = diags;
		return j.dump();
	}

	std::string getScriptSymbolsJson(std::string path, std::string code) {
		std::string virtualPath = path.empty() ? "input.al" : path;
		auto syms = compiler.getScriptSymbols(code, virtualPath);
		if (!syms.has_value()) {
			return "null";
		}
		nlohmann::json j;
		nlohmann::json classes = nlohmann::json::array();
		for (const auto &c : syms->classes) {
			classes.push_back(classMetaToJson(c));
		}
		nlohmann::json funcs = nlohmann::json::array();
		for (const auto &f : syms->functions) {
			funcs.push_back(functionMetaToJson(f));
		}
		nlohmann::json globals = nlohmann::json::array();
		for (const auto &g : syms->globals) {
			globals.push_back(varMetaToJson(g));
		}
		j["classes"] = classes;
		j["functions"] = funcs;
		j["globals"] = globals;
		return j.dump();
	}

	std::string typeOfJson(std::string code, uint32_t line, uint32_t col) {
		auto t = compiler.typeOf(code, line, col);
		if (!t.has_value()) {
			return "null";
		}
		return typeMetaToJson(*t).dump();
	}

	std::string scopeAtJson(std::string code, uint32_t line, uint32_t col) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &v : compiler.scopeAt(code, line, col)) {
			arr.push_back(varMetaToJson(v));
		}
		return arr.dump();
	}

	std::string getLibrariesJson() {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &lib : compiler.getLibraries()) {
			nlohmann::json j;
			j["name"] = lib.name;
			j["autoImport"] = lib.autoImport;
			j["loaded"] = lib.loaded;
			arr.push_back(j);
		}
		return arr.dump();
	}

	std::string getClassesJson() {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &c : compiler.getClasses()) {
			arr.push_back(classMetaToJson(c));
		}
		return arr.dump();
	}

	std::string getFunctionsJson() {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &f : compiler.getFunctions()) {
			arr.push_back(functionMetaToJson(f));
		}
		return arr.dump();
	}

	void throwException(std::string message) {
		if (compiler.vm.callFrames.getSize() == 0) {
			return;
		}
		compiler.vm.notifier->throwException(message);
	}

	bool isAvailableType(std::string name) {
		return compiler.isAvailableType(name);
	}

	bool isAvailableFunction(std::string name) {
		return compiler.isAvailableFunction(name);
	}

	bool isAvailableClass(std::string name) {
		return compiler.isAvailableClass(name);
	}

	bool isAvailableGlobalVariable(std::string name) {
		return compiler.isAvailableGlobalVariable(name);
	}

	// ---- Language Intelligence & Analysis Session (0.0.37) ----
	std::string analyzeJson(std::string path, std::string code) {
		auto snap = compiler.analyze(path, code);
		if (!snap) return "null";
		return Autolang::LIJson::analysisSummaryToJson(*snap).dump();
	}

	std::string analyzeProjectJson(std::string entryPath, std::string filesJson) {
		std::map<std::string, std::string> files;
		try {
			auto j = nlohmann::json::parse(filesJson);
			if (j.is_object()) {
				for (auto it = j.begin(); it != j.end(); ++it) {
					if (it.value().is_string()) {
						files[it.key()] = it.value().get<std::string>();
					}
				}
			}
		} catch (...) {}
		auto snap = compiler.analyzeProject(entryPath, files);
		if (!snap) return "null";
		return Autolang::LIJson::analysisSummaryToJson(*snap).dump();
	}

	void disposeAnalysis() {
		compiler.disposeAnalysis(0);
	}

	std::string getTypeAtPositionJson(std::string file, uint32_t line, uint32_t col) {
		auto t = compiler.getTypeAtPosition(file, line, col);
		if (!t.has_value()) return "null";
		return Autolang::LIJson::typeMetaToJson(*t).dump();
	}

	std::string getDefinitionAtPositionJson(std::string file, uint32_t line, uint32_t col) {
		auto d = compiler.getDefinitionAtPosition(file, line, col);
		if (!d.has_value()) return "null";
		return Autolang::LIJson::symbolLocationToJson(*d).dump();
	}

	std::string findReferencesJson(std::string file, uint32_t line, uint32_t col, bool includeDeclaration) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &ref : compiler.findReferences(file, line, col, includeDeclaration)) {
			arr.push_back(Autolang::LIJson::referenceToJson(ref));
		}
		return arr.dump();
	}

	std::string prepareRenameJson(std::string file, uint32_t line, uint32_t col) {
		return Autolang::LIJson::prepareRenameToJson(compiler.prepareRename(file, line, col)).dump();
	}

	std::string getRenameEditsJson(std::string file, uint32_t line, uint32_t col, std::string newName) {
		return Autolang::LIJson::renameResultToJson(compiler.getRenameEdits(file, line, col, newName)).dump();
	}

	std::string getCompletionsJson(std::string file, uint32_t line, uint32_t col) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &ci : compiler.getCompletions(file, line, col)) {
			arr.push_back(Autolang::LIJson::completionItemToJson(ci));
		}
		return arr.dump();
	}

	std::string getSignatureHelpJson(std::string file, uint32_t line, uint32_t col) {
		return Autolang::LIJson::signatureHelpToJson(compiler.getSignatureHelp(file, line, col)).dump();
	}

	std::string getExecutionReportJson() {
		return compiler.getExecutionReportJson();
	}

	void setCollectDetailedMetrics(bool enable) {
		compiler.setCollectDetailedMetrics(enable);
	}

	bool getCollectDetailedMetrics() {
		return compiler.getCollectDetailedMetrics();
	}

	void setMaxNativeCalls(double limit) {
		if (limit < 0) {
			compiler.setMaxNativeCalls(std::nullopt);
		} else {
			compiler.setMaxNativeCalls(static_cast<uint64_t>(limit));
		}
	}

	void clearMaxNativeCalls() {
		compiler.setMaxNativeCalls(std::nullopt);
	}

	void setNativeFunctionLimit(std::string name, double limit) {
		if (limit >= 0) {
			compiler.setNativeFunctionLimit(name, static_cast<uint64_t>(limit));
		}
	}

	void clearNativeCallLimits() {
		compiler.clearNativeCallLimits();
	}

	std::string setNativeCallLimitsJson(std::string limitsJson) {
		try {
			auto j = limitsJson.empty() ? nlohmann::json::object() : nlohmann::json::parse(limitsJson);
			compiler.setNativeCallLimits(Autolang::RIJson::parseNativeCallLimitConfig(j));
			return "";
		} catch (const std::exception &e) {
			return e.what();
		}
	}

	// Note: In single-threaded JS/WASM event loops, requestCancel() only takes
	// effect at safe points (Asyncify/Promise boundaries or Web Worker + shared memory).
	void requestCancel() {
		compiler.requestCancel();
	}

	void resetCancel() {
		compiler.resetCancel();
	}

	bool isCancelled() {
		return compiler.isCancelled();
	}

	std::string exportApiSchemaJson(std::string optionsJson) {
		try {
			auto j = optionsJson.empty() ? nlohmann::json::object() : nlohmann::json::parse(optionsJson);
			auto opts = Autolang::ApiSchemaExporter::parseOptionsJson(j);
			return compiler.exportApiSchema(opts);
		} catch (const std::exception &e) {
			return nlohmann::json{{"error", e.what()}}.dump();
		}
	}

	std::string exportApiMarkdown(std::string optionsJson) {
		try {
			auto j = optionsJson.empty() ? nlohmann::json::object() : nlohmann::json::parse(optionsJson);
			auto opts = Autolang::ApiSchemaExporter::parseOptionsJson(j);
			return compiler.exportApiMarkdown(opts);
		} catch (...) {
			return "";
		}
	}

	std::string exportCompactSchema(std::string optionsJson) {
		try {
			auto j = optionsJson.empty() ? nlohmann::json::object() : nlohmann::json::parse(optionsJson);
			auto opts = Autolang::ApiSchemaExporter::parseOptionsJson(j);
			return compiler.exportCompactSchema(opts);
		} catch (...) {
			return "";
		}
	}

	std::string getStructuredDiagnosticsJson() {
		return compiler.getStructuredDiagnosticsJson();
	}

	// ---- AI DX: Execution Trace, Metadata, Capabilities, Analysis, Mocks & Dry Run ----
	void setTraceConfigJson(std::string configJson) {
		compiler.setTraceConfigJson(configJson);
	}

	std::string getExecutionTraceJson() {
		return compiler.getExecutionTraceJson();
	}

	void clearExecutionTrace() {
		compiler.clearExecutionTrace();
	}

	std::string registerNativeMetadataJson(std::string metadataJson) {
		try {
			compiler.registerNativeMetadataJson(metadataJson);
			return "";
		} catch (const std::exception &e) {
			return e.what();
		}
	}

	void clearNativeMetadata() {
		compiler.clearNativeMetadata();
	}

	std::string setCapabilityPolicyJson(std::string policyJson) {
		try {
			compiler.setCapabilityPolicyJson(policyJson);
			return "";
		} catch (const std::exception &e) {
			return e.what();
		}
	}

	void allowCapability(std::string capability) {
		compiler.allowCapability(capability);
	}

	void clearCapabilityPolicy() {
		compiler.clearCapabilityPolicy();
	}

	std::string getDependenciesJson(double analysisId) {
		return compiler.getDependenciesJson(static_cast<uint64_t>(analysisId));
	}

	std::string analyzeDependenciesJson(std::string path, std::string code) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		std::string out = compiler.analyzeDependenciesJson(path, code);
		std::cerr.rdbuf(old);
		return out;
	}

	std::string getRequiredCapabilitiesJson(double analysisId) {
		return compiler.getRequiredCapabilitiesJson(static_cast<uint64_t>(analysisId));
	}

	std::string getSideEffectsJson(double analysisId) {
		return compiler.getSideEffectsJson(static_cast<uint64_t>(analysisId));
	}

	void disposeAnalysisById(double analysisId) {
		compiler.disposeAnalysis(static_cast<uint64_t>(analysisId));
	}

	std::string setNativeMockJson(std::string name, std::string valueJson) {
		try {
			compiler.setNativeMockJson(name, valueJson);
			return "";
		} catch (const std::exception &e) {
			return e.what();
		}
	}

	void clearNativeMocks() {
		compiler.clearNativeMocks();
	}

	std::string dryRunJson(std::string path, std::string code, std::string optionsJson) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			std::string out = compiler.dryRunJson(path, code, optionsJson);
			std::cerr.rdbuf(old);
			return out;
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return nlohmann::json{{"success", false}, {"mode", "dry_run"}, {"simulated", true}, {"error", e.what()}}.dump();
		}
	}

	// ---- Developer Tooling: Formatter, Linter & Code Actions ----
	static Autolang::Tooling::FormatOptions parseFormatOpts(const std::string &optionsJson) {
		Autolang::Tooling::FormatOptions opts;
		if (optionsJson.empty()) return opts;
		try {
			auto j = nlohmann::json::parse(optionsJson);
			if (j.is_object()) {
				if (j.contains("indentSize") && j["indentSize"].is_number_unsigned()) opts.indentSize = j["indentSize"].get<uint32_t>();
				if (j.contains("useTabs") && j["useTabs"].is_boolean()) opts.useTabs = j["useTabs"].get<bool>();
				if (j.contains("lineWidth") && j["lineWidth"].is_number_unsigned()) opts.lineWidth = j["lineWidth"].get<uint32_t>();
				if (j.contains("newline") && j["newline"].is_string()) opts.newline = j["newline"].get<std::string>();
				if (j.contains("finalNewline") && j["finalNewline"].is_boolean()) opts.finalNewline = j["finalNewline"].get<bool>();
			}
		} catch (...) {}
		return opts;
	}

	std::string formatCode(std::string source, std::string optionsJson) {
		return Autolang::Tooling::formatSource(source, parseFormatOpts(optionsJson)).formatted;
	}

	std::string formatCodeRange(std::string source, uint32_t startLine, uint32_t endLine, std::string optionsJson) {
		return Autolang::Tooling::formatRange(source, startLine, endLine, parseFormatOpts(optionsJson)).formatted;
	}

	std::string lintJson(std::string path, std::string source) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			std::string out = Autolang::Tooling::lintSourceJson(compiler, path, source);
			std::cerr.rdbuf(old);
			return out;
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return "[]";
		} catch (...) {
			std::cerr.rdbuf(old);
			return "[]";
		}
	}

	std::string lintAnalysisJson(double analysisId) {
		try {
			return Autolang::Tooling::lintAnalysisJson(compiler, static_cast<uint64_t>(analysisId));
		} catch (...) {
			return "[]";
		}
	}

	std::string getCodeActionsJson(std::string path, std::string source, uint32_t startLine, uint32_t endLine) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			std::string out = Autolang::Tooling::getCodeActionsJson(compiler, path, source, startLine, endLine);
			std::cerr.rdbuf(old);
			return out;
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return "[]";
		} catch (...) {
			std::cerr.rdbuf(old);
			return "[]";
		}
	}

	std::string getCodeActionsAnalysisJson(double analysisId, uint32_t startLine, uint32_t endLine) {
		try {
			return Autolang::Tooling::getCodeActionsAnalysisJson(
			    compiler, static_cast<uint64_t>(analysisId), startLine, endLine);
		} catch (...) {
			return "[]";
		}
	}

	// ---- Compiled Program Reuse, Typed Input/Output & Function Handles ----
	std::map<uint32_t, std::shared_ptr<Autolang::ProgramHandle>> programs;
	std::map<uint32_t, std::shared_ptr<Autolang::ProgramFunctionHandle>> programFunctions;
	uint32_t nextProgHandle = 1;
	uint32_t nextProgFnHandle = 1;

	static std::string makeProgramErrorJson(const char *code, const std::string &msg) {
		return nlohmann::json{
		    {"success", false},
		    {"valueKind", "void"},
		    {"value", nullptr},
		    {"output", ""},
		    {"diagnostics", nlohmann::json::array()},
		    {"executionTrace", nlohmann::json::object()},
		    {"errorCode", code},
		    {"errorMessage", msg},
		    {"report", {{"success", false}, {"terminationReason", "internal_error"}, {"errorCode", code}, {"errorMessage", msg}}},
		}.dump();
	}

	std::string compileProgramJson(std::string path, std::string source, std::string optionsJson) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			Autolang::ProgramCompileOptions opts;
			if (!optionsJson.empty()) {
				opts = Autolang::ProgramJson::parseCompileOptions(nlohmann::json::parse(optionsJson));
			}
			auto prog = compiler.compileProgram(source, opts, path.empty() ? "main.atl" : path);
			std::cerr.rdbuf(old);
			if (!prog) {
				return nlohmann::json{
				    {"ok", false},
				    {"handle", 0},
				    {"diagnostics", nlohmann::json::parse(compiler.getStructuredDiagnosticsJson())},
				}.dump();
			}
			uint32_t handle = nextProgHandle++;
			auto intro = Autolang::ProgramJson::introspectionToJson(prog->introspect());
			programs[handle] = std::move(prog);
			return nlohmann::json{
			    {"ok", true},
			    {"handle", handle},
			    {"introspection", std::move(intro)},
			}.dump();
		} catch (const std::exception &e) {
			std::cerr.rdbuf(old);
			return nlohmann::json{
			    {"ok", false},
			    {"handle", 0},
			    {"error", e.what()},
			    {"diagnostics", nlohmann::json::array()},
			}.dump();
		}
	}

	void disposeProgram(uint32_t handle) {
		auto it = programs.find(handle);
		if (it != programs.end()) {
			if (it->second) it->second->dispose();
			programs.erase(it);
		}
	}

	bool isProgramValid(uint32_t handle) {
		auto it = programs.find(handle);
		return it != programs.end() && it->second && it->second->isValid();
	}

	std::string runProgramJson(uint32_t handle, std::string inputsJson, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return makeProgramErrorJson("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			auto inputs = inputsJson.empty()
			                  ? std::map<std::string, Autolang::RuntimeValue>{}
			                  : Autolang::ProgramJson::parseInputsMap(nlohmann::json::parse(inputsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			auto res = it->second->run(inputs, opts);
			return Autolang::ProgramJson::executionResultToJson(res).dump();
		} catch (const std::exception &e) {
			return makeProgramErrorJson("AL_INTERNAL_ERROR", e.what());
		}
	}

	std::string callProgramJson(uint32_t handle, std::string funcName, std::string argsJson, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return makeProgramErrorJson("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			auto args = argsJson.empty()
			                ? std::vector<Autolang::RuntimeValue>{}
			                : Autolang::ProgramJson::parseArgsArray(nlohmann::json::parse(argsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			auto res = it->second->call(funcName, args, opts);
			return Autolang::ProgramJson::executionResultToJson(res).dump();
		} catch (const std::exception &e) {
			return makeProgramErrorJson("AL_INTERNAL_ERROR", e.what());
		}
	}

	std::string callProgramNamedJson(uint32_t handle, std::string funcName, std::string namedArgsJson, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return makeProgramErrorJson("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			auto named = namedArgsJson.empty()
			                 ? std::map<std::string, Autolang::RuntimeValue>{}
			                 : Autolang::ProgramJson::parseInputsMap(nlohmann::json::parse(namedArgsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			auto res = it->second->callNamed(funcName, named, opts);
			return Autolang::ProgramJson::executionResultToJson(res).dump();
		} catch (const std::exception &e) {
			return makeProgramErrorJson("AL_INTERNAL_ERROR", e.what());
		}
	}

	std::string dryRunProgramJson(uint32_t handle, std::string inputsJson, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return nlohmann::json{{"success", false}, {"mode", "dry_run"}, {"simulated", true}, {"errorCode", "AL_PROGRAM_DISPOSED"}, {"errorMessage", "Compiled program has been disposed"}}.dump();
		}
		try {
			auto inputs = inputsJson.empty()
			                  ? std::map<std::string, Autolang::RuntimeValue>{}
			                  : Autolang::ProgramJson::parseInputsMap(nlohmann::json::parse(inputsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramDryRunOptions{}
			                : Autolang::ProgramJson::parseDryRunOptions(nlohmann::json::parse(optionsJson));
			auto dr = it->second->dryRun(inputs, opts);
			return Autolang::ProgramJson::dryRunResultToJson(dr).dump();
		} catch (const std::exception &e) {
			return nlohmann::json{{"success", false}, {"mode", "dry_run"}, {"simulated", true}, {"errorCode", "AL_INTERNAL_ERROR"}, {"errorMessage", e.what()}}.dump();
		}
	}

	std::string introspectProgramJson(uint32_t handle) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) return "null";
		return Autolang::ProgramJson::introspectionToJson(it->second->introspect()).dump();
	}

	std::string getProgramCountersJson(uint32_t handle) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) return "{}";
		return Autolang::ProgramJson::countersToJson(it->second->getCounters()).dump();
	}

	std::string getProgramFunctionJson(uint32_t progHandle, std::string funcName, int32_t argCount) {
		auto it = programs.find(progHandle);
		if (it == programs.end() || !it->second) return "null";
		std::optional<uint32_t> ac = (argCount >= 0) ? std::optional<uint32_t>(static_cast<uint32_t>(argCount)) : std::nullopt;
		auto fn = it->second->getFunction(funcName, ac);
		if (!fn) return "null";
		uint32_t fh = nextProgFnHandle++;
		auto info = Autolang::ProgramJson::functionInfoToJson(fn->getInfo());
		programFunctions[fh] = std::move(fn);
		return nlohmann::json{{"handle", fh}, {"info", std::move(info)}}.dump();
	}

	void disposeProgramFunction(uint32_t fnHandle) {
		auto it = programFunctions.find(fnHandle);
		if (it != programFunctions.end()) {
			if (it->second) it->second->dispose();
			programFunctions.erase(it);
		}
	}

	bool isProgramFunctionValid(uint32_t fnHandle) {
		auto it = programFunctions.find(fnHandle);
		return it != programFunctions.end() && it->second && it->second->isValid();
	}

	std::string callProgramFunctionJson(uint32_t fnHandle, std::string argsJson, std::string optionsJson) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return makeProgramErrorJson("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			auto args = argsJson.empty()
			                ? std::vector<Autolang::RuntimeValue>{}
			                : Autolang::ProgramJson::parseArgsArray(nlohmann::json::parse(argsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			auto res = it->second->call(args, opts);
			return Autolang::ProgramJson::executionResultToJson(res).dump();
		} catch (const std::exception &e) {
			return makeProgramErrorJson("AL_INTERNAL_ERROR", e.what());
		}
	}

	std::string callProgramFunctionNamedJson(uint32_t fnHandle, std::string namedArgsJson, std::string optionsJson) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return makeProgramErrorJson("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			auto named = namedArgsJson.empty()
			                 ? std::map<std::string, Autolang::RuntimeValue>{}
			                 : Autolang::ProgramJson::parseInputsMap(nlohmann::json::parse(namedArgsJson));
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			auto res = it->second->callNamed(named, opts);
			return Autolang::ProgramJson::executionResultToJson(res).dump();
		} catch (const std::exception &e) {
			return makeProgramErrorJson("AL_INTERNAL_ERROR", e.what());
		}
	}

	// ---- Fast Value-Only & Batch Binary Transport (Protocol v1) ----
	// Header layout (16 bytes, little-endian):
	//   [0]    uint8_t  tag (0=void,1=null,2=int64,3=float64,4=bool,5=char,6=string,7=complexJson,8=error)
	//   [1]    uint8_t  version (1)
	//   [4..7] uint32_t payloadLen (for tags 6,7,8 or batch buffer)
	//   [8..15] scalar payload (int64 / double / uint8 bool / uint32 char)
	alignas(8) uint8_t fastHeader[16]{};
	std::vector<uint8_t> fastArgBuf;
	std::vector<uint8_t> fastResBuf;
	static constexpr size_t kFastBufMaxRetained = 4 * 1024 * 1024;
	static constexpr size_t kFastBufDefaultCap = 64 * 1024;

	static void trimFastBuf(std::vector<uint8_t> &buf) {
		if (buf.capacity() > kFastBufMaxRetained) {
			buf.clear();
			buf.shrink_to_fit();
			buf.reserve(kFastBufDefaultCap);
		}
	}

	static void appendU8(std::vector<uint8_t> &b, uint8_t v) { b.push_back(v); }
	static void appendU32(std::vector<uint8_t> &b, uint32_t v) {
		size_t pos = b.size();
		b.resize(pos + 4);
		std::memcpy(b.data() + pos, &v, 4);
	}
	static void appendI64(std::vector<uint8_t> &b, int64_t v) {
		size_t pos = b.size();
		b.resize(pos + 8);
		std::memcpy(b.data() + pos, &v, 8);
	}
	static void appendF64(std::vector<uint8_t> &b, double v) {
		size_t pos = b.size();
		b.resize(pos + 8);
		std::memcpy(b.data() + pos, &v, 8);
	}
	static void appendBytes(std::vector<uint8_t> &b, const void *ptr, size_t len) {
		if (len == 0) return;
		size_t pos = b.size();
		b.resize(pos + len);
		std::memcpy(b.data() + pos, ptr, len);
	}

	static bool readU8(const uint8_t *buf, size_t len, size_t &off, uint8_t &out) {
		if (off + 1 > len) return false;
		out = buf[off++];
		return true;
	}
	static bool readU32(const uint8_t *buf, size_t len, size_t &off, uint32_t &out) {
		if (off + 4 > len) return false;
		std::memcpy(&out, buf + off, 4);
		off += 4;
		return true;
	}
	static bool readI64(const uint8_t *buf, size_t len, size_t &off, int64_t &out) {
		if (off + 8 > len) return false;
		std::memcpy(&out, buf + off, 8);
		off += 8;
		return true;
	}
	static bool readF64(const uint8_t *buf, size_t len, size_t &off, double &out) {
		if (off + 8 > len) return false;
		std::memcpy(&out, buf + off, 8);
		off += 8;
		return true;
	}
	static bool readStr(const uint8_t *buf, size_t len, size_t &off, std::string &out) {
		uint32_t slen = 0;
		if (!readU32(buf, len, off, slen)) return false;
		if (slen > len - off) return false;
		out.assign(reinterpret_cast<const char *>(buf + off), slen);
		off += slen;
		return true;
	}

	static bool readBinValue(const uint8_t *buf, size_t len, size_t &off, Autolang::RuntimeValue &out) {
		uint8_t tag = 0;
		if (!readU8(buf, len, off, tag)) return false;
		switch (tag) {
			case 0: out = Autolang::RuntimeValue::makeVoid(); return true;
			case 1: out = Autolang::RuntimeValue::makeNull(); return true;
			case 2: {
				int64_t v = 0;
				if (!readI64(buf, len, off, v)) return false;
				out = Autolang::RuntimeValue::makeInt(v);
				return true;
			}
			case 3: {
				double v = 0.0;
				if (!readF64(buf, len, off, v)) return false;
				out = Autolang::RuntimeValue::makeFloat(v);
				return true;
			}
			case 4: {
				uint8_t v = 0;
				if (!readU8(buf, len, off, v)) return false;
				out = Autolang::RuntimeValue::makeBool(v != 0);
				return true;
			}
			case 5: {
				uint32_t v = 0;
				if (!readU32(buf, len, off, v)) return false;
				out = Autolang::RuntimeValue::makeChar(static_cast<char32_t>(v));
				return true;
			}
			case 6: {
				std::string s;
				if (!readStr(buf, len, off, s)) return false;
				out = Autolang::RuntimeValue::makeString(std::move(s));
				return true;
			}
			case 7: {
				std::string s;
				if (!readStr(buf, len, off, s)) return false;
				out = Autolang::RuntimeValueConv::jsonToRuntimeValue(nlohmann::json::parse(s));
				return true;
			}
			default:
				return false;
		}
	}

	static void appendBinValue(std::vector<uint8_t> &b, const Autolang::RuntimeValue &v) {
		switch (v.kind) {
			case Autolang::RuntimeValueKind::Void:
				appendU8(b, 0);
				return;
			case Autolang::RuntimeValueKind::Null:
				appendU8(b, 1);
				return;
			case Autolang::RuntimeValueKind::Int:
				appendU8(b, 2);
				appendI64(b, v.intVal);
				return;
			case Autolang::RuntimeValueKind::Float:
				appendU8(b, 3);
				appendF64(b, v.floatVal);
				return;
			case Autolang::RuntimeValueKind::Bool:
				appendU8(b, 4);
				appendU8(b, v.boolVal ? 1 : 0);
				return;
			case Autolang::RuntimeValueKind::Char:
				appendU8(b, 5);
				appendU32(b, static_cast<uint32_t>(v.charVal));
				return;
			case Autolang::RuntimeValueKind::String:
			case Autolang::RuntimeValueKind::Enum:
				appendU8(b, 6);
				appendU32(b, static_cast<uint32_t>(v.stringVal.size()));
				appendBytes(b, v.stringVal.data(), v.stringVal.size());
				return;
			default: {
				std::string dumped = Autolang::RuntimeValueConv::runtimeValueToPlainJson(v).dump();
				appendU8(b, 7);
				appendU32(b, static_cast<uint32_t>(dumped.size()));
				appendBytes(b, dumped.data(), dumped.size());
				return;
			}
		}
	}

	uint32_t writeFastError(const std::string &code, const std::string &msg) {
		fastResBuf.clear();
		appendU32(fastResBuf, static_cast<uint32_t>(code.size()));
		appendU32(fastResBuf, static_cast<uint32_t>(msg.size()));
		appendBytes(fastResBuf, code.data(), code.size());
		appendBytes(fastResBuf, msg.data(), msg.size());
		fastHeader[0] = 8; // Error
		fastHeader[1] = 1; // version
		uint32_t totalLen = static_cast<uint32_t>(fastResBuf.size());
		std::memcpy(fastHeader + 4, &totalLen, 4);
		return 8;
	}

	uint32_t writeFastResult(const Autolang::ProgramValueResult &res) {
		if (!res.success) {
			return writeFastError(res.errorCode, res.errorMessage);
		}
		fastHeader[1] = 1;
		uint32_t zeroLen = 0;
		const auto &v = res.value;
		switch (v.kind) {
			case Autolang::RuntimeValueKind::Void:
				fastHeader[0] = 0;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				return 0;
			case Autolang::RuntimeValueKind::Null:
				fastHeader[0] = 1;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				return 1;
			case Autolang::RuntimeValueKind::Int:
				fastHeader[0] = 2;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				std::memcpy(fastHeader + 8, &v.intVal, 8);
				return 2;
			case Autolang::RuntimeValueKind::Float:
				fastHeader[0] = 3;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				std::memcpy(fastHeader + 8, &v.floatVal, 8);
				return 3;
			case Autolang::RuntimeValueKind::Bool:
				fastHeader[0] = 4;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				fastHeader[8] = v.boolVal ? 1 : 0;
				return 4;
			case Autolang::RuntimeValueKind::Char: {
				fastHeader[0] = 5;
				std::memcpy(fastHeader + 4, &zeroLen, 4);
				uint32_t ch = static_cast<uint32_t>(v.charVal);
				std::memcpy(fastHeader + 8, &ch, 4);
				return 5;
			}
			case Autolang::RuntimeValueKind::String:
			case Autolang::RuntimeValueKind::Enum: {
				fastResBuf.assign(v.stringVal.begin(), v.stringVal.end());
				uint32_t slen = static_cast<uint32_t>(fastResBuf.size());
				fastHeader[0] = 6;
				std::memcpy(fastHeader + 4, &slen, 4);
				return 6;
			}
			default: {
				std::string dumped = Autolang::RuntimeValueConv::runtimeValueToPlainJson(v).dump();
				fastResBuf.assign(dumped.begin(), dumped.end());
				uint32_t dlen = static_cast<uint32_t>(fastResBuf.size());
				fastHeader[0] = 7;
				std::memcpy(fastHeader + 4, &dlen, 4);
				return 7;
			}
		}
	}

	uint32_t writeFastBatchResult(const Autolang::BatchExecutionResult &b) {
		fastResBuf.clear();
		std::string summaryStr = Autolang::ProgramJson::batchSummaryToJson(b.summary).dump();
		fastResBuf.reserve(summaryStr.size() + b.results.size() * 12 + 16);
		appendU32(fastResBuf, 1); // protocol version
		appendU32(fastResBuf, static_cast<uint32_t>(summaryStr.size()));
		appendBytes(fastResBuf, summaryStr.data(), summaryStr.size());
		appendU32(fastResBuf, static_cast<uint32_t>(b.results.size()));
		for (const auto &it : b.results) {
			if (it.success) {
				appendU8(fastResBuf, 0);
				appendBinValue(fastResBuf, it.value);
			} else if (it.cancelled) {
				appendU8(fastResBuf, 3);
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorCode.size()));
				appendBytes(fastResBuf, it.errorCode.data(), it.errorCode.size());
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorMessage.size()));
				appendBytes(fastResBuf, it.errorMessage.data(), it.errorMessage.size());
			} else if (it.skipped) {
				appendU8(fastResBuf, 2);
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorCode.size()));
				appendBytes(fastResBuf, it.errorCode.data(), it.errorCode.size());
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorMessage.size()));
				appendBytes(fastResBuf, it.errorMessage.data(), it.errorMessage.size());
			} else {
				appendU8(fastResBuf, 1);
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorCode.size()));
				appendBytes(fastResBuf, it.errorCode.data(), it.errorCode.size());
				appendU32(fastResBuf, static_cast<uint32_t>(it.errorMessage.size()));
				appendBytes(fastResBuf, it.errorMessage.data(), it.errorMessage.size());
			}
		}
		uint32_t totalLen = static_cast<uint32_t>(fastResBuf.size());
		fastHeader[0] = 9; // Batch result
		fastHeader[1] = 1;
		std::memcpy(fastHeader + 4, &totalLen, 4);
		return totalLen;
	}

	uint32_t writeFastNumericBatchResult(const Autolang::NumericBatchResult &res) {
		fastResBuf.clear();
		std::string summaryStr = Autolang::ProgramJson::batchSummaryToJson(res.summary).dump();
		nlohmann::json errArr = nlohmann::json::array();
		for (const auto &e : res.errors) {
			errArr.push_back({{"i", e.index}, {"c", e.errorCode}, {"m", e.errorMessage}});
		}
		std::string errStr = errArr.dump();
		const uint32_t n = static_cast<uint32_t>(res.statuses.size());
		appendU32(fastResBuf, 1); // version
		appendU32(fastResBuf, n);
		appendU32(fastResBuf, static_cast<uint32_t>(summaryStr.size()));
		appendBytes(fastResBuf, summaryStr.data(), summaryStr.size());
		appendU32(fastResBuf, static_cast<uint32_t>(errStr.size()));
		appendBytes(fastResBuf, errStr.data(), errStr.size());
		if (n > 0) {
			appendBytes(fastResBuf, res.statuses.data(), n);
			appendBytes(fastResBuf, res.valueKinds.data(), n);
			// Align to 8 bytes before f64/i64 payload
			size_t pad = (8 - (fastResBuf.size() % 8)) % 8;
			for (size_t p = 0; p < pad; ++p) fastResBuf.push_back(0);
			appendBytes(fastResBuf, res.f64Values.data(), static_cast<size_t>(n) * sizeof(double));
			appendBytes(fastResBuf, res.i64Values.data(), static_cast<size_t>(n) * sizeof(int64_t));
		}
		uint32_t totalLen = static_cast<uint32_t>(fastResBuf.size());
		fastHeader[0] = 10; // Numeric batch result
		fastHeader[1] = 1;
		std::memcpy(fastHeader + 4, &totalLen, 4);
		return totalLen;
	}

	uint32_t getFastHeaderPtr() {
		return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fastHeader));
	}
	uint32_t getFastResPtr() {
		return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fastResBuf.data()));
	}
	uint32_t allocFastArgBuf(uint32_t size) {
		fastArgBuf.resize(size);
		return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(fastArgBuf.data()));
	}
	void trimFastBuffers() {
		trimFastBuf(fastArgBuf);
		trimFastBuf(fastResBuf);
	}

	uint32_t callProgramFnFast0(uint32_t fnHandle) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			return writeFastResult(it->second->callFast0());
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramFnFastFloat2(uint32_t fnHandle, double a, double b, bool secondIsInt) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			return writeFastResult(it->second->callFastFloat2(a, b, secondIsInt));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramFnFastInt2(uint32_t fnHandle, double a, double b) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			return writeFastResult(it->second->callFastInt2(static_cast<int64_t>(a), static_cast<int64_t>(b)));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t runProgramValueBin(uint32_t handle, uint32_t argLen, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			if (argLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid argument buffer length");
			}
			std::map<std::string, Autolang::RuntimeValue> inputs;
			if (argLen > 0) {
				size_t off = 0;
				uint32_t count = 0;
				if (!readU32(fastArgBuf.data(), argLen, off, count)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary input buffer");
				}
				for (uint32_t i = 0; i < count; ++i) {
					std::string name;
					Autolang::RuntimeValue val;
					if (!readStr(fastArgBuf.data(), argLen, off, name) ||
					    !readBinValue(fastArgBuf.data(), argLen, off, val)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary input entry");
					}
					inputs.emplace(std::move(name), std::move(val));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			return writeFastResult(it->second->runValue(inputs, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramValueBin(uint32_t handle, std::string funcName, uint32_t argLen, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			if (argLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid argument buffer length");
			}
			std::vector<Autolang::RuntimeValue> args;
			if (argLen > 0) {
				size_t off = 0;
				uint32_t count = 0;
				if (!readU32(fastArgBuf.data(), argLen, off, count)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary args buffer");
				}
				args.reserve(count);
				for (uint32_t i = 0; i < count; ++i) {
					Autolang::RuntimeValue val;
					if (!readBinValue(fastArgBuf.data(), argLen, off, val)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary argument");
					}
					args.push_back(std::move(val));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			return writeFastResult(it->second->callValue(funcName, args, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramFnValueBin(uint32_t fnHandle, uint32_t argLen, std::string optionsJson) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			if (argLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid argument buffer length");
			}
			std::vector<Autolang::RuntimeValue> args;
			if (argLen > 0) {
				size_t off = 0;
				uint32_t count = 0;
				if (!readU32(fastArgBuf.data(), argLen, off, count)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary args buffer");
				}
				args.reserve(count);
				for (uint32_t i = 0; i < count; ++i) {
					Autolang::RuntimeValue val;
					if (!readBinValue(fastArgBuf.data(), argLen, off, val)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary argument");
					}
					args.push_back(std::move(val));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::ProgramExecutionOptions{}
			                : Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(optionsJson));
			return writeFastResult(it->second->callValue(args, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t runProgramBatchBin(uint32_t handle, uint32_t batchLen, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			if (batchLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid batch buffer length");
			}
			std::vector<std::map<std::string, Autolang::RuntimeValue>> batch;
			if (batchLen > 0) {
				size_t off = 0;
				uint32_t itemCount = 0;
				if (!readU32(fastArgBuf.data(), batchLen, off, itemCount)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch buffer");
				}
				batch.reserve(itemCount);
				for (uint32_t i = 0; i < itemCount; ++i) {
					uint32_t mapCount = 0;
					if (!readU32(fastArgBuf.data(), batchLen, off, mapCount)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch item");
					}
					std::map<std::string, Autolang::RuntimeValue> m;
					for (uint32_t k = 0; k < mapCount; ++k) {
						std::string name;
						Autolang::RuntimeValue val;
						if (!readStr(fastArgBuf.data(), batchLen, off, name) ||
						    !readBinValue(fastArgBuf.data(), batchLen, off, val)) {
							return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch field");
						}
						m.emplace(std::move(name), std::move(val));
					}
					batch.push_back(std::move(m));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::BatchExecutionOptions{}
			                : Autolang::ProgramJson::parseBatchOptions(nlohmann::json::parse(optionsJson));
			return writeFastBatchResult(it->second->runBatch(batch, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramBatchBin(uint32_t handle, std::string funcName, uint32_t batchLen, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		try {
			if (batchLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid batch buffer length");
			}
			std::vector<std::vector<Autolang::RuntimeValue>> batch;
			if (batchLen > 0) {
				size_t off = 0;
				uint32_t itemCount = 0;
				if (!readU32(fastArgBuf.data(), batchLen, off, itemCount)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch buffer");
				}
				batch.reserve(itemCount);
				for (uint32_t i = 0; i < itemCount; ++i) {
					uint32_t argCount = 0;
					if (!readU32(fastArgBuf.data(), batchLen, off, argCount)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch item");
					}
					std::vector<Autolang::RuntimeValue> row;
					row.reserve(argCount);
					for (uint32_t k = 0; k < argCount; ++k) {
						Autolang::RuntimeValue val;
						if (!readBinValue(fastArgBuf.data(), batchLen, off, val)) {
							return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch arg");
						}
						row.push_back(std::move(val));
					}
					batch.push_back(std::move(row));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::BatchExecutionOptions{}
			                : Autolang::ProgramJson::parseBatchOptions(nlohmann::json::parse(optionsJson));
			return writeFastBatchResult(it->second->callBatch(funcName, batch, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t callProgramFnBatchBin(uint32_t fnHandle, uint32_t batchLen, std::string optionsJson) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		try {
			if (batchLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid batch buffer length");
			}
			std::vector<std::vector<Autolang::RuntimeValue>> batch;
			if (batchLen > 0) {
				size_t off = 0;
				uint32_t itemCount = 0;
				if (!readU32(fastArgBuf.data(), batchLen, off, itemCount)) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch buffer");
				}
				batch.reserve(itemCount);
				for (uint32_t i = 0; i < itemCount; ++i) {
					uint32_t argCount = 0;
					if (!readU32(fastArgBuf.data(), batchLen, off, argCount)) {
						return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch item");
					}
					std::vector<Autolang::RuntimeValue> row;
					row.reserve(argCount);
					for (uint32_t k = 0; k < argCount; ++k) {
						Autolang::RuntimeValue val;
						if (!readBinValue(fastArgBuf.data(), batchLen, off, val)) {
							return writeFastError("AL_INPUT_VALIDATION_ERROR", "Malformed binary batch arg");
						}
						row.push_back(std::move(val));
					}
					batch.push_back(std::move(row));
				}
			}
			auto opts = optionsJson.empty()
			                ? Autolang::BatchExecutionOptions{}
			                : Autolang::ProgramJson::parseBatchOptions(nlohmann::json::parse(optionsJson));
			return writeFastBatchResult(it->second->callBatch(batch, opts));
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t parseAndRunColumnsBin(Autolang::ProgramHandle *prog,
	                               Autolang::ProgramFunctionHandle *fn,
	                               std::string specJson,
	                               uint32_t numRows,
	                               uint32_t bufLen,
	                               std::string optionsJson) {
		try {
			if (bufLen > fastArgBuf.size()) {
				return writeFastError("AL_INTERNAL_ERROR", "Invalid column buffer length");
			}
			auto specs = nlohmann::json::parse(specJson);
			if (!specs.is_array()) {
				return writeFastError("AL_INPUT_VALIDATION_ERROR", "Column spec must be an array");
			}
			std::vector<Autolang::NumericColumnInput> cols;
			cols.reserve(specs.size());
			const uint8_t *base = fastArgBuf.data();
			for (const auto &s : specs) {
				Autolang::NumericColumnInput ci;
				ci.name = s.value("name", "");
				std::string kind = s.value("kind", "f64");
				size_t offset = s.value("offset", size_t(0));
				ci.length = numRows;
				size_t elemBytes = (kind == "f64" || kind == "i64") ? 8 : (kind == "i32" ? 4 : 1);
				if (numRows > 0 && (offset > bufLen || (static_cast<size_t>(numRows) * elemBytes) > (bufLen - offset))) {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Column buffer out of bounds for '" + ci.name + "'");
				}
				if (kind == "f64") {
					ci.kind = Autolang::NumericColumnKind::Float64;
					ci.f64Data = reinterpret_cast<const double *>(base + offset);
				} else if (kind == "i32") {
					ci.kind = Autolang::NumericColumnKind::Int32;
					ci.i32Data = reinterpret_cast<const int32_t *>(base + offset);
				} else if (kind == "i64") {
					ci.kind = Autolang::NumericColumnKind::Int64;
					ci.i64Data = reinterpret_cast<const int64_t *>(base + offset);
				} else if (kind == "bool") {
					ci.kind = Autolang::NumericColumnKind::Bool;
					ci.boolData = base + offset;
				} else {
					return writeFastError("AL_INPUT_VALIDATION_ERROR", "Unsupported column kind: " + kind);
				}
				cols.push_back(std::move(ci));
			}
			auto opts = optionsJson.empty()
			                ? Autolang::BatchExecutionOptions{}
			                : Autolang::ProgramJson::parseBatchOptions(nlohmann::json::parse(optionsJson));
			auto res = fn ? fn->callBatchColumns(cols, opts) : prog->runBatchColumns(cols, opts);
			return writeFastNumericBatchResult(res);
		} catch (const std::exception &e) {
			return writeFastError("AL_INTERNAL_ERROR", e.what());
		}
	}

	uint32_t runProgramBatchColsBin(uint32_t handle, std::string specJson, uint32_t numRows, uint32_t bufLen, std::string optionsJson) {
		auto it = programs.find(handle);
		if (it == programs.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Compiled program has been disposed");
		}
		return parseAndRunColumnsBin(it->second.get(), nullptr, std::move(specJson), numRows, bufLen, std::move(optionsJson));
	}

	uint32_t callProgramFnBatchColsBin(uint32_t fnHandle, std::string specJson, uint32_t numRows, uint32_t bufLen, std::string optionsJson) {
		auto it = programFunctions.find(fnHandle);
		if (it == programFunctions.end() || !it->second) {
			return writeFastError("AL_PROGRAM_DISPOSED", "Function handle has been disposed");
		}
		return parseAndRunColumnsBin(nullptr, it->second.get(), std::move(specJson), numRows, bufLen, std::move(optionsJson));
	}
};

static val exportFunction(Autolang::ANotifier &notifier, Autolang::AObject *object) {
	auto *wrapper = static_cast<CompilerWrapper *>(notifier.vm->hostContext);
	if (!wrapper || wrapper->functionFactory.isUndefined()) {
		return val::undefined();
	}
	auto handle = wrapper->compiler.holdFunction(object);
	if (!handle) {
		return val::undefined();
	}
	return wrapper->functionFactory(static_cast<double>(handle),
	                                wrapper->compiler.getHeldFunctionParamCount(handle));
}

EMSCRIPTEN_BINDINGS(autolang_module) {
	Autolang::jsFunctionExporter = exportFunction;
	class_<CompilerWrapper>("ACompiler")
	    .constructor<std::string>()
	    .function("compileAndRun", &CompilerWrapper::compileAndRun)
	    .function("run", &CompilerWrapper::run)
	    .function("compile", &CompilerWrapper::compile)
	    .function("refresh", &CompilerWrapper::refresh)
	    .function("setOnError", &CompilerWrapper::setOnError)
	    .function("setOnWarning", &CompilerWrapper::setOnWarning)
	    .function("setKotlinCompat", &CompilerWrapper::setKotlinCompat)
	    .function("setStrictMode", &CompilerWrapper::setStrictMode)
	    .function("getStrictMode", &CompilerWrapper::getStrictMode)
	    .function("setShowWarnings", &CompilerWrapper::setShowWarnings)
	    .function("getShowWarnings", &CompilerWrapper::getShowWarnings)
	    .function("setAllowImplicitVarDeclaration", &CompilerWrapper::setAllowImplicitVarDeclaration)
	    .function("getAllowImplicitVarDeclaration", &CompilerWrapper::getAllowImplicitVarDeclaration)
	    .function("setMainSourceConfig", &CompilerWrapper::setMainSourceConfig)
	    .function("setLimitOpcodeCount", &CompilerWrapper::setLimitOpcodeCount)
	    .function("getLimitOpcodeCount", &CompilerWrapper::getLimitOpcodeCount)
	    .function("setMaxManagedMemory", &CompilerWrapper::setMaxManagedMemory)
	    .function("getMaxManagedMemory", &CompilerWrapper::getMaxManagedMemory)
	    .function("getCurrentManagedMemory",
	              &CompilerWrapper::getCurrentManagedMemory)
	    .function("setEnableGC", &CompilerWrapper::setEnableGC)
	    .function("getEnableGC", &CompilerWrapper::getEnableGC)
	    .function("collectGarbage", &CompilerWrapper::collectGarbage)
	    .function("setKeepAliveAfterRun", &CompilerWrapper::setKeepAliveAfterRun)
	    .function("getKeepAliveAfterRun", &CompilerWrapper::getKeepAliveAfterRun)
	    .function("isProgramAlive", &CompilerWrapper::isProgramAlive)
	    .function("releaseProgram", &CompilerWrapper::releaseProgram)
	    .function("setFunctionFactory", &CompilerWrapper::setFunctionFactory)
	    .function("dropFunction", &CompilerWrapper::dropFunction)
	    .function("isFunctionHeld", &CompilerWrapper::isFunctionHeld)
	    .function("callFunction", &CompilerWrapper::callFunction)
	    .function("callFunctionById", &CompilerWrapper::callFunctionById)
	    .function("callHeldFunction", &CompilerWrapper::callHeldFunction)
	    .function("setExecutionTimeoutMs",
	              &CompilerWrapper::setExecutionTimeoutMs)
	    .function("getExecutionTimeoutMs",
	              &CompilerWrapper::getExecutionTimeoutMs)
	    .function("clearDomainRules", &CompilerWrapper::clearDomainRules)
	    .function("addDomainRule", &CompilerWrapper::addDomainRule)
	    .function("applyDomainRules", &CompilerWrapper::applyDomainRules)
	    .function("loadBuiltInLibraries",
	              &CompilerWrapper::loadBuiltInFunctions)

	    .function("setAllowFileRead", &CompilerWrapper::setAllowFileRead)
	    .function("setAllowFileWrite", &CompilerWrapper::setAllowFileWrite)
	    .function("setAllowFileDelete", &CompilerWrapper::setAllowFileDelete)
	    .function("clearPathRules", &CompilerWrapper::clearPathRules)
	    .function("addPathRule", &CompilerWrapper::addPathRule)
	    .function("applyPathRules", &CompilerWrapper::applyPathRules)
	    .function("setFileBasePath", &CompilerWrapper::setFileBasePath)
	    .function("getOutput", &CompilerWrapper::getOutput)
	    .function("setOutput", &CompilerWrapper::setOutput)
	    .function("clearOutput", &CompilerWrapper::clearOutput)
	    .function("registerBuiltInLibrary",
	              &CompilerWrapper::registerBuiltInLibrary)
	    .function("hasCompilerError", &CompilerWrapper::hasCompilerError)
	    .function("throwException", &CompilerWrapper::throwException)
	    .function("getException", &CompilerWrapper::getException)
	    .function("hasException", &CompilerWrapper::hasException)
	    .function("isAvailableType", &CompilerWrapper::isAvailableType)
	    .function("isAvailableFunction", &CompilerWrapper::isAvailableFunction)
	    .function("isAvailableClass", &CompilerWrapper::isAvailableClass)
	    .function("isAvailableGlobalVariable", &CompilerWrapper::isAvailableGlobalVariable)
	    .function("getDiagnosticsJson", &CompilerWrapper::getDiagnosticsJson)
	    .function("clearDiagnostics", &CompilerWrapper::clearDiagnostics)
	    .function("checkScriptJson", &CompilerWrapper::checkScriptJson)
	    .function("checkPartialScriptJson", &CompilerWrapper::checkPartialScriptJson)
	    .function("getScriptSymbolsJson", &CompilerWrapper::getScriptSymbolsJson)
	    .function("typeOfJson", &CompilerWrapper::typeOfJson)
	    .function("scopeAtJson", &CompilerWrapper::scopeAtJson)
	    .function("getLibrariesJson", &CompilerWrapper::getLibrariesJson)
	    .function("getClassesJson", &CompilerWrapper::getClassesJson)
	    .function("getFunctionsJson", &CompilerWrapper::getFunctionsJson)
	    .function("analyzeJson", &CompilerWrapper::analyzeJson)
	    .function("analyzeProjectJson", &CompilerWrapper::analyzeProjectJson)
	    .function("disposeAnalysis", &CompilerWrapper::disposeAnalysis)
	    .function("getTypeAtPositionJson", &CompilerWrapper::getTypeAtPositionJson)
	    .function("getDefinitionAtPositionJson", &CompilerWrapper::getDefinitionAtPositionJson)
	    .function("findReferencesJson", &CompilerWrapper::findReferencesJson)
	    .function("prepareRenameJson", &CompilerWrapper::prepareRenameJson)
	    .function("getRenameEditsJson", &CompilerWrapper::getRenameEditsJson)
	    .function("getCompletionsJson", &CompilerWrapper::getCompletionsJson)
	    .function("getSignatureHelpJson", &CompilerWrapper::getSignatureHelpJson)
	    .function("getExecutionReportJson", &CompilerWrapper::getExecutionReportJson)
	    .function("setCollectDetailedMetrics", &CompilerWrapper::setCollectDetailedMetrics)
	    .function("getCollectDetailedMetrics", &CompilerWrapper::getCollectDetailedMetrics)
	    .function("setMaxNativeCalls", &CompilerWrapper::setMaxNativeCalls)
	    .function("clearMaxNativeCalls", &CompilerWrapper::clearMaxNativeCalls)
	    .function("setNativeFunctionLimit", &CompilerWrapper::setNativeFunctionLimit)
	    .function("clearNativeCallLimits", &CompilerWrapper::clearNativeCallLimits)
	    .function("setNativeCallLimitsJson", &CompilerWrapper::setNativeCallLimitsJson)
	    .function("requestCancel", &CompilerWrapper::requestCancel)
	    .function("resetCancel", &CompilerWrapper::resetCancel)
	    .function("isCancelled", &CompilerWrapper::isCancelled)
	    .function("exportApiSchemaJson", &CompilerWrapper::exportApiSchemaJson)
	    .function("exportApiMarkdown", &CompilerWrapper::exportApiMarkdown)
	    .function("exportCompactSchema", &CompilerWrapper::exportCompactSchema)
	    .function("getStructuredDiagnosticsJson", &CompilerWrapper::getStructuredDiagnosticsJson)
	    .function("setTraceConfigJson", &CompilerWrapper::setTraceConfigJson)
	    .function("getExecutionTraceJson", &CompilerWrapper::getExecutionTraceJson)
	    .function("clearExecutionTrace", &CompilerWrapper::clearExecutionTrace)
	    .function("registerNativeMetadataJson", &CompilerWrapper::registerNativeMetadataJson)
	    .function("clearNativeMetadata", &CompilerWrapper::clearNativeMetadata)
	    .function("setCapabilityPolicyJson", &CompilerWrapper::setCapabilityPolicyJson)
	    .function("allowCapability", &CompilerWrapper::allowCapability)
	    .function("clearCapabilityPolicy", &CompilerWrapper::clearCapabilityPolicy)
	    .function("getDependenciesJson", &CompilerWrapper::getDependenciesJson)
	    .function("analyzeDependenciesJson", &CompilerWrapper::analyzeDependenciesJson)
	    .function("getRequiredCapabilitiesJson", &CompilerWrapper::getRequiredCapabilitiesJson)
	    .function("getSideEffectsJson", &CompilerWrapper::getSideEffectsJson)
	    .function("disposeAnalysisById", &CompilerWrapper::disposeAnalysisById)
	    .function("setNativeMockJson", &CompilerWrapper::setNativeMockJson)
	    .function("clearNativeMocks", &CompilerWrapper::clearNativeMocks)
	    .function("dryRunJson", &CompilerWrapper::dryRunJson)
	    .function("formatCode", &CompilerWrapper::formatCode)
	    .function("formatCodeRange", &CompilerWrapper::formatCodeRange)
	    .function("lintJson", &CompilerWrapper::lintJson)
	    .function("lintAnalysisJson", &CompilerWrapper::lintAnalysisJson)
	    .function("getCodeActionsJson", &CompilerWrapper::getCodeActionsJson)
	    .function("getCodeActionsAnalysisJson", &CompilerWrapper::getCodeActionsAnalysisJson)
	    .function("compileProgramJson", &CompilerWrapper::compileProgramJson)
	    .function("disposeProgram", &CompilerWrapper::disposeProgram)
	    .function("isProgramValid", &CompilerWrapper::isProgramValid)
	    .function("runProgramJson", &CompilerWrapper::runProgramJson)
	    .function("callProgramJson", &CompilerWrapper::callProgramJson)
	    .function("callProgramNamedJson", &CompilerWrapper::callProgramNamedJson)
	    .function("dryRunProgramJson", &CompilerWrapper::dryRunProgramJson)
	    .function("introspectProgramJson", &CompilerWrapper::introspectProgramJson)
	    .function("getProgramCountersJson", &CompilerWrapper::getProgramCountersJson)
	    .function("getProgramFunctionJson", &CompilerWrapper::getProgramFunctionJson)
	    .function("disposeProgramFunction", &CompilerWrapper::disposeProgramFunction)
	    .function("isProgramFunctionValid", &CompilerWrapper::isProgramFunctionValid)
	    .function("callProgramFunctionJson", &CompilerWrapper::callProgramFunctionJson)
	    .function("callProgramFunctionNamedJson", &CompilerWrapper::callProgramFunctionNamedJson)
	    .function("getFastHeaderPtr", &CompilerWrapper::getFastHeaderPtr)
	    .function("getFastResPtr", &CompilerWrapper::getFastResPtr)
	    .function("allocFastArgBuf", &CompilerWrapper::allocFastArgBuf)
	    .function("trimFastBuffers", &CompilerWrapper::trimFastBuffers)
	    .function("callProgramFnFast0", &CompilerWrapper::callProgramFnFast0)
	    .function("callProgramFnFastFloat2", &CompilerWrapper::callProgramFnFastFloat2)
	    .function("callProgramFnFastInt2", &CompilerWrapper::callProgramFnFastInt2)
	    .function("runProgramValueBin", &CompilerWrapper::runProgramValueBin)
	    .function("callProgramValueBin", &CompilerWrapper::callProgramValueBin)
	    .function("callProgramFnValueBin", &CompilerWrapper::callProgramFnValueBin)
	    .function("runProgramBatchBin", &CompilerWrapper::runProgramBatchBin)
	    .function("callProgramBatchBin", &CompilerWrapper::callProgramBatchBin)
	    .function("callProgramFnBatchBin", &CompilerWrapper::callProgramFnBatchBin)
	    .function("runProgramBatchColsBin", &CompilerWrapper::runProgramBatchColsBin)
	    .function("callProgramFnBatchColsBin", &CompilerWrapper::callProgramFnBatchColsBin);
}
