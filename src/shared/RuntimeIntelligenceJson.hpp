#ifndef AUTOLANG_RUNTIME_INTELLIGENCE_JSON_HPP
#define AUTOLANG_RUNTIME_INTELLIGENCE_JSON_HPP

#include "shared/ExecutionTrace.hpp"
#include "shared/NativeMetadata.hpp"
#include "shared/NativeMock.hpp"
#include "shared/RuntimeIntelligence.hpp"
#include <third_party/nlohmann/json.hpp>

namespace Autolang {
namespace RIJson {

inline nlohmann::json executionReportToJson(const ExecutionReport &r) {
	nlohmann::json j;
	j["success"] = r.success;
	j["terminationReason"] = terminationReasonToString(r.terminationReason);
	if (r.compilationTimeMs.has_value()) {
		j["compilationTimeMs"] = *r.compilationTimeMs;
	} else {
		j["compilationTimeMs"] = nullptr;
	}
	j["executionTimeMs"] = r.executionTimeMs;
	j["totalTimeMs"] = r.totalTimeMs;
	j["executedOpcodes"] = r.executedOpcodes;
	j["peakMemoryBytes"] = r.peakMemoryBytes;
	j["currentMemoryBytes"] = r.currentMemoryBytes;
	if (r.allocatedBytes.has_value()) {
		j["allocatedBytes"] = *r.allocatedBytes;
	} else {
		j["allocatedBytes"] = nullptr;
	}
	if (r.freedBytes.has_value()) {
		j["freedBytes"] = *r.freedBytes;
	} else {
		j["freedBytes"] = nullptr;
	}
	j["gcCount"] = r.gcCount;
	if (r.gcTimeMs.has_value()) {
		j["gcTimeMs"] = *r.gcTimeMs;
	} else {
		j["gcTimeMs"] = nullptr;
	}
	j["nativeCallCount"] = r.nativeCallCount;
	j["rejectedNativeCallCount"] = r.rejectedNativeCallCount;
	if (r.nativeExecutionTimeMs.has_value()) {
		j["nativeExecutionTimeMs"] = *r.nativeExecutionTimeMs;
	} else {
		j["nativeExecutionTimeMs"] = nullptr;
	}
	if (r.detailedMetricsCollected) {
		nlohmann::json byFn = nlohmann::json::object();
		for (const auto &[k, v] : r.nativeCallsByFunction) {
			byFn[k] = v;
		}
		j["nativeCallsByFunction"] = std::move(byFn);
	} else {
		j["nativeCallsByFunction"] = nullptr;
	}
	j["maxCallDepth"] = r.maxCallDepth;
	if (r.remainingOpcodeBudget.has_value()) {
		j["remainingOpcodeBudget"] = *r.remainingOpcodeBudget;
	} else {
		j["remainingOpcodeBudget"] = nullptr;
	}
	if (r.limit.has_value()) {
		j["limit"] = *r.limit;
	}
	if (r.function.has_value()) {
		j["function"] = *r.function;
	}
	if (r.errorCode.has_value()) {
		j["errorCode"] = *r.errorCode;
	} else {
		j["errorCode"] = nullptr;
	}
	if (r.errorMessage.has_value()) {
		j["errorMessage"] = *r.errorMessage;
	} else {
		j["errorMessage"] = nullptr;
	}
	return j;
}

inline NativeCallLimitConfig parseNativeCallLimitConfig(const nlohmann::json &limits) {
	NativeCallLimitConfig cfg;
	if (!limits.is_object()) {
		return cfg;
	}
	if (limits.contains("maxNativeCalls")) {
		const auto &v = limits["maxNativeCalls"];
		if (v.is_number_unsigned()) {
			cfg.maxNativeCalls = v.get<uint64_t>();
		} else if (v.is_number_integer()) {
			int64_t iv = v.get<int64_t>();
			if (iv >= 0) {
				cfg.maxNativeCalls = static_cast<uint64_t>(iv);
			}
		}
	}
	if (limits.contains("countStandardLibraryNativeCalls") &&
	    limits["countStandardLibraryNativeCalls"].is_boolean()) {
		cfg.countStandardLibrary =
		    limits["countStandardLibraryNativeCalls"].get<bool>();
	}
	if (limits.contains("nativeFunctionLimits") &&
	    limits["nativeFunctionLimits"].is_object()) {
		for (auto it = limits["nativeFunctionLimits"].begin();
		     it != limits["nativeFunctionLimits"].end(); ++it) {
			if (it.value().is_number_unsigned()) {
				cfg.nativeFunctionLimits[it.key()] = it.value().get<uint64_t>();
			} else if (it.value().is_number_integer()) {
				int64_t iv = it.value().get<int64_t>();
				if (iv >= 0) {
					cfg.nativeFunctionLimits[it.key()] =
					    static_cast<uint64_t>(iv);
				}
			}
		}
	}
	return cfg;
}

inline TraceConfig parseTraceConfig(const nlohmann::json &j) {
	TraceConfig cfg;
	const nlohmann::json *src = &j;
	if (j.is_object() && j.contains("trace") && j["trace"].is_object()) {
		src = &j["trace"];
	}
	if (!src->is_object()) return cfg;
	if (src->contains("enabled") && (*src)["enabled"].is_boolean())
		cfg.enabled = (*src)["enabled"].get<bool>();
	if (src->contains("maxEvents") && (*src)["maxEvents"].is_number_unsigned())
		cfg.maxEvents = (*src)["maxEvents"].get<uint32_t>();
	if (src->contains("maxBytes") && (*src)["maxBytes"].is_number_unsigned())
		cfg.maxBytes = (*src)["maxBytes"].get<size_t>();
	if (src->contains("includeArguments") && (*src)["includeArguments"].is_boolean())
		cfg.includeArguments = (*src)["includeArguments"].get<bool>();
	if (src->contains("includeReturnValues") && (*src)["includeReturnValues"].is_boolean())
		cfg.includeReturnValues = (*src)["includeReturnValues"].get<bool>();
	if (src->contains("includeInternalCalls") && (*src)["includeInternalCalls"].is_boolean())
		cfg.includeInternalCalls = (*src)["includeInternalCalls"].get<bool>();
	if (src->contains("includeSourceLocation") && (*src)["includeSourceLocation"].is_boolean())
		cfg.includeSourceLocation = (*src)["includeSourceLocation"].get<bool>();
	if (src->contains("nativeCallsOnly") && (*src)["nativeCallsOnly"].is_boolean())
		cfg.nativeCallsOnly = (*src)["nativeCallsOnly"].get<bool>();
	if (src->contains("maxValueDepth") && (*src)["maxValueDepth"].is_number_unsigned())
		cfg.maxValueDepth = (*src)["maxValueDepth"].get<uint32_t>();
	if (src->contains("maxStringLength") && (*src)["maxStringLength"].is_number_unsigned())
		cfg.maxStringLength = (*src)["maxStringLength"].get<uint32_t>();
	if (src->contains("maxCollectionItems") && (*src)["maxCollectionItems"].is_number_unsigned())
		cfg.maxCollectionItems = (*src)["maxCollectionItems"].get<uint32_t>();
	return cfg;
}

inline nlohmann::json executionTraceToJson(const ExecutionTrace &trace) {
	nlohmann::json events = nlohmann::json::array();
	for (const auto &ev : trace.events) {
		nlohmann::json ej;
		ej["sequence"] = ev.sequence;
		ej["type"] = traceEventTypeToString(ev.type);
		ej["timestampUs"] = ev.timestampUs;
		if (!ev.function.empty()) {
			ej["function"] = ev.function;
		}
		if (ev.depth > 0) {
			ej["depth"] = ev.depth;
		}
		if (ev.location.has_value() && (ev.location->line > 0 || !ev.location->file.empty())) {
			ej["location"] = {
			    {"file", ev.location->file},
			    {"line", ev.location->line},
			    {"column", ev.location->column}
			};
		}
		if (ev.durationUs.has_value()) {
			ej["durationUs"] = *ev.durationUs;
		}
		if (ev.mocked) {
			ej["mocked"] = true;
		}
		if (ev.errorCode.has_value()) {
			ej["errorCode"] = *ev.errorCode;
		}
		if (ev.message.has_value()) {
			ej["message"] = *ev.message;
		}
		if (!ev.argumentsJson.empty()) {
			nlohmann::json args = nlohmann::json::array();
			for (const auto &a : ev.argumentsJson) {
				try {
					args.push_back(nlohmann::json::parse(a));
				} catch (...) {
					args.push_back(a);
				}
			}
			ej["arguments"] = std::move(args);
		}
		if (ev.returnValueJson.has_value()) {
			try {
				ej["returnValue"] = nlohmann::json::parse(*ev.returnValueJson);
			} catch (...) {
				ej["returnValue"] = *ev.returnValueJson;
			}
		}
		if (ev.collectedBytes.has_value()) {
			ej["collectedBytes"] = *ev.collectedBytes;
		}
		events.push_back(std::move(ej));
	}
	return {
	    {"events", std::move(events)},
	    {"truncated", trace.truncated},
	    {"droppedEventCount", trace.droppedEventCount}
	};
}

inline NativeFunctionMetadata parseNativeFunctionMetadata(const std::string &name,
                                                          const nlohmann::json &j) {
	NativeFunctionMetadata m;
	m.name = name;
	if (!j.is_object()) return m;
	if (j.contains("library") && j["library"].is_string()) {
		m.library = j["library"].get<std::string>();
	}
	if (j.contains("description") && j["description"].is_string()) {
		m.description = j["description"].get<std::string>();
	}
	if (j.contains("capabilities") && j["capabilities"].is_array()) {
		m.hasCapabilitiesDeclared = true;
		for (const auto &c : j["capabilities"]) {
			if (c.is_string()) m.capabilities.push_back(c.get<std::string>());
		}
		std::sort(m.capabilities.begin(), m.capabilities.end());
		m.capabilities.erase(std::unique(m.capabilities.begin(), m.capabilities.end()),
		                     m.capabilities.end());
	}
	if (j.contains("effects") && j["effects"].is_array()) {
		m.hasEffectsDeclared = true;
		for (const auto &e : j["effects"]) {
			if (e.is_string()) {
				auto eff = parseSideEffect(e.get<std::string>());
				m.effects.push_back(eff.value_or(SideEffect::Unknown));
			}
		}
		if (m.effects.size() > 1) {
			m.effects.erase(std::remove(m.effects.begin(), m.effects.end(), SideEffect::Pure),
			                m.effects.end());
		}
		std::sort(m.effects.begin(), m.effects.end());
		m.effects.erase(std::unique(m.effects.begin(), m.effects.end()), m.effects.end());
	}
	if (j.contains("sensitive") && j["sensitive"].is_boolean()) {
		m.sensitive = j["sensitive"].get<bool>();
	}
	if (j.contains("sensitiveReturn") && j["sensitiveReturn"].is_boolean()) {
		m.sensitiveReturn = j["sensitiveReturn"].get<bool>();
	}
	if (j.contains("sensitiveArgs") && j["sensitiveArgs"].is_array()) {
		for (const auto &idx : j["sensitiveArgs"]) {
			if (idx.is_number_unsigned()) {
				m.sensitiveParamIndices.push_back(idx.get<uint32_t>());
			}
		}
	}
	if (j.contains("mockable") && j["mockable"].is_boolean()) {
		m.mockable = j["mockable"].get<bool>();
	}
	return m;
}

inline CapabilityPolicy parseCapabilityPolicy(const nlohmann::json &j) {
	CapabilityPolicy policy;
	if (!j.is_object()) return policy;
	if (j.contains("enabled") && j["enabled"].is_boolean()) {
		policy.enabled = j["enabled"].get<bool>();
	}
	if (j.contains("strict") && j["strict"].is_boolean()) {
		policy.strict = j["strict"].get<bool>();
	}
	if (j.contains("allowedCapabilities") && j["allowedCapabilities"].is_array()) {
		policy.enabled = true;
		for (const auto &c : j["allowedCapabilities"]) {
			if (c.is_string()) policy.allowedCapabilities.insert(c.get<std::string>());
		}
	}
	return policy;
}

inline NativeMockEntry parseMockEntry(const nlohmann::json &v) {
	NativeMockEntry entry;
	if (v.is_null()) {
		entry.kind = MockKind::Null;
		entry.jsonValue = "null";
		return entry;
	}
	if (v.is_object() && v.contains("__mock")) {
		std::string mode = v["__mock"].is_string() ? v["__mock"].get<std::string>() : "";
		if (mode == "void") {
			entry.kind = MockKind::Void;
			return entry;
		}
		if (mode == "null") {
			entry.kind = MockKind::Null;
			entry.jsonValue = "null";
			return entry;
		}
		if (mode == "error") {
			entry.kind = MockKind::Error;
			entry.errorMessage = v.value("message", "Simulated mock error");
			return entry;
		}
		if (mode == "sequence" && v.contains("values") && v["values"].is_array()) {
			entry.kind = MockKind::Sequence;
			for (const auto &item : v["values"]) {
				entry.sequenceJson.push_back(item.dump());
			}
			return entry;
		}
		if (mode == "value" && v.contains("value")) {
			entry.kind = MockKind::JsonValue;
			entry.jsonValue = v["value"].dump();
			return entry;
		}
	}
	entry.kind = MockKind::JsonValue;
	entry.jsonValue = v.dump();
	return entry;
}

inline DryRunOptions parseDryRunOptions(const nlohmann::json &j) {
	DryRunOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("strict") && j["strict"].is_boolean()) {
		opts.strict = j["strict"].get<bool>();
	}
	if (j.contains("includeTrace") && j["includeTrace"].is_boolean()) {
		opts.includeTrace = j["includeTrace"].get<bool>();
	}
	if (j.contains("mocks") && j["mocks"].is_object()) {
		for (auto it = j["mocks"].begin(); it != j["mocks"].end(); ++it) {
			opts.mocks[it.key()] = parseMockEntry(it.value());
		}
	}
	return opts;
}

inline std::string dryRunReportToJsonString(const DryRunReport &r) {
	nlohmann::json calls = nlohmann::json::array();
	for (const auto &c : r.calls) {
		nlohmann::json cj;
		cj["function"] = c.function;
		cj["mocked"] = c.mocked;
		if (c.durationUs > 0) cj["durationUs"] = c.durationUs;
		calls.push_back(std::move(cj));
	}
	std::string out;
	out.reserve(r.executionReportJson.size() + r.executionTraceJson.size() +
	            r.diagnosticsJson.size() + 256);
	out += "{\"success\":";
	out += (r.success ? "true" : "false");
	out += ",\"mode\":";
	out += nlohmann::json(r.mode).dump();
	out += ",\"simulated\":";
	out += (r.simulated ? "true" : "false");
	out += ",\"calls\":";
	out += calls.dump();
	out += ",\"executionReport\":";
	out += r.executionReportJson.empty() ? "{}" : r.executionReportJson;
	out += ",\"executionTrace\":";
	out += r.executionTraceJson.empty() ? "{}" : r.executionTraceJson;
	out += ",\"diagnostics\":";
	out += r.diagnosticsJson.empty() ? "[]" : r.diagnosticsJson;
	out += "}";
	return out;
}

inline nlohmann::json dryRunReportToJson(const DryRunReport &r) {
	nlohmann::json calls = nlohmann::json::array();
	for (const auto &c : r.calls) {
		nlohmann::json cj;
		cj["function"] = c.function;
		cj["mocked"] = c.mocked;
		if (c.durationUs > 0) cj["durationUs"] = c.durationUs;
		calls.push_back(std::move(cj));
	}
	nlohmann::json j;
	j["success"] = r.success;
	j["mode"] = r.mode;
	j["simulated"] = r.simulated;
	j["calls"] = std::move(calls);
	try {
		j["executionReport"] = r.executionReportJson.empty()
		                           ? nlohmann::json::object()
		                           : nlohmann::json::parse(r.executionReportJson);
	} catch (...) {
		j["executionReport"] = nlohmann::json::object();
	}
	try {
		j["executionTrace"] = r.executionTraceJson.empty()
		                          ? nlohmann::json::object()
		                          : nlohmann::json::parse(r.executionTraceJson);
	} catch (...) {
		j["executionTrace"] = nlohmann::json::object();
	}
	try {
		j["diagnostics"] = r.diagnosticsJson.empty()
		                       ? nlohmann::json::array()
		                       : nlohmann::json::parse(r.diagnosticsJson);
	} catch (...) {
		j["diagnostics"] = nlohmann::json::array();
	}
	return j;
}

} // namespace RIJson
} // namespace Autolang

#endif
