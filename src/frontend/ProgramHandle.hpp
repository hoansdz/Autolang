#ifndef AUTOLANG_PROGRAM_HANDLE_HPP
#define AUTOLANG_PROGRAM_HANDLE_HPP

#include "backend/vm/AVM.hpp"
#include "frontend/HostCall.hpp"
#include "shared/ErrorCodes.hpp"
#include "shared/ExecutionTrace.hpp"
#include "shared/NativeMock.hpp"
#include "shared/RuntimeIntelligence.hpp"
#include "shared/RuntimeValue.hpp"
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Autolang {

class ACompiler;

// Shared lifetime token connecting ACompiler and any outstanding ProgramHandle instances.
// Prevents dangling ACompiler* dereferences if the compiler is destroyed first.
struct CompilerAliveState {
	std::atomic<bool> alive{true};
	ACompiler *compiler = nullptr;
	uint64_t compilerGeneration = 1;
	uint64_t libraryGeneration = 1;
	uint64_t baselineId = 0;

	explicit CompilerAliveState(ACompiler *c) : compiler(c) {}
};

struct ProgramInputDecl {
	std::string name;
	std::string typeExpr;
	bool required = true;
	std::optional<RuntimeValue> defaultValue;
};

struct ProgramInputDescriptor {
	std::string name;
	std::string typeName;
	ClassId classId = 0;
	uint32_t slotId = 0;
	bool nullable = false;
	bool required = true;
	std::optional<RuntimeValue> defaultValue;
};

struct ProgramCompileOptions {
	std::vector<ProgramInputDecl> inputs;
	std::string entryPoint;
	bool allowLateinitKeyword = true;
	bool allowNonNullAssertion = true;
	bool strictInputs = true; // Reject unknown input keys when true
};

struct ProgramExecutionLimits {
	std::optional<uint32_t> maxOpcodeCount;
	std::optional<size_t> maxMemoryBytes;
	std::optional<uint32_t> executionTimeoutMs;
	std::optional<uint64_t> maxNativeCalls;
	std::map<std::string, uint64_t> nativeFunctionLimits;
};

enum class ExecutionResultMode : uint8_t {
	Full = 0,
	ValueOnly = 1
};

struct ProgramExecutionOptions {
	std::optional<ProgramExecutionLimits> limits;
	std::optional<TraceConfig> trace;
	std::optional<CapabilityPolicy> capabilityPolicy;
	std::map<std::string, NativeMockEntry> mocks;
	CancellationToken cancelToken;
	bool captureOutput = true;
	ExecutionResultMode resultMode = ExecutionResultMode::Full;
	std::optional<std::string> entryPoint;
	std::optional<RuntimeValueConvertOptions> valueOptions;

	bool hasRuntimeOverrides() const noexcept {
		return limits.has_value() || trace.has_value() || capabilityPolicy.has_value() ||
		       cancelToken.valid() || !mocks.empty();
	}
};

struct ProgramValueResult {
	bool success = false;
	RuntimeValue value; // Void when no value returned, Null when explicitly null
	ErrorCode errorCodeEnum = ErrorCode::None;
	std::string errorCode;
	std::string errorMessage;
	std::optional<ExceptionInfo> exception;

	bool ok() const noexcept { return success; }
};

struct BatchExecutionOptions {
	bool continueOnError = false;
	ExecutionResultMode resultMode = ExecutionResultMode::ValueOnly;
	size_t maxItems = 100000;
	uint32_t totalTimeoutMs = 0;
	uint64_t totalOpcodeBudget = 0;
	uint64_t totalNativeCallBudget = 0;
	size_t maxResultBytes = 64 * 1024 * 1024;
	bool validateAllBeforeRun = false;
	bool captureOutput = false;
	std::optional<ProgramExecutionLimits> limits;
	std::optional<TraceConfig> trace;
	std::optional<CapabilityPolicy> capabilityPolicy;
	std::map<std::string, NativeMockEntry> mocks;
	CancellationToken cancelToken;
	std::optional<std::string> entryPoint;
	std::optional<RuntimeValueConvertOptions> valueOptions;
};

struct BatchItemResult {
	size_t index = 0;
	bool success = false;
	bool skipped = false;
	bool cancelled = false;
	RuntimeValue value;
	std::string output;
	std::string errorCode;
	std::string errorMessage;
	std::optional<ExceptionInfo> exception;
	std::optional<ExecutionReport> report;
};

struct BatchExecutionSummary {
	bool success = false;
	size_t totalCount = 0;
	size_t completedCount = 0;
	size_t successCount = 0;
	size_t failedCount = 0;
	size_t skippedCount = 0;
	size_t cancelledCount = 0;
	double totalExecutionTimeMs = 0.0;
	uint64_t totalExecutedOpcodes = 0;
	uint64_t totalNativeCalls = 0;
	uint64_t rejectedNativeCalls = 0;
	size_t peakManagedMemoryBytes = 0;
	TerminationReason terminationReason = TerminationReason::Completed;
	bool cancelled = false;
	bool truncated = false;
	std::string errorCode;
	std::string errorMessage;
};

struct BatchExecutionResult {
	BatchExecutionSummary summary;
	std::vector<BatchItemResult> results;
};

enum class NumericColumnKind : uint8_t {
	Float64 = 0,
	Int32 = 1,
	Int64 = 2,
	Bool = 3
};

struct NumericColumnInput {
	std::string name;
	NumericColumnKind kind = NumericColumnKind::Float64;
	const double *f64Data = nullptr;
	const int32_t *i32Data = nullptr;
	const int64_t *i64Data = nullptr;
	const uint8_t *boolData = nullptr;
	size_t length = 0;
};

struct NumericBatchResult {
	BatchExecutionSummary summary;
	// Tagged per-item output arrays (always owned by host/caller).
	// status: 0=ok, 1=error, 2=skipped, 3=cancelled
	std::vector<uint8_t> statuses;
	// valueKind: 0=void, 1=null, 2=int64, 3=float64, 4=bool
	std::vector<uint8_t> valueKinds;
	std::vector<double> f64Values;
	std::vector<int64_t> i64Values;
	// Compact error table indexed only for failed items.
	struct ItemError {
		size_t index = 0;
		std::string errorCode;
		std::string errorMessage;
	};
	std::vector<ItemError> errors;
};

struct ProgramParamInfo {
	std::string name;
	std::string typeName;
	ClassId classId = 0;
	bool nullable = false;
	bool hasDefault = false;
};

struct ProgramFunctionInfo {
	FunctionId id = 0;
	std::string name;
	std::string qualifiedName;
	std::vector<ProgramParamInfo> params;
	std::string returnTypeName;
	ClassId returnClassId = 0;
	bool returnNullable = false;
	bool isStatic = true;
	bool isNative = false;
	bool isHostCallable = false;
};

struct ProgramExecutionResult {
	bool success = false;
	RuntimeValue value; // Void when no value returned, Null when explicitly null
	std::string output;
	ExecutionReport report;
	std::string diagnosticsJson = "[]";
	std::string executionTraceJson = "{}";
	std::string errorCode;
	std::string errorMessage;
	std::optional<ExceptionInfo> exception;
};

struct ProgramDryRunOptions {
	bool strict = true;
	bool includeTrace = true;
	std::map<std::string, NativeMockEntry> mocks;
	std::optional<ProgramExecutionLimits> limits;
	std::optional<CapabilityPolicy> capabilityPolicy;
	CancellationToken cancelToken;
	std::optional<std::string> entryPoint;
};

struct ProgramDryRunResult {
	bool success = false;
	std::string mode = "dry_run";
	bool simulated = true;
	RuntimeValue value;
	std::string output;
	std::vector<DryRunCallRecord> calls;
	ExecutionReport report;
	std::string executionTraceJson = "{}";
	std::string diagnosticsJson = "[]";
	std::string errorCode;
	std::string errorMessage;
};

struct ProgramIntrospection {
	uint64_t programId = 0;
	std::string sourcePath;
	std::string entryPoint;
	bool valid = false;
	std::string invalidReason;
	std::vector<ProgramInputDescriptor> inputs;
	std::string outputType = "Void";
	std::vector<ProgramFunctionInfo> exportedFunctions;
	std::vector<std::string> importedLibraries;
	std::vector<std::string> requiredCapabilities;
	std::vector<std::string> sideEffects;
	size_t bytecodeSize = 0;
	size_t snapshotBytes = 0;
	size_t functionCount = 0;
	size_t classCount = 0;
};

// Compilation-reuse instrumentation counters (used to verify zero re-lex/re-parse/re-codegen on run).
struct ProgramReuseCounters {
	uint64_t lexCount = 0;
	uint64_t parseCount = 0;
	uint64_t codegenCount = 0;
	uint64_t runCount = 0;
	uint64_t callCount = 0;
	uint64_t functionHandleCallCount = 0;
	uint64_t functionNameLookupCount = 0;
	uint64_t snapshotRestoreCount = 0;
	uint64_t snapshotSkipCount = 0;
	uint64_t valueOnlyCallCount = 0;
	uint64_t batchExecutionCount = 0;
	uint64_t batchItemCount = 0;
};

// Snapshot of ONLY the delta compiled above CompilerBaseline (never copies the 7.3 MB compiler).
struct ProgramSnapshot {
	bool hasBaseline = false;
	bool matchesBaselineMain = false;
	size_t baseClasses = 0;
	size_t baseFunctions = 0;
	size_t baseConstPool = 0;
	size_t baseBytecodes = 0;
	size_t baseOpcodeLines = 0;
	size_t baseMemberId = 0;
	size_t baseMemberNullable = 0;
	size_t baseGenericType = 0;
	size_t baseGenericTypeNullable = 0;

	FunctionId mainFunctionId = 0;
	uint32_t mainMaxDeclaration = 0;
	uint32_t mainBytecodeOffset = 0;
	uint32_t mainBytecodeSize = 0;
	uint32_t mainOpcodeIndex = 0;
	uint32_t mainOpcodeLineCount = 0;
	std::string mainPath;
	std::vector<uint8_t> baselineMainBytecodes;
	std::vector<OpcodeLine> baselineMainOpcodeLines;

	std::vector<uint8_t> deltaBytecodes;
	std::vector<OpcodeLine> deltaOpcodeLines;
	std::vector<MainOpcodeLine> mainFunctionOpcodeLines;
	std::vector<uint32_t> deltaMemberId;
	std::vector<bool> deltaMemberNullable;
	std::vector<uint32_t> deltaGenericType;
	std::vector<bool> deltaGenericTypeNullable;

	// Owned strings referenced by Function::path, AClass maps, MainOpcodeLine::path, etc.
	std::vector<std::unique_ptr<std::string>> ownedStrings;

	struct FunctionRecord {
		FunctionId id = 0;
		std::string name;
		std::string description;
		std::string nativeName;
		std::string path;
		uint32_t argSize = 0;
		uint32_t opcodeIndex = 0;
		uint32_t opcodeLineCount = 0;
		ClassId returnId = 0;
		uint32_t functionFlags = 0;
		uint32_t maxDeclaration = 0;
		std::vector<ClassId> args;
		ANativeFunctionData *nativePtr = nullptr;
		Bytecodes bytecodes{0, 0};
		bool isPrimaryInFuncMap = false;
		ClassId ownerClassId = UINT32_MAX;
		std::string shortName;
	};
	std::vector<FunctionRecord> deltaFunctions;

	struct ClassRecord {
		ClassId id = 0;
		std::string name;
		uint32_t classFlags = 0;
		ClassId parentId = 0;
		ClassId genericBaseClassId = 0;
		GenericTypes genericType{0, 0};
		Offset memberIdOffset = 0;
		SmallVector<FunctionId, 4> vtable;
		std::vector<std::pair<std::string, MemberOffset>> memberMap;
		std::vector<std::pair<std::string, std::vector<FunctionId>>> funcMap;
		std::vector<std::pair<std::string, Offset>> enumEntries;
		std::vector<uint32_t> inheritedClassIds;
		uint32_t inheritanceMaxClassId = 0;
	};
	std::vector<ClassRecord> deltaClasses;

	struct ConstRecord {
		uint8_t kind = 0; // 0=null,1=true,2=false,3=int,4=float,5=char,6=string,7=enum
		int64_t intVal = 0;
		double floatVal = 0.0;
		uint32_t charVal = 0;
		std::string strVal;
		ClassId classId = 0;
	};
	std::vector<ConstRecord> deltaConsts;

	// Baseline mutations performed by this user program (e.g. overriding a virtual method or adding funcMap entries)
	struct BaselineVtablePatch {
		ClassId cid = 0;
		SmallVector<FunctionId, 4> vtable;
	};
	struct BaselineFuncVirtualPatch {
		FunctionId fid = 0;
		uint32_t flags = 0;
	};
	struct BaselineClassFuncPatch {
		ClassId cid = 0;
		std::string name;
		std::vector<FunctionId> addedIds;
	};
	std::vector<BaselineVtablePatch> baselineVtablePatches;
	std::vector<BaselineFuncVirtualPatch> baselineFuncVirtualPatches;
	std::vector<BaselineClassFuncPatch> baselineClassFuncPatches;

	// Exported global functions metadata (for HostCall & introspection without AST dependency)
	std::vector<ProgramFunctionInfo> exportedFunctions;
	std::vector<std::pair<std::string, std::vector<FunctionId>>> funcMapAdditions;
	std::vector<std::pair<std::string, ClassId>> classMapAdditions;

	// Precomputed size estimate for memory reporting
	size_t estimatedBytes() const;
};

class ProgramHandle;

// Pre-resolved function handle bound to a ProgramHandle.
// Calling invoke() skips function name lookup and overload resolution completely.
class ProgramFunctionHandle {
  public:
	ProgramFunctionHandle(std::shared_ptr<ProgramHandle> program,
	                      ProgramFunctionInfo info);

	bool isValid() const noexcept;
	ErrorCode checkValidity(std::string &outMessage) const;
	const ProgramFunctionInfo &getInfo() const noexcept { return info_; }
	FunctionId getFunctionId() const noexcept { return info_.id; }
	const std::string &getName() const noexcept { return info_.name; }

	ProgramExecutionResult call(const std::vector<RuntimeValue> &args = {},
	                            const ProgramExecutionOptions &options = {}) const;
	ProgramExecutionResult callNamed(const std::map<std::string, RuntimeValue> &namedArgs,
	                                 const ProgramExecutionOptions &options = {}) const;

	// Fast value-only invocation (skips report/diagnostics/trace/output JSON materialization).
	ProgramValueResult callValue(const std::vector<RuntimeValue> &args = {},
	                             const ProgramExecutionOptions &options = {}) const;
	ProgramValueResult callNamedValue(const std::map<std::string, RuntimeValue> &namedArgs,
	                                  const ProgramExecutionOptions &options = {}) const;

	// Real native batch invocation (single activation, metadata bind & function resolution).
	BatchExecutionResult callBatch(const std::vector<std::vector<RuntimeValue>> &argsBatch,
	                               const BatchExecutionOptions &options = {}) const;
	BatchExecutionResult callNamedBatch(const std::vector<std::map<std::string, RuntimeValue>> &namedArgsBatch,
	                                    const BatchExecutionOptions &options = {}) const;
	NumericBatchResult callBatchColumns(const std::vector<NumericColumnInput> &columns,
	                                    const BatchExecutionOptions &options = {}) const;

	// Zero-RuntimeValue scalar fast path for common primitive calls (Int64 / Float64).
	ProgramValueResult callFastFloat2(double a, double b, bool secondIsInt = false) const;
	ProgramValueResult callFastInt2(int64_t a, int64_t b) const;
	ProgramValueResult callFast0() const;

	void dispose() noexcept;

  private:
	std::weak_ptr<ProgramHandle> program_;
	ProgramFunctionInfo info_;
	uint64_t stampedCompilerGen_ = 0;
	uint64_t stampedLibraryGen_ = 0;
	bool disposed_ = false;
};

// Reusable compiled program handle supporting:
// - Compile once, run many
// - Multiple coexisting programs per ACompiler
// - Typed runtime input & output
// - Isolated per-run execution state
// - Direct function invocation & resolved function handles
// - Dry run without recompiling
// - Safe invalidation and explicit disposal
class ProgramHandle : public std::enable_shared_from_this<ProgramHandle> {
  public:
	uint64_t id = 0;
	std::string sourcePath;
	std::string entryPoint;
	bool strictInputs = true;

	std::shared_ptr<CompilerAliveState> compilerState;
	uint64_t stampedCompilerGen = 0;
	uint64_t stampedLibraryGen = 0;
	uint64_t stampedBaselineId = 0;

	std::vector<ProgramInputDescriptor> inputs;
	std::map<std::string, size_t> inputIndexByName;
	std::map<std::string, std::vector<FunctionId>> exportedByName;
	std::map<FunctionId, ProgramFunctionInfo> exportedById;
	std::vector<std::string> importedLibraries;
	std::vector<std::string> requiredCapabilities;
	std::vector<std::string> sideEffects;
	std::string outputType = "Void";

	ProgramSnapshot snapshot;
	mutable ProgramReuseCounters counters;
	bool disposed = false;

	bool isValid() const noexcept;
	ErrorCode checkValidity(std::string &outMessage) const;

	ProgramExecutionResult run(const std::map<std::string, RuntimeValue> &inputValues = {},
	                           const ProgramExecutionOptions &options = {});

	ProgramExecutionResult call(const std::string &funcName,
	                            const std::vector<RuntimeValue> &args = {},
	                            const ProgramExecutionOptions &options = {});

	ProgramExecutionResult callNamed(const std::string &funcName,
	                                 const std::map<std::string, RuntimeValue> &namedArgs,
	                                 const ProgramExecutionOptions &options = {});

	ProgramExecutionResult callById(FunctionId functionId,
	                                const std::vector<RuntimeValue> &args = {},
	                                const ProgramExecutionOptions &options = {});

	// Fast value-only execution APIs (full validation, limits, capabilities & isolation preserved).
	ProgramValueResult runValue(const std::map<std::string, RuntimeValue> &inputValues = {},
	                            const ProgramExecutionOptions &options = {});
	ProgramValueResult callValue(const std::string &funcName,
	                             const std::vector<RuntimeValue> &args = {},
	                             const ProgramExecutionOptions &options = {});
	ProgramValueResult callNamedValue(const std::string &funcName,
	                                  const std::map<std::string, RuntimeValue> &namedArgs,
	                                  const ProgramExecutionOptions &options = {});
	ProgramValueResult callByIdValue(FunctionId functionId,
	                                 const std::vector<RuntimeValue> &args = {},
	                                 const ProgramExecutionOptions &options = {});

	// Real native batch execution APIs (single activation, cumulative resource limits, per-item isolation).
	BatchExecutionResult runBatch(const std::vector<std::map<std::string, RuntimeValue>> &inputsBatch,
	                              const BatchExecutionOptions &options = {});
	BatchExecutionResult callBatch(const std::string &funcName,
	                               const std::vector<std::vector<RuntimeValue>> &argsBatch,
	                               const BatchExecutionOptions &options = {});
	BatchExecutionResult callNamedBatch(const std::string &funcName,
	                                    const std::vector<std::map<std::string, RuntimeValue>> &namedArgsBatch,
	                                    const BatchExecutionOptions &options = {});
	BatchExecutionResult callByIdBatch(FunctionId functionId,
	                                   const std::vector<std::vector<RuntimeValue>> &argsBatch,
	                                   const BatchExecutionOptions &options = {});
	NumericBatchResult runBatchColumns(const std::vector<NumericColumnInput> &columns,
	                                   const BatchExecutionOptions &options = {});

	std::shared_ptr<ProgramFunctionHandle> getFunction(
	    const std::string &funcName,
	    std::optional<uint32_t> argCount = std::nullopt);

	std::shared_ptr<ProgramFunctionHandle> getFunctionById(FunctionId functionId);

	ProgramDryRunResult dryRun(const std::map<std::string, RuntimeValue> &inputValues = {},
	                           const ProgramDryRunOptions &options = {});

	ProgramIntrospection introspect() const;
	const ProgramReuseCounters &getCounters() const noexcept { return counters; }
	void dispose() noexcept;
	~ProgramHandle();

  private:
	friend class ACompiler;
	friend class ProgramFunctionHandle;
};

} // namespace Autolang

#endif
