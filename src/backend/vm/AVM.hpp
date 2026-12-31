#ifndef AVM_HPP
#define AVM_HPP

#include "backend/vm/Opcode.hpp"
#include "shared/AClass.hpp"
#include "shared/CompiledProgram.hpp"
#include "shared/FixedPool.hpp"
#include "shared/FixedPoolLoaded.hpp"
#include "shared/ExecutionTrace.hpp"
#include "shared/Function.hpp"
#include "shared/NativeMetadata.hpp"
#include "shared/NativeMock.hpp"
#include "shared/ObjectManager.hpp"
#include "shared/RuntimeIntelligence.hpp"
#include "shared/StackAllocator.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace Autolang {

enum class VMState { READY, RUNNING, HALTED, WAITING, ERR };

#ifndef MAX_STACK_OBJECT
#define MAX_STACK_OBJECT 256
#endif

#ifndef MAX_STACK_ALLOCATOR
#define MAX_STACK_ALLOCATOR 1024
#endif

#ifndef MAX_CALL_FRAME
#define MAX_CALL_FRAME 512
#endif

struct StackFrameInfo {
	std::string functionName;
	std::string file;
	uint32_t line = 0;
	uint32_t col = 0;
	bool isNative = false;
};

struct ExceptionInfo {
	std::string message;
	std::string type;
	std::string file;
	uint32_t line = 0;
	uint32_t col = 0;
	std::vector<StackFrameInfo> stackTrace;
};

struct CallFrame {
	// Khởi tạo mặc định: VM mới không được đọc rác (exception khác null làm hasException() báo sai)
	Function *func = nullptr;
	uint32_t i = 0;
	uint32_t fromStackAllocator = 0;
	uint32_t startStackCount = 0;
	uint32_t handlerIndex = 0;
	AObject *exception = nullptr;
	void *savedPointerVariable = nullptr;
	ClassId savedPointerClassId = 0;
};

struct NativeLimitBucket {
	uint64_t limit = 0;
	uint64_t count = 0;
	std::string canonicalName;
};

class ANotifier;

class AVM {
  public:
	ANotifier *notifier;
	// Set by the language binding that owns this VM, nullptr otherwise
	void *hostContext = nullptr;
	uint32_t get_u32(uint8_t *code, uint32_t &ip);
	void log(Function *currentFunction);

	Stack<AObject *, MAX_STACK_OBJECT> stack;
	FixedPoolLoaded<CallFrame, MAX_CALL_FRAME> callFrames;
	StackAllocator stackAllocator = StackAllocator(MAX_STACK_ALLOCATOR);
	AObject **tempAllocateArea = new AObject *[3]{};
#ifdef AUTOLANG_LIMIT_OPCODE
	uint32_t limitOpcodeCount = UINT32_MAX;
	uint32_t currentLimitOpcodeCount = 0;
#endif
	static constexpr uint32_t TIMEOUT_CHECK_INTERVAL = 1024;
	uint32_t executionTimeoutMs = 0;
	std::chrono::time_point<std::chrono::steady_clock> executionDeadline;
	uint32_t timeoutCheckCounter = TIMEOUT_CHECK_INTERVAL;
	bool hasPeriodicGuard = false;
	std::shared_ptr<std::atomic<bool>> cancelFlag;

	NativeCallLimitConfig nativeCallLimitConfig;
	std::vector<NativeLimitBucket> nativeLimitBuckets;

	// Unified native metadata & capability policy (resolved to nativeMetaId before execution)
	std::vector<NativeFunctionMetadata> nativeMetaEntries;
	CapabilityPolicy capabilityPolicy;

	// Execution-scoped mocks & dry-run state (never modifies LibraryData::nativeFuncMap)
	std::vector<NativeMockEntry> nativeMockEntries;
	bool dryRunMode = false;
	bool dryRunStrict = true;
	std::vector<DryRunCallRecord> dryRunCalls;

	// Bounded execution trace (default disabled; zero allocation when off)
	TraceConfig traceConfig;
	ExecutionTrace executionTrace;

	bool collectDetailedMetrics = false;
	uint64_t executedOpcodesAccum = 0;
	uint32_t startingOpcodeCount = UINT32_MAX;
	uint64_t nativeCallCount = 0;
	uint64_t rejectedNativeCallCount = 0;
	double nativeExecutionTimeMs = 0.0;
	std::map<std::string, uint64_t> nativeCallsByFunction;
	uint32_t maxCallDepth = 0;

	TerminationReason terminationReason = TerminationReason::NotStarted;
	ErrorCode terminationErrorCode = ErrorCode::None;
	std::optional<uint64_t> terminationLimit;
	std::optional<std::string> terminationFunction;
	std::string terminationMessage;
#ifndef NO_INCLUDE_LIBS_HTTP
	uint32_t maxDownloadSize = UINT32_MAX;
	std::regex *allowedDomainsRegex = nullptr;
#endif
#ifndef NO_INCLUDE_LIBS_FILE
	bool allowFileRead = true;
	bool allowFileWrite = true;
	bool allowFileDelete = true;
	std::regex *allowedFilePathsRegex = nullptr;
	std::string fileBasePath = "";
#endif
	AObject *getConstObject(uint32_t id);

	void initGlobalVariables();
	AObject **globalVariables = nullptr;
	size_t globalVariablesCapacity = 0;
	inline AObject **loopVariable(bool isGlobal, uint32_t index) {
		return isGlobal ? &globalVariables[index] : &stackAllocator[index];
	}
	void *pointerVariable = nullptr;
	ClassId pointerClassId = 0;
	void setGlobalVariables(uint32_t i, AObject *object);
	void restart();
	uint32_t searchLine(Function *func, uint32_t opcodeIndex);
	std::pair<uint32_t, const char *> searchMainLine(Function *func,
	                                                 uint32_t opcodeIndex);

	template <size_t index> inline void inputTempAllocateArea() {
		if constexpr (index > 0) {
			AObject *obj = stack.pop();
			tempAllocateArea[std::integral_constant<size_t, index - 1>{}] = obj;
			inputTempAllocateArea<index - 1>();
		}
	}

	template <size_t index> inline void clearTempAllocateArea() {
		if constexpr (index > 0) {
			data.manager.release(
			    tempAllocateArea[std::integral_constant<size_t, index - 1>{}]);
			clearTempAllocateArea<index - 1>();
		}
	}

	bool allowDebug;
	template <ANativeFunction native, size_t size, bool push = true>
	inline bool operate();
	template <size_t size> inline bool fastOperate(ANativeFunction native);
	template <bool loadVirtual, bool hasValue, bool isConstructor>
	inline bool callFunction(CallFrame *&currentCallFrame,
	                         Function *currentFunction, uint8_t *bytecodes,
	                         uint32_t &i);
	// template <bool hasValue>
	// inline bool callNativeFunction(CallFrame *&currentCallFrame,
	//                                Function *currentFunction,
	//                                uint8_t *bytecodes, uint32_t &i);
	bool callFunctionObject(AObject *obj);
	bool callFunction(Function *currentFunction);
	bool callFunction(CallFrame *currentCallFrame,
	                         uint32_t argumentCount);
	void resume();
	void run();
	void input(AObject *inputData);
	// `hostBase` is the frame a host call was made from; it is not part of the trace
	std::optional<ExceptionInfo> getExceptionInfo(int64_t hostBase = -1);
	// Opcode and time limits start counting again
	void resetLimits();
	void resetExecutionMetrics();
	inline void updatePeriodicGuard() noexcept {
		hasPeriodicGuard = (executionTimeoutMs > 0) || static_cast<bool>(cancelFlag);
	}
	inline bool isCancellationRequested() const noexcept {
		return cancelFlag && cancelFlag->load(std::memory_order_acquire);
	}
	inline void setCancelFlag(std::shared_ptr<std::atomic<bool>> flag) noexcept {
		cancelFlag = std::move(flag);
		updatePeriodicGuard();
	}
	void stopWithReason(TerminationReason reason, ErrorCode code,
	                    const std::string &message,
	                    std::optional<uint64_t> limit = std::nullopt,
	                    std::optional<std::string> function = std::nullopt);
	uint64_t getExecutedOpcodes() const noexcept;
	std::optional<uint64_t> getRemainingOpcodeBudget() const noexcept;
	std::string resolveNativeFunctionDisplayName(Function *func);
	AObject *invokeNativeFunction(Function *func, AObject **argsPtr,
	                              uint32_t argumentCount);
	AObject *executeNativeMock(Function *func, NativeMockEntry &mock,
	                           const std::string &displayName);
	std::string snapshotValueForTrace(AObject *obj, uint32_t depth = 0,
	                                  std::vector<AObject *> *visited = nullptr) const;
	TraceLocation currentTraceLocation() const;

	VMState state = VMState::READY;
	bool isFatalException = false;
	[[nodiscard]] explicit AVM(bool allowDebug);
	void start();
	void log();
	CompiledProgram data;

	inline void setMaxManagedMemory(size_t limit) {
		data.manager.setMaxManagedMemory(limit);
	}
	inline size_t getMaxManagedMemory() {
		return data.manager.getMaxManagedMemory();
	}
	inline size_t getCurrentManagedMemory() {
		return data.manager.getCurrentManagedMemory();
	}

	inline void setEnableGC(bool enable) {
		data.manager.setEnableGC(enable);
	}
	inline bool getEnableGC() const {
		return data.manager.getEnableGC();
	}
	inline size_t collectGarbage() {
		return data.manager.collectGarbage();
	}

	inline void setExecutionTimeoutMs(uint32_t ms) {
		executionTimeoutMs = ms;
		updatePeriodicGuard();
	}
	inline uint32_t getExecutionTimeoutMs() const {
		return executionTimeoutMs;
	}
	inline void setCollectDetailedMetrics(bool enable) {
		collectDetailedMetrics = enable;
		data.manager.trackDetailedMetrics = enable;
	}
	inline bool getCollectDetailedMetrics() const {
		return collectDetailedMetrics;
	}

	~AVM();
	// friend ACompiler;
};

} // namespace Autolang

#endif