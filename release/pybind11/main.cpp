#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#define __PYBIND11__ 1

#include "backend/vm/ANotifier.hpp"
#include "shared/ANativeFunctionData.hpp"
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
			bool result = compiler.compileAndRun(
			    path.c_str(), data.c_str(), mainSourceConfig);
			std::cerr.rdbuf(old);
			return result && !compiler.hasException();
		} catch (const Autolang::HostCallError &) {
			std::cerr.rdbuf(old);
			throw;
		} catch (const std::exception &e) {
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
	    .def("scopeAt", afterCheck(&CompilerWrapper::scopeAt), py::arg("code"), py::arg("line"), py::arg("col"));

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