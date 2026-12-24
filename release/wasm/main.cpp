#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif

#include "backend/vm/ANotifier.hpp"
#include "shared/ANativeFunctionData.hpp"
#include "shared/JSFunction.hpp"
#include <Autolang.hpp>
#include "frontend/reflection/LanguageIntelligenceJson.hpp"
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

static nlohmann::json typeMetaToJson(const Autolang::TypeMeta &t) {
	nlohmann::json j;
	j["name"] = t.name;
	j["nullable"] = t.nullable;
	j["isGeneric"] = t.isGeneric;
	if (t.classId.has_value()) {
		j["classId"] = *t.classId;
	} else {
		j["classId"] = nullptr;
	}
	nlohmann::json inputs = nlohmann::json::array();
	for (const auto &in : t.inputs) {
		inputs.push_back(typeMetaToJson(in));
	}
	j["inputs"] = inputs;
	return j;
}

static nlohmann::json varMetaToJson(const Autolang::VarMeta &v) {
	nlohmann::json j;
	j["name"] = v.name;
	j["type"] = typeMetaToJson(v.type);
	j["isStatic"] = v.isStatic;
	j["isVal"] = v.isVal;
	j["isLateinit"] = v.isLateinit;
	j["hasDefault"] = v.hasDefault;
	return j;
}

static nlohmann::json genericMetaToJson(const Autolang::GenericMeta &g) {
	nlohmann::json j;
	j["name"] = g.name;
	j["mustBeExtends"] = g.mustBeExtends;
	if (g.extendClassId.has_value()) {
		j["extendClassId"] = *g.extendClassId;
	} else {
		j["extendClassId"] = nullptr;
	}
	return j;
}

static nlohmann::json functionMetaToJson(const Autolang::FunctionMeta &f) {
	nlohmann::json j;
	j["id"] = f.id;
	j["name"] = f.name;
	j["library"] = f.library;
	if (f.ownerClassId.has_value()) {
		j["ownerClassId"] = *f.ownerClassId;
	} else {
		j["ownerClassId"] = nullptr;
	}
	j["isStatic"] = f.isStatic;
	j["hasTrailingClosure"] = f.hasTrailingClosure;
	j["isInfix"] = f.isInfix;
	j["infixPrecedence"] = f.infixPrecedence;
	j["description"] = f.description;
	j["returnType"] = typeMetaToJson(f.returnType);
	nlohmann::json params = nlohmann::json::array();
	for (const auto &p : f.params) {
		params.push_back(varMetaToJson(p));
	}
	j["params"] = params;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : f.generics) {
		generics.push_back(genericMetaToJson(g));
	}
	j["generics"] = generics;
	return j;
}

static nlohmann::json classMetaToJson(const Autolang::ClassMeta &c) {
	nlohmann::json j;
	j["classId"] = c.classId;
	j["name"] = c.name;
	j["library"] = c.library;
	j["description"] = c.description;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : c.generics) {
		generics.push_back(genericMetaToJson(g));
	}
	j["generics"] = generics;
	nlohmann::json props = nlohmann::json::array();
	for (const auto &p : c.properties) {
		props.push_back(varMetaToJson(p));
	}
	j["properties"] = props;
	nlohmann::json funcs = nlohmann::json::object();
	for (const auto &[name, overloads] : c.functions) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &f : overloads) {
			arr.push_back(functionMetaToJson(f));
		}
		funcs[name] = arr;
	}
	j["functions"] = funcs;
	j["enumEntries"] = c.enumEntries;
	return j;
}

static nlohmann::json diagnosticToJson(const Autolang::Diagnostic &d) {
	nlohmann::json j;
	j["file"] = d.file;
	j["line"] = d.line;
	j["col"] = d.col;
	j["endLine"] = d.endLine;
	j["endCol"] = d.endCol;
	j["code"] = d.code;
	j["message"] = d.message;
	j["severity"] = d.severity;
	j["suggestions"] = d.suggestions;
	j["expectedType"] = d.expectedType;
	j["actualType"] = d.actualType;
	return j;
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
	    : compiler([&]() {
			nlohmann::json j;
			try {
				if (!configJson.empty()) {
					j = nlohmann::json::parse(configJson);
				}
			} catch (...) {}
			return parseCompilerConfig(j);
		}()) {
		setvbuf(stderr, NULL, _IONBF, 0);
		compiler.vm.hostContext = this;
		nlohmann::json j;
		try {
			if (!configJson.empty()) {
				j = nlohmann::json::parse(configJson);
			}
		} catch (...) {}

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
		try {
			compiler.run();
			return !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			throw;
		} catch (const std::exception &e) {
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
		if (compiler.lastAnalysis) {
			compiler.lastAnalysis->dispose();
			compiler.lastAnalysis.reset();
		}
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
	    .function("getSignatureHelpJson", &CompilerWrapper::getSignatureHelpJson);
}
