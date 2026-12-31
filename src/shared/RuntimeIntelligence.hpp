#ifndef AUTOLANG_RUNTIME_INTELLIGENCE_HPP
#define AUTOLANG_RUNTIME_INTELLIGENCE_HPP

#include "shared/ErrorCodes.hpp"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace Autolang {

enum class TerminationReason : uint8_t {
	NotStarted = 0,
	Completed,
	CompileError,
	RuntimeError,
	OpcodeLimitExceeded,
	MemoryLimitExceeded,
	ExecutionTimeout,
	NativeCallLimitExceeded,
	CapabilityDenied,
	DryRunViolation,
	Cancelled,
	InternalError
};

inline const char *terminationReasonToString(TerminationReason reason) noexcept {
	switch (reason) {
		case TerminationReason::NotStarted: return "not_started";
		case TerminationReason::Completed: return "completed";
		case TerminationReason::CompileError: return "compile_error";
		case TerminationReason::RuntimeError: return "runtime_error";
		case TerminationReason::OpcodeLimitExceeded: return "opcode_limit_exceeded";
		case TerminationReason::MemoryLimitExceeded: return "memory_limit_exceeded";
		case TerminationReason::ExecutionTimeout: return "execution_timeout";
		case TerminationReason::NativeCallLimitExceeded: return "native_call_limit_exceeded";
		case TerminationReason::CapabilityDenied: return "capability_denied";
		case TerminationReason::DryRunViolation: return "dry_run_violation";
		case TerminationReason::Cancelled: return "cancelled";
		case TerminationReason::InternalError: return "internal_error";
	}
	return "internal_error";
}

// Deterministic termination precedence so lower-priority errors never overwrite
// higher-priority host stops (e.g. Cancelled > Timeout > Opcode > Memory > Capability > Limit > DryRun > Runtime).
inline uint8_t terminationReasonPriority(TerminationReason reason) noexcept {
	switch (reason) {
		case TerminationReason::Cancelled: return 100;
		case TerminationReason::ExecutionTimeout: return 90;
		case TerminationReason::OpcodeLimitExceeded: return 80;
		case TerminationReason::MemoryLimitExceeded: return 70;
		case TerminationReason::CapabilityDenied: return 60;
		case TerminationReason::NativeCallLimitExceeded: return 50;
		case TerminationReason::DryRunViolation: return 40;
		case TerminationReason::RuntimeError: return 30;
		case TerminationReason::InternalError: return 20;
		case TerminationReason::CompileError: return 10;
		case TerminationReason::Completed: return 1;
		case TerminationReason::NotStarted: return 0;
	}
	return 0;
}

// Thread-safe cooperative cancellation handle shared between host threads and VM.
// Copying a token keeps the underlying flag alive until all copies are destroyed.
class CancellationToken {
  public:
	CancellationToken() = default;

	static CancellationToken create() {
		return CancellationToken(std::make_shared<std::atomic<bool>>(false));
	}

	void cancel() const noexcept {
		if (flag_) {
			flag_->store(true, std::memory_order_release);
		}
	}

	void reset() const noexcept {
		if (flag_) {
			flag_->store(false, std::memory_order_release);
		}
	}

	bool isCancelled() const noexcept {
		return flag_ && flag_->load(std::memory_order_acquire);
	}

	bool valid() const noexcept {
		return static_cast<bool>(flag_);
	}

	explicit operator bool() const noexcept {
		return valid();
	}

	std::shared_ptr<std::atomic<bool>> raw() const noexcept {
		return flag_;
	}

  private:
	explicit CancellationToken(std::shared_ptr<std::atomic<bool>> flag)
	    : flag_(std::move(flag)) {}

	std::shared_ptr<std::atomic<bool>> flag_;
};

// Extends existing execution limits with global and per-function native call quotas.
// By default maxNativeCalls is unset (unlimited) to preserve backward compatibility.
// Setting maxNativeCalls = 0 forbids all counted host native calls.
struct NativeCallLimitConfig {
	std::optional<uint64_t> maxNativeCalls;
	std::map<std::string, uint64_t> nativeFunctionLimits;
	// Standard library functions (e.g. println, Array/String helpers) are internal
	// runtime operations by default unless explicitly listed in nativeFunctionLimits.
	bool countStandardLibrary = false;

	void clear() {
		maxNativeCalls.reset();
		nativeFunctionLimits.clear();
		countStandardLibrary = false;
	}

	bool hasAnyLimit() const noexcept {
		return maxNativeCalls.has_value() || !nativeFunctionLimits.empty();
	}
};

struct ExecutionReport {
	bool success = false;
	TerminationReason terminationReason = TerminationReason::NotStarted;
	// Optional compilation duration when compilation occurred for this run.
	std::optional<double> compilationTimeMs;
	double executionTimeMs = 0.0;
	double totalTimeMs = 0.0;
	uint64_t executedOpcodes = 0;
	// VM-managed memory only (NOT total host process RSS/RAM).
	size_t peakMemoryBytes = 0;
	size_t currentMemoryBytes = 0;
	std::optional<uint64_t> allocatedBytes;
	std::optional<uint64_t> freedBytes;
	uint64_t gcCount = 0;
	std::optional<double> gcTimeMs;
	uint64_t nativeCallCount = 0;
	uint64_t rejectedNativeCallCount = 0;
	std::optional<double> nativeExecutionTimeMs;
	std::map<std::string, uint64_t> nativeCallsByFunction;
	uint32_t maxCallDepth = 0;
	std::optional<uint64_t> remainingOpcodeBudget;
	// Limit details populated when terminationReason is a limit violation.
	std::optional<uint64_t> limit;
	std::optional<std::string> function;
	std::optional<std::string> errorCode;
	std::optional<std::string> errorMessage;
	bool detailedMetricsCollected = false;

	void resetForRun(bool preserveCompilationTime) {
		std::optional<double> savedCompile =
		    preserveCompilationTime ? compilationTimeMs : std::nullopt;
		*this = ExecutionReport{};
		compilationTimeMs = savedCompile;
	}
};

} // namespace Autolang

#endif
