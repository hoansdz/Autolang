#ifndef HOST_CALL_HPP
#define HOST_CALL_HPP

#include "backend/vm/AVM.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace Autolang {

// The host asked for something the program cannot do in its current state
struct HostCallError : std::logic_error {
	using std::logic_error::logic_error;
};

struct HostCallResult {
	enum class Status : uint8_t {
		OK,
		// The program threw while the call was running
		EXCEPTION,
		// The call never started: no live program, unknown function, wrong arguments...
		INVALID
	};
	Status status = Status::OK;
	std::string error;
	std::optional<ExceptionInfo> info;

	inline explicit operator bool() const { return status == Status::OK; }
};

// Builds argument `index` for a parameter of type `expected`. An error is
// reported with notifier.throwException
using HostArgument =
    std::function<AObject *(ANotifier &notifier, uint32_t index, ClassId expected)>;
// Receives the returned value, nullptr when the function returns nothing. The
// value is only guaranteed to live until this function returns
using HostReturn = std::function<void(ANotifier &notifier, AObject *value)>;
using HostFunctionHandle = uint64_t;

// State behind ACompiler::callFunction and friends
struct HostCallState {
	bool keepAliveAfterRun = false;
	bool alive = false;
	// Nesting level of run() and host calls, and the thread that is inside them
	uint32_t depth = 0;
	std::atomic<std::thread::id> owner{std::thread::id()};

	// Function objects held by the host. Handles are never reused, so one that
	// outlives its program is simply not found
	HostFunctionHandle nextHandle = 1;
	std::unordered_map<HostFunctionHandle, AObject *> handles;

	// A host garbage collector may drop a handle at any time and from any thread,
	// so drops wait here until the program is not in the middle of something
	std::mutex droppedMutex;
	std::vector<HostFunctionHandle> dropped;
};

} // namespace Autolang

#endif
