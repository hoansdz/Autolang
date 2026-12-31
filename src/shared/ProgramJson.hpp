#ifndef AUTOLANG_PROGRAM_JSON_HPP
#define AUTOLANG_PROGRAM_JSON_HPP

#include "frontend/ProgramHandle.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include "shared/RuntimeValue.hpp"
#include <map>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {
namespace ProgramJson {

inline ProgramCompileOptions parseCompileOptions(const nlohmann::json &j) {
	ProgramCompileOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("entryPoint") && j["entryPoint"].is_string()) {
		opts.entryPoint = j["entryPoint"].get<std::string>();
	}
	if (j.contains("allowLateinitKeyword") && j["allowLateinitKeyword"].is_boolean()) {
		opts.allowLateinitKeyword = j["allowLateinitKeyword"].get<bool>();
	}
	if (j.contains("allowNonNullAssertion") && j["allowNonNullAssertion"].is_boolean()) {
		opts.allowNonNullAssertion = j["allowNonNullAssertion"].get<bool>();
	}
	if (j.contains("strictInputs") && j["strictInputs"].is_boolean()) {
		opts.strictInputs = j["strictInputs"].get<bool>();
	}
	if (j.contains("inputs") && j["inputs"].is_object()) {
		for (auto it = j["inputs"].begin(); it != j["inputs"].end(); ++it) {
			ProgramInputDecl decl;
			decl.name = it.key();
			if (it.value().is_string()) {
				decl.typeExpr = it.value().get<std::string>();
			} else if (it.value().is_object()) {
				decl.typeExpr = it.value().value("type", "");
				decl.required = it.value().value("required", true);
				if (it.value().contains("default")) {
					decl.defaultValue = RuntimeValueConv::jsonToRuntimeValue(it.value()["default"]);
					decl.required = false;
				}
			}
			opts.inputs.push_back(std::move(decl));
		}
	}
	return opts;
}

inline std::map<std::string, RuntimeValue> parseInputsMap(const nlohmann::json &j) {
	std::map<std::string, RuntimeValue> out;
	if (!j.is_object()) return out;
	for (auto it = j.begin(); it != j.end(); ++it) {
		out.emplace(it.key(), RuntimeValueConv::jsonToRuntimeValue(it.value()));
	}
	return out;
}

inline std::vector<RuntimeValue> parseArgsArray(const nlohmann::json &j) {
	std::vector<RuntimeValue> out;
	if (!j.is_array()) return out;
	out.reserve(j.size());
	for (const auto &el : j) {
		out.push_back(RuntimeValueConv::jsonToRuntimeValue(el));
	}
	return out;
}

inline std::optional<ProgramExecutionLimits> parseLimits(const nlohmann::json &j) {
	if (!j.is_object()) return std::nullopt;
	ProgramExecutionLimits lim;
	bool any = false;
	if (j.contains("maxOpcodeCount") && j["maxOpcodeCount"].is_number_unsigned()) {
		lim.maxOpcodeCount = j["maxOpcodeCount"].get<uint32_t>();
		any = true;
	}
	if (j.contains("maxMemoryBytes") && j["maxMemoryBytes"].is_number_unsigned()) {
		lim.maxMemoryBytes = j["maxMemoryBytes"].get<size_t>();
		any = true;
	}
	if (j.contains("executionTimeoutMs") && j["executionTimeoutMs"].is_number_unsigned()) {
		lim.executionTimeoutMs = j["executionTimeoutMs"].get<uint32_t>();
		any = true;
	}
	if (j.contains("maxNativeCalls") && j["maxNativeCalls"].is_number_unsigned()) {
		lim.maxNativeCalls = j["maxNativeCalls"].get<uint64_t>();
		any = true;
	}
	if (j.contains("nativeFunctionLimits") && j["nativeFunctionLimits"].is_object()) {
		for (auto it = j["nativeFunctionLimits"].begin(); it != j["nativeFunctionLimits"].end(); ++it) {
			if (it.value().is_number_unsigned()) {
				lim.nativeFunctionLimits[it.key()] = it.value().get<uint64_t>();
				any = true;
			}
		}
	}
	return any ? std::optional<ProgramExecutionLimits>(std::move(lim)) : std::nullopt;
}

inline ProgramExecutionOptions parseExecutionOptions(const nlohmann::json &j) {
	ProgramExecutionOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("limits") && j["limits"].is_object()) {
		opts.limits = parseLimits(j["limits"]);
	}
	if (j.contains("trace") && j["trace"].is_object()) {
		opts.trace = RIJson::parseTraceConfig(j["trace"]);
	}
	if (j.contains("capabilityPolicy") && j["capabilityPolicy"].is_object()) {
		opts.capabilityPolicy = RIJson::parseCapabilityPolicy(j["capabilityPolicy"]);
	}
	if (j.contains("mocks") && j["mocks"].is_object()) {
		for (auto it = j["mocks"].begin(); it != j["mocks"].end(); ++it) {
			NativeMockEntry entry;
			if (it.value().is_null()) {
				entry.kind = MockKind::Null;
				entry.jsonValue = "null";
			} else {
				entry.kind = MockKind::JsonValue;
				entry.jsonValue = it.value().dump();
			}
			opts.mocks[it.key()] = std::move(entry);
		}
	}
	if (j.contains("captureOutput") && j["captureOutput"].is_boolean()) {
		opts.captureOutput = j["captureOutput"].get<bool>();
	}
	if (j.contains("entryPoint") && j["entryPoint"].is_string()) {
		opts.entryPoint = j["entryPoint"].get<std::string>();
	}
	return opts;
}

inline ProgramDryRunOptions parseDryRunOptions(const nlohmann::json &j) {
	ProgramDryRunOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("strict") && j["strict"].is_boolean()) {
		opts.strict = j["strict"].get<bool>();
	}
	if (j.contains("includeTrace") && j["includeTrace"].is_boolean()) {
		opts.includeTrace = j["includeTrace"].get<bool>();
	}
	if (j.contains("limits") && j["limits"].is_object()) {
		opts.limits = parseLimits(j["limits"]);
	}
	if (j.contains("capabilityPolicy") && j["capabilityPolicy"].is_object()) {
		opts.capabilityPolicy = RIJson::parseCapabilityPolicy(j["capabilityPolicy"]);
	}
	if (j.contains("entryPoint") && j["entryPoint"].is_string()) {
		opts.entryPoint = j["entryPoint"].get<std::string>();
	}
	if (j.contains("mocks") && j["mocks"].is_object()) {
		for (auto it = j["mocks"].begin(); it != j["mocks"].end(); ++it) {
			NativeMockEntry entry;
			if (it.value().is_null()) {
				entry.kind = MockKind::Null;
				entry.jsonValue = "null";
			} else {
				entry.kind = MockKind::JsonValue;
				entry.jsonValue = it.value().dump();
			}
			opts.mocks[it.key()] = std::move(entry);
		}
	}
	return opts;
}

inline nlohmann::json functionInfoToJson(const ProgramFunctionInfo &info) {
	nlohmann::json params = nlohmann::json::array();
	for (const auto &p : info.params) {
		params.push_back({
		    {"name", p.name},
		    {"type", p.typeName},
		    {"nullable", p.nullable},
		    {"hasDefault", p.hasDefault},
		});
	}
	return {
	    {"id", info.id},
	    {"name", info.name},
	    {"qualifiedName", info.qualifiedName},
	    {"params", std::move(params)},
	    {"returnType", info.returnTypeName},
	    {"returnNullable", info.returnNullable},
	    {"isStatic", info.isStatic},
	    {"isNative", info.isNative},
	    {"isHostCallable", info.isHostCallable},
	};
}

inline nlohmann::json executionResultToJson(const ProgramExecutionResult &res) {
	nlohmann::json j;
	j["success"] = res.success;
	j["valueKind"] = runtimeValueKindToString(res.value.kind);
	if (res.value.kind == RuntimeValueKind::Void) {
		j["value"] = nullptr;
	} else {
		j["value"] = RuntimeValueConv::runtimeValueToPlainJson(res.value);
	}
	j["output"] = res.output;
	j["report"] = RIJson::executionReportToJson(res.report);
	try {
		j["diagnostics"] = nlohmann::json::parse(res.diagnosticsJson.empty() ? "[]" : res.diagnosticsJson);
	} catch (...) {
		j["diagnostics"] = nlohmann::json::array();
	}
	try {
		j["executionTrace"] = nlohmann::json::parse(res.executionTraceJson.empty() ? "{}" : res.executionTraceJson);
	} catch (...) {
		j["executionTrace"] = nlohmann::json::object();
	}
	if (!res.errorCode.empty()) j["errorCode"] = res.errorCode;
	if (!res.errorMessage.empty()) j["errorMessage"] = res.errorMessage;
	if (res.exception.has_value()) {
		nlohmann::json frames = nlohmann::json::array();
		for (const auto &sf : res.exception->stackTrace) {
			frames.push_back({
			    {"functionName", sf.functionName},
			    {"file", sf.file},
			    {"line", sf.line},
			    {"col", sf.col},
			    {"native", sf.isNative},
			});
		}
		j["exception"] = {
		    {"message", res.exception->message},
		    {"type", res.exception->type},
		    {"file", res.exception->file},
		    {"line", res.exception->line},
		    {"col", res.exception->col},
		    {"stackTrace", std::move(frames)},
		};
	}
	return j;
}

inline nlohmann::json dryRunResultToJson(const ProgramDryRunResult &dr) {
	nlohmann::json calls = nlohmann::json::array();
	for (const auto &c : dr.calls) {
		calls.push_back({
		    {"function", c.function},
		    {"mocked", c.mocked},
		    {"durationUs", c.durationUs},
		});
	}
	nlohmann::json j;
	j["success"] = dr.success;
	j["mode"] = dr.mode;
	j["simulated"] = dr.simulated;
	j["valueKind"] = runtimeValueKindToString(dr.value.kind);
	j["value"] = (dr.value.kind == RuntimeValueKind::Void)
	                 ? nlohmann::json(nullptr)
	                 : RuntimeValueConv::runtimeValueToPlainJson(dr.value);
	j["output"] = dr.output;
	j["calls"] = std::move(calls);
	j["executionReport"] = RIJson::executionReportToJson(dr.report);
	try {
		j["executionTrace"] = nlohmann::json::parse(dr.executionTraceJson.empty() ? "{}" : dr.executionTraceJson);
	} catch (...) {
		j["executionTrace"] = nlohmann::json::object();
	}
	try {
		j["diagnostics"] = nlohmann::json::parse(dr.diagnosticsJson.empty() ? "[]" : dr.diagnosticsJson);
	} catch (...) {
		j["diagnostics"] = nlohmann::json::array();
	}
	if (!dr.errorCode.empty()) j["errorCode"] = dr.errorCode;
	if (!dr.errorMessage.empty()) j["errorMessage"] = dr.errorMessage;
	return j;
}

inline nlohmann::json introspectionToJson(const ProgramIntrospection &info) {
	nlohmann::json inputs = nlohmann::json::array();
	for (const auto &inp : info.inputs) {
		inputs.push_back({
		    {"name", inp.name},
		    {"type", inp.typeName},
		    {"nullable", inp.nullable},
		    {"required", inp.required},
		    {"slotId", inp.slotId},
		});
	}
	nlohmann::json funcs = nlohmann::json::array();
	for (const auto &f : info.exportedFunctions) {
		funcs.push_back(functionInfoToJson(f));
	}
	return {
	    {"programId", info.programId},
	    {"sourcePath", info.sourcePath},
	    {"entryPoint", info.entryPoint},
	    {"valid", info.valid},
	    {"invalidReason", info.invalidReason},
	    {"inputs", std::move(inputs)},
	    {"outputType", info.outputType},
	    {"exportedFunctions", std::move(funcs)},
	    {"importedLibraries", info.importedLibraries},
	    {"requiredCapabilities", info.requiredCapabilities},
	    {"sideEffects", info.sideEffects},
	    {"bytecodeSize", info.bytecodeSize},
	    {"snapshotBytes", info.snapshotBytes},
	    {"functionCount", info.functionCount},
	    {"classCount", info.classCount},
	};
}

inline nlohmann::json countersToJson(const ProgramReuseCounters &c) {
	return {
	    {"lexCount", c.lexCount},
	    {"parseCount", c.parseCount},
	    {"codegenCount", c.codegenCount},
	    {"runCount", c.runCount},
	    {"callCount", c.callCount},
	    {"functionHandleCallCount", c.functionHandleCallCount},
	    {"functionNameLookupCount", c.functionNameLookupCount},
	    {"snapshotRestoreCount", c.snapshotRestoreCount},
	    {"snapshotSkipCount", c.snapshotSkipCount},
	    {"valueOnlyCallCount", c.valueOnlyCallCount},
	    {"batchExecutionCount", c.batchExecutionCount},
	    {"batchItemCount", c.batchItemCount},
	};
}

inline BatchExecutionOptions parseBatchOptions(const nlohmann::json &j) {
	BatchExecutionOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("continueOnError") && j["continueOnError"].is_boolean()) {
		opts.continueOnError = j["continueOnError"].get<bool>();
	}
	if (j.contains("resultMode") && j["resultMode"].is_string()) {
		std::string mode = j["resultMode"].get<std::string>();
		opts.resultMode = (mode == "full") ? ExecutionResultMode::Full : ExecutionResultMode::ValueOnly;
	}
	if (j.contains("maxItems") && j["maxItems"].is_number_unsigned()) {
		opts.maxItems = j["maxItems"].get<size_t>();
	}
	if (j.contains("totalTimeoutMs") && j["totalTimeoutMs"].is_number_unsigned()) {
		opts.totalTimeoutMs = j["totalTimeoutMs"].get<uint32_t>();
	} else if (j.contains("timeoutMs") && j["timeoutMs"].is_number_unsigned()) {
		opts.totalTimeoutMs = j["timeoutMs"].get<uint32_t>();
	}
	if (j.contains("totalOpcodeBudget") && j["totalOpcodeBudget"].is_number_unsigned()) {
		opts.totalOpcodeBudget = j["totalOpcodeBudget"].get<uint64_t>();
	}
	if (j.contains("totalNativeCallBudget") && j["totalNativeCallBudget"].is_number_unsigned()) {
		opts.totalNativeCallBudget = j["totalNativeCallBudget"].get<uint64_t>();
	}
	if (j.contains("maxResultBytes") && j["maxResultBytes"].is_number_unsigned()) {
		opts.maxResultBytes = j["maxResultBytes"].get<size_t>();
	}
	if (j.contains("validateAllBeforeRun") && j["validateAllBeforeRun"].is_boolean()) {
		opts.validateAllBeforeRun = j["validateAllBeforeRun"].get<bool>();
	}
	if (j.contains("captureOutput") && j["captureOutput"].is_boolean()) {
		opts.captureOutput = j["captureOutput"].get<bool>();
	}
	if (j.contains("entryPoint") && j["entryPoint"].is_string()) {
		opts.entryPoint = j["entryPoint"].get<std::string>();
	}
	if (j.contains("limits") && j["limits"].is_object()) {
		opts.limits = parseLimits(j["limits"]);
	}
	if (j.contains("trace") && j["trace"].is_object()) {
		opts.trace = RIJson::parseTraceConfig(j["trace"]);
	}
	if (j.contains("capabilityPolicy") && j["capabilityPolicy"].is_object()) {
		opts.capabilityPolicy = RIJson::parseCapabilityPolicy(j["capabilityPolicy"]);
	}
	if (j.contains("mocks") && j["mocks"].is_object()) {
		for (auto it = j["mocks"].begin(); it != j["mocks"].end(); ++it) {
			NativeMockEntry entry;
			if (it.value().is_null()) {
				entry.kind = MockKind::Null;
				entry.jsonValue = "null";
			} else {
				entry.kind = MockKind::JsonValue;
				entry.jsonValue = it.value().dump();
			}
			opts.mocks[it.key()] = std::move(entry);
		}
	}
	return opts;
}

inline nlohmann::json valueResultToJson(const ProgramValueResult &res) {
	if (res.success) {
		return {
		    {"ok", true},
		    {"k", runtimeValueKindToString(res.value.kind)},
		    {"v", (res.value.kind == RuntimeValueKind::Void)
		              ? nlohmann::json(nullptr)
		              : RuntimeValueConv::runtimeValueToPlainJson(res.value)},
		};
	}
	return {
	    {"ok", false},
	    {"code", res.errorCode},
	    {"msg", res.errorMessage},
	};
}

inline nlohmann::json batchSummaryToJson(const BatchExecutionSummary &s) {
	nlohmann::json j = {
	    {"success", s.success},
	    {"totalCount", s.totalCount},
	    {"completedCount", s.completedCount},
	    {"successCount", s.successCount},
	    {"failedCount", s.failedCount},
	    {"skippedCount", s.skippedCount},
	    {"cancelledCount", s.cancelledCount},
	    {"totalExecutionTimeMs", s.totalExecutionTimeMs},
	    {"totalExecutedOpcodes", s.totalExecutedOpcodes},
	    {"totalNativeCalls", s.totalNativeCalls},
	    {"rejectedNativeCalls", s.rejectedNativeCalls},
	    {"peakManagedMemoryBytes", s.peakManagedMemoryBytes},
	    {"terminationReason", terminationReasonToString(s.terminationReason)},
	    {"cancelled", s.cancelled},
	    {"truncated", s.truncated},
	};
	if (!s.errorCode.empty()) j["errorCode"] = s.errorCode;
	if (!s.errorMessage.empty()) j["errorMessage"] = s.errorMessage;
	return j;
}

inline nlohmann::json batchResultToJson(const BatchExecutionResult &b) {
	nlohmann::json items = nlohmann::json::array();
	items.get_ref<nlohmann::json::array_t &>().reserve(b.results.size());
	for (const auto &it : b.results) {
		nlohmann::json ij;
		ij["index"] = it.index;
		ij["success"] = it.success;
		if (it.skipped) ij["skipped"] = true;
		if (it.cancelled) ij["cancelled"] = true;
		if (it.success) {
			ij["valueKind"] = runtimeValueKindToString(it.value.kind);
			ij["value"] = (it.value.kind == RuntimeValueKind::Void)
			                  ? nlohmann::json(nullptr)
			                  : RuntimeValueConv::runtimeValueToPlainJson(it.value);
			if (!it.output.empty()) ij["output"] = it.output;
		} else {
			if (!it.errorCode.empty()) ij["errorCode"] = it.errorCode;
			if (!it.errorMessage.empty()) ij["errorMessage"] = it.errorMessage;
		}
		if (it.report.has_value()) {
			ij["report"] = RIJson::executionReportToJson(*it.report);
		}
		items.push_back(std::move(ij));
	}
	return {
	    {"summary", batchSummaryToJson(b.summary)},
	    {"results", std::move(items)},
	};
}

} // namespace ProgramJson
} // namespace Autolang

#endif
