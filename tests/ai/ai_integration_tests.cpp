#include "test_support.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <atomic>
#include <chrono>
#include <third_party/nlohmann/json.hpp>
#include <thread>

namespace AutolangTests {

static bool assertAI(bool cond, const std::string &name, const std::string &msg) {
	if (!cond) {
		std::cout << "FAIL [" << name << "]: " << msg << "\n";
		return false;
	}
	return true;
}

struct OrderFixture {
	int getCount = 0;
	int createCount = 0;
	int updateCount = 0;
	int deleteCount = 0;
	int emailCount = 0;
	int unknownCount = 0;

	void reset() {
		getCount = createCount = updateCount = deleteCount = emailCount = unknownCount = 0;
	}

	void registerInto(Autolang::ACompiler &c) {
		ANativeMap funcs;
		funcs["order_get"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **args, uint32_t) -> Autolang::AObject * {
			    ++getCount;
			    auto cls = n.vm->data.classes[n.callFrame->func->returnId];
			    auto obj = n.createMemberObject(cls->id, cls->memberMap.size());
			    auto idObj = n.createInt(args[0]->i);
			    idObj->retain();
			    obj->member->data[cls->memberMap["id"]] = idObj;
			    auto stObj = n.createString("pending");
			    stObj->retain();
			    obj->member->data[cls->memberMap["status"]] = stObj;
			    return obj;
		    }));
		funcs["order_create"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++createCount;
			    return n.createInt(100 + createCount);
		    }));
		funcs["order_update"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++updateCount;
			    return n.createBool(true);
		    }));
		funcs["order_delete"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++deleteCount;
			    return n.createBool(true);
		    }));
		funcs["email_send"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++emailCount;
			    return n.createBool(true);
		    }));
		funcs["unknown_op"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([this](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++unknownCount;
			    return n.createInt(42);
		    }));
		funcs["order_get_alias"] = funcs["order_get"];

		c.registerBuiltInLibrary(
		    "business/order",
		    R"(
class OrderInfo(
	val id: Int,
	val status: String
)
class Order {
	@native("order_get")
	static fun get(id: Int): OrderInfo
	@native("order_get")
	static fun getAlias(id: Int): OrderInfo
	@native("order_create")
	static fun create(title: String): Int
	@native("order_update")
	static fun updateStatus(id: Int, status: String): Bool
	@native("order_delete")
	static fun delete(id: Int): Bool
}
class Email {
	@native("email_send")
	static fun send(to: String, secretToken: String): Bool
}
@native("unknown_op")
fun unknownOp(): Int
)",
		    Autolang::LibraryConfig(true),
		    funcs);

		c.registerNativeMetadataJson(R"({
			"Order.get": { "capabilities": ["order.read"], "effects": ["read_data"] },
			"Order.create": { "capabilities": ["order.write"], "effects": ["write_data"] },
			"Order.updateStatus": { "capabilities": ["order.write"], "effects": ["write_data"] },
			"Order.delete": { "capabilities": ["order.delete"], "effects": ["delete_data"] },
			"Email.send": {
				"capabilities": ["email.send"],
				"effects": ["send_message", "external_call"],
				"sensitiveArgs": [1]
			}
		})");
	}
};

static bool testStructuredErrorPropagation() {
	const std::string name = "testStructuredErrorPropagation";
	Autolang::ACompiler c;

	// 1. Division by zero emits AL_RUNTIME_DIVISION_BY_ZERO directly
	{
		ScopedCerrSilence silence;
		c.compileAndRun("div.atl", "var d = 0\nval x = 10 / d");
	}
	auto dDiv = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertAI(!dDiv.empty() && dDiv.back()["code"] == "AL_RUNTIME_DIVISION_BY_ZERO",
	              name, "div0 expected AL_RUNTIME_DIVISION_BY_ZERO, got " + dDiv.dump()))
		return false;

	// 2. Modulo by zero emits AL_RUNTIME_DIVISION_BY_ZERO directly
	{
		ScopedCerrSilence silence;
		c.compileAndRun("mod.atl", "var d = 0\nval x = 10 % d");
	}
	auto dMod = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertAI(!dMod.empty() && dMod.back()["code"] == "AL_RUNTIME_DIVISION_BY_ZERO",
	              name, "mod0 expected AL_RUNTIME_DIVISION_BY_ZERO, got " + dMod.dump()))
		return false;

	// 3. Array index out of bounds emits AL_RUNTIME_INDEX_OUT_OF_BOUNDS directly
	{
		ScopedCerrSilence silence;
		c.compileAndRun("oob.atl", "val a = arrayOf(1, 2)\nval v = a.get(9)");
	}
	auto dOob = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertAI(!dOob.empty() && dOob.back()["code"] == "AL_RUNTIME_INDEX_OUT_OF_BOUNDS",
	              name, "oob expected AL_RUNTIME_INDEX_OUT_OF_BOUNDS, got " + dOob.dump()))
		return false;

	// 4. Legacy native callback throwing arbitrary text containing "Division by zero"
	//    must NOT be misclassified — it must emit AL_NATIVE_ERROR!
	ANativeMap funcs;
	funcs["custom_err"] = Autolang::ANativeFunctionData(
	    ANativeLambdaFunction([](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
		    n.throwException("Division by zero inside custom business logic");
		    return nullptr;
	    }));
	Autolang::ACompiler c2;
	c2.registerBuiltInLibrary("biz/e", "@native(\"custom_err\")\nfun customErr(): Int",
	                          Autolang::LibraryConfig(true), funcs);
	{
		ScopedCerrSilence silence;
		c2.compileAndRun("ce.atl", "customErr()");
	}
	auto dCustom = nlohmann::json::parse(c2.getStructuredDiagnosticsJson());
	if (!assertAI(!dCustom.empty() && dCustom.back()["code"] == "AL_NATIVE_ERROR",
	              name, "legacy native error must not guess from message, got " + dCustom.dump()))
		return false;

	// 5. Check-only library emits AL_NATIVE_CHECK_ONLY directly
	Autolang::ACompiler c3;
	c3.registerBuiltInLibrary("chk/only", "@native(\"fn\")\nfun chkFn(): Int",
	                          Autolang::LibraryConfig(true, true, true, true));
	{
		ScopedCerrSilence silence;
		c3.compileAndRun("chk.atl", "chkFn()");
	}
	auto dChk = nlohmann::json::parse(c3.getStructuredDiagnosticsJson());
	if (!assertAI(!dChk.empty() && dChk.back()["code"] == "AL_NATIVE_CHECK_ONLY",
	              name, "check-only expected AL_NATIVE_CHECK_ONLY, got " + dChk.dump()))
		return false;

	return true;
}

static bool testExecutionTraceComprehensive() {
	const std::string name = "testExecutionTraceComprehensive";
	OrderFixture fx;
	Autolang::ACompiler c;
	fx.registerInto(c);

	// 1. Default disabled -> empty trace
	if (!assertAI(c.compileAndRun("t0.atl", "val o = Order.get(1)"), name, "baseline run failed")) return false;
	auto tr0 = nlohmann::json::parse(c.getExecutionTraceJson());
	if (!assertAI(tr0["events"].empty() && tr0["truncated"] == false, name, "disabled trace must be empty")) return false;

	// 2. Enabled with arguments & return values + sensitive parameter redaction!
	Autolang::TraceConfig cfg;
	cfg.enabled = true;
	cfg.includeArguments = true;
	cfg.includeReturnValues = true;
	cfg.includeSourceLocation = true;
	c.setTraceConfig(cfg);
	const char *code = R"(
fun helper(id: Int): Int {
	val o = Order.get(id)
	Email.send("a@b.com", "SUPER_SECRET_PASSWORD_123")
	return o.id
}
val res = helper(7)
)";
	if (!assertAI(c.compileAndRun("t1.atl", code), name, "traced run failed")) return false;
	std::string rawTrace = c.getExecutionTraceJson();
	if (!assertAI(rawTrace.find("SUPER_SECRET_PASSWORD_123") == std::string::npos,
	              name, "sensitive arg leaked into trace!"))
		return false;
	if (!assertAI(rawTrace.find("<redacted>") != std::string::npos,
	              name, "expected <redacted> marker in trace"))
		return false;

	auto tr1 = nlohmann::json::parse(rawTrace);
	bool sawStart = false, sawEnd = false, sawNative = false, sawFnEnter = false, sawFnExit = false;
	for (const auto &ev : tr1["events"]) {
		std::string t = ev["type"];
		if (t == "execution_started") sawStart = true;
		if (t == "execution_completed") sawEnd = true;
		if (t == "native_call_started" && ev.value("function", "") == "Order.get") sawNative = true;
		if (t == "function_enter" && ev.value("function", "") == "helper") sawFnEnter = true;
		if (t == "function_exit" && ev.value("function", "") == "helper") sawFnExit = true;
	}
	if (!assertAI(sawStart && sawEnd && sawNative && sawFnEnter && sawFnExit,
	              name, "missing expected trace events"))
		return false;

	// 3. Overflow / truncation limit
	cfg.maxEvents = 2;
	c.setTraceConfig(cfg);
	if (!assertAI(c.compileAndRun("t2.atl", code), name, "truncated run failed")) return false;
	auto tr2 = nlohmann::json::parse(c.getExecutionTraceJson());
	if (!assertAI(tr2["events"].size() == 2 && tr2["truncated"] == true && tr2["droppedEventCount"].get<uint64_t>() > 0,
	              name, "trace truncation failed: " + tr2.dump()))
		return false;

	// 4. Trace clear + nativeCallsOnly
	c.clearExecutionTrace();
	auto trClr = nlohmann::json::parse(c.getExecutionTraceJson());
	if (!assertAI(trClr["events"].empty(), name, "clearExecutionTrace failed")) return false;

	cfg.maxEvents = 100;
	cfg.nativeCallsOnly = true;
	c.setTraceConfig(cfg);
	if (!assertAI(c.compileAndRun("t3.atl", code), name, "nativeCallsOnly failed")) return false;
	auto tr3 = nlohmann::json::parse(c.getExecutionTraceJson());
	for (const auto &ev : tr3["events"]) {
		if (!assertAI(ev["type"] != "function_enter" && ev["type"] != "function_exit",
		              name, "nativeCallsOnly emitted script function event"))
			return false;
	}

	// 5. Rejected native call recorded in trace
	{
		ScopedCerrSilence silence;
		c.setMaxNativeCalls(0);
		c.compileAndRun("t4.atl", "Order.get(1)");
	}
	auto tr4 = nlohmann::json::parse(c.getExecutionTraceJson());
	bool sawRejected = false;
	for (const auto &ev : tr4["events"]) {
		if (ev["type"] == "native_call_rejected" && ev.value("errorCode", "") == "AL_LIMIT_NATIVE_CALL") {
			sawRejected = true;
		}
	}
	if (!assertAI(sawRejected, name, "expected native_call_rejected trace event")) return false;

	return true;
}

static bool testDependencyCapabilityAndSideEffectAnalysis() {
	const std::string name = "testDependencyCapabilityAndSideEffectAnalysis";
	OrderFixture fx;
	Autolang::ACompiler c;
	fx.registerInto(c);

	const char *code = R"(
fun stepA(n: Int): Int {
	if (n <= 0) return 0
	return stepB(n - 1)
}
fun stepB(n: Int): Int {
	val o = Order.get(n)
	return stepA(n - 1)
}
fun neverCalled(): Bool {
	return Order.delete(99)
}
val x = stepA(2)
val ok = Email.send("user@example.com", "tok")
)";
	auto snap = c.analyze("workflow.atl", code);
	if (!assertAI(snap != nullptr && snap->ok && snap->id > 0, name, "analyze failed")) return false;
	if (!assertAI(fx.getCount == 0 && fx.emailCount == 0 && fx.deleteCount == 0,
	              name, "static analysis must never execute callbacks"))
		return false;

	// Dependencies (mutual recursion handled without infinite loop; unreachable detected)
	auto deps = nlohmann::json::parse(c.getDependenciesJson(snap->id));
	if (!assertAI(deps["complete"] == true, name, "expected complete dependency analysis")) return false;
	bool sawUnreachable = false;
	for (const auto &u : deps["unreachableFunctions"]) {
		if (u == "neverCalled") sawUnreachable = true;
	}
	if (!assertAI(sawUnreachable, name, "expected neverCalled in unreachableFunctions: " + deps.dump())) return false;

	// Capabilities (neverCalled uses Order.delete -> must NOT require order.delete!)
	auto caps = nlohmann::json::parse(c.getRequiredCapabilitiesJson(snap->id));
	std::set<std::string> reqCaps;
	for (const auto &cap : caps["requiredCapabilities"]) reqCaps.insert(cap.get<std::string>());
	if (!assertAI(reqCaps.count("order.read") && reqCaps.count("email.send") && !reqCaps.count("order.delete"),
	              name, "unexpected required capabilities: " + caps.dump()))
		return false;

	// Side effects (propagated through mutually recursive stepA <-> stepB!)
	auto effs = nlohmann::json::parse(c.getSideEffectsJson(snap->id));
	if (!assertAI(effs["readsData"] == true && effs["sendsMessage"] == true &&
	              effs["hasExternalCall"] == true && effs["deletesData"] == false &&
	              effs["hasUnknownEffects"] == false && effs["complete"] == true,
	              name, "unexpected side effects: " + effs.dump()))
		return false;

	// Unknown native function -> marked Unknown & complete=false
	auto snapUnk = c.analyze("unk.atl", "val u = unknownOp()");
	auto effUnk = nlohmann::json::parse(c.getSideEffectsJson(snapUnk->id));
	auto capUnk = nlohmann::json::parse(c.getRequiredCapabilitiesJson(snapUnk->id));
	if (!assertAI(effUnk["hasUnknownEffects"] == true && effUnk["complete"] == false &&
	              !capUnk["unknownCapabilities"].empty() && capUnk["complete"] == false,
	              name, "unknown function must mark complete=false"))
		return false;

	// Snapshot disposal frees metadata cleanly
	c.disposeAnalysis(snap->id);
	auto afterDispose = nlohmann::json::parse(c.getDependenciesJson(snap->id));
	if (!assertAI(afterDispose["complete"] == false, name, "disposed snapshot should report complete=false")) return false;

	return true;
}

static bool testCapabilityEnforcementAndSchemaFilter() {
	const std::string name = "testCapabilityEnforcementAndSchemaFilter";
	OrderFixture fx;
	Autolang::ACompiler c;
	fx.registerInto(c);

	// 1. Allow only order.read -> Order.get succeeds, Order.delete fails with AL_CAPABILITY_DENIED
	Autolang::CapabilityPolicy policy;
	policy.enabled = true;
	policy.strict = true;
	policy.allow("order.read");
	c.setCapabilityPolicy(policy);

	if (!assertAI(c.compileAndRun("ok.atl", "val o = Order.get(1)"), name, "allowed cap failed")) return false;
	if (!assertAI(fx.getCount == 1, name, "expected 1 Order.get call")) return false;

	{
		ScopedCerrSilence silence;
		bool ok = c.compileAndRun("deny.atl", "Order.delete(1)");
		if (!assertAI(!ok && fx.deleteCount == 0, name, "denied cap must not invoke callback")) return false;
	}
	auto rep = c.getExecutionReport();
	if (!assertAI(rep.terminationReason == Autolang::TerminationReason::CapabilityDenied &&
	              rep.errorCode.value_or("") == "AL_CAPABILITY_DENIED",
	              name, "expected AL_CAPABILITY_DENIED, got " + rep.errorCode.value_or("")))
		return false;

	// 2. Alias cannot bypass capability enforcement!
	{
		ScopedCerrSilence silence;
		Autolang::CapabilityPolicy emptyPolicy;
		emptyPolicy.enabled = true;
		emptyPolicy.strict = true;
		c.setCapabilityPolicy(emptyPolicy);
		bool ok = c.compileAndRun("alias_deny.atl", "Order.getAlias(1)");
		if (!assertAI(!ok && fx.getCount == 1, name, "alias bypassed capability policy!")) return false;
	}

	// 3. Strict mode fails closed on unknown native function with AL_CAPABILITY_UNKNOWN
	{
		ScopedCerrSilence silence;
		bool ok = c.compileAndRun("unk_deny.atl", "unknownOp()");
		if (!assertAI(!ok && fx.unknownCount == 0, name, "strict mode did not fail closed on unknown op")) return false;
	}
	auto repUnk = c.getExecutionReport();
	if (!assertAI(repUnk.errorCode.value_or("") == "AL_CAPABILITY_UNKNOWN",
	              name, "expected AL_CAPABILITY_UNKNOWN, got " + repUnk.errorCode.value_or("")))
		return false;

	// 4. Schema export hides restricted APIs & invalidates cache on policy change!
	c.setCapabilityPolicy(policy); // only order.read allowed
	Autolang::ApiSchemaOptions sOpts;
	sOpts.includeBuiltins = false;
	sOpts.includeStandardLibrary = false;
	sOpts.includeNativeLibraries = true;
	std::string restrictedSchema = c.exportApiSchema(sOpts);
	if (!assertAI(restrictedSchema.find("order.read") != std::string::npos &&
	              restrictedSchema.find("order.delete") == std::string::npos,
	              name, "schema leaked unauthorized API: " + restrictedSchema))
		return false;

	c.allowCapability("order.delete"); // cache must invalidate!
	std::string expandedSchema = c.exportApiSchema(sOpts);
	if (!assertAI(expandedSchema.find("order.delete") != std::string::npos,
	              name, "schema cache did not invalidate after allowCapability"))
		return false;

	return true;
}

static bool testMocksAndDryRunEndToEnd() {
	const std::string name = "testMocksAndDryRunEndToEnd";
	OrderFixture fx;
	Autolang::ACompiler c;
	fx.registerInto(c);

	const char *workflow = R"(
val o = Order.get(123)
val ok = Order.updateStatus(o.id, "approved")
val sent = Email.send("user@example.com", "secret_abc")
)";

	// 1. Strict dry run with mocks -> ZERO real external callbacks!
	Autolang::DryRunOptions opts;
	opts.strict = true;
	opts.includeTrace = true;
	Autolang::NativeMockEntry getMock;
	getMock.kind = Autolang::MockKind::JsonValue;
	getMock.jsonValue = R"({"id":123,"status":"pending"})";
	opts.mocks["Order.get"] = getMock;
	Autolang::NativeMockEntry boolMock;
	boolMock.kind = Autolang::MockKind::JsonValue;
	boolMock.jsonValue = "true";
	opts.mocks["Order.updateStatus"] = boolMock;
	opts.mocks["Email.send"] = boolMock;

	auto preview = c.dryRun("wf.atl", workflow, opts);
	if (!assertAI(preview.success && preview.simulated && preview.mode == "dry_run",
	              name, "dryRun failed: " + preview.executionReportJson))
		return false;
	if (!assertAI(fx.getCount == 0 && fx.updateCount == 0 && fx.emailCount == 0,
	              name, "dryRun executed real external callbacks!"))
		return false;
	if (!assertAI(preview.calls.size() == 3 && preview.calls[0].mocked &&
	              preview.calls[1].mocked && preview.calls[2].mocked,
	              name, "dryRun calls list mismatch"))
		return false;

	// 2. Missing mock in strict dry run fails with AL_DRY_RUN_MOCK_MISSING & zero real call
	{
		ScopedCerrSilence silence;
		Autolang::DryRunOptions missingOpts;
		missingOpts.strict = true;
		missingOpts.mocks["Order.get"] = getMock;
		auto miss = c.dryRun("miss.atl", workflow, missingOpts);
		auto mRep = nlohmann::json::parse(miss.executionReportJson);
		if (!assertAI(!miss.success && fx.updateCount == 0 &&
		              mRep["errorCode"] == "AL_DRY_RUN_MOCK_MISSING",
		              name, "missing mock failed: " + miss.executionReportJson))
			return false;
	}

	// 3. Invalid mock type fails with AL_DRY_RUN_INVALID_MOCK
	{
		ScopedCerrSilence silence;
		Autolang::DryRunOptions badOpts;
		badOpts.strict = true;
		Autolang::NativeMockEntry badMock;
		badMock.kind = Autolang::MockKind::JsonValue;
		badMock.jsonValue = "\"not_an_order_object\"";
		badOpts.mocks["Order.get"] = badMock;
		auto bad = c.dryRun("bad.atl", "val o = Order.get(1)", badOpts);
		auto bRep = nlohmann::json::parse(bad.executionReportJson);
		if (!assertAI(!bad.success && bRep["errorCode"] == "AL_DRY_RUN_INVALID_MOCK",
		              name, "invalid mock failed: " + bad.executionReportJson))
			return false;
	}

	// 4. Dry run followed by real execution -> real callbacks run cleanly (dry run state cleaned up!)
	if (!assertAI(c.compileAndRun("real.atl", workflow), name, "real run after dryRun failed")) return false;
	if (!assertAI(fx.getCount == 1 && fx.updateCount == 1 && fx.emailCount == 1,
	              name, "real run did not invoke callbacks after dryRun"))
		return false;

	// 5. Sequence mock & error mock
	c.setNativeMockSequenceJson("Order.create", {"10", "20"});
	if (!assertAI(c.compileAndRun("seq.atl", "val a = Order.create(\"x\")\nval b = Order.create(\"y\")"),
	              name, "sequence mock failed"))
		return false;
	if (!assertAI(fx.createCount == 0, name, "sequence mock called real function")) return false;
	c.clearNativeMocks();

	c.setNativeMockError("Order.create", "Simulated DB outage");
	{
		ScopedCerrSilence silence;
		if (!assertAI(!c.compileAndRun("merr.atl", "Order.create(\"x\")"), name, "error mock should throw")) return false;
	}
	c.clearNativeMocks();

	return true;
}

static bool testCancellationStressAndIsolation() {
	const std::string name = "testCancellationStressAndIsolation";
	for (int iter = 0; iter < 15; ++iter) {
		ScopedCerrSilence silence;
		Autolang::ACompiler c;
		c.setLimitOpcodeCount(UINT32_MAX);
		c.setExecutionTimeoutMs(3000);
		auto tok = c.createCancellationToken();
		std::thread t([tok]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
			tok.cancel();
			tok.cancel();
		});
		bool ok = c.compileAndRun("stress.atl", "var i = 0\nwhile (i < 100000000) { i = i + 1 }", tok);
		t.join();
		if (!assertAI(!ok && c.getExecutionReport().terminationReason == Autolang::TerminationReason::Cancelled,
		              name, "stress cancel failed at iter " + std::to_string(iter)))
			return false;
		// Reuse immediately with fresh execution
		c.setExecutionTimeoutMs(0);
		if (!assertAI(c.compileAndRun("ok.atl", "val z = 2 + 2"), name, "reuse after stress cancel failed"))
			return false;
	}
	return true;
}

void runAiIntegrationTests(size_t &totalCount, size_t &passedCount) {
	auto run = [&](const char *name, const std::function<bool()> &fn) {
		++totalCount;
		if (fn()) {
			std::cout << "Passed " << name << "\n";
			++passedCount;
		} else {
			std::cerr << "Failed " << name << "\n";
		}
	};
	run("testStructuredErrorPropagation", testStructuredErrorPropagation);
	run("testExecutionTraceComprehensive", testExecutionTraceComprehensive);
	run("testDependencyCapabilityAndSideEffectAnalysis", testDependencyCapabilityAndSideEffectAnalysis);
	run("testCapabilityEnforcementAndSchemaFilter", testCapabilityEnforcementAndSchemaFilter);
	run("testMocksAndDryRunEndToEnd", testMocksAndDryRunEndToEnd);
	run("testCancellationStressAndIsolation", testCancellationStressAndIsolation);
}

} // namespace AutolangTests
