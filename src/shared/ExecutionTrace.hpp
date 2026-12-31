#ifndef AUTOLANG_EXECUTION_TRACE_HPP
#define AUTOLANG_EXECUTION_TRACE_HPP

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Autolang {

enum class TraceEventType : uint8_t {
	ExecutionStarted = 0,
	ExecutionCompleted,
	FunctionEnter,
	FunctionExit,
	NativeCallStarted,
	NativeCallCompleted,
	NativeCallRejected,
	RuntimeException,
	ResourceLimitExceeded,
	CancellationRequested,
	ExecutionCancelled,
	GarbageCollection
};

inline const char *traceEventTypeToString(TraceEventType type) noexcept {
	switch (type) {
		case TraceEventType::ExecutionStarted: return "execution_started";
		case TraceEventType::ExecutionCompleted: return "execution_completed";
		case TraceEventType::FunctionEnter: return "function_enter";
		case TraceEventType::FunctionExit: return "function_exit";
		case TraceEventType::NativeCallStarted: return "native_call_started";
		case TraceEventType::NativeCallCompleted: return "native_call_completed";
		case TraceEventType::NativeCallRejected: return "native_call_rejected";
		case TraceEventType::RuntimeException: return "runtime_exception";
		case TraceEventType::ResourceLimitExceeded: return "resource_limit_exceeded";
		case TraceEventType::CancellationRequested: return "cancellation_requested";
		case TraceEventType::ExecutionCancelled: return "execution_cancelled";
		case TraceEventType::GarbageCollection: return "garbage_collection";
	}
	return "unknown";
}

struct TraceConfig {
	bool enabled = false;
	uint32_t maxEvents = 1000;
	size_t maxBytes = 1048576; // 1 MiB
	bool includeArguments = false;
	bool includeReturnValues = false;
	bool includeInternalCalls = false;
	bool includeSourceLocation = true;
	bool nativeCallsOnly = false;
	uint32_t maxValueDepth = 3;
	uint32_t maxStringLength = 256;
	uint32_t maxCollectionItems = 16;
};

struct TraceLocation {
	std::string file;
	uint32_t line = 0;
	uint32_t column = 0;
};

struct TraceEvent {
	uint64_t sequence = 0;
	TraceEventType type = TraceEventType::ExecutionStarted;
	uint64_t timestampUs = 0;
	std::string function;
	uint32_t depth = 0;
	std::optional<TraceLocation> location;
	std::optional<uint64_t> durationUs;
	bool mocked = false;
	std::optional<std::string> errorCode;
	std::optional<std::string> message;
	// Safe serialized snapshot strings (never raw AObject* pointers)
	std::vector<std::string> argumentsJson;
	std::optional<std::string> returnValueJson;
	std::optional<size_t> collectedBytes;

	size_t estimateBytes() const noexcept {
		size_t total = sizeof(TraceEvent) + function.size();
		if (location) total += location->file.size();
		if (errorCode) total += errorCode->size();
		if (message) total += message->size();
		for (const auto &a : argumentsJson) total += a.size();
		if (returnValueJson) total += returnValueJson->size();
		return total;
	}
};

struct ExecutionTrace {
	std::vector<TraceEvent> events;
	bool truncated = false;
	uint64_t droppedEventCount = 0;
	size_t usedBytes = 0;
	uint64_t nextSequence = 1;
	std::chrono::steady_clock::time_point startTime;
	bool started = false;

	void clear() {
		events.clear();
		truncated = false;
		droppedEventCount = 0;
		usedBytes = 0;
		nextSequence = 1;
		started = false;
	}

	void beginExecution() {
		clear();
		startTime = std::chrono::steady_clock::now();
		started = true;
	}

	uint64_t elapsedUs() const noexcept {
		if (!started) return 0;
		auto now = std::chrono::steady_clock::now();
		auto diff = std::chrono::duration_cast<std::chrono::microseconds>(now - startTime).count();
		return diff > 0 ? static_cast<uint64_t>(diff) : 0;
	}

	bool record(const TraceConfig &cfg, TraceEvent ev) {
		if (!cfg.enabled) {
			return false;
		}
		const size_t est = ev.estimateBytes();
		if (events.size() >= cfg.maxEvents || usedBytes + est > cfg.maxBytes) {
			truncated = true;
			++droppedEventCount;
			return false;
		}
		ev.sequence = nextSequence++;
		ev.timestampUs = elapsedUs();
		usedBytes += est;
		events.push_back(std::move(ev));
		return true;
	}
};

} // namespace Autolang

#endif
