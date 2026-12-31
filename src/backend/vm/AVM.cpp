#ifndef AVM_CPP
#define AVM_CPP

#include "backend/vm/AVM.hpp"
#include "backend/libs/array.hpp"
#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "shared/DefaultOperator.hpp"
#include "shared/NativeMockJson.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <third_party/nlohmann/json.hpp>

namespace Autolang {

std::optional<ExceptionInfo> AVM::getExceptionInfo(int64_t hostBase) {
	if (callFrames.getMaxSize() == 0) {
		return std::nullopt;
	}
	auto *mainCallFrame = &callFrames.objects[hostBase < 0 ? 0 : hostBase];
	if (!mainCallFrame->exception) {
		return std::nullopt;
	}
	ExceptionInfo info;
	if (mainCallFrame->exception->member &&
	    mainCallFrame->exception->member->data &&
	    mainCallFrame->exception->member->data[0] &&
	    mainCallFrame->exception->member->data[0]->str) {
		auto *s = mainCallFrame->exception->member->data[0]->str;
		info.message.assign(s->data, s->size);
	}
	info.type = isFatalException ? "VMException" : "Exception";

	std::vector<uint32_t> frameIndices;
	for (uint32_t i = static_cast<uint32_t>(hostBase + 1);
	     i < callFrames.getMaxSize(); ++i) {
		auto *currentCallFrame = &callFrames.objects[i];
		if (currentCallFrame->exception != mainCallFrame->exception ||
		    !currentCallFrame->func) {
			break;
		}
		frameIndices.push_back(i);
	}

	auto pushFrame = [&](uint32_t idx) {
		auto *frame = &callFrames.objects[idx];
		Function *func = frame->func;
		StackFrameInfo sf;
		if (hostBase < 0 && idx == 0) {
			sf.functionName = ".main";
			auto [line, path] = searchMainLine(func, frame->i);
			if (path && path[0] != '\0') {
				sf.file = path;
			}
			sf.line = line;
			sf.isNative = false;
		} else {
			sf.functionName = func->getName(data);
			sf.isNative = (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) != 0;
			if (!sf.isNative) {
				if (func->path && func->path[0] != '\0') {
					sf.file = func->path;
				}
				sf.line = searchLine(func, frame->i);
			}
		}
		if (info.file.empty() && !sf.isNative && !sf.file.empty()) {
			info.file = sf.file;
			info.line = sf.line;
		}
		info.stackTrace.push_back(std::move(sf));
	};

	if (frameIndices.size() > 64) {
		for (size_t k = frameIndices.size(); k-- > frameIndices.size() - 32;) {
			pushFrame(frameIndices[k]);
		}
		for (size_t k = 32; k-- > 1;) {
			pushFrame(frameIndices[k]);
		}
	} else {
		for (size_t k = frameIndices.size(); k-- > 1;) {
			pushFrame(frameIndices[k]);
		}
	}
	if (!frameIndices.empty()) {
		pushFrame(frameIndices[0]);
	}
	return info;
}

void AVM::stopWithReason(TerminationReason reason, ErrorCode code,
                         const std::string &message,
                         std::optional<uint64_t> limit,
                         std::optional<std::string> function) {
	// Respect deterministic precedence so lower-priority errors never overwrite
	// a higher-priority stop condition (e.g. Cancelled > Timeout > Opcode > ...).
	const bool shouldOverwrite =
	    terminationReason == TerminationReason::NotStarted ||
	    terminationReasonPriority(reason) >= terminationReasonPriority(terminationReason);
	if (shouldOverwrite) {
		terminationReason = reason;
		terminationErrorCode = code;
		terminationLimit = limit;
		terminationFunction = std::move(function);
		terminationMessage = message;
	}
	if (traceConfig.enabled) {
		TraceEvent ev;
		if (reason == TerminationReason::Cancelled) {
			ev.type = TraceEventType::ExecutionCancelled;
		} else if (reason == TerminationReason::OpcodeLimitExceeded ||
		           reason == TerminationReason::MemoryLimitExceeded ||
		           reason == TerminationReason::ExecutionTimeout ||
		           reason == TerminationReason::NativeCallLimitExceeded) {
			ev.type = TraceEventType::ResourceLimitExceeded;
		} else {
			ev.type = TraceEventType::RuntimeException;
		}
		if (terminationFunction.has_value()) ev.function = *terminationFunction;
		ev.depth = callFrames.getSize();
		ev.errorCode = errorCodeToString(code);
		ev.message = message;
		if (traceConfig.includeSourceLocation) ev.location = currentTraceLocation();
		executionTrace.record(traceConfig, std::move(ev));
	}
	if (callFrames.getSize() > 0 && notifier) {
		notifier->callFrame = callFrames.top();
		notifier->throwFatalException(code, message);
	} else {
		isFatalException = true;
		state = VMState::ERR;
	}
}

TraceLocation AVM::currentTraceLocation() const {
	TraceLocation loc;
	if (callFrames.index == 0) return loc;
	// Walk from top frame down to find the nearest script frame with source position
	for (uint32_t idx = callFrames.index; idx-- > 0;) {
		const auto &frame = callFrames.objects[idx];
		Function *fn = frame.func;
		if (!fn) continue;
		if (fn->functionFlags & FunctionFlags::FUNC_IS_NATIVE) continue;
		if (idx == 0) {
			auto [line, path] = const_cast<AVM *>(this)->searchMainLine(fn, frame.i);
			if (path) loc.file = path;
			loc.line = line;
			loc.column = 1;
			return loc;
		}
		if (fn->path) loc.file = fn->path;
		loc.line = const_cast<AVM *>(this)->searchLine(fn, frame.i);
		loc.column = 1;
		return loc;
	}
	return loc;
}

std::string AVM::snapshotValueForTrace(AObject *obj, uint32_t depth,
                                       std::vector<AObject *> *visited) const {
	if (!obj || obj->type == DefaultClass::nullClassId) return "null";
	if (depth >= traceConfig.maxValueDepth) return "\"<max_depth>\"";

	std::vector<AObject *> localVisited;
	if (!visited) visited = &localVisited;

	auto truncStr = [&](const char *s, size_t n) -> std::string {
		if (!s) return "\"\"";
		const size_t maxLen = traceConfig.maxStringLength;
		if (n > maxLen) {
			std::string part(s, maxLen);
			part += "...<truncated>";
			return nlohmann::json(part).dump();
		}
		return nlohmann::json(std::string(s, n)).dump();
	};

	switch (obj->type) {
		case DefaultClass::intClassId: return std::to_string(obj->i);
		case DefaultClass::floatClassId: return nlohmann::json(obj->f).dump();
		case DefaultClass::boolClassId: return obj->b ? "true" : "false";
		case DefaultClass::charClassId: {
			std::string s(1, static_cast<char>(obj->chr));
			return nlohmann::json(s).dump();
		}
		case DefaultClass::stringClassId:
			return obj->str ? truncStr(obj->str->data, obj->str->size) : "\"\"";
		case DefaultClass::bytesClassId:
			return "\"<bytes:" + std::to_string(obj->bytes ? obj->bytes->size : 0) + ">\"";
		case DefaultClass::functionClassId:
			return "\"<function>\"";
#ifndef NO_INCLUDE_LIBS_JSON
		case DefaultClass::jsonClassId: {
			if (!obj->json) return "null";
			std::string dumped = obj->json->dump();
			if (dumped.size() > traceConfig.maxStringLength) {
				return truncStr(dumped.data(), dumped.size());
			}
			return dumped;
		}
#endif
		default:
			break;
	}

	// Cycle detection (never retains AObject* or modifies refCount)
	for (AObject *seen : *visited) {
		if (seen == obj) return "\"<circular>\"";
	}
	visited->push_back(obj);
	struct Guard {
		std::vector<AObject *> *v;
		~Guard() { v->pop_back(); }
	} guard{visited};

	const uint32_t maxItems = traceConfig.maxCollectionItems;
	if (obj->flags & AObject::Flags::OBJ_IS_ARRAY) {
		if (!obj->array) return "[]";
		std::string out = "[";
		uint32_t count = std::min(obj->array->size, maxItems);
		for (uint32_t i = 0; i < count; ++i) {
			if (i > 0) out += ",";
			if (obj->array->key == DefaultClass::intClassId) {
				out += std::to_string(obj->array->intData[i]);
			} else if (obj->array->key == DefaultClass::floatClassId) {
				out += nlohmann::json(obj->array->floatData[i]).dump();
			} else {
				out += snapshotValueForTrace(obj->array->objData[i], depth + 1, visited);
			}
		}
		if (obj->array->size > maxItems) {
			if (count > 0) out += ",";
			out += "\"<+" + std::to_string(obj->array->size - maxItems) + " more>\"";
		}
		out += "]";
		return out;
	}
	if (obj->flags & AObject::Flags::OBJ_IS_MAP) {
		if (!obj->data || !obj->data->data) return "{}";
		auto *hm = static_cast<Libs::map::AHashMap *>(obj->data->data);
		std::string out = "{";
		uint32_t count = 0;
		bool truncated = false;
		auto emitPair = [&](const std::string &kJson, AObject *v) {
			if (count >= maxItems) { truncated = true; return; }
			if (count > 0) out += ",";
			out += kJson + ":" + snapshotValueForTrace(v, depth + 1, visited);
			++count;
		};
		switch (hm->type) {
			case DefaultClass::intClassId:
				for (const auto &[k, v] : *static_cast<Libs::map::IntHashMap *>(hm->data))
					emitPair(nlohmann::json(std::to_string(k)).dump(), v);
				break;
			case DefaultClass::floatClassId:
				for (const auto &[k, v] : *static_cast<Libs::map::FloatHashMap *>(hm->data))
					emitPair(nlohmann::json(std::to_string(k)).dump(), v);
				break;
			case DefaultClass::stringClassId:
				for (const auto &[k, v] : *static_cast<Libs::map::StringHashMap *>(hm->data))
					emitPair(k && k->str ? truncStr(k->str->data, k->str->size) : "\"\"", v);
				break;
			default:
				for (const auto &[k, v] : *static_cast<Libs::map::ObjectHashMap *>(hm->data))
					emitPair(nlohmann::json("<obj>").dump(), v);
				break;
		}
		if (truncated) {
			if (count > 0) out += ",";
			out += "\"__truncated__\":true";
		}
		out += "}";
		return out;
	}
	if (obj->flags & AObject::Flags::OBJ_IS_SET) {
		return "\"<set>\"";
	}
	if (obj->flags & AObject::Flags::OBJ_IS_HOST_OBJECT) {
		return "\"<host_object>\"";
	}
	if ((obj->flags & AObject::Flags::OBJ_HAS_MEMBER_DATA) && obj->member &&
	    obj->type < data.classes.size() && data.classes[obj->type]) {
		auto *cls = data.classes[obj->type];
		std::string out = "{";
		uint32_t count = 0;
		for (const auto &[mname, mpos] : cls->memberMap) {
			if (count >= maxItems) {
				out += ",\"__truncated__\":true";
				break;
			}
			if (mpos >= obj->member->size) continue;
			if (count > 0) out += ",";
			out += nlohmann::json(std::string(mname)).dump() + ":" +
			       snapshotValueForTrace(obj->member->data[mpos], depth + 1, visited);
			++count;
		}
		out += "}";
		return out;
	}
	return "\"<object>\"";
}

AObject *AVM::executeNativeMock(Function *func, NativeMockEntry &mock,
                                const std::string &displayName) {
	const bool isNullable = (func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE) != 0;
	switch (mock.kind) {
		case MockKind::Void:
			if (func->returnId != DefaultClass::voidClassId) {
				notifier->throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid void mock for non-void function '" + displayName + "'");
			}
			return nullptr;
		case MockKind::Null:
			return NativeMockJson::jsonToAObject(*notifier, nullptr, func->returnId, isNullable, displayName);
		case MockKind::Error:
			notifier->throwException(ErrorCode::NativeError, mock.errorMessage);
			return nullptr;
		case MockKind::Callback:
			if (!mock.callback) {
				notifier->throwException(ErrorCode::DryRunInvalidMock,
				                         "Null mock callback for '" + displayName + "'");
				return nullptr;
			}
			return mock.callback(*notifier, nullptr, 0);
		case MockKind::Sequence: {
			if (mock.cursor >= mock.sequenceJson.size()) {
				notifier->throwException(
				    ErrorCode::DryRunMockMissing,
				    "Mock sequence exhausted for '" + displayName + "'");
				return nullptr;
			}
			const std::string &raw = mock.sequenceJson[mock.cursor++];
			try {
				auto parsed = nlohmann::json::parse(raw);
				return NativeMockJson::jsonToAObject(*notifier, parsed, func->returnId, isNullable, displayName);
			} catch (const std::exception &e) {
				notifier->throwException(ErrorCode::DryRunInvalidMock,
				                         "Invalid mock JSON for '" + displayName + "': " + e.what());
				return nullptr;
			}
		}
		case MockKind::JsonValue: {
			try {
				auto parsed = mock.jsonValue.empty() ? nlohmann::json(nullptr)
				                                     : nlohmann::json::parse(mock.jsonValue);
				return NativeMockJson::jsonToAObject(*notifier, parsed, func->returnId, isNullable, displayName);
			} catch (const std::exception &e) {
				notifier->throwException(ErrorCode::DryRunInvalidMock,
				                         "Invalid mock JSON for '" + displayName + "': " + e.what());
				return nullptr;
			}
		}
	}
	return nullptr;
}

void AVM::resetExecutionMetrics() {
	executedOpcodesAccum = 0;
#ifdef AUTOLANG_LIMIT_OPCODE
	startingOpcodeCount = limitOpcodeCount;
#endif
	nativeCallCount = 0;
	rejectedNativeCallCount = 0;
	nativeExecutionTimeMs = 0.0;
	nativeCallsByFunction.clear();
	maxCallDepth = 0;
	terminationReason = TerminationReason::NotStarted;
	terminationErrorCode = ErrorCode::None;
	terminationLimit.reset();
	terminationFunction.reset();
	terminationMessage.clear();
	for (auto &bucket : nativeLimitBuckets) {
		bucket.count = 0;
	}
	for (auto &mock : nativeMockEntries) {
		mock.resetCursor();
	}
	dryRunCalls.clear();
	if (traceConfig.enabled) {
		executionTrace.beginExecution();
	}
	data.manager.trackDetailedMetrics = collectDetailedMetrics;
	data.manager.resetStats();
}

uint64_t AVM::getExecutedOpcodes() const noexcept {
#ifdef AUTOLANG_LIMIT_OPCODE
	if (startingOpcodeCount >= currentLimitOpcodeCount) {
		return executedOpcodesAccum +
		       static_cast<uint64_t>(startingOpcodeCount - currentLimitOpcodeCount);
	}
#endif
	return executedOpcodesAccum;
}

std::optional<uint64_t> AVM::getRemainingOpcodeBudget() const noexcept {
#ifdef AUTOLANG_LIMIT_OPCODE
	if (limitOpcodeCount != UINT32_MAX) {
		return static_cast<uint64_t>(currentLimitOpcodeCount);
	}
#endif
	return std::nullopt;
}

std::string AVM::resolveNativeFunctionDisplayName(Function *func) {
	if (!func) return "";
	std::string name = func->getName(data);
	if (func->nativeNameStringOffset != 0) {
		const char *rawNative = data.stringArena.get(func->nativeNameStringOffset);
		if (rawNative && rawNative[0] != '\0') {
			if (name.empty() || name[0] == '.') {
				return rawNative;
			}
		}
	}
	return name;
}

AObject *AVM::invokeNativeFunction(Function *func, AObject **argsPtr,
                                   uint32_t argumentCount) {
	// 1. Pre-call cancellation check
	if (isCancellationRequested()) {
		stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
		               "Execution cancelled");
		return nullptr;
	}

	const bool isHostNative =
	    (func->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE) != 0;
	const bool isExplicitlyLimited = (func->nativeLimitId != UINT32_MAX) &&
	                                 (func->nativeLimitId < nativeLimitBuckets.size());
	const bool hasMeta = (func->nativeMetaId != UINT32_MAX) &&
	                     (func->nativeMetaId < nativeMetaEntries.size());
	const NativeFunctionMetadata *meta = hasMeta ? &nativeMetaEntries[func->nativeMetaId] : nullptr;
	const bool hasMock = (func->nativeMockId != UINT32_MAX) &&
	                     (func->nativeMockId < nativeMockEntries.size());
	const bool shouldCountGlobal =
	    isHostNative || isExplicitlyLimited ||
	    (nativeCallLimitConfig.countStandardLibrary &&
	     (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE));

	auto lazyDisplayName = [&]() -> std::string {
		if (meta && !meta->name.empty()) return meta->name;
		if (isExplicitlyLimited) return nativeLimitBuckets[func->nativeLimitId].canonicalName;
		return resolveNativeFunctionDisplayName(func);
	};

	auto emitRejected = [&](ErrorCode code, const std::string &fnName, const std::string &msg) {
		if (traceConfig.enabled) {
			TraceEvent ev;
			ev.type = TraceEventType::NativeCallRejected;
			ev.function = fnName;
			ev.depth = callFrames.getSize();
			ev.errorCode = errorCodeToString(code);
			ev.message = msg;
			if (traceConfig.includeSourceLocation) ev.location = currentTraceLocation();
			executionTrace.record(traceConfig, std::move(ev));
		}
	};

	// 2. Capability policy enforcement (runs BEFORE quota consumption, callback, or mock!)
	if (capabilityPolicy.enabled && (isHostNative || hasMeta)) {
		std::string missingCap;
		ErrorCode capErr = capabilityPolicy.check(meta, isHostNative, missingCap);
		if (capErr != ErrorCode::None) {
			++rejectedNativeCallCount;
			std::string fnName = lazyDisplayName();
			std::string msg = (capErr == ErrorCode::CapabilityUnknown)
			                      ? ("Capability metadata missing for native function '" + fnName + "'")
			                      : ("Capability denied: '" + fnName + "' requires capability '" + missingCap + "'");
			emitRejected(capErr, fnName, msg);
			stopWithReason(TerminationReason::CapabilityDenied, capErr, msg, std::nullopt, fnName);
			return nullptr;
		}
	}

	// 3. Strict dry-run enforcement (before consuming quota or invoking callback)
	if (dryRunMode && dryRunStrict && !hasMock) {
		const bool safeInDryRun = !isHostNative && meta && meta->isSafeInStrictDryRun();
		if (!safeInDryRun) {
			++rejectedNativeCallCount;
			std::string fnName = lazyDisplayName();
			if (meta && !meta->mockable) {
				std::string msg = "Unsupported operation in dry run: '" + fnName + "' cannot be mocked";
				emitRejected(ErrorCode::DryRunUnsupportedOperation, fnName, msg);
				stopWithReason(TerminationReason::DryRunViolation,
				               ErrorCode::DryRunUnsupportedOperation, msg, std::nullopt, fnName);
			} else {
				std::string msg = "Missing mock in strict dry run for '" + fnName + "'";
				emitRejected(ErrorCode::DryRunMockMissing, fnName, msg);
				stopWithReason(TerminationReason::DryRunViolation,
				               ErrorCode::DryRunMockMissing, msg, std::nullopt, fnName);
			}
			return nullptr;
		}
	}

	// 4. Native call quota check (global + per-function)
	if (shouldCountGlobal && nativeCallLimitConfig.maxNativeCalls.has_value() &&
	    nativeCallCount >= *nativeCallLimitConfig.maxNativeCalls) {
		++rejectedNativeCallCount;
		std::string fnName = lazyDisplayName();
		std::string msg = "Native call limit exceeded (" +
		                  std::to_string(*nativeCallLimitConfig.maxNativeCalls) +
		                  ") while calling '" + fnName + "'";
		emitRejected(ErrorCode::LimitNativeCall, fnName, msg);
		stopWithReason(TerminationReason::NativeCallLimitExceeded,
		               ErrorCode::LimitNativeCall, msg,
		               *nativeCallLimitConfig.maxNativeCalls, fnName);
		return nullptr;
	}

	if (isExplicitlyLimited) {
		auto &bucket = nativeLimitBuckets[func->nativeLimitId];
		if (bucket.count >= bucket.limit) {
			++rejectedNativeCallCount;
			std::string msg = "Native call limit exceeded (" +
			                  std::to_string(bucket.limit) +
			                  ") for function '" + bucket.canonicalName + "'";
			emitRejected(ErrorCode::LimitNativeCall, bucket.canonicalName, msg);
			stopWithReason(TerminationReason::NativeCallLimitExceeded,
			               ErrorCode::LimitNativeCall, msg,
			               bucket.limit, bucket.canonicalName);
			return nullptr;
		}
		++bucket.count;
	}

	if (shouldCountGlobal) {
		++nativeCallCount;
	}

	const bool wantTrace =
	    traceConfig.enabled &&
	    (isHostNative || hasMock || isExplicitlyLimited || traceConfig.includeInternalCalls);
	std::string tracedName;
	std::chrono::steady_clock::time_point t0;
	const bool measureTime = collectDetailedMetrics || wantTrace || dryRunMode;
	if (wantTrace) {
		tracedName = lazyDisplayName();
		TraceEvent ev;
		ev.type = TraceEventType::NativeCallStarted;
		ev.function = tracedName;
		ev.depth = callFrames.getSize();
		ev.mocked = hasMock;
		if (traceConfig.includeSourceLocation) ev.location = currentTraceLocation();
		if (traceConfig.includeArguments) {
			const uint32_t startArg =
			    (func->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0u : 1u;
			for (uint32_t ai = startArg; ai < argumentCount; ++ai) {
				if (meta && meta->isParamSensitive(ai - startArg)) {
					ev.argumentsJson.push_back("\"<redacted>\"");
				} else {
					ev.argumentsJson.push_back(snapshotValueForTrace(argsPtr[ai]));
				}
			}
		}
		executionTrace.record(traceConfig, std::move(ev));
	}

	if (measureTime && (shouldCountGlobal || isExplicitlyLimited || hasMock || wantTrace)) {
		t0 = std::chrono::steady_clock::now();
	}

	// 5. Execute mock OR real native callback
	AObject *result = nullptr;
	if (hasMock) {
		std::string fnName = tracedName.empty() ? lazyDisplayName() : tracedName;
		auto &mock = nativeMockEntries[func->nativeMockId];
		if (mock.kind == MockKind::Callback && mock.callback) {
			result = mock.callback(*notifier, argsPtr, argumentCount);
		} else {
			result = executeNativeMock(func, mock, fnName);
		}
	} else {
		result = (*func->native)(*notifier, argsPtr, argumentCount);
	}

	uint64_t durationUs = 0;
	if (measureTime && (shouldCountGlobal || isExplicitlyLimited || hasMock || wantTrace)) {
		auto t1 = std::chrono::steady_clock::now();
		auto us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
		durationUs = us > 0 ? static_cast<uint64_t>(us) : 0;
		if (collectDetailedMetrics && (shouldCountGlobal || isExplicitlyLimited)) {
			nativeExecutionTimeMs +=
			    std::chrono::duration<double, std::milli>(t1 - t0).count();
			std::string key = isExplicitlyLimited
			                      ? nativeLimitBuckets[func->nativeLimitId].canonicalName
			                      : resolveNativeFunctionDisplayName(func);
			++nativeCallsByFunction[key];
		}
	}

	if (dryRunMode && (isHostNative || hasMock)) {
		dryRunCalls.push_back(
		    DryRunCallRecord{tracedName.empty() ? lazyDisplayName() : tracedName,
		                     hasMock, durationUs});
	}

	if (wantTrace) {
		TraceEvent ev;
		ev.type = TraceEventType::NativeCallCompleted;
		ev.function = tracedName;
		ev.depth = callFrames.getSize();
		ev.durationUs = durationUs;
		ev.mocked = hasMock;
		if (traceConfig.includeReturnValues && result &&
		    !(notifier && notifier->callFrame && notifier->callFrame->exception)) {
			if (meta && meta->sensitiveReturn) {
				ev.returnValueJson = "\"<redacted>\"";
			} else {
				ev.returnValueJson = snapshotValueForTrace(result);
			}
		}
		if (notifier && notifier->callFrame && notifier->callFrame->exception) {
			ev.errorCode = errorCodeToString(
			    terminationErrorCode != ErrorCode::None ? terminationErrorCode : ErrorCode::NativeError);
		}
		executionTrace.record(traceConfig, std::move(ev));
	}

	// 6. Post-call cancellation check (cannot be swallowed by callback exception)
	if (notifier && notifier->callFrame && notifier->callFrame->exception &&
	    isCancellationRequested() &&
	    terminationReason != TerminationReason::Cancelled) {
		stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
		               "Execution cancelled");
		return nullptr;
	}
	if (isCancellationRequested() &&
	    terminationReason != TerminationReason::Cancelled) {
		if (result) {
			data.manager.tryRelease(result);
		}
		stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
		               "Execution cancelled");
		return nullptr;
	}
	return result;
}

void AVM::resetLimits() {
#ifdef AUTOLANG_LIMIT_OPCODE
	currentLimitOpcodeCount = limitOpcodeCount;
	startingOpcodeCount = limitOpcodeCount;
#endif
	updatePeriodicGuard();
	timeoutCheckCounter = TIMEOUT_CHECK_INTERVAL;
	if (executionTimeoutMs > 0) {
		executionDeadline = std::chrono::steady_clock::now() +
		                    std::chrono::milliseconds(executionTimeoutMs);
	}
}

void AVM::run() {
	// std::cerr << "----------------RUNTIME----------------" << '\n';
	// auto start = std::chrono::high_resolution_clock::now();
	stackAllocator.setTop(0);
	auto mainCallFrame = callFrames.push();
	mainCallFrame->func = data.main;
	mainCallFrame->fromStackAllocator = 0;
	mainCallFrame->exception = nullptr;
	mainCallFrame->startStackCount = 0;
	mainCallFrame->i = 0;
	mainCallFrame->handlerIndex = 0;
	mainCallFrame->savedPointerVariable = nullptr;
	mainCallFrame->savedPointerClassId = 0;
	pointerVariable = nullptr;
	pointerClassId = 0;
	if (callFrames.getSize() > maxCallDepth) {
		maxCallDepth = callFrames.getSize();
	}
	resetLimits();
	if (traceConfig.enabled) {
		TraceEvent ev;
		ev.type = TraceEventType::ExecutionStarted;
		ev.depth = 0;
		executionTrace.record(traceConfig, std::move(ev));
	}
	if (isCancellationRequested()) {
		if (traceConfig.enabled) {
			TraceEvent req;
			req.type = TraceEventType::CancellationRequested;
			executionTrace.record(traceConfig, std::move(req));
		}
		stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
		               "Execution cancelled before execution started");
		state = VMState::ERR;
		return;
	}
	resume();
	if (traceConfig.enabled && state == VMState::HALTED &&
	    terminationReason == TerminationReason::NotStarted) {
		TraceEvent ev;
		ev.type = TraceEventType::ExecutionCompleted;
		ev.depth = 0;
		ev.durationUs = executionTrace.elapsedUs();
		executionTrace.record(traceConfig, std::move(ev));
	}
	switch (state) {
		case VMState::ERR: {
			assert(mainCallFrame->exception);
			std::vector<Function *> funcs;
			std::cerr << (isFatalException ? std::string("VMException: ")
			                               : std::string("Exception: "))
			          << mainCallFrame->exception->member->data[0]->str->data
			          << "\n";
			for (uint32_t i = 0; i < callFrames.getMaxSize(); ++i) {
				auto currentCallFrame = &callFrames.objects[i];
				if (currentCallFrame->exception != mainCallFrame->exception)
					break;
				funcs.push_back(currentCallFrame->func);
			}
			if (funcs.size() > 16) {
				for (size_t i = funcs.size(); i-- > funcs.size() - 8;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
				std::cerr << "  ... (" << funcs.size() - 16
				          << " frames omitted) \n";
				for (size_t i = 8; i-- > 1;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
			} else {
				for (size_t i = funcs.size(); i-- > 1;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
			}
			auto [line, path] =
			    searchMainLine(funcs[0], callFrames.objects[0].i);
			std::cerr << "  At .main ("
			          << std::string(path) + ":" + std::to_string(line)
			          << ")\n";
			break;
		}
		case VMState::WAITING: {

			break;
		}
	}
	// auto end = std::chrono::high_resolution_clock::now();
	// auto duration =
	//     std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
	// std::cerr << '\n' << "Total runtime : " << duration.count() << " ms\n";
}

void AVM::input(AObject *inputData) {
	switch (state) {
		case VMState::WAITING: {
			break;
		}
		default: {
			throw std::logic_error(
			    "VM isn't required waiting, call restart() to restart");
		}
	}
	stack.push(inputData);
	inputData->retain();
	state = VMState::RUNNING;
}

template <bool loadVirtual, bool hasValue, bool isConstructor>
bool AVM::callFunction(CallFrame *&currentCallFrame, Function *currentFunction,
                       uint8_t *bytecodes, uint32_t &i) {
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		stopWithReason(
		    TerminationReason::RuntimeError, ErrorCode::RuntimeStackOverflow,
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		        std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	currentCallFrame = callFrames.push();
	if (callFrames.getSize() > maxCallDepth) {
		maxCallDepth = callFrames.getSize();
	}
	currentCallFrame->fromStackAllocator =
	    stackAllocator.getTop() + currentFunction->maxDeclaration;
	currentCallFrame->exception = nullptr;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(currentCallFrame->fromStackAllocator);
	uint32_t argumentCount;
	if constexpr (loadVirtual) {
		uint32_t funcPos = get_u32(bytecodes, i);
		argumentCount = get_u32(bytecodes, i);
		// std::cerr<<"Pos: "<<funcPos<<" & "<<argumentCount<<"\n";
		// Ensure
		stackAllocator.ensure(argumentCount);
		for (size_t size = argumentCount; size-- > 0;) {
			auto object = stack.pop();
			assert(object != nullptr);
			stackAllocator[size] = object;
		}
		// std::cerr<<data.classes[stackAllocator[0]->type]->getName(compile)<<"
		// type\n";
		currentCallFrame->func =
		    data.functions[data.classes[stackAllocator[0]->type]
		                       ->vtable[funcPos]];
	} else {
		uint32_t funcPos = get_u32(bytecodes, i);
		currentCallFrame->func = data.functions[funcPos];
		// Ensure
		argumentCount = currentCallFrame->func->argSize;
		stackAllocator.ensure(argumentCount);
		for (size_t size = argumentCount; size-- > 0;) {
			auto object = stack.pop();
			assert(object != nullptr);
			stackAllocator[size] = object;
		}
	}

	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();
	stackAllocator.ensure(currentCallFrame->func->maxDeclaration);

	notifier->callFrame = currentCallFrame;

	if (currentCallFrame->func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		auto obj = invokeNativeFunction(currentCallFrame->func, argsPtr,
		                                argumentCount);
		uint32_t clearCount =
		    std::max(argumentCount, currentCallFrame->func->maxDeclaration);
		if (currentCallFrame->exception) {
			if (clearCount > 0) {
				stackAllocator.clear(data.manager,
				                     currentCallFrame->fromStackAllocator,
				                     currentCallFrame->fromStackAllocator +
				                         clearCount - 1);
			}
			return false;
		}
		if constexpr (hasValue) {
			if (obj) {
				obj->retain();
			}
		} else {
			if (obj) {
				data.manager.tryRelease(obj);
			}
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " & "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";
		if (clearCount > 0) {
			stackAllocator.clear(data.manager,
			                     currentCallFrame->fromStackAllocator,
			                     currentCallFrame->fromStackAllocator +
			                         clearCount - 1);
		}
		if constexpr (hasValue) {
			stack.push(obj);
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";
		pointerVariable = currentCallFrame->savedPointerVariable;
		pointerClassId = currentCallFrame->savedPointerClassId;
		callFrames.pop();
		currentCallFrame = callFrames.top();
		notifier->callFrame = currentCallFrame;
		stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		return true;
	}
	if constexpr (isConstructor) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		Autolang::DefaultFunction::data_constructor(*notifier, argsPtr,
		                                            argumentCount);
	}
	currentCallFrame->i = 0;
	if (traceConfig.enabled && !traceConfig.nativeCallsOnly) {
		TraceEvent ev;
		ev.type = TraceEventType::FunctionEnter;
		ev.function = currentCallFrame->func->getName(data);
		ev.depth = callFrames.getSize();
		if (traceConfig.includeSourceLocation) ev.location = currentTraceLocation();
		executionTrace.record(traceConfig, std::move(ev));
	}
	return false;
}

// template <bool hasValue>
// bool AVM::callNativeFunction(CallFrame *&currentCallFrame,
//                              Function *currentFunction, uint8_t *bytecodes,
//                              uint32_t &i) {
// 	uint32_t fromStackAllocator =
// 	    stackAllocator.getTop() + currentFunction->maxDeclaration;
// 	stackAllocator.setTop(fromStackAllocator);
// 	auto *func = data.functions[get_u32(bytecodes, i)];
// 	stackAllocator.ensure(func->argSize);
// 	currentCallFrame->func = func;
// 	for (size_t size = func->argSize; size-- > 0;) {
// 		auto object = stack.pop();
// 		assert(object != nullptr);
// 		stackAllocator[size] = object;
// 	}

// 	auto obj =
// 	    (*func->native)(*notifier, stackAllocator.currentPtr, func->argSize);
// 	currentCallFrame->func = currentFunction;
// 	stackAllocator.clear(data.manager, fromStackAllocator,
// 	                     fromStackAllocator + func->argSize - 1);
// 	if (currentCallFrame->exception) {
// 		if (callFrames.getSize() == callFrames.getMaxSize()) {
// 			notifier->throwException("Runtime Error: Stack Overflow.\nDetails: "
// 			                         "Maximum call frame limit of " +
// 			                         std::to_string(callFrames.getMaxSize()) +
// 			                         " exceeded.");
// 			return false;
// 		}
// 		auto callFrame = callFrames.push();
// 		callFrame->fromStackAllocator = fromStackAllocator;
// 		callFrame->func = func;
// 		callFrame->startStackCount = stack.getSize();
// 		callFrame->exception = currentCallFrame->exception;
// 		callFrame->catchPosition.clear();
// 		currentCallFrame->exception = nullptr;
// 		return false;
// 	}
// 	if constexpr (hasValue) {
// 		assert(obj != nullptr);
// 		obj->retain();
// 		stack.push(obj);
// 	}
// 	stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
// 	return true;
// }

bool AVM::callFunctionObject(AObject *obj) {
	auto funcObj = obj->function;
	uint32_t argumentCount = funcObj->function->argSize;
	uint32_t fromStackAllocator =
	    stackAllocator.getTop() +
	    ((callFrames.index != 0) ? callFrames.top()->func->maxDeclaration : 0);
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		stopWithReason(
		    TerminationReason::RuntimeError, ErrorCode::RuntimeStackOverflow,
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		        std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	auto currentCallFrame = callFrames.push();
	if (callFrames.getSize() > maxCallDepth) {
		maxCallDepth = callFrames.getSize();
	}
	currentCallFrame->fromStackAllocator = fromStackAllocator;
	currentCallFrame->exception = nullptr;
	currentCallFrame->func = funcObj->function;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(fromStackAllocator);

	stackAllocator.ensure(
	    std::max(argumentCount, currentCallFrame->func->maxDeclaration));
	for (uint32_t i = argumentCount; i-- > funcObj->size;) {
		stackAllocator[i] = stack.pop();
	}
	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();
	for (uint32_t i = 0; i < funcObj->size; ++i) {
		auto object = funcObj->args[i];
		stackAllocator[i] = object;
		object->retain();
	}
	return callFunction(currentCallFrame, argumentCount);
}

bool AVM::callFunction(Function *currentFunction) {
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		stopWithReason(
		    TerminationReason::RuntimeError, ErrorCode::RuntimeStackOverflow,
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		        std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	auto currentCallFrame = callFrames.push();
	if (callFrames.getSize() > maxCallDepth) {
		maxCallDepth = callFrames.getSize();
	}
	currentCallFrame->fromStackAllocator =
	    stackAllocator.getTop() + currentFunction->maxDeclaration;
	currentCallFrame->exception = nullptr;
	currentCallFrame->func = currentFunction;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(currentCallFrame->fromStackAllocator);
	uint32_t argumentCount = currentFunction->argSize;

	stackAllocator.ensure(
	    std::max(argumentCount, currentFunction->maxDeclaration));

	for (uint32_t i = argumentCount; i-- > 0;) {
		stackAllocator[i] = stack.pop();
	}
	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();

	return callFunction(currentCallFrame, argumentCount);
}

bool AVM::callFunction(CallFrame *currentCallFrame, uint32_t argumentCount) {
	notifier->callFrame = currentCallFrame;

	if (currentCallFrame->func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		auto obj = invokeNativeFunction(currentCallFrame->func, argsPtr,
		                                argumentCount);
		uint32_t clearCount =
		    std::max(argumentCount, currentCallFrame->func->maxDeclaration);
		if (currentCallFrame->exception) {
			AObject *ex = currentCallFrame->exception;
			if (clearCount > 0) {
				stackAllocator.clear(data.manager,
				                     currentCallFrame->fromStackAllocator,
				                     currentCallFrame->fromStackAllocator +
				                         clearCount - 1);
			}
			pointerVariable = currentCallFrame->savedPointerVariable;
			pointerClassId = currentCallFrame->savedPointerClassId;
			callFrames.pop();
			if (callFrames.getSize() != 0) {
				auto oldCallFrame = callFrames.top();
				oldCallFrame->exception = ex;
				notifier->callFrame = oldCallFrame;
				stackAllocator.freeTo(oldCallFrame->fromStackAllocator);
			} else {
				stackAllocator.freeTo(0);
			}
			return false;
		}
		if (currentCallFrame->func->returnId != DefaultClass::voidClassId) {
			if (obj) {
				obj->retain();
			}
			stack.push(obj);
		} else if (obj) {
			data.manager.tryRelease(obj);
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";

		if (clearCount > 0) {
			stackAllocator.clear(data.manager,
			                     currentCallFrame->fromStackAllocator,
			                     currentCallFrame->fromStackAllocator +
			                         clearCount - 1);
		}
		pointerVariable = currentCallFrame->savedPointerVariable;
		pointerClassId = currentCallFrame->savedPointerClassId;
		callFrames.pop();
		if (callFrames.getSize() != 0) {
			currentCallFrame = callFrames.top();
			notifier->callFrame = currentCallFrame;
			stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		} else {
			stackAllocator.freeTo(0);
		}
		return true;
	}
	if (currentCallFrame->func->functionFlags &
	    FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		Autolang::DefaultFunction::data_constructor(*notifier, argsPtr,
		                                            argumentCount);
		// if (currentCallFrame->func->)
		// stack.push(stackAllocator[0]);
		// stackAllocator[0] = nullptr;
		// stackAllocator.clear(
		//     data.manager, currentCallFrame->fromStackAllocator + 1,
		//     stackAllocator.getTop() + currentCallFrame->func->maxDeclaration
		//     -
		//         1);
		// callFrames.pop();
		// currentCallFrame = callFrames.top();
		// notifier->callFrame = currentCallFrame;
		// stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		// return true;
	}
	currentCallFrame->i = 0;
	resume();
	// The caller may still throw: its exception must land on its own frame
	if (callFrames.getSize() != 0) {
		notifier->callFrame = callFrames.top();
	}

	if (currentCallFrame->exception) {
		if (currentCallFrame->func &&
		    (currentCallFrame->func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) &&
		    isCancellationRequested() &&
		    terminationReason != TerminationReason::Cancelled) {
			stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
			               "Execution cancelled");
		}
	}
	return !(currentCallFrame->exception);
}

AObject *AVM::getConstObject(uint32_t id) {
	AObject *obj = data.constPool[id];
	switch (obj->type) {
		case Autolang::DefaultClass::intClassId: {
			auto newObj = data.manager.create(obj->i);
			newObj->refCount = 1;
			return newObj;
		}
		case Autolang::DefaultClass::floatClassId: {
			auto newObj = data.manager.create(obj->f);
			newObj->refCount = 1;
			return newObj;
		}
		default:
			return obj;
	}
}

void AVM::initGlobalVariables() {
	if (globalVariables) {
		delete[] globalVariables;
		globalVariables = nullptr;
		globalVariablesCapacity = 0;
	}
	globalVariablesCapacity = data.main ? data.main->maxDeclaration : 0;
	if (globalVariablesCapacity > 0) {
		globalVariables = new AObject *[globalVariablesCapacity] {};
	}
}

void AVM::setGlobalVariables(uint32_t i, AObject *object) {
	if (!globalVariables || i >= globalVariablesCapacity) {
		if (object) data.manager.release(object);
		return;
	}
	AObject **last = &globalVariables[i];
	if (*last != nullptr) {
		data.manager.release(*last);
	}
	*last = object;
}

template <ANativeFunction native, size_t size, bool push> bool AVM::operate() {
	inputTempAllocateArea<size>();
	if constexpr (push) {
		auto obj = native(*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			clearTempAllocateArea<size>();
			return false;
		} else {
			stack.push(obj);
			obj->retain();
		}
	} else {
		native(*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			clearTempAllocateArea<size>();
			return false;
		}
	}
	clearTempAllocateArea<size>();
	return true;
}

template <size_t size> inline bool AVM::fastOperate(ANativeFunction native) {
	auto obj = native(*notifier, tempAllocateArea, size);
	if (notifier->callFrame->exception) {
		return false;
	}
	if (obj != nullptr) {
		stack.push(obj);
		obj->retain();
	}
	return true;
}

uint32_t AVM::get_u32(uint8_t *code, uint32_t &ip) {
	// uint32_t val = *reinterpret_cast<uint32_t *>(code + ip);
	uint32_t val;
	memcpy(&val, code + ip, 4);
	ip += 4;
	return val;
}

} // namespace Autolang

#include "backend/vm/AVM_run.cpp"

#endif