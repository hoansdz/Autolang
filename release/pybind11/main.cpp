#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#define __PYBIND11__ 1

#include "backend/vm/ANotifier.hpp"
#include "frontend/reflection/ApiSchemaExporter.hpp"
#include "tooling/CodeActions.hpp"
#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "frontend/reflection/StructuredDiagnostics.hpp"
#include "shared/ANativeFunctionData.hpp"
#include "shared/ProgramJson.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <Autolang.hpp>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>
#include <third_party/nlohmann/json.hpp>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;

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

class CompilerWrapper {
  public:
	Autolang::ACompiler compiler;
	Autolang::LibraryConfig mainSourceConfig;
	std::stringstream buffer;

	// Khóa được giữ trong lúc kiểm tra mã (lúc đó GIL đã nhả). Chỉ khóa khi đang
	// giữ GIL nên không có lần kiểm nào bắt đầu giữa chừng một hàm khác.
	std::recursive_mutex checkMutex;

	std::unique_lock<std::recursive_mutex> waitForCheck() {
		std::unique_lock<std::recursive_mutex> lock(checkMutex, std::try_to_lock);
		while (!lock.owns_lock()) {
			{
				py::gil_scoped_release release;
				lock.lock();
				lock.unlock();
			}
			lock.try_lock();
		}
		return lock;
	}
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

	void setOnError(py::object func) {
		if (func.is_none()) {
			compiler.setOnError(nullptr);
			return;
		}
		compiler.setOnError(new Autolang::FunctionEvent(func));
	}

	void setOnWarning(py::object func) {
		if (func.is_none()) {
			compiler.setOnWarning(nullptr);
			return;
		}
		compiler.setOnWarning(new Autolang::FunctionEvent(func));
	}

	void registerBuiltInLibrary(std::string name, std::string data,
	                            bool autoImport, bool allowLateinitKeyword,
	                            bool allowNonNullAssertion, py::object mapFunction) {
		registerLibrary(name, data,
		                Autolang::LibraryConfig(autoImport, allowLateinitKeyword,
		                                        allowNonNullAssertion),
		                mapFunction);
	}

	void registerLibrary(const std::string &name, const std::string &data,
	                     Autolang::LibraryConfig config, py::object mapFunction) {
		if (mapFunction.is_none()) {
			compiler.registerBuiltInLibrary(name.c_str(), data.c_str(), config);
			return;
		}

		py::dict pyMap = mapFunction.cast<py::dict>();
		ANativeMap nativeMap;
		nativeMap.reserve(pyMap.size());

		for (auto item : pyMap) {
			std::string key = item.first.cast<std::string>();
			py::object value = py::reinterpret_borrow<py::object>(item.second);

			if (value.is_none()) {
				continue;
			}

			if (py::hasattr(value, "__call__")) {
				Autolang::ANativeFunctionData funcData;
				funcData.type = Autolang::ANativeFunctionType::PY_FUNCTION;
				funcData.pyFunction = new py::object(value);
				nativeMap[key] = funcData;
			}
		}

		auto lib = compiler.registerBuiltInLibrary(name.c_str(), data.c_str(),
		                                           config, nativeMap);
		lib->flags |= Autolang::LibraryFlags::IS_PY_BRIDGE;
	}

	void registerBuiltInLibraryConfig(std::string name, std::string data,
	                                  py::object config, py::object mapFunction) {
		bool autoImport = true;
		bool allowLateinit = false;
		bool allowNonNull = false;
		bool checkOnly = false;
		if (py::isinstance<py::dict>(config)) {
			py::dict d = config.cast<py::dict>();
			if (d.contains("autoImport") && py::isinstance<py::bool_>(d["autoImport"])) {
				autoImport = d["autoImport"].cast<bool>();
			}
			if (d.contains("allowLateinitKeyword") && py::isinstance<py::bool_>(d["allowLateinitKeyword"])) {
				allowLateinit = d["allowLateinitKeyword"].cast<bool>();
			}
			if (d.contains("allowNonNullAssertion") && py::isinstance<py::bool_>(d["allowNonNullAssertion"])) {
				allowNonNull = d["allowNonNullAssertion"].cast<bool>();
			}
			if (d.contains("checkOnly") && py::isinstance<py::bool_>(d["checkOnly"])) {
				checkOnly = d["checkOnly"].cast<bool>();
			}
		} else if (py::isinstance<py::bool_>(config)) {
			autoImport = config.cast<bool>();
		}
		registerLibrary(name, data,
		                Autolang::LibraryConfig(autoImport, allowLateinit, allowNonNull, checkOnly),
		                mapFunction);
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

	// Shared with the functions handed to Python, cleared when this object goes away
	std::shared_ptr<CompilerWrapper *> self =
	    std::make_shared<CompilerWrapper *>(this);

	~CompilerWrapper() { *self = nullptr; }

	using HostInvoke = std::function<Autolang::HostCallResult(
	    uint32_t, const Autolang::HostArgument &, const Autolang::HostReturn &)>;

	py::object callFromPython(const py::args &args, const HostInvoke &invoke) {
		py::object result = py::none();
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		Autolang::HostCallResult status;
		try {
			status = invoke(
			    static_cast<uint32_t>(args.size()),
			    [&](Autolang::ANotifier &notifier, uint32_t index,
			        ClassId expected) -> Autolang::AObject * {
				    return Autolang::pyValueToAObject(
				        notifier, py::object(args[index]), expected);
			    },
			    [&](Autolang::ANotifier &notifier, Autolang::AObject *value) {
				    result = Autolang::aobjectToPy(notifier, value);
			    });
		} catch (...) {
			std::cerr.rdbuf(old);
			throw;
		}
		std::cerr.rdbuf(old);
		if (status) {
			return result;
		}
		if (status.status == Autolang::HostCallResult::Status::INVALID) {
			throw Autolang::HostCallError(status.error);
		}
		py::object type = py::module_::import("autolang").attr("ProgramException");
		py::object error = type(status.error);
		error.attr("message") = status.error;
		error.attr("type") = status.info ? status.info->type : "";
		error.attr("file") = status.info ? status.info->file : "";
		error.attr("line") = status.info ? status.info->line : 0;
		py::list frames;
		if (status.info) {
			for (const auto &frame : status.info->stackTrace) {
				py::dict item;
				item["functionName"] = frame.functionName;
				item["file"] = frame.file;
				item["line"] = frame.line;
				item["native"] = frame.isNative;
				frames.append(item);
			}
		}
		error.attr("stackTrace") = frames;
		PyErr_SetObject(type.ptr(), error.ptr());
		throw py::error_already_set();
	}

	void setExecutionTimeoutMs(uint32_t ms) {
		compiler.setExecutionTimeoutMs(ms);
	}

	uint32_t getExecutionTimeoutMs() {
		return compiler.getExecutionTimeoutMs();
	}

	// ---- Domain whitelist builder ----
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

	// ---- File path whitelist builder ----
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
			bool compiled =
			    compiler.compile(path.c_str(), data.c_str(), mainSourceConfig);
			if (!compiled) {
				std::cerr.rdbuf(old);
				return false;
			}
			{
				py::gil_scoped_release release;
				compiler.run();
			}
			std::cerr.rdbuf(old);
			return !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &e) {
		}
		std::cerr.rdbuf(old);
		return false;
	}

	bool compileAndRunWithToken(std::string path, std::string data,
	                            Autolang::CancellationToken token) {
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		try {
			bool compiled =
			    compiler.compile(path.c_str(), data.c_str(), mainSourceConfig);
			if (!compiled) {
				std::cerr.rdbuf(old);
				return false;
			}
			bool ok = false;
			{
				py::gil_scoped_release release;
				ok = compiler.run(token);
			}
			std::cerr.rdbuf(old);
			return ok && !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &) {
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
			{
				py::gil_scoped_release release;
				compiler.run();
			}
			return !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			throw;
		} catch (const std::exception &e) {
			return false;
		}
	}

	py::dict getExecutionReport() const {
		auto j = Autolang::RIJson::executionReportToJson(compiler.getExecutionReport());
		return py::module_::import("json").attr("loads")(j.dump()).cast<py::dict>();
	}

	std::string getExecutionReportJson() const {
		return compiler.getExecutionReportJson();
	}

	void setCollectDetailedMetrics(bool enable) {
		compiler.setCollectDetailedMetrics(enable);
	}

	bool getCollectDetailedMetrics() const {
		return compiler.getCollectDetailedMetrics();
	}

	void setMaxNativeCalls(py::object limit) {
		if (limit.is_none()) {
			compiler.setMaxNativeCalls(std::nullopt);
		} else {
			compiler.setMaxNativeCalls(limit.cast<uint64_t>());
		}
	}

	py::object getMaxNativeCalls() const {
		auto lim = compiler.getMaxNativeCalls();
		if (!lim.has_value()) return py::none();
		return py::int_(*lim);
	}

	void setNativeFunctionLimit(const std::string &name, uint64_t limit) {
		compiler.setNativeFunctionLimit(name, limit);
	}

	void clearNativeCallLimits() {
		compiler.clearNativeCallLimits();
	}

	void setNativeCallLimits(py::dict config) {
		std::string raw = py::module_::import("json").attr("dumps")(config).cast<std::string>();
		auto j = nlohmann::json::parse(raw);
		compiler.setNativeCallLimits(Autolang::RIJson::parseNativeCallLimitConfig(j));
	}

	Autolang::CancellationToken createCancellationToken() const {
		return compiler.createCancellationToken();
	}

	void requestCancel() {
		compiler.requestCancel();
	}

	void resetCancel() {
		compiler.resetCancel();
	}

	bool isCancelled() const {
		return compiler.isCancelled();
	}

	std::string exportApiSchema(py::object options) const {
		Autolang::ApiSchemaOptions opts;
		if (!options.is_none()) {
			std::string raw = py::module_::import("json").attr("dumps")(options).cast<std::string>();
			opts = Autolang::ApiSchemaExporter::parseOptionsJson(nlohmann::json::parse(raw));
		}
		return compiler.exportApiSchema(opts);
	}

	std::string exportApiMarkdown(py::object options) const {
		Autolang::ApiSchemaOptions opts;
		if (!options.is_none()) {
			std::string raw = py::module_::import("json").attr("dumps")(options).cast<std::string>();
			opts = Autolang::ApiSchemaExporter::parseOptionsJson(nlohmann::json::parse(raw));
		}
		return compiler.exportApiMarkdown(opts);
	}

	std::string exportCompactSchema(py::object options) const {
		Autolang::ApiSchemaOptions opts;
		if (!options.is_none()) {
			std::string raw = py::module_::import("json").attr("dumps")(options).cast<std::string>();
			opts = Autolang::ApiSchemaExporter::parseOptionsJson(nlohmann::json::parse(raw));
		}
		return compiler.exportCompactSchema(opts);
	}

	py::list getStructuredDiagnostics() const {
		std::string raw = compiler.getStructuredDiagnosticsJson();
		return py::module_::import("json").attr("loads")(raw).cast<py::list>();
	}

	std::string getStructuredDiagnosticsJson() const {
		return compiler.getStructuredDiagnosticsJson();
	}

	// ---- AI DX: Execution Trace, Metadata, Capabilities, Analysis, Mocks & Dry Run ----
	void setTraceConfig(py::dict cfg) {
		compiler.setTraceConfigJson(py::module_::import("json").attr("dumps")(cfg).cast<std::string>());
	}

	py::dict getExecutionTrace() const {
		return py::module_::import("json").attr("loads")(compiler.getExecutionTraceJson()).cast<py::dict>();
	}

	std::string getExecutionTraceJson() const {
		return compiler.getExecutionTraceJson();
	}

	void clearExecutionTrace() {
		compiler.clearExecutionTrace();
	}

	void registerNativeMetadata(py::dict meta) {
		compiler.registerNativeMetadataJson(py::module_::import("json").attr("dumps")(meta).cast<std::string>());
	}

	void clearNativeMetadata() {
		compiler.clearNativeMetadata();
	}

	void setCapabilityPolicy(py::dict policy) {
		compiler.setCapabilityPolicyJson(py::module_::import("json").attr("dumps")(policy).cast<std::string>());
	}

	void allowCapability(const std::string &capability) {
		compiler.allowCapability(capability);
	}

	void clearCapabilityPolicy() {
		compiler.clearCapabilityPolicy();
	}

	py::dict analyze(const std::string &path, const std::string &code) {
		auto snap = compiler.analyze(path, code);
		if (!snap) return py::dict();
		py::dict out;
		out["id"] = snap->id;
		out["ok"] = snap->ok;
		out["file"] = snap->filePath;
		return out;
	}

	py::dict getDependencies(uint64_t analysisId = 0) const {
		return py::module_::import("json").attr("loads")(compiler.getDependenciesJson(analysisId)).cast<py::dict>();
	}

	py::dict getRequiredCapabilities(uint64_t analysisId = 0) const {
		return py::module_::import("json").attr("loads")(compiler.getRequiredCapabilitiesJson(analysisId)).cast<py::dict>();
	}

	py::dict getSideEffects(uint64_t analysisId = 0) const {
		return py::module_::import("json").attr("loads")(compiler.getSideEffectsJson(analysisId)).cast<py::dict>();
	}

	void disposeAnalysis(uint64_t analysisId = 0) {
		compiler.disposeAnalysis(analysisId);
	}

	void setNativeMock(const std::string &name, py::object value) {
		std::string dumped = py::module_::import("json").attr("dumps")(value).cast<std::string>();
		compiler.setNativeMockJson(name, dumped);
	}

	void clearNativeMocks() {
		compiler.clearNativeMocks();
	}

	py::dict dryRun(const std::string &path, const std::string &code, py::object options = py::none()) {
		std::string optsJson = "{}";
		if (!options.is_none()) {
			optsJson = py::module_::import("json").attr("dumps")(options).cast<std::string>();
		}
		std::streambuf *old = std::cerr.rdbuf(buffer.rdbuf());
		std::string resJson;
		try {
			resJson = compiler.dryRunJson(path, code, optsJson);
			std::cerr.rdbuf(old);
		} catch (...) {
			std::cerr.rdbuf(old);
			throw;
		}
		return py::module_::import("json").attr("loads")(resJson).cast<py::dict>();
	}

	std::string formatCode(const std::string &source, py::object options = py::none()) const {
		Autolang::Tooling::FormatOptions opts;
		if (!options.is_none() && py::isinstance<py::dict>(options)) {
			auto d = options.cast<py::dict>();
			if (d.contains("indentSize")) opts.indentSize = d["indentSize"].cast<uint32_t>();
			if (d.contains("useTabs")) opts.useTabs = d["useTabs"].cast<bool>();
			if (d.contains("lineWidth")) opts.lineWidth = d["lineWidth"].cast<uint32_t>();
			if (d.contains("newline")) opts.newline = d["newline"].cast<std::string>();
			if (d.contains("finalNewline")) opts.finalNewline = d["finalNewline"].cast<bool>();
		}
		return Autolang::Tooling::formatSource(source, opts).formatted;
	}

	std::string formatCodeRange(const std::string &source, uint32_t startLine,
	                            uint32_t endLine, py::object options = py::none()) const {
		Autolang::Tooling::FormatOptions opts;
		if (!options.is_none() && py::isinstance<py::dict>(options)) {
			auto d = options.cast<py::dict>();
			if (d.contains("indentSize")) opts.indentSize = d["indentSize"].cast<uint32_t>();
			if (d.contains("useTabs")) opts.useTabs = d["useTabs"].cast<bool>();
			if (d.contains("lineWidth")) opts.lineWidth = d["lineWidth"].cast<uint32_t>();
			if (d.contains("newline")) opts.newline = d["newline"].cast<std::string>();
			if (d.contains("finalNewline")) opts.finalNewline = d["finalNewline"].cast<bool>();
		}
		return Autolang::Tooling::formatRange(source, startLine, endLine, opts).formatted;
	}

	py::list lint(const std::string &path, const std::string &source) {
		std::string raw = Autolang::Tooling::lintSourceJson(compiler, path, source);
		return py::module_::import("json").attr("loads")(raw).cast<py::list>();
	}

	py::list getCodeActions(const std::string &path, const std::string &source,
	                        uint32_t startLine = 0, uint32_t endLine = 0) {
		std::string raw = Autolang::Tooling::getCodeActionsJson(compiler, path, source, startLine, endLine);
		return py::module_::import("json").attr("loads")(raw).cast<py::list>();
	}

	std::string getOutput() {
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
	bool hasError() { return compiler.hasError(); }

	bool hasException() {
		if (compiler.hasException()) {
			return true;
		}
		if (compiler.vm.callFrames.objects[0].exception) {
			return true;
		}
		return false;
	}

	py::object getException() {
		if (compiler.hasException()) {
			py::dict obj;
			obj["message"] = std::string(compiler.exceptionMessage ? compiler.exceptionMessage : "");
			return obj;
		}
		if (compiler.vm.callFrames.objects[0].exception) {
			py::dict obj;
			auto exception = compiler.exceptionMessage;
			obj["message"] = std::string(exception ? exception : "");
			return obj;
		}
		return py::none();
	}

	void throwException(std::string message) {
		if (compiler.vm.callFrames.getSize() == 0) {
			return;
		}
		compiler.vm.notifier->throwException(message);
	}

	bool isAvailableType(const std::string &name) const {
		return compiler.isAvailableType(name);
	}

	bool isAvailableFunction(const std::string &name) const {
		return compiler.isAvailableFunction(name);
	}

	bool isAvailableClass(const std::string &name) const {
		return compiler.isAvailableClass(name);
	}

	bool isAvailableGlobalVariable(const std::string &name) const {
		return compiler.isAvailableGlobalVariable(name);
	}

	// 1. Phân giải thành viên lớp & kiểu dữ liệu
	uint32_t getTypeCount() const {
		return compiler.getTypeCount();
	}
	uint32_t getTypeIdAt(uint32_t index) const {
		return compiler.getTypeIdAt(index);
	}
	const char *getTypeNameById(uint32_t type_id) const {
		return compiler.getTypeNameById(type_id);
	}
	uint32_t getTypeId(const std::string &type_name) const {
		return compiler.getTypeId(type_name);
	}
	bool isAvailableMember(const std::string &target_type, const std::string &member_name) const {
		return compiler.isAvailableMember(target_type, member_name);
	}
	uint32_t getMemberId(const std::string &target_type, const std::string &member_name) const {
		return compiler.getMemberId(target_type, member_name);
	}
	uint32_t getMemberIdByType(uint32_t type_id, const std::string &member_name) const {
		return compiler.getMemberIdByType(type_id, member_name);
	}
	uint32_t getMemberIdAt(uint32_t type_id, uint32_t index) const {
		return compiler.getMemberIdAt(type_id, index);
	}
	bool isMemberStatic(uint32_t member_id) const {
		return compiler.isMemberStatic(member_id);
	}
	bool isMemberMethod(uint32_t member_id) const {
		return compiler.isMemberMethod(member_id);
	}
	bool isMemberTrailingClosure(uint32_t member_id) const {
		return compiler.isMemberTrailingClosure(member_id);
	}
	const char *getMemberReturnType(uint32_t member_id) const {
		return compiler.getMemberReturnType(member_id);
	}
	int getMemberParamCount(uint32_t member_id) const {
		return compiler.getMemberParamCount(member_id);
	}
	const char *getMemberNameById(uint32_t member_id) const {
		return compiler.getMemberNameById(member_id);
	}
	uint32_t getMemberCountByType(uint32_t type_id) const {
		return compiler.getMemberCountByType(type_id);
	}
	std::vector<std::string> getMembersForType(const std::string &target_type) const {
		return compiler.getMembersForType(target_type);
	}

	// 2. Thuộc tính biến toàn cục & chữ ký hàm
	uint32_t getGlobalVariableId(const std::string &var_name) const {
		return compiler.getGlobalVariableId(var_name);
	}
	bool isGlobalVariableConst(uint32_t var_id) const {
		return compiler.isGlobalVariableConst(var_id);
	}
	const char *getGlobalVariableType(uint32_t var_id) const {
		return compiler.getGlobalVariableType(var_id);
	}
	uint32_t getFunctionCount() const {
		return compiler.getFunctionCount();
	}
	uint32_t getFunctionIdAt(uint32_t index) const {
		return compiler.getFunctionIdAt(index);
	}
	const char *getFunctionNameById(uint32_t func_id) const {
		return compiler.getFunctionNameById(func_id);
	}
	uint32_t getFunctionId(const std::string &func_name) const {
		return compiler.getFunctionId(func_name);
	}
	int getFunctionParamCount(const std::string &func_name) const {
		return compiler.getFunctionParamCount(func_name);
	}
	int getFunctionParamCountById(uint32_t func_id) const {
		return compiler.getFunctionParamCountById(func_id);
	}
	std::string getFunctionReturnType(const std::string &func_name) const {
		return compiler.getFunctionReturnType(func_name);
	}
	const char *getFunctionReturnTypeById(uint32_t func_id) const {
		return compiler.getFunctionReturnTypeById(func_id);
	}
	bool hasTrailingClosure(const std::string &func_name) const {
		return compiler.hasTrailingClosure(func_name);
	}
	bool isFunctionTrailingClosure(uint32_t func_id) const {
		return compiler.isFunctionTrailingClosure(func_id);
	}

	// P7. API phản chiếu metadata đầy đủ
	py::object getLibraries() const {
		return compiler.getLibrariesPy();
	}
	py::object getClasses() const {
		return compiler.getClassesPy();
	}
	py::object getClass(uint32_t class_id) const {
		return compiler.getClassPy(class_id);
	}
	py::object getFunctions() const {
		return compiler.getFunctionsPy();
	}
	py::object getFunction(uint32_t func_id) const {
		return compiler.getFunctionPy(func_id);
	}
	py::object getAliases() const {
		return compiler.getAliasesPy();
	}
	py::object getIntrinsicFunctions() const {
		return compiler.getIntrinsicFunctionsPy();
	}
	py::object getScopeFunctions() const {
		return compiler.getScopeFunctionsPy();
	}

	// P13. API hỏi ngữ nghĩa cho mã người dùng
	py::dict checkScript(const std::string &code) {
		auto lock = waitForCheck();
		return compiler.checkScriptPy(code);
	}
	py::dict checkPartialScript(const std::string &code) {
		auto lock = waitForCheck();
		return compiler.checkPartialScriptPy(code);
	}
	py::list getCompletions(const std::string &code, uint32_t line, uint32_t col) {
		auto lock = waitForCheck();
		return compiler.getCompletionsPy(code, line, col);
	}
	py::dict getSignatureHelp(const std::string &code, uint32_t line, uint32_t col) {
		auto lock = waitForCheck();
		return compiler.getSignatureHelpPy(code, line, col);
	}
	py::object getScriptSymbols(const std::string &code) {
		return compiler.getScriptSymbolsPy(code);
	}
	py::object typeOf(const std::string &code, uint32_t line, uint32_t col) {
		return compiler.typeOfPy(code, line, col);
	}
	py::list scopeAt(const std::string &code, uint32_t line, uint32_t col) {
		return compiler.scopeAtPy(code, line, col);
	}
};

// Bọc phương thức: chờ lần kiểm đang chạy trên cùng trình biên dịch xong rồi mới gọi
template <typename Result, typename... Args>
static auto afterCheck(Result (CompilerWrapper::*method)(Args...)) {
	return [method](CompilerWrapper &self, Args... args) -> Result {
		self.waitForCheck().unlock();
		return (self.*method)(std::forward<Args>(args)...);
	};
}

template <typename Result, typename... Args>
static auto afterCheck(Result (CompilerWrapper::*method)(Args...) const) {
	return [method](CompilerWrapper &self, Args... args) -> Result {
		self.waitForCheck().unlock();
		return (self.*method)(std::forward<Args>(args)...);
	};
}

// A function object of a kept program, callable from Python
class HeldFunction {
  public:
	HeldFunction(std::shared_ptr<CompilerWrapper *> owner,
	             Autolang::HostFunctionHandle handle)
	    : owner(std::move(owner)), handle(handle) {}
	HeldFunction(const HeldFunction &) = delete;
	HeldFunction &operator=(const HeldFunction &) = delete;
	~HeldFunction() { release(); }

	py::object call(const py::args &args) {
		auto *compiler = live();
		// The call itself may drop the last reference to the compiler
		py::object keep = py::cast(compiler, py::return_value_policy::reference);
		compiler->waitForCheck().unlock();
		return compiler->callFromPython(
		    args, [&](uint32_t count, const Autolang::HostArgument &argument,
		              const Autolang::HostReturn &onReturn) {
			    return compiler->compiler.callHeldFunction(handle, count, argument,
			                                               onReturn);
		    });
	}

	bool isAlive() const {
		if (!*owner || !handle) {
			return false;
		}
		(*owner)->waitForCheck().unlock();
		return (*owner)->compiler.isFunctionHeld(handle);
	}

	int getParamCount() const {
		auto *compiler = live();
		compiler->waitForCheck().unlock();
		int count = compiler->compiler.getHeldFunctionParamCount(handle);
		if (count < 0) {
			throw Autolang::HostCallError(RELEASED);
		}
		return count;
	}

	void release() {
		if (handle && *owner) {
			(*owner)->compiler.dropFunction(handle);
		}
		handle = 0;
	}

  private:
	static constexpr const char *RELEASED =
	    "This function belongs to a program that has been released";
	std::shared_ptr<CompilerWrapper *> owner;
	Autolang::HostFunctionHandle handle;

	CompilerWrapper *live() const {
		if (!*owner || !handle) {
			throw Autolang::HostCallError(RELEASED);
		}
		return *owner;
	}
};

static py::object exportFunction(Autolang::ANotifier &notifier,
                                 Autolang::AObject *object) {
	auto *wrapper = static_cast<CompilerWrapper *>(notifier.vm->hostContext);
	if (!wrapper) {
		return py::object();
	}
	auto handle = wrapper->compiler.holdFunction(object);
	if (!handle) {
		return py::object();
	}
	return py::cast(new HeldFunction(wrapper->self, handle),
	                py::return_value_policy::take_ownership);
}

static Autolang::RuntimeValue pyObjToRuntimeValue(py::handle obj, uint32_t depth = 0) {
	if (depth > 64) {
		throw py::value_error("Maximum nesting depth exceeded during Python value conversion");
	}
	if (!obj || obj.is_none()) return Autolang::RuntimeValue::makeNull();
	// Check bool BEFORE int because bool subclasses int in Python.
	if (py::isinstance<py::bool_>(obj)) {
		return Autolang::RuntimeValue::makeBool(obj.cast<bool>());
	}
	if (py::isinstance<py::int_>(obj)) {
		int overflow = 0;
		long long val = PyLong_AsLongLongAndOverflow(obj.ptr(), &overflow);
		if (overflow != 0 || PyErr_Occurred()) {
			PyErr_Clear();
			throw py::value_error("Python integer overflows signed 64-bit Int range");
		}
		return Autolang::RuntimeValue::makeInt(static_cast<int64_t>(val));
	}
	if (py::isinstance<py::float_>(obj)) {
		return Autolang::RuntimeValue::makeFloat(obj.cast<double>());
	}
	if (py::isinstance<py::str>(obj)) {
		return Autolang::RuntimeValue::makeString(obj.cast<std::string>());
	}
	if (py::isinstance<py::bytes>(obj) || py::isinstance<py::bytearray>(obj)) {
		std::string_view sv = obj.cast<std::string_view>();
		return Autolang::RuntimeValue::makeBytes(
		    std::vector<uint8_t>(sv.begin(), sv.end()));
	}
	if (py::isinstance<py::list>(obj) || py::isinstance<py::tuple>(obj)) {
		std::vector<Autolang::RuntimeValue> items;
		items.reserve(py::len(obj));
		for (py::handle item : obj) {
			items.push_back(pyObjToRuntimeValue(item, depth + 1));
		}
		return Autolang::RuntimeValue::makeArray(std::move(items));
	}
	if (py::isinstance<py::set>(obj) || py::isinstance<py::frozenset>(obj)) {
		std::vector<Autolang::RuntimeValue> items;
		items.reserve(py::len(obj));
		for (py::handle item : obj) {
			items.push_back(pyObjToRuntimeValue(item, depth + 1));
		}
		return Autolang::RuntimeValue::makeSet(std::move(items));
	}
	if (py::isinstance<py::dict>(obj)) {
		py::dict d = py::reinterpret_borrow<py::dict>(obj);
		std::vector<std::pair<Autolang::RuntimeValue, Autolang::RuntimeValue>> entries;
		entries.reserve(d.size());
		for (auto item : d) {
			entries.emplace_back(
			    pyObjToRuntimeValue(item.first, depth + 1),
			    pyObjToRuntimeValue(item.second, depth + 1));
		}
		return Autolang::RuntimeValue::makeMap(std::move(entries));
	}
	throw py::type_error("Unsupported Python value type for AutoLang runtime input");
}

static py::object runtimeValueToPyObj(const Autolang::RuntimeValue &v) {
	switch (v.kind) {
		case Autolang::RuntimeValueKind::Void:
		case Autolang::RuntimeValueKind::Null:
			return py::none();
		case Autolang::RuntimeValueKind::Int:
			return py::int_(v.intVal);
		case Autolang::RuntimeValueKind::Float:
			return py::float_(v.floatVal);
		case Autolang::RuntimeValueKind::Bool:
			return py::bool_(v.boolVal);
		case Autolang::RuntimeValueKind::Char:
			return py::str(std::string(1, static_cast<char>(v.charVal)));
		case Autolang::RuntimeValueKind::String:
		case Autolang::RuntimeValueKind::Enum:
			return py::str(v.stringVal);
		case Autolang::RuntimeValueKind::Bytes:
			return py::bytes(reinterpret_cast<const char *>(v.bytesVal.data()), v.bytesVal.size());
		case Autolang::RuntimeValueKind::Array: {
			py::list lst;
			for (const auto &item : v.arrayVal) lst.append(runtimeValueToPyObj(item));
			return lst;
		}
		case Autolang::RuntimeValueKind::Set: {
			py::set s;
			for (const auto &item : v.arrayVal) s.add(runtimeValueToPyObj(item));
			return s;
		}
		case Autolang::RuntimeValueKind::Map: {
			py::dict d;
			for (const auto &[k, val] : v.mapVal) {
				d[runtimeValueToPyObj(k)] = runtimeValueToPyObj(val);
			}
			return d;
		}
		case Autolang::RuntimeValueKind::Object: {
			py::dict d;
			for (const auto &[k, val] : v.objectVal) {
				d[py::str(k)] = runtimeValueToPyObj(val);
			}
			return d;
		}
		case Autolang::RuntimeValueKind::Json: {
			py::module_ json_mod = py::module_::import("json");
			return json_mod.attr("loads")(v.jsonVal.dump());
		}
	}
	return py::none();
}

static Autolang::ProgramExecutionOptions parsePyExecOptions(py::object options,
                                                           py::object cancelToken) {
	Autolang::ProgramExecutionOptions opts;
	if (!options.is_none()) {
		py::module_ json_mod = py::module_::import("json");
		std::string s = json_mod.attr("dumps")(options).cast<std::string>();
		opts = Autolang::ProgramJson::parseExecutionOptions(nlohmann::json::parse(s));
	}
	if (!cancelToken.is_none()) {
		opts.cancelToken = cancelToken.cast<Autolang::CancellationToken>();
	}
	return opts;
}

static py::dict execResultToPyDict(const Autolang::ProgramExecutionResult &res) {
	py::module_ json_mod = py::module_::import("json");
	py::dict out;
	out["success"] = res.success;
	out["value_kind"] = std::string(Autolang::runtimeValueKindToString(res.value.kind));
	out["value"] = runtimeValueToPyObj(res.value);
	out["output"] = res.output;
	out["report"] = json_mod.attr("loads")(Autolang::RIJson::executionReportToJson(res.report).dump());
	out["diagnostics"] = json_mod.attr("loads")(res.diagnosticsJson.empty() ? "[]" : res.diagnosticsJson);
	out["execution_trace"] = json_mod.attr("loads")(res.executionTraceJson.empty() ? "{}" : res.executionTraceJson);
	if (!res.errorCode.empty()) out["error_code"] = res.errorCode;
	if (!res.errorMessage.empty()) out["error_message"] = res.errorMessage;
	return out;
}

static py::dict dryRunResultToPyDict(const Autolang::ProgramDryRunResult &dr) {
	py::module_ json_mod = py::module_::import("json");
	py::dict out;
	out["success"] = dr.success;
	out["mode"] = dr.mode;
	out["simulated"] = dr.simulated;
	out["value_kind"] = std::string(Autolang::runtimeValueKindToString(dr.value.kind));
	out["value"] = runtimeValueToPyObj(dr.value);
	out["output"] = dr.output;
	py::list calls;
	for (const auto &c : dr.calls) {
		py::dict item;
		item["function"] = c.function;
		item["mocked"] = c.mocked;
		item["duration_us"] = c.durationUs;
		calls.append(std::move(item));
	}
	out["calls"] = std::move(calls);
	out["execution_report"] = json_mod.attr("loads")(Autolang::RIJson::executionReportToJson(dr.report).dump());
	out["execution_trace"] = json_mod.attr("loads")(dr.executionTraceJson.empty() ? "{}" : dr.executionTraceJson);
	out["diagnostics"] = json_mod.attr("loads")(dr.diagnosticsJson.empty() ? "[]" : dr.diagnosticsJson);
	if (!dr.errorCode.empty()) out["error_code"] = dr.errorCode;
	if (!dr.errorMessage.empty()) out["error_message"] = dr.errorMessage;
	return out;
}

static Autolang::BatchExecutionOptions parsePyBatchOptions(py::object options,
                                                           py::object cancelToken) {
	Autolang::BatchExecutionOptions opts;
	if (!options.is_none()) {
		py::module_ json_mod = py::module_::import("json");
		std::string s = json_mod.attr("dumps")(options).cast<std::string>();
		opts = Autolang::ProgramJson::parseBatchOptions(nlohmann::json::parse(s));
	}
	if (!cancelToken.is_none()) {
		opts.cancelToken = cancelToken.cast<Autolang::CancellationToken>();
	}
	return opts;
}

static py::object unwrapPyValueResult(const Autolang::ProgramValueResult &res) {
	if (!res.success) {
		std::string msg = res.errorCode.empty() ? res.errorMessage
		                                        : (res.errorCode + ": " + res.errorMessage);
		throw Autolang::HostCallError(msg);
	}
	return runtimeValueToPyObj(res.value);
}

static py::dict batchResultToPyDict(const Autolang::BatchExecutionResult &b) {
	py::dict summary;
	summary["success"] = b.summary.success;
	summary["total_count"] = b.summary.totalCount;
	summary["completed_count"] = b.summary.completedCount;
	summary["success_count"] = b.summary.successCount;
	summary["failed_count"] = b.summary.failedCount;
	summary["skipped_count"] = b.summary.skippedCount;
	summary["cancelled_count"] = b.summary.cancelledCount;
	summary["total_execution_time_ms"] = b.summary.totalExecutionTimeMs;
	summary["total_executed_opcodes"] = b.summary.totalExecutedOpcodes;
	summary["total_native_calls"] = b.summary.totalNativeCalls;
	summary["rejected_native_calls"] = b.summary.rejectedNativeCalls;
	summary["peak_managed_memory_bytes"] = b.summary.peakManagedMemoryBytes;
	summary["termination_reason"] = std::string(Autolang::terminationReasonToString(b.summary.terminationReason));
	summary["cancelled"] = b.summary.cancelled;
	summary["truncated"] = b.summary.truncated;
	if (!b.summary.errorCode.empty()) summary["error_code"] = b.summary.errorCode;
	if (!b.summary.errorMessage.empty()) summary["error_message"] = b.summary.errorMessage;

	py::list results;
	for (const auto &it : b.results) {
		py::dict d;
		d["index"] = it.index;
		d["success"] = it.success;
		if (it.skipped) d["skipped"] = true;
		if (it.cancelled) d["cancelled"] = true;
		if (it.success) {
			d["value_kind"] = std::string(Autolang::runtimeValueKindToString(it.value.kind));
			d["value"] = runtimeValueToPyObj(it.value);
			if (!it.output.empty()) d["output"] = it.output;
		} else {
			if (!it.errorCode.empty()) d["error_code"] = it.errorCode;
			if (!it.errorMessage.empty()) d["error_message"] = it.errorMessage;
		}
		results.append(std::move(d));
	}
	py::dict out;
	out["summary"] = std::move(summary);
	out["results"] = std::move(results);
	return out;
}

class PyProgramFunction {
  public:
	std::shared_ptr<Autolang::ProgramFunctionHandle> handle;
	explicit PyProgramFunction(std::shared_ptr<Autolang::ProgramFunctionHandle> h)
	    : handle(std::move(h)) {}

	bool isValid() const { return handle && handle->isValid(); }
	void dispose() { if (handle) handle->dispose(); }
	py::dict info() const {
		py::module_ json_mod = py::module_::import("json");
		if (!handle) return py::dict();
		return json_mod.attr("loads")(Autolang::ProgramJson::functionInfoToJson(handle->getInfo()).dump());
	}
	py::dict call(py::args args, py::kwargs kwargs) {
		if (!handle) {
			Autolang::ProgramExecutionResult r;
			r.errorCode = "AL_PROGRAM_DISPOSED";
			r.errorMessage = "Function handle has been disposed";
			return execResultToPyDict(r);
		}
		std::vector<Autolang::RuntimeValue> rvArgs;
		rvArgs.reserve(args.size());
		for (py::handle a : args) rvArgs.push_back(pyObjToRuntimeValue(a));
		py::object optsObj = kwargs.contains("options") ? py::object(kwargs["options"]) : py::none();
		py::object tokObj = kwargs.contains("cancel_token") ? py::object(kwargs["cancel_token"]) : py::none();
		auto opts = parsePyExecOptions(optsObj, tokObj);
		Autolang::ProgramExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->call(rvArgs, opts);
		}
		return execResultToPyDict(res);
	}
	py::object callValue(py::args args, py::kwargs kwargs) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Function handle has been disposed");
		}
		std::vector<Autolang::RuntimeValue> rvArgs;
		rvArgs.reserve(args.size());
		for (py::handle a : args) rvArgs.push_back(pyObjToRuntimeValue(a));
		py::object optsObj = kwargs.contains("options") ? py::object(kwargs["options"]) : py::none();
		py::object tokObj = kwargs.contains("cancel_token") ? py::object(kwargs["cancel_token"]) : py::none();
		auto opts = parsePyExecOptions(optsObj, tokObj);
		Autolang::ProgramValueResult res;
		{
			py::gil_scoped_release release;
			res = handle->callValue(rvArgs, opts);
		}
		return unwrapPyValueResult(res);
	}
	py::dict callBatch(py::sequence argsBatch, py::object options, py::object cancelToken) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Function handle has been disposed");
		}
		std::vector<std::vector<Autolang::RuntimeValue>> batch;
		batch.reserve(py::len(argsBatch));
		for (py::handle row : argsBatch) {
			std::vector<Autolang::RuntimeValue> rvArgs;
			if (py::isinstance<py::list>(row) || py::isinstance<py::tuple>(row)) {
				rvArgs.reserve(py::len(row));
				for (py::handle a : row) rvArgs.push_back(pyObjToRuntimeValue(a));
			} else {
				throw py::type_error("Each batch item must be a list or tuple of arguments");
			}
			batch.push_back(std::move(rvArgs));
		}
		auto opts = parsePyBatchOptions(options, cancelToken);
		Autolang::BatchExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->callBatch(batch, opts);
		}
		return batchResultToPyDict(res);
	}
	py::dict callNamed(py::dict namedArgs, py::object options, py::object cancelToken) {
		if (!handle) {
			Autolang::ProgramExecutionResult r;
			r.errorCode = "AL_PROGRAM_DISPOSED";
			r.errorMessage = "Function handle has been disposed";
			return execResultToPyDict(r);
		}
		std::map<std::string, Autolang::RuntimeValue> rvNamed;
		for (auto item : namedArgs) {
			rvNamed.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
		}
		auto opts = parsePyExecOptions(options, cancelToken);
		Autolang::ProgramExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->callNamed(rvNamed, opts);
		}
		return execResultToPyDict(res);
	}
};

class PyCompiledProgram {
  public:
	std::shared_ptr<Autolang::ProgramHandle> handle;
	explicit PyCompiledProgram(std::shared_ptr<Autolang::ProgramHandle> h)
	    : handle(std::move(h)) {}

	bool isValid() const { return handle && handle->isValid(); }
	void dispose() { if (handle) handle->dispose(); }
	PyCompiledProgram *enter() { return this; }
	void exit(py::object, py::object, py::object) { dispose(); }

	py::dict run(py::object inputs, py::object options, py::object cancelToken) {
		if (!handle) {
			Autolang::ProgramExecutionResult r;
			r.errorCode = "AL_PROGRAM_DISPOSED";
			r.errorMessage = "Compiled program has been disposed";
			return execResultToPyDict(r);
		}
		std::map<std::string, Autolang::RuntimeValue> rvInputs;
		if (!inputs.is_none() && py::isinstance<py::dict>(inputs)) {
			for (auto item : inputs.cast<py::dict>()) {
				rvInputs.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
			}
		}
		auto opts = parsePyExecOptions(options, cancelToken);
		Autolang::ProgramExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->run(rvInputs, opts);
		}
		return execResultToPyDict(res);
	}

	py::object runValue(py::object inputs, py::object options, py::object cancelToken) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Compiled program has been disposed");
		}
		std::map<std::string, Autolang::RuntimeValue> rvInputs;
		if (!inputs.is_none() && py::isinstance<py::dict>(inputs)) {
			for (auto item : inputs.cast<py::dict>()) {
				rvInputs.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
			}
		}
		auto opts = parsePyExecOptions(options, cancelToken);
		Autolang::ProgramValueResult res;
		{
			py::gil_scoped_release release;
			res = handle->runValue(rvInputs, opts);
		}
		return unwrapPyValueResult(res);
	}

	py::object callValue(const std::string &funcName, py::args args, py::kwargs kwargs) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Compiled program has been disposed");
		}
		std::vector<Autolang::RuntimeValue> rvArgs;
		rvArgs.reserve(args.size());
		for (py::handle a : args) rvArgs.push_back(pyObjToRuntimeValue(a));
		py::object optsObj = kwargs.contains("options") ? py::object(kwargs["options"]) : py::none();
		py::object tokObj = kwargs.contains("cancel_token") ? py::object(kwargs["cancel_token"]) : py::none();
		auto opts = parsePyExecOptions(optsObj, tokObj);
		Autolang::ProgramValueResult res;
		{
			py::gil_scoped_release release;
			res = handle->callValue(funcName, rvArgs, opts);
		}
		return unwrapPyValueResult(res);
	}

	py::dict runBatch(py::sequence inputsBatch, py::object options, py::object cancelToken) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Compiled program has been disposed");
		}
		std::vector<std::map<std::string, Autolang::RuntimeValue>> batch;
		batch.reserve(py::len(inputsBatch));
		for (py::handle row : inputsBatch) {
			std::map<std::string, Autolang::RuntimeValue> rvInputs;
			if (!row.is_none()) {
				if (!py::isinstance<py::dict>(row)) {
					throw py::type_error("Each batch input item must be a dict");
				}
				for (auto item : row.cast<py::dict>()) {
					rvInputs.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
				}
			}
			batch.push_back(std::move(rvInputs));
		}
		auto opts = parsePyBatchOptions(options, cancelToken);
		Autolang::BatchExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->runBatch(batch, opts);
		}
		return batchResultToPyDict(res);
	}

	py::dict callBatch(const std::string &funcName, py::sequence argsBatch,
	                   py::object options, py::object cancelToken) {
		if (!handle) {
			throw Autolang::HostCallError("AL_PROGRAM_DISPOSED: Compiled program has been disposed");
		}
		std::vector<std::vector<Autolang::RuntimeValue>> batch;
		batch.reserve(py::len(argsBatch));
		for (py::handle row : argsBatch) {
			std::vector<Autolang::RuntimeValue> rvArgs;
			if (py::isinstance<py::list>(row) || py::isinstance<py::tuple>(row)) {
				rvArgs.reserve(py::len(row));
				for (py::handle a : row) rvArgs.push_back(pyObjToRuntimeValue(a));
			} else {
				throw py::type_error("Each batch item must be a list or tuple of arguments");
			}
			batch.push_back(std::move(rvArgs));
		}
		auto opts = parsePyBatchOptions(options, cancelToken);
		Autolang::BatchExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->callBatch(funcName, batch, opts);
		}
		return batchResultToPyDict(res);
	}

	py::dict call(const std::string &funcName, py::args args, py::kwargs kwargs) {
		if (!handle) {
			Autolang::ProgramExecutionResult r;
			r.errorCode = "AL_PROGRAM_DISPOSED";
			r.errorMessage = "Compiled program has been disposed";
			return execResultToPyDict(r);
		}
		std::vector<Autolang::RuntimeValue> rvArgs;
		rvArgs.reserve(args.size());
		for (py::handle a : args) rvArgs.push_back(pyObjToRuntimeValue(a));
		py::object optsObj = kwargs.contains("options") ? py::object(kwargs["options"]) : py::none();
		py::object tokObj = kwargs.contains("cancel_token") ? py::object(kwargs["cancel_token"]) : py::none();
		auto opts = parsePyExecOptions(optsObj, tokObj);
		Autolang::ProgramExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->call(funcName, rvArgs, opts);
		}
		return execResultToPyDict(res);
	}

	py::dict callNamed(const std::string &funcName, py::dict namedArgs,
	                   py::object options, py::object cancelToken) {
		if (!handle) {
			Autolang::ProgramExecutionResult r;
			r.errorCode = "AL_PROGRAM_DISPOSED";
			r.errorMessage = "Compiled program has been disposed";
			return execResultToPyDict(r);
		}
		std::map<std::string, Autolang::RuntimeValue> rvNamed;
		for (auto item : namedArgs) {
			rvNamed.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
		}
		auto opts = parsePyExecOptions(options, cancelToken);
		Autolang::ProgramExecutionResult res;
		{
			py::gil_scoped_release release;
			res = handle->callNamed(funcName, rvNamed, opts);
		}
		return execResultToPyDict(res);
	}

	py::object getFunction(const std::string &funcName, py::object argCount) {
		if (!handle) return py::none();
		std::optional<uint32_t> ac;
		if (!argCount.is_none()) ac = argCount.cast<uint32_t>();
		auto fn = handle->getFunction(funcName, ac);
		if (!fn) return py::none();
		return py::cast(new PyProgramFunction(std::move(fn)),
		                py::return_value_policy::take_ownership);
	}

	py::dict dryRun(py::object inputs, py::object options, py::object cancelToken) {
		if (!handle) {
			Autolang::ProgramDryRunResult dr;
			dr.errorCode = "AL_PROGRAM_DISPOSED";
			dr.errorMessage = "Compiled program has been disposed";
			return dryRunResultToPyDict(dr);
		}
		std::map<std::string, Autolang::RuntimeValue> rvInputs;
		if (!inputs.is_none() && py::isinstance<py::dict>(inputs)) {
			for (auto item : inputs.cast<py::dict>()) {
				rvInputs.emplace(item.first.cast<std::string>(), pyObjToRuntimeValue(item.second));
			}
		}
		Autolang::ProgramDryRunOptions opts;
		if (!options.is_none()) {
			py::module_ json_mod = py::module_::import("json");
			std::string s = json_mod.attr("dumps")(options).cast<std::string>();
			opts = Autolang::ProgramJson::parseDryRunOptions(nlohmann::json::parse(s));
		}
		if (!cancelToken.is_none()) {
			opts.cancelToken = cancelToken.cast<Autolang::CancellationToken>();
		}
		Autolang::ProgramDryRunResult dr;
		{
			py::gil_scoped_release release;
			dr = handle->dryRun(rvInputs, opts);
		}
		return dryRunResultToPyDict(dr);
	}

	py::dict introspect() const {
		py::module_ json_mod = py::module_::import("json");
		if (!handle) return py::dict();
		return json_mod.attr("loads")(
		    Autolang::ProgramJson::introspectionToJson(handle->introspect()).dump());
	}

	py::dict getCounters() const {
		py::module_ json_mod = py::module_::import("json");
		if (!handle) return py::dict();
		return json_mod.attr("loads")(
		    Autolang::ProgramJson::countersToJson(handle->getCounters()).dump());
	}
};

PYBIND11_MODULE(autolang, m) {
	py::register_exception<Autolang::HostCallError>(m, "CallError",
	                                                PyExc_RuntimeError);
	m.attr("ProgramException") = py::reinterpret_steal<py::object>(
	    PyErr_NewException("autolang.ProgramException", PyExc_RuntimeError,
	                       nullptr));
	Autolang::pyFunctionExporter = exportFunction;
	py::class_<HeldFunction>(m, "Function")
	    .def("__call__", &HeldFunction::call)
	    .def("isAlive", &HeldFunction::isAlive)
	    .def("getParamCount", &HeldFunction::getParamCount)
	    .def("release", &HeldFunction::release);
	py::class_<PyProgramFunction>(m, "ProgramFunction")
	    .def("is_valid", &PyProgramFunction::isValid)
	    .def("info", &PyProgramFunction::info)
	    .def("call", &PyProgramFunction::call)
	    .def("call_value", &PyProgramFunction::callValue)
	    .def("call_batch", &PyProgramFunction::callBatch,
	         py::arg("args_batch"), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("call_named", &PyProgramFunction::callNamed,
	         py::arg("named_args"), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("__call__", &PyProgramFunction::call)
	    .def("dispose", &PyProgramFunction::dispose);
	py::class_<PyCompiledProgram>(m, "CompiledProgram")
	    .def("is_valid", &PyCompiledProgram::isValid)
	    .def("run", &PyCompiledProgram::run,
	         py::arg("inputs") = py::none(), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("run_value", &PyCompiledProgram::runValue,
	         py::arg("inputs") = py::none(), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("run_batch", &PyCompiledProgram::runBatch,
	         py::arg("inputs_batch"), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("call", &PyCompiledProgram::call)
	    .def("call_value", &PyCompiledProgram::callValue)
	    .def("call_batch", &PyCompiledProgram::callBatch,
	         py::arg("name"), py::arg("args_batch"),
	         py::arg("options") = py::none(), py::arg("cancel_token") = py::none())
	    .def("call_named", &PyCompiledProgram::callNamed,
	         py::arg("name"), py::arg("named_args"),
	         py::arg("options") = py::none(), py::arg("cancel_token") = py::none())
	    .def("get_function", &PyCompiledProgram::getFunction,
	         py::arg("name"), py::arg("arg_count") = py::none())
	    .def("dry_run", &PyCompiledProgram::dryRun,
	         py::arg("inputs") = py::none(), py::arg("options") = py::none(),
	         py::arg("cancel_token") = py::none())
	    .def("introspect", &PyCompiledProgram::introspect)
	    .def("get_counters", &PyCompiledProgram::getCounters)
	    .def("dispose", &PyCompiledProgram::dispose)
	    .def("__enter__", &PyCompiledProgram::enter, py::return_value_policy::reference)
	    .def("__exit__", &PyCompiledProgram::exit);
	py::class_<Autolang::CancellationToken>(m, "CancellationToken")
	    .def(py::init<>())
	    .def_static("create", &Autolang::CancellationToken::create)
	    .def("cancel", &Autolang::CancellationToken::cancel)
	    .def("reset", &Autolang::CancellationToken::reset)
	    .def("is_cancelled", &Autolang::CancellationToken::isCancelled)
	    .def("isCancelled", &Autolang::CancellationToken::isCancelled);

	py::class_<CompilerWrapper>(m, "ACompiler")
	    .def(py::init([](py::object config) {
		    std::string configJson = "{}";
		    if (!config.is_none()) {
			    if (py::isinstance<py::str>(config)) {
				    configJson = config.cast<std::string>();
			    } else if (py::isinstance<py::dict>(config)) {
				    py::object json_mod = py::module_::import("json");
				    configJson = json_mod.attr("dumps")(config).cast<std::string>();
			    }
		    }
		    return new CompilerWrapper(configJson);
	    }), py::arg("config") = "{}")
	    .def("compileAndRun", afterCheck(&CompilerWrapper::compileAndRun),
	         py::arg("path"), py::arg("data"))
	    .def("run", afterCheck(&CompilerWrapper::run))
	    .def("compile", afterCheck(&CompilerWrapper::compile),
	         py::arg("path"), py::arg("data"))
	    .def("refresh", afterCheck(&CompilerWrapper::refresh))
	    .def("setOnError", afterCheck(&CompilerWrapper::setOnError),
	         py::arg("func"))
	    .def("setOnWarning", afterCheck(&CompilerWrapper::setOnWarning),
	         py::arg("func"))
	    .def("setKotlinCompat", afterCheck(&CompilerWrapper::setKotlinCompat),
	         py::arg("enable"))
	    .def("setStrictMode", afterCheck(&CompilerWrapper::setStrictMode),
	         py::arg("enable"))
	    .def("getStrictMode", afterCheck(&CompilerWrapper::getStrictMode))
	    .def("setShowWarnings", afterCheck(&CompilerWrapper::setShowWarnings),
	         py::arg("enable"))
	    .def("getShowWarnings", afterCheck(&CompilerWrapper::getShowWarnings))
	    .def("setAllowImplicitVarDeclaration", afterCheck(&CompilerWrapper::setAllowImplicitVarDeclaration),
	         py::arg("enable"))
	    .def("getAllowImplicitVarDeclaration", afterCheck(&CompilerWrapper::getAllowImplicitVarDeclaration))
	    .def("setMainSourceConfig", afterCheck(&CompilerWrapper::setMainSourceConfig),
	         py::arg("allowLateinitKeyword"), py::arg("allowNonNullAssertion"))
	    .def("setLimitOpcodeCount", afterCheck(&CompilerWrapper::setLimitOpcodeCount),
	         py::arg("count"))
	    .def("getLimitOpcodeCount", afterCheck(&CompilerWrapper::getLimitOpcodeCount))
	    .def("setMaxManagedMemory", afterCheck(&CompilerWrapper::setMaxManagedMemory),
	         py::arg("limit"))
	    .def("getMaxManagedMemory", afterCheck(&CompilerWrapper::getMaxManagedMemory))
	    .def("getCurrentManagedMemory", afterCheck(&CompilerWrapper::getCurrentManagedMemory))
	    .def("setEnableGC", afterCheck(&CompilerWrapper::setEnableGC),
	         py::arg("enable"))
	    .def("getEnableGC", afterCheck(&CompilerWrapper::getEnableGC))
	    .def("collectGarbage", afterCheck(&CompilerWrapper::collectGarbage))
	    .def("setKeepAliveAfterRun",
	         afterCheck(&CompilerWrapper::setKeepAliveAfterRun), py::arg("enable"))
	    .def("getKeepAliveAfterRun",
	         afterCheck(&CompilerWrapper::getKeepAliveAfterRun))
	    .def("isProgramAlive", afterCheck(&CompilerWrapper::isProgramAlive))
	    .def("releaseProgram", afterCheck(&CompilerWrapper::releaseProgram))
	    .def("callFunction",
	         [](CompilerWrapper &self, const std::string &name, py::args args) {
		         self.waitForCheck().unlock();
		         return self.callFromPython(
		             args, [&](uint32_t count, const Autolang::HostArgument &argument,
		                       const Autolang::HostReturn &onReturn) {
			             return self.compiler.callFunction(name, count, argument,
			                                               onReturn);
		             });
	         },
	         py::arg("name"))
	    .def("callFunctionById",
	         [](CompilerWrapper &self, uint32_t functionId, py::args args) {
		         self.waitForCheck().unlock();
		         return self.callFromPython(
		             args, [&](uint32_t count, const Autolang::HostArgument &argument,
		                       const Autolang::HostReturn &onReturn) {
			             return self.compiler.callFunctionById(functionId, count,
			                                                   argument, onReturn);
		             });
	         },
	         py::arg("functionId"))
	    .def("setExecutionTimeoutMs", afterCheck(&CompilerWrapper::setExecutionTimeoutMs),
	         py::arg("ms"))
	    .def("getExecutionTimeoutMs", afterCheck(&CompilerWrapper::getExecutionTimeoutMs))
	    .def("clearDomainRules", afterCheck(&CompilerWrapper::clearDomainRules))
	    .def("addDomainRule", afterCheck(&CompilerWrapper::addDomainRule),
	         py::arg("type"), py::arg("value"))
	    .def("applyDomainRules", afterCheck(&CompilerWrapper::applyDomainRules))
	    .def("loadBuiltInLibraries", afterCheck(&CompilerWrapper::loadBuiltInFunctions))
	    .def("setAllowFileRead", afterCheck(&CompilerWrapper::setAllowFileRead),
	         py::arg("allow"))
	    .def("setAllowFileWrite", afterCheck(&CompilerWrapper::setAllowFileWrite),
	         py::arg("allow"))
	    .def("setAllowFileDelete", afterCheck(&CompilerWrapper::setAllowFileDelete),
	         py::arg("allow"))
	    .def("clearPathRules", afterCheck(&CompilerWrapper::clearPathRules))
	    .def("addPathRule", afterCheck(&CompilerWrapper::addPathRule),
	         py::arg("type"), py::arg("value"))
	    .def("applyPathRules", afterCheck(&CompilerWrapper::applyPathRules))
	    .def("setFileBasePath", afterCheck(&CompilerWrapper::setFileBasePath),
	         py::arg("path"))
	    .def("getOutput", afterCheck(&CompilerWrapper::getOutput))
	    .def("setOutput", afterCheck(&CompilerWrapper::setOutput),
	         py::arg("output"))
	    .def("clearOutput", afterCheck(&CompilerWrapper::clearOutput))
	    .def("registerBuiltInLibrary", afterCheck(&CompilerWrapper::registerBuiltInLibraryConfig),
	         py::arg("name"), py::arg("data"),
	         py::arg("config") = py::dict(),
	         py::arg("mapFunction") = py::none())
	    .def("registerBuiltInLibrary", afterCheck(&CompilerWrapper::registerBuiltInLibrary),
	         py::arg("name"), py::arg("data"),
	         py::arg("autoImport"),
	         py::arg("allowLateinitKeyword"),
	         py::arg("allowNonNullAssertion"),
	         py::arg("mapFunction") = py::none())
	    .def("isAvailableType", afterCheck(&CompilerWrapper::isAvailableType),
	         py::arg("name"))
	    .def("isAvailableFunction", afterCheck(&CompilerWrapper::isAvailableFunction),
	         py::arg("name"))
	    .def("isAvailableClass", afterCheck(&CompilerWrapper::isAvailableClass),
	         py::arg("name"))
	    .def("isAvailableGlobalVariable", afterCheck(&CompilerWrapper::isAvailableGlobalVariable),
	         py::arg("name"))
	    // 1. Phân giải thành viên lớp & kiểu dữ liệu
	    .def("getTypeCount", afterCheck(&CompilerWrapper::getTypeCount))
	    .def("getTypeIdAt", afterCheck(&CompilerWrapper::getTypeIdAt),
	         py::arg("index"))
	    .def("getTypeNameById", afterCheck(&CompilerWrapper::getTypeNameById),
	         py::arg("type_id"))
	    .def("getTypeId", afterCheck(&CompilerWrapper::getTypeId),
	         py::arg("type_name"))
	    .def("isAvailableMember", afterCheck(&CompilerWrapper::isAvailableMember),
	         py::arg("target_type"), py::arg("member_name"))
	    .def("getMemberId", afterCheck(&CompilerWrapper::getMemberId),
	         py::arg("target_type"), py::arg("member_name"))
	    .def("getMemberIdByType", afterCheck(&CompilerWrapper::getMemberIdByType),
	         py::arg("type_id"), py::arg("member_name"))
	    .def("getMemberIdAt", afterCheck(&CompilerWrapper::getMemberIdAt),
	         py::arg("type_id"), py::arg("index"))
	    .def("isMemberStatic", afterCheck(&CompilerWrapper::isMemberStatic),
	         py::arg("member_id"))
	    .def("isMemberMethod", afterCheck(&CompilerWrapper::isMemberMethod),
	         py::arg("member_id"))
	    .def("isMemberTrailingClosure", afterCheck(&CompilerWrapper::isMemberTrailingClosure),
	         py::arg("member_id"))
	    .def("getMemberReturnType", afterCheck(&CompilerWrapper::getMemberReturnType),
	         py::arg("member_id"))
	    .def("getMemberParamCount", afterCheck(&CompilerWrapper::getMemberParamCount),
	         py::arg("member_id"))
	    .def("getMemberNameById", afterCheck(&CompilerWrapper::getMemberNameById),
	         py::arg("member_id"))
	    .def("getMemberCountByType", afterCheck(&CompilerWrapper::getMemberCountByType),
	         py::arg("type_id"))
	    .def("getMembersForType", afterCheck(&CompilerWrapper::getMembersForType),
	         py::arg("target_type"))
	    // 2. Thuộc tính biến toàn cục & chữ ký hàm
	    .def("getGlobalVariableId", afterCheck(&CompilerWrapper::getGlobalVariableId),
	         py::arg("var_name"))
	    .def("isGlobalVariableConst", afterCheck(&CompilerWrapper::isGlobalVariableConst),
	         py::arg("var_id"))
	    .def("getGlobalVariableType", afterCheck(&CompilerWrapper::getGlobalVariableType),
	         py::arg("var_id"))
	    .def("getFunctionCount", afterCheck(&CompilerWrapper::getFunctionCount))
	    .def("getFunctionIdAt", afterCheck(&CompilerWrapper::getFunctionIdAt),
	         py::arg("index"))
	    .def("getFunctionNameById", afterCheck(&CompilerWrapper::getFunctionNameById),
	         py::arg("func_id"))
	    .def("getFunctionId", afterCheck(&CompilerWrapper::getFunctionId),
	         py::arg("func_name"))
	    .def("getFunctionParamCount", afterCheck(&CompilerWrapper::getFunctionParamCount),
	         py::arg("func_name"))
	    .def("getFunctionParamCountById", afterCheck(&CompilerWrapper::getFunctionParamCountById),
	         py::arg("func_id"))
	    .def("getFunctionReturnType", afterCheck(&CompilerWrapper::getFunctionReturnType),
	         py::arg("func_name"))
	    .def("getFunctionReturnTypeById", afterCheck(&CompilerWrapper::getFunctionReturnTypeById),
	         py::arg("func_id"))
	    .def("hasTrailingClosure", afterCheck(&CompilerWrapper::hasTrailingClosure),
	         py::arg("func_name"))
	    .def("isFunctionTrailingClosure", afterCheck(&CompilerWrapper::isFunctionTrailingClosure),
	         py::arg("func_id"))
	    .def("hasCompilerError", afterCheck(&CompilerWrapper::hasCompilerError))
	    .def("hasError", afterCheck(&CompilerWrapper::hasError))
	    .def("throwException", afterCheck(&CompilerWrapper::throwException),
	         py::arg("message"))
	    .def("getException", afterCheck(&CompilerWrapper::getException))
	    .def("hasException", afterCheck(&CompilerWrapper::hasException))
	    // P7. API phản chiếu metadata đầy đủ
	    .def("getLibraries", afterCheck(&CompilerWrapper::getLibraries))
	    .def("getClasses", afterCheck(&CompilerWrapper::getClasses))
	    .def("getClass", afterCheck(&CompilerWrapper::getClass), py::arg("class_id"))
	    .def("getFunctions", afterCheck(&CompilerWrapper::getFunctions))
	    .def("getFunction", afterCheck(&CompilerWrapper::getFunction), py::arg("func_id"))
	    .def("getAliases", afterCheck(&CompilerWrapper::getAliases))
	    .def("getIntrinsicFunctions", afterCheck(&CompilerWrapper::getIntrinsicFunctions))
	    .def("getScopeFunctions", afterCheck(&CompilerWrapper::getScopeFunctions))
	    // P13. API hỏi ngữ nghĩa cho mã người dùng
	    .def("checkScript", &CompilerWrapper::checkScript, py::arg("code"))
	    .def("checkPartialScript", &CompilerWrapper::checkPartialScript, py::arg("code"))
	    .def("getCompletions", &CompilerWrapper::getCompletions, py::arg("code"), py::arg("line"), py::arg("col"))
	    .def("getSignatureHelp", &CompilerWrapper::getSignatureHelp, py::arg("code"), py::arg("line"), py::arg("col"))
	    .def("getScriptSymbols", afterCheck(&CompilerWrapper::getScriptSymbols), py::arg("code"))
	    .def("typeOf", afterCheck(&CompilerWrapper::typeOf), py::arg("code"), py::arg("line"), py::arg("col"))
	    .def("scopeAt", afterCheck(&CompilerWrapper::scopeAt), py::arg("code"), py::arg("line"), py::arg("col"))
	    // Runtime Intelligence APIs
	    .def("compile_and_run_with_token", afterCheck(&CompilerWrapper::compileAndRunWithToken),
	         py::arg("path"), py::arg("data"), py::arg("token"))
	    .def("get_execution_report", afterCheck(&CompilerWrapper::getExecutionReport))
	    .def("getExecutionReport", afterCheck(&CompilerWrapper::getExecutionReport))
	    .def("get_execution_report_json", afterCheck(&CompilerWrapper::getExecutionReportJson))
	    .def("set_collect_detailed_metrics", afterCheck(&CompilerWrapper::setCollectDetailedMetrics),
	         py::arg("enable"))
	    .def("get_collect_detailed_metrics", afterCheck(&CompilerWrapper::getCollectDetailedMetrics))
	    .def("set_max_native_calls", afterCheck(&CompilerWrapper::setMaxNativeCalls),
	         py::arg("limit") = py::none())
	    .def("get_max_native_calls", afterCheck(&CompilerWrapper::getMaxNativeCalls))
	    .def("set_native_function_limit", afterCheck(&CompilerWrapper::setNativeFunctionLimit),
	         py::arg("name"), py::arg("limit"))
	    .def("clear_native_call_limits", afterCheck(&CompilerWrapper::clearNativeCallLimits))
	    .def("set_native_call_limits", afterCheck(&CompilerWrapper::setNativeCallLimits),
	         py::arg("config"))
	    .def("create_cancellation_token", afterCheck(&CompilerWrapper::createCancellationToken))
	    .def("request_cancel", &CompilerWrapper::requestCancel)
	    .def("requestCancel", &CompilerWrapper::requestCancel)
	    .def("reset_cancel", &CompilerWrapper::resetCancel)
	    .def("is_cancelled", &CompilerWrapper::isCancelled)
	    .def("export_api_schema", afterCheck(&CompilerWrapper::exportApiSchema),
	         py::arg("options") = py::none())
	    .def("exportApiSchema", afterCheck(&CompilerWrapper::exportApiSchema),
	         py::arg("options") = py::none())
	    .def("export_api_markdown", afterCheck(&CompilerWrapper::exportApiMarkdown),
	         py::arg("options") = py::none())
	    .def("exportApiMarkdown", afterCheck(&CompilerWrapper::exportApiMarkdown),
	         py::arg("options") = py::none())
	    .def("export_compact_schema", afterCheck(&CompilerWrapper::exportCompactSchema),
	         py::arg("options") = py::none())
	    .def("exportCompactSchema", afterCheck(&CompilerWrapper::exportCompactSchema),
	         py::arg("options") = py::none())
	    .def("get_structured_diagnostics", afterCheck(&CompilerWrapper::getStructuredDiagnostics))
	    .def("getStructuredDiagnostics", afterCheck(&CompilerWrapper::getStructuredDiagnostics))
	    .def("get_structured_diagnostics_json", afterCheck(&CompilerWrapper::getStructuredDiagnosticsJson))
	    // AI Developer Experience APIs
	    .def("set_trace_config", afterCheck(&CompilerWrapper::setTraceConfig), py::arg("config"))
	    .def("get_execution_trace", afterCheck(&CompilerWrapper::getExecutionTrace))
	    .def("get_execution_trace_json", afterCheck(&CompilerWrapper::getExecutionTraceJson))
	    .def("clear_execution_trace", afterCheck(&CompilerWrapper::clearExecutionTrace))
	    .def("register_native_metadata", afterCheck(&CompilerWrapper::registerNativeMetadata), py::arg("metadata"))
	    .def("clear_native_metadata", afterCheck(&CompilerWrapper::clearNativeMetadata))
	    .def("set_capability_policy", afterCheck(&CompilerWrapper::setCapabilityPolicy), py::arg("policy"))
	    .def("allow_capability", afterCheck(&CompilerWrapper::allowCapability), py::arg("capability"))
	    .def("clear_capability_policy", afterCheck(&CompilerWrapper::clearCapabilityPolicy))
	    .def("analyze", afterCheck(&CompilerWrapper::analyze), py::arg("path"), py::arg("code"))
	    .def("get_dependencies", afterCheck(&CompilerWrapper::getDependencies), py::arg("analysis_id") = 0)
	    .def("get_required_capabilities", afterCheck(&CompilerWrapper::getRequiredCapabilities), py::arg("analysis_id") = 0)
	    .def("get_side_effects", afterCheck(&CompilerWrapper::getSideEffects), py::arg("analysis_id") = 0)
	    .def("dispose_analysis", afterCheck(&CompilerWrapper::disposeAnalysis), py::arg("analysis_id") = 0)
	    .def("set_native_mock", afterCheck(&CompilerWrapper::setNativeMock), py::arg("name"), py::arg("value"))
	    .def("clear_native_mocks", afterCheck(&CompilerWrapper::clearNativeMocks))
	    .def("dry_run", afterCheck(&CompilerWrapper::dryRun), py::arg("path"), py::arg("code"), py::arg("options") = py::none())
	    .def("format", &CompilerWrapper::formatCode, py::arg("source"), py::arg("options") = py::none())
	    .def("format_range", &CompilerWrapper::formatCodeRange, py::arg("source"), py::arg("start_line"), py::arg("end_line"), py::arg("options") = py::none())
	    .def("lint", afterCheck(&CompilerWrapper::lint), py::arg("path"), py::arg("source"))
	    .def("get_code_actions", afterCheck(&CompilerWrapper::getCodeActions), py::arg("path"), py::arg("source"), py::arg("start_line") = 0, py::arg("end_line") = 0)
	    .def("compile_program", [](CompilerWrapper &self,
	                               const std::string &source,
	                               py::object inputs,
	                               const std::string &entryPoint,
	                               const std::string &path,
	                               bool strictInputs) -> py::object {
		    auto lock = self.waitForCheck();
		    Autolang::ProgramCompileOptions opts;
		    opts.entryPoint = entryPoint;
		    opts.strictInputs = strictInputs;
		    if (!inputs.is_none() && py::isinstance<py::dict>(inputs)) {
			    for (auto item : inputs.cast<py::dict>()) {
				    Autolang::ProgramInputDecl decl;
				    decl.name = item.first.cast<std::string>();
				    if (py::isinstance<py::str>(item.second)) {
					    decl.typeExpr = item.second.cast<std::string>();
				    } else if (py::isinstance<py::dict>(item.second)) {
					    auto d = item.second.cast<py::dict>();
					    if (d.contains("type")) decl.typeExpr = d["type"].cast<std::string>();
					    if (d.contains("required")) decl.required = d["required"].cast<bool>();
					    if (d.contains("default")) {
						    decl.defaultValue = pyObjToRuntimeValue(d["default"]);
						    decl.required = false;
					    }
				    }
				    opts.inputs.push_back(std::move(decl));
			    }
		    }
		    auto handle = self.compiler.compileProgram(source, opts, path);
		    if (!handle) {
			    std::string err = self.compiler.getLastError();
			    if (err.empty()) err = "Compilation failed";
			    throw std::runtime_error(err);
		    }
		    return py::cast(new PyCompiledProgram(std::move(handle)),
		                    py::return_value_policy::take_ownership);
	    }, py::arg("source"), py::arg("inputs") = py::none(),
	       py::arg("entry_point") = "", py::arg("path") = "main.atl",
	       py::arg("strict_inputs") = true);

	// Cấp module
	m.def("checkScript", [](const std::string &code) {
		CompilerWrapper w;
		return w.checkScript(code);
	}, py::arg("code"));

	m.def("checkPartialScript", [](const std::string &code) {
		CompilerWrapper w;
		return w.checkPartialScript(code);
	}, py::arg("code"));

	m.def("getScriptSymbols", [](const std::string &code) {
		CompilerWrapper w;
		return w.getScriptSymbols(code);
	}, py::arg("code"));

	m.def("typeOf", [](const std::string &code, uint32_t line, uint32_t col) {
		CompilerWrapper w;
		return w.typeOf(code, line, col);
	}, py::arg("code"), py::arg("line"), py::arg("col"));

	m.def("scopeAt", [](const std::string &code, uint32_t line, uint32_t col) {
		CompilerWrapper w;
		return w.scopeAt(code, line, col);
	}, py::arg("code"), py::arg("line"), py::arg("col"));
}