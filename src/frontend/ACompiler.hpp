#ifndef ACOMPILER_HPP
#define ACOMPILER_HPP

#include "frontend/HostCall.hpp"
#include "frontend/ProgramHandle.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/FunctionEvent.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/reflection/ReflectionMeta.hpp"
#include "frontend/reflection/ScriptAnalysis.hpp"
#include "shared/ANativeFunctionData.hpp"
#include "shared/ExecutionTrace.hpp"
#include "shared/NativeMetadata.hpp"
#include "shared/NativeMock.hpp"
#include "shared/RuntimeIntelligence.hpp"
#include <iostream>
#include <map>
#include <memory>
#include <optional>

namespace Autolang {

enum class CompilerState { CT_READY, CT_ERROR, CT_ANALYZED, CT_BYTECODE_READY };

enum class AllowRuleType {
	PLAIN_PREFIX = 0, // Plain string prefix match (special chars escaped automatically)
	REGEX        = 1  // Full ECMAScript regex pattern
};

struct AllowRule {
	AllowRuleType type;
	std::string   value;
	AllowRule(AllowRuleType type, std::string value)
	    : type(type), value(std::move(value)) {}
};

enum LibraryFlags : uint32_t {
	IS_BUILT_IN = 1u << 0,
	AUTO_IMPORT = 1u << 1,
	IS_MAIN_LIB = 1u << 2,
	IS_FILE = 1u << 3,
#ifdef __PYBIND11__
	IS_PY_BRIDGE = 1u << 4,
#else
	IS_JS_BRIDGE = 1u << 4,
#endif
	ALLOW_LATEINIT_KEYWORD = 1u << 5,
	ALLOW_NON_NULL_ASSERTION = 1u << 6,
	// Chỉ đăng ký để kiểm tra: hàm @native không cần hàm chủ, gọi thật thì ném ngoại lệ
	CHECK_ONLY = 1u << 7,
	// Đánh dấu thư viện chuẩn nội bộ do compiler tự nạp
	IS_STANDARD_LIB = 1u << 8
};

static const ANativeMap EMPTY_NATIVE_MAP;

struct LibraryConfig {
	bool autoImport;
	bool allowLateinitKeyword;
	bool allowNonNullAssertion;
	bool checkOnly;
	LibraryConfig(bool autoImport = false, bool allowLateinitKeyword = true,
	              bool allowNonNullAssertion = true, bool checkOnly = false)
	    : autoImport(autoImport), allowLateinitKeyword(allowLateinitKeyword),
	      allowNonNullAssertion(allowNonNullAssertion), checkOnly(checkOnly) {}
};

struct LibraryData {
	std::string path;
	Lexer::Context lexerContext;
	HashMap<std::string, LibraryData *> dependencies;
	ANativeMap nativeFuncMap;
	std::string rawData;
	uint32_t flags;
	LibraryData(std::string path, uint32_t flags,
	            ANativeMap nativeFuncMap = EMPTY_NATIVE_MAP)
	    : path(std::move(path)), nativeFuncMap(std::move(nativeFuncMap)),
	      flags(flags) {}
	// Hàm chủ của @native("name"); nullptr nếu chưa đăng ký
	ANativeFunctionData *findNativeFunction(const std::string &name);
	~LibraryData() {
#if defined(__EMSCRIPTEN__) || defined(__PYBIND11__)
		for (auto &[k, v] : nativeFuncMap) {
#ifdef __EMSCRIPTEN__
			if ((flags & IS_JS_BRIDGE) && v.type == ANativeFunctionType::JS_FUNCTION && v.jsFunction) {
				delete v.jsFunction;
				v.jsFunction = nullptr;
			}
#elif __PYBIND11__
			if ((flags & IS_PY_BRIDGE) && v.type == ANativeFunctionType::PY_FUNCTION && v.pyFunction) {
				delete v.pyFunction;
				v.pyFunction = nullptr;
			}
#endif
		}
#endif
	}
};

struct ACompilerConfig {
#ifndef NO_INCLUDE_LIBS_FILE
	bool addStdFile = true;
#endif
#ifndef NO_INCLUDE_LIBS_REGEX
	bool addStdRegex = true;
#endif
#ifndef NO_INCLUDE_LIBS_JSON
	bool addStdJson = true;
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
	bool addStdHttp = true;
#endif
	bool addStdMath = true;
	bool addStdBytes = true;
	bool addStdDate = true;
	bool enableKotlinCompat = true;
	bool strictMode = false;
	bool showWarnings = false;
	bool allowImplicitVarDeclaration = true;
	bool outputJsonDiagnostics = false;
	bool enableGC = false;
	// Keep globals and objects after a successful run, see setKeepAliveAfterRun
	bool keepAliveAfterRun = false;
};

class ACompiler {
  public:
	LibraryData *mainSource = nullptr;
	ParserContext parserContext;
	CompilerState state = CompilerState::CT_READY;
	bool loadedMainSource = false;
	bool loadedBuiltIn = false;
	bool shouldRefresh = false;

	const char* exceptionMessage = nullptr;
	std::optional<ExceptionInfo> lastExceptionInfo;

	std::vector<std::unique_ptr<LibraryData>> generatedLibraries;
	std::vector<std::unique_ptr<LibraryData>> builtInLibraries;
	// Số thư viện do chính compiler nạp; từ vị trí này trở đi là thư viện do người dùng đăng ký
	size_t standardLibraryCount = 0;
	HashMap<std::string, LibraryData *> autoImportMap;
	HashMap<std::string, Offset> generatedLibraryMap;
	HashMap<std::string, Offset> builtInLibrariesMap;
	// Add built in library
	void loadSource(LibraryData *library);
	void lexerTextToToken(LibraryData *library);
	void loadMainSource(LibraryData *library);
	void loadMainSource(
	    const char *path, LibraryConfig config = LibraryConfig(),
	    const ANativeMap &nativeFuncMap = Autolang::EMPTY_NATIVE_MAP);
	void loadMainSource(
	    const char *path, const char *data,
	    LibraryConfig config = LibraryConfig(),
	    const ANativeMap &nativeFuncMap = Autolang::EMPTY_NATIVE_MAP);
	LibraryData *requestImport(LibraryData *currentLibrary, const char *path);

	AVM vm = AVM(false);
	ACompiler(ACompilerConfig config = ACompilerConfig());
	~ACompiler();
	inline Autolang::CompilerState getState() { return state; }
	void refresh();
	inline void reset() { refresh(); }

	LibraryData *
	registerBuiltInLibrary(const char *path,
	                       LibraryConfig config = LibraryConfig(),
	                       const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	LibraryData *
	registerBuiltInLibrary(const char *path, const char *data,
	                       LibraryConfig config = LibraryConfig(),
	                       const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);

	inline LibraryData *
	registerBuiltInLibrary(const std::string &path,
	                       LibraryConfig config = LibraryConfig(),
	                       const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return registerBuiltInLibrary(path.c_str(), config, nativeFuncMap);
	}
	inline LibraryData *
	registerBuiltInLibrary(const std::string &path, const std::string &data,
	                       LibraryConfig config = LibraryConfig(),
	                       const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return registerBuiltInLibrary(path.c_str(), data.c_str(), config, nativeFuncMap);
	}
	inline bool registerLibraryFunction(const std::string &libraryPath,
	                                    const std::string &functionName,
	                                    ANativeLambdaFunction func) {
		auto it = builtInLibrariesMap.find(libraryPath);
		if (it != builtInLibrariesMap.end()) {
			builtInLibraries[it->second]->nativeFuncMap[functionName] =
			    ANativeFunctionData(std::move(func));
			bumpLibraryGeneration();
			invalidateBaseline();
			return true;
		}
		return false;
	}

	// ---- Compiled Program Reuse, Typed Input/Output & Host Integration ----
	std::shared_ptr<ProgramHandle> compileProgram(
	    const std::string &source,
	    const ProgramCompileOptions &options = {},
	    const std::string &path = "main.atl",
	    const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	std::shared_ptr<ProgramHandle> compileProgramFile(
	    const std::string &path,
	    const ProgramCompileOptions &options = {},
	    const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);

	uint64_t getCompilerGeneration() const noexcept;
	uint64_t getLibraryGeneration() const noexcept;
	uint64_t getNativeBindingIndexRebuildCount() const noexcept {
		return nativeBindingIndex.rebuildCount;
	}
	uint64_t getNativeBindingFastHitCount() const noexcept {
		return nativeBindingIndex.fastHitCount;
	}
	size_t getNativeBindingIndexedNameCount() const noexcept {
		return nativeBindingIndex.nameToFunctionIds.size();
	}
	void bumpCompilerGeneration() noexcept;
	void bumpLibraryGeneration() noexcept;
	void invalidateNativeBindingIndex() noexcept;
	void rebuildNativeBindingIndex();

	struct NativeBindingIndex {
		bool valid = false;
		uint64_t programKey = 0;
		size_t functionsSize = 0;
		uint64_t metadataVersion = 0;
		uint64_t libraryGeneration = 0;
		uint64_t rebuildCount = 0;
		uint64_t fastHitCount = 0;

		bool metaBound = false;
		bool hasAnyMetaEntries = false;
		std::vector<FunctionId> hostNativeIds;
		std::vector<FunctionId> boundMetaIds;
		std::vector<FunctionId> boundMockIds;
		std::vector<FunctionId> boundLimitIds;
		// Maps qualifiedName, lib.qualified, @native name, bare name -> FunctionIds
		HashMap<std::string, std::vector<FunctionId>> nameToFunctionIds;
		// Only pointers shared by 2+ functions (aliases / wrappers)
		HashMap<ANativeFunctionData *, std::vector<FunctionId>> aliasGroups;
		// Pre-cached resolved metadata for functions with overrides + library defaults
		HashMap<std::string, uint32_t> libMetaIdByPath;
		std::vector<NativeFunctionMetadata> cachedMetaEntries;
		// Pairs (FunctionId, metaEntryIndex) for fast re-apply
		std::vector<std::pair<FunctionId, uint32_t>> cachedMetaBindings;
	};
	mutable NativeBindingIndex nativeBindingIndex;

	// ---- Precompiled / Reusable Standard Library Baseline ----
	std::unique_ptr<struct CompilerBaseline> baseline;
	bool isBaselineValid() const noexcept;
	uint64_t getStdlibBuildCount() const noexcept;
	uint64_t getBaselineReuseCount() const noexcept;
	size_t getBaselineNewClassesCount() const noexcept;
	size_t getBaselineNewFunctionsCount() const noexcept;
	size_t getBaselineAllClassDeclsCount() const noexcept;
	void invalidateBaseline();
	void buildBaseline();
	void rollbackToBaseline();

	void loadBuiltInFunctions();
	void generateBytecodes();
	void run();
	bool run(const CancellationToken &token);
	bool compileAndRun(const char *path, LibraryConfig config = LibraryConfig(),
	             const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	bool compileAndRun(const char *path, const char *data,
	             LibraryConfig config = LibraryConfig(),
	             const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	bool compileAndRun(const char *path, const char *data,
	             const CancellationToken &token,
	             LibraryConfig config = LibraryConfig(),
	             const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	bool compile(const char *path, LibraryConfig config = LibraryConfig(),
	             const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);
	bool compile(const char *path, const char *data,
	             LibraryConfig config = LibraryConfig(),
	             const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP);

	inline bool runSource(const std::string &source, const std::string &path = "main.atl",
	                      LibraryConfig config = LibraryConfig(),
	                      const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return compileAndRun(path.c_str(), source.c_str(), config, nativeFuncMap);
	}
	inline bool runFile(const std::string &path,
	                    LibraryConfig config = LibraryConfig(),
	                    const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return compileAndRun(path.c_str(), config, nativeFuncMap);
	}
	inline bool compileSource(const std::string &source, const std::string &path = "main.atl",
	                         LibraryConfig config = LibraryConfig(),
	                         const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return compile(path.c_str(), source.c_str(), config, nativeFuncMap);
	}
	inline bool compileFile(const std::string &path,
	                       LibraryConfig config = LibraryConfig(),
	                       const ANativeMap &nativeFuncMap = EMPTY_NATIVE_MAP) {
		return compile(path.c_str(), config, nativeFuncMap);
	}

#ifdef AUTOLANG_LIMIT_OPCODE
	void setLimitOpcodeCount(uint32_t limitOpcodeCount);
	uint32_t getLimitOpcodeCount();
#endif

	void setMaxManagedMemory(size_t limit);
	size_t getMaxManagedMemory();
	size_t getCurrentManagedMemory();

	void setEnableGC(bool enable);
	bool getEnableGC() const;
	size_t collectGarbage();

	// Gọi vào chương trình từ phía host sau khi chạy xong.
	// Khi bật, một lần chạy thành công giữ nguyên biến toàn cục và object để host
	// gọi tiếp. Chương trình được dọn khi run/compile/refresh lần sau, khi gọi
	// releaseProgram, hoặc khi một lời gọi vượt giới hạn (opcode, thời gian, bộ nhớ).
	inline void setKeepAliveAfterRun(bool enable) { host.keepAliveAfterRun = enable; }
	inline bool getKeepAliveAfterRun() const { return host.keepAliveAfterRun; }
	inline bool isProgramAlive() const { return host.alive; }
	void releaseProgram();
	// Mỗi lời gọi có giới hạn opcode và thời gian riêng, giới hạn bộ nhớ thì cộng dồn.
	// `name` là hàm toàn cục hoặc biến toàn cục đang giữ một function object
	HostCallResult callFunction(const std::string &name, uint32_t argumentCount,
	                            const HostArgument &argument,
	                            const HostReturn &onReturn);
	HostCallResult callFunctionById(uint32_t functionId, uint32_t argumentCount,
	                                const HostArgument &argument,
	                                const HostReturn &onReturn);
	// Giữ một function object cho host; trả về 0 nếu không giữ được
	HostFunctionHandle holdFunction(AObject *function);
	// Gọi được từ mọi luồng; object được nhả ở lời gọi hoặc lần gom rác kế tiếp
	void dropFunction(HostFunctionHandle handle);
	bool isFunctionHeld(HostFunctionHandle handle) const;
	int getHeldFunctionParamCount(HostFunctionHandle handle) const;
	HostCallResult callHeldFunction(HostFunctionHandle handle, uint32_t argumentCount,
	                                const HostArgument &argument,
	                                const HostReturn &onReturn);

	void setExecutionTimeoutMs(uint32_t executionTimeoutMs);
	uint32_t getExecutionTimeoutMs() const;

	// ---- Runtime Intelligence: Execution Report ----
	const ExecutionReport &getExecutionReport() const noexcept {
		return lastExecutionReport;
	}
	std::string getExecutionReportJson() const;
	void setCollectDetailedMetrics(bool enable);
	bool getCollectDetailedMetrics() const;

	// ---- Runtime Intelligence: Native Call Limits ----
	void setNativeCallLimits(const NativeCallLimitConfig &config);
	const NativeCallLimitConfig &getNativeCallLimits() const noexcept {
		return vm.nativeCallLimitConfig;
	}
	void setMaxNativeCalls(std::optional<uint64_t> limit);
	std::optional<uint64_t> getMaxNativeCalls() const noexcept {
		return vm.nativeCallLimitConfig.maxNativeCalls;
	}
	void setNativeFunctionLimit(const std::string &name, uint64_t limit);
	void clearNativeCallLimits();
	std::string bindAndValidateNativeLimits();

	// ---- Runtime Intelligence: Cancellation Token ----
	// Thread-safe: requestCancel() / resetCancel() / token.cancel() may be
	// invoked from another thread while run()/compileAndRun() is executing.
	CancellationToken createCancellationToken() const;
	void requestCancel();
	void resetCancel();
	bool isCancelled() const noexcept;

	// ---- Runtime Intelligence: API Schema Export ----
	std::string exportApiSchema(const ApiSchemaOptions &options = ApiSchemaOptions()) const;
	std::string exportApiMarkdown(const ApiSchemaOptions &options = ApiSchemaOptions()) const;
	std::string exportCompactSchema(const ApiSchemaOptions &options = ApiSchemaOptions()) const;

	// ---- Runtime Intelligence: Structured Diagnostics ----
	std::vector<Diagnostic> getStructuredDiagnostics() const;
	std::string getStructuredDiagnosticsJson() const;

	// ---- AI DX: Execution Trace (Phase B1) ----
	void setTraceConfig(const TraceConfig &config);
	void setTraceConfigJson(const std::string &configJson);
	const TraceConfig &getTraceConfig() const noexcept { return vm.traceConfig; }
	const ExecutionTrace &getExecutionTrace() const noexcept { return vm.executionTrace; }
	std::string getExecutionTraceJson() const;
	void clearExecutionTrace();

	// ---- AI DX: Unified Native Metadata & Capabilities (Phase B3 & C1) ----
	NativeMetadataRegistry nativeMetadataRegistry;
	void registerNativeMetadata(const std::string &name, const NativeFunctionMetadata &meta);
	void registerNativeMetadataJson(const std::string &jsonStr);
	void registerLibraryMetadata(const std::string &libraryPath, const NativeFunctionMetadata &meta);
	void clearNativeMetadata();
	void setCapabilityPolicy(const CapabilityPolicy &policy);
	void setCapabilityPolicyJson(const std::string &jsonStr);
	const CapabilityPolicy &getCapabilityPolicy() const noexcept { return vm.capabilityPolicy; }
	void allowCapability(const std::string &capability);
	void clearCapabilityPolicy();
	void bindNativeMetadataAndMocks(const std::map<std::string, NativeMockEntry> *extraMocks = nullptr);

	// ---- AI DX: Script Dependency / Capability / Side Effect Analysis (Phase B2/B3/B4) ----
	DependencyReport getDependencies(uint64_t analysisId = 0) const;
	std::string getDependenciesJson(uint64_t analysisId = 0) const;
	std::string analyzeDependenciesJson(const std::string &filePath, const std::string &code);
	CapabilityManifest getRequiredCapabilities(uint64_t analysisId = 0) const;
	std::string getRequiredCapabilitiesJson(uint64_t analysisId = 0) const;
	SideEffectReport getSideEffects(uint64_t analysisId = 0) const;
	std::string getSideEffectsJson(uint64_t analysisId = 0) const;
	void disposeAnalysis(uint64_t analysisId = 0);
	std::shared_ptr<struct AnalysisSnapshot> resolveAnalysis(uint64_t analysisId) const;

	// ---- AI DX: Native Mocks & Dry Run (Phase B5 & B6) ----
	std::map<std::string, NativeMockEntry> configuredMocks;
	void setNativeMockJson(const std::string &name, const std::string &valueJson);
	void setNativeMockSequenceJson(const std::string &name, const std::vector<std::string> &valuesJson);
	void setNativeMockNull(const std::string &name);
	void setNativeMockVoid(const std::string &name);
	void setNativeMockError(const std::string &name, const std::string &message);
	void setNativeMockCallback(const std::string &name, ANativeLambdaFunction cb);
	void clearNativeMocks();
	DryRunReport dryRun(const std::string &filePath, const std::string &code,
	                    const DryRunOptions &options = DryRunOptions());
	std::string dryRunJson(const std::string &filePath, const std::string &code,
	                       const std::string &optionsJson = "{}");
	void invalidateSchemaCache() noexcept { ++schemaCacheVersion; }

#ifndef NO_INCLUDE_LIBS_HTTP
	void setAllowedDomainsRules(const std::vector<AllowRule> &rules);
#endif

#ifndef NO_INCLUDE_LIBS_FILE
	void setAllowFileRead(bool allow);
	void setAllowFileWrite(bool allow);
	void setAllowFileDelete(bool allow);
	void setAllowedFilePathsRules(const std::vector<AllowRule> &rules);
	void setFileBasePath(const std::string &path);
#endif

	inline void setOnError(std::function<void(std::string_view)> onErrorCallback) {
		if (parserContext.onError) {
			delete parserContext.onError;
		}
		parserContext.onError = new FunctionEvent(std::move(onErrorCallback));
	}
	inline void setOnError(FunctionEvent *onError) {
		if (parserContext.onError) {
			delete parserContext.onError;
		}
		parserContext.onError = onError;
	}
	inline void setOnWarning(std::function<void(std::string_view)> onWarningCallback) {
		if (parserContext.onWarning) {
			delete parserContext.onWarning;
		}
		parserContext.onWarning = new FunctionEvent(std::move(onWarningCallback));
	}
	inline void setOnWarning(FunctionEvent *onWarning) {
		if (parserContext.onWarning) {
			delete parserContext.onWarning;
		}
		parserContext.onWarning = onWarning;
	}
	inline const std::string &getLastError() const {
		return parserContext.lastErrorMessage;
	}
	inline void clearLastError() {
		parserContext.lastErrorMessage.clear();
	}
	inline const char *getExceptionMessage() const {
		return exceptionMessage;
	}
	inline std::string getException() const {
		return exceptionMessage ? exceptionMessage : "";
	}
	inline const std::optional<ExceptionInfo> &getExceptionInfo() const {
		return lastExceptionInfo;
	}
	inline void setIgnoreForeignImports(bool ignore) {
		parserContext.ignoreForeignImports = ignore;
	}
	inline void setKotlinCompat(bool enable) {
		if (parserContext.kotlinCompatEnabled != enable) {
			bumpCompilerGeneration();
			invalidateBaseline();
		}
		parserContext.kotlinCompatEnabled = enable;
		if (!enable) {
			parserContext.classAliasMap.erase("kotlin.math");
		} else {
			auto it = parserContext.defaultClassMap.find(
			    parserContext.createLexerStringIfNotExists("Math"));
			if (it != parserContext.defaultClassMap.end()) {
				parserContext.classAliasMap[parserContext.stringArena.allocateView("kotlin.math")] = it->second;
			}
		}
	}
	inline void setStrictMode(bool enable) {
		parserContext.strictMode = enable;
		parserContext.allowImplicitVarDeclaration = !enable;
	}
	inline bool getStrictMode() const {
		return parserContext.strictMode;
	}
	inline void setShowWarnings(bool enable) {
		parserContext.showWarnings = enable;
	}
	inline bool getShowWarnings() const {
		return parserContext.showWarnings;
	}
	inline void setAllowImplicitVarDeclaration(bool enable) {
		parserContext.allowImplicitVarDeclaration = enable;
	}
	inline bool getAllowImplicitVarDeclaration() const {
		return parserContext.allowImplicitVarDeclaration;
	}
	inline bool hasError() {
		return state == Autolang::CompilerState::CT_ERROR || parserContext.hasError;
	}
	inline bool hasException() {
		return exceptionMessage != nullptr;
	}

	bool isAvailableType(const std::string &name) const;
	bool isAvailableFunction(const std::string &name) const;
	bool isAvailableClass(const std::string &name) const;
	bool isAvailableGlobalVariable(const std::string &name) const;

	// 1. Phân giải thành viên lớp & kiểu dữ liệu
	uint32_t getTypeCount() const;
	uint32_t getTypeIdAt(uint32_t index) const;
	const char *getTypeNameById(uint32_t type_id) const;
	uint32_t getTypeId(const std::string &type_name) const;
	bool isAvailableMember(const std::string &target_type, const std::string &member_name) const;
	uint32_t getMemberId(const std::string &target_type, const std::string &member_name) const;
	uint32_t getMemberIdByType(uint32_t type_id, const std::string &member_name) const;
	uint32_t getMemberIdAt(uint32_t type_id, uint32_t index) const;
	bool isMemberStatic(uint32_t member_id) const;
	bool isMemberMethod(uint32_t member_id) const;
	bool isMemberTrailingClosure(uint32_t member_id) const;
	const char *getMemberReturnType(uint32_t member_id) const;
	int getMemberParamCount(uint32_t member_id) const;
	const char *getMemberNameById(uint32_t member_id) const;
	uint32_t getMemberCountByType(uint32_t type_id) const;
	std::vector<std::string> getMembersForType(const std::string &target_type) const;

	// 2. Thuộc tính biến toàn cục & chữ ký hàm
	uint32_t getGlobalVariableId(const std::string &var_name) const;
	bool isGlobalVariableConst(uint32_t var_id) const;
	const char *getGlobalVariableType(uint32_t var_id) const;
	uint32_t getFunctionCount() const;
	uint32_t getFunctionIdAt(uint32_t index) const;
	const char *getFunctionNameById(uint32_t func_id) const;
	uint32_t getFunctionId(const std::string &func_name) const;
	int getFunctionParamCount(const std::string &func_name) const;
	int getFunctionParamCountById(uint32_t func_id) const;
	std::string getFunctionReturnType(const std::string &func_name) const;
	const char *getFunctionReturnTypeById(uint32_t func_id) const;
	bool hasTrailingClosure(const std::string &func_name) const;
	bool isFunctionTrailingClosure(uint32_t func_id) const;

	// P7. API phản chiếu metadata đầy đủ
	std::vector<LibraryMeta> getLibraries() const;
	std::vector<ClassMeta> getClasses() const;
	std::optional<ClassMeta> getClass(uint32_t classId) const;
	std::vector<FunctionMeta> getFunctions() const;
	std::optional<FunctionMeta> getFunction(uint32_t funcId) const;
	std::vector<AliasMeta> getAliases() const;
	std::vector<IntrinsicMeta> getIntrinsicFunctions() const;
	std::vector<ScopeFunctionMeta> getScopeFunctions() const;

	// P13. API hỏi ngữ nghĩa cho mã người dùng
	CheckResult checkScript(const std::string &code);
	CheckResult checkScript(const std::string &code, const std::string &filePath);
	PartialCheckResult checkPartialScript(const std::string &code);
	PartialCheckResult checkPartialScript(const std::string &code, const std::string &filePath);
	std::optional<ScriptSymbols> getScriptSymbols(const std::string &code);
	std::optional<ScriptSymbols> getScriptSymbols(const std::string &code, const std::string &filePath);
	std::optional<TypeMeta> typeOf(const std::string &code, uint32_t line, uint32_t col);
	std::vector<VarMeta> scopeAt(const std::string &code, uint32_t line, uint32_t col);

	// Phase 3-8: Language Intelligence & Analysis Session
	std::shared_ptr<struct AnalysisSnapshot> lastAnalysis;
	std::map<uint64_t, std::shared_ptr<AnalysisSnapshot>> analyses;
	uint64_t nextAnalysisId = 1;
	static constexpr size_t kMaxRetainedAnalyses = 16;
	std::shared_ptr<AnalysisSnapshot> analyze(const std::string &filePath, const std::string &code);
	std::shared_ptr<AnalysisSnapshot> analyzeProject(const std::string &entryPath,
	                                                 const std::map<std::string, std::string> &files);
	std::optional<TypeMeta> getTypeAtPosition(const std::string &file, uint32_t line, uint32_t col) const;
	std::optional<SymbolLocation> getDefinitionAtPosition(const std::string &file, uint32_t line, uint32_t col) const;
	std::vector<ReferenceItem> findReferences(const std::string &file, uint32_t line, uint32_t col,
	                                          bool includeDeclaration = true) const;
	PrepareRenameResult prepareRename(const std::string &file, uint32_t line, uint32_t col) const;
	RenameResult getRenameEdits(const std::string &file, uint32_t line, uint32_t col,
	                            const std::string &newName) const;
	std::vector<CompletionItem> getCompletions(const std::string &file, uint32_t line, uint32_t col) const;
	SignatureHelpResult getSignatureHelp(const std::string &file, uint32_t line, uint32_t col) const;

#ifdef __PYBIND11__
	py::object getLibrariesPy() const;
	py::object getClassesPy() const;
	py::object getClassPy(uint32_t classId) const;
	py::object getFunctionsPy() const;
	py::object getFunctionPy(uint32_t funcId) const;
	py::object getAliasesPy() const;
	py::object getIntrinsicFunctionsPy() const;
	py::object getScopeFunctionsPy() const;

	py::dict checkScriptPy(const std::string &code);
	py::dict checkPartialScriptPy(const std::string &code);
	py::list getCompletionsPy(const std::string &code, uint32_t line, uint32_t col);
	py::dict getSignatureHelpPy(const std::string &code, uint32_t line, uint32_t col);
	py::object getScriptSymbolsPy(const std::string &code);
	py::object typeOfPy(const std::string &code, uint32_t line, uint32_t col);
	py::list scopeAtPy(const std::string &code, uint32_t line, uint32_t col);
#endif

  private:
	// Marks the current thread as being inside the program
	struct ExecutionScope {
		HostCallState &host;
		explicit ExecutionScope(ACompiler &compiler);
		~ExecutionScope();
		ExecutionScope(const ExecutionScope &) = delete;
		ExecutionScope &operator=(const ExecutionScope &) = delete;
	};
	HostCallState host;
	CancellationToken defaultCancelToken = CancellationToken::create();
	ExecutionReport lastExecutionReport;
	std::optional<double> lastCompileTimeMs;
	bool lastCompileSucceeded = false;

	// Lightweight per-instance API schema cache keyed by options + version
	struct SchemaCacheEntry {
		uint64_t version = 0;
		std::string key;
		std::string value;
	};
	uint64_t schemaCacheVersion = 1;
	mutable std::map<std::string, SchemaCacheEntry> schemaCache;

	std::shared_ptr<CompilerAliveState> aliveState =
	    std::make_shared<CompilerAliveState>(this);
	uint64_t nextProgramId = 1;
	uint64_t activeProgramId = 0;
	uint64_t baselineId = 0;
	std::vector<ProgramInputDecl> pendingInputs;
	std::vector<ProgramInputDescriptor> lastCompiledInputs;
	std::string lastInputError;
	bool strictPendingInputs = true;
	bool buildingBaseline = false;

	bool injectPendingInputs();
	void captureProgramSnapshot(ProgramHandle &program);
	bool activateProgram(ProgramHandle &program, std::string &outError);
	void resetExecutionStateForProgram();
	ProgramExecutionResult executeActiveProgram(
	    ProgramHandle &program,
	    const std::map<std::string, RuntimeValue> *inputValues,
	    const ProgramExecutionOptions &options,
	    Function *directEntryFunc,
	    const std::vector<RuntimeValue> *directArgs,
	    const std::map<std::string, RuntimeValue> *directNamedArgs,
	    bool skipUserTopLevel);
	ProgramValueResult executeActiveProgramValue(
	    ProgramHandle &program,
	    const std::map<std::string, RuntimeValue> *inputValues,
	    const ProgramExecutionOptions &options,
	    Function *directEntryFunc,
	    const std::vector<RuntimeValue> *directArgs,
	    const std::map<std::string, RuntimeValue> *directNamedArgs,
	    bool skipUserTopLevel);
	ProgramValueResult executeActiveProgramFastScalar(
	    ProgramHandle &program,
	    Function *directEntryFunc,
	    uint32_t argCount,
	    const int64_t *intArgs,
	    const double *floatArgs,
	    const uint8_t *argIsFloat);
	BatchExecutionResult executeBatchCore(
	    ProgramHandle &program,
	    const std::vector<std::map<std::string, RuntimeValue>> *inputsBatch,
	    Function *directEntryFunc,
	    const std::vector<std::vector<RuntimeValue>> *argsBatch,
	    const std::vector<std::map<std::string, RuntimeValue>> *namedArgsBatch,
	    const BatchExecutionOptions &options,
	    bool skipUserTopLevel);
	NumericBatchResult executeNumericBatchCore(
	    ProgramHandle &program,
	    const std::vector<NumericColumnInput> &columns,
	    Function *directEntryFunc,
	    const BatchExecutionOptions &options,
	    bool skipUserTopLevel);
	bool lastReportStale = false;
	bool isFunctionInBaselineOrProgram(FunctionId fid, const ProgramHandle &program) const;
	void clearBoundMockIds();
	void clearBoundLimitIds();
	friend class ProgramHandle;
	friend class ProgramFunctionHandle;

	void storeAnalysisSnapshot(const std::shared_ptr<AnalysisSnapshot> &snap);

	void captureExecutionReport(double executionTimeMs, bool hasCompilationTime);
	void captureCompileFailureReport();

	uint32_t getMemberIdByTypeId(uint32_t type_id, LexerStringId name_id) const;
	void requireIdle(const char *action) const;
	void setException(std::optional<ExceptionInfo> info);
	void discardProgram();
	void flushDroppedFunctions();
	std::string checkHostCall();
	bool isHostCallable(Function *function) const;
	HostCallResult invokeFromHost(Function *function, AObject *closure,
	                              const std::string &name, uint32_t argumentCount,
	                              const HostArgument &argument,
	                              const HostReturn &onReturn);
};

} // namespace Autolang

#endif