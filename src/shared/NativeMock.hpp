#ifndef AUTOLANG_NATIVE_MOCK_HPP
#define AUTOLANG_NATIVE_MOCK_HPP

#include "shared/Type.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Autolang {

enum class MockKind : uint8_t {
	JsonValue = 0,
	Sequence,
	Null,
	Void,
	Error,
	Callback
};

struct NativeMockEntry {
	MockKind kind = MockKind::Null;
	// Serialized JSON string for JsonValue mode (avoids pulling nlohmann/json into AVM.hpp).
	std::string jsonValue;
	// Queue of JSON strings for Sequence mode.
	std::vector<std::string> sequenceJson;
	// Error message for Error mode.
	std::string errorMessage;
	// Host-provided mock callback (C++ only).
	ANativeLambdaFunction callback;
	// Per-execution index into sequenceJson.
	size_t cursor = 0;

	void resetCursor() noexcept { cursor = 0; }
};

struct DryRunCallRecord {
	std::string function;
	bool mocked = false;
	uint64_t durationUs = 0;
};

struct DryRunOptions {
	bool strict = true;
	bool includeTrace = true;
	std::map<std::string, NativeMockEntry> mocks;
};

struct DryRunReport {
	bool success = false;
	std::string mode = "dry_run";
	bool simulated = true;
	std::vector<DryRunCallRecord> calls;
	std::string executionReportJson;
	std::string executionTraceJson;
	std::string diagnosticsJson;
};

} // namespace Autolang

#endif
