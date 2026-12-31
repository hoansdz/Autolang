#include "test_support.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <atomic>
#include <chrono>
#include <third_party/nlohmann/json.hpp>
#include <thread>

namespace AutolangTests {

static bool assertTrue(bool cond, const std::string &name, const std::string &msg) {
	if (!cond) {
		std::cout << "FAIL [" << name << "]: " << msg << "\n";
		return false;
	}
	return true;
}

static bool testExecutionReportLifecycle() {
	using Autolang::TerminationReason;
	Autolang::ACompiler c;
	c.setLimitOpcodeCount(500000);
	c.setMaxManagedMemory(4 * 1024 * 1024);

	// 1. Default NotStarted
	if (!assertTrue(c.getExecutionReport().terminationReason == TerminationReason::NotStarted,
	                "testExecutionReportLifecycle", "expected NotStarted initially"))
		return false;

	// 2. Successful compileAndRun
	const char *code = R"(
		fun fib(n: Int): Int {
			if (n <= 1) return n
			return fib(n - 1) + fib(n - 2)
		}
		val r = fib(10)
	)";
	if (!assertTrue(c.compileAndRun("fib.atl", code), "testExecutionReportLifecycle", "compileAndRun failed"))
		return false;

	auto r1 = c.getExecutionReport();
	if (!assertTrue(r1.success, "testExecutionReportLifecycle", "r1.success should be true")) return false;
	if (!assertTrue(r1.terminationReason == TerminationReason::Completed, "testExecutionReportLifecycle", "r1 reason")) return false;
	if (!assertTrue(r1.compilationTimeMs.has_value() && *r1.compilationTimeMs >= 0.0, "testExecutionReportLifecycle", "r1 compilationTimeMs")) return false;
	if (!assertTrue(r1.executionTimeMs >= 0.0, "testExecutionReportLifecycle", "r1 executionTimeMs")) return false;
	if (!assertTrue(r1.totalTimeMs >= r1.executionTimeMs, "testExecutionReportLifecycle", "r1 totalTimeMs")) return false;
	if (!assertTrue(r1.executedOpcodes > 0, "testExecutionReportLifecycle", "r1 executedOpcodes > 0")) return false;
	if (!assertTrue(r1.peakMemoryBytes >= r1.currentMemoryBytes, "testExecutionReportLifecycle", "r1 peak >= current")) return false;
	if (!assertTrue(r1.allocatedBytes.has_value() && *r1.allocatedBytes > 0, "testExecutionReportLifecycle", "r1 allocatedBytes")) return false;
	if (!assertTrue(r1.maxCallDepth >= 10, "testExecutionReportLifecycle", "r1 maxCallDepth >= 10")) return false;
	if (!assertTrue(r1.remainingOpcodeBudget.has_value(), "testExecutionReportLifecycle", "r1 remainingOpcodeBudget")) return false;
	if (!assertTrue(!r1.gcTimeMs.has_value(), "testExecutionReportLifecycle", "gcTimeMs should be unset when detailed metrics off")) return false;

	// Verify JSON parses cleanly and matches schema
	auto j = nlohmann::json::parse(c.getExecutionReportJson());
	if (!assertTrue(j["success"] == true && j["terminationReason"] == "completed" && j["errorCode"].is_null(),
	                "testExecutionReportLifecycle", "JSON fields mismatch"))
		return false;

	// 3. Reset check: run smaller script, executedOpcodes must drop (not accumulate)
	if (!assertTrue(c.compileAndRun("tiny.atl", "val x = 1 + 2"), "testExecutionReportLifecycle", "tiny failed"))
		return false;
	auto r2 = c.getExecutionReport();
	if (!assertTrue(r2.executedOpcodes < r1.executedOpcodes, "testExecutionReportLifecycle", "metrics did not reset"))
		return false;

	// 4. Separate compile() + run(): second run() should not reuse compilationTimeMs
	if (!assertTrue(c.compile("two.atl", "val y = 40 + 2"), "testExecutionReportLifecycle", "compile failed"))
		return false;
	c.run();
	auto rCompileRun = c.getExecutionReport();
	if (!assertTrue(rCompileRun.compilationTimeMs.has_value(), "testExecutionReportLifecycle", "expected compilationTimeMs on first run"))
		return false;

	// 5. Compile error report
	if (!assertTrue(!c.compileAndRun("err.atl", "val a: Int = \"oops\""), "testExecutionReportLifecycle", "expected compile error"))
		return false;
	auto rErr = c.getExecutionReport();
	if (!assertTrue(!rErr.success && rErr.terminationReason == TerminationReason::CompileError &&
	                rErr.errorCode.has_value() && *rErr.errorCode == "AL_TYPE_MISMATCH",
	                "testExecutionReportLifecycle", "compile error report mismatch"))
		return false;

	// 6. Runtime error report (division by zero)
	{
		ScopedCerrSilence silence;
		bool ok = c.compileAndRun("div0.atl", "var d = 0\nval z = 10 / d");
		if (!assertTrue(!ok, "testExecutionReportLifecycle", "div0 should fail")) return false;
	}
	auto rDiv = c.getExecutionReport();
	if (!assertTrue(!rDiv.success && rDiv.terminationReason == TerminationReason::RuntimeError &&
	                rDiv.errorCode.has_value() && *rDiv.errorCode == "AL_RUNTIME_DIVISION_BY_ZERO",
	                "testExecutionReportLifecycle", "div0 report mismatch: " + rDiv.errorCode.value_or("")))
		return false;

	// 7. Opcode limit report
	{
		ScopedCerrSilence silence;
		c.setLimitOpcodeCount(50);
		bool ok = c.compileAndRun("op.atl", "var i = 0\nwhile (i < 1000) { i = i + 1 }");
		if (!assertTrue(!ok, "testExecutionReportLifecycle", "opcode limit should fail")) return false;
	}
	auto rOp = c.getExecutionReport();
	if (!assertTrue(rOp.terminationReason == TerminationReason::OpcodeLimitExceeded &&
	                rOp.errorCode.value_or("") == "AL_LIMIT_OPCODE" &&
	                rOp.limit.value_or(0) == 50,
	                "testExecutionReportLifecycle", "opcode limit report mismatch"))
		return false;

	// 8. Memory limit report
	{
		ScopedCerrSilence silence;
		c.setLimitOpcodeCount(500000);
		c.setMaxManagedMemory(8192);
		bool ok = c.compileAndRun("mem.atl", R"(
			val arr = arrayOf<String>()
			var i = 0
			while (i < 500) {
				arr.add("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" + i.toString())
				i = i + 1
			}
		)");
		if (!assertTrue(!ok, "testExecutionReportLifecycle", "memory limit should fail")) return false;
	}
	auto rMem = c.getExecutionReport();
	if (!assertTrue(rMem.terminationReason == TerminationReason::MemoryLimitExceeded &&
	                rMem.errorCode.value_or("") == "AL_MEMORY_LIMIT_EXCEEDED" &&
	                rMem.limit.value_or(0) == 8192,
	                "testExecutionReportLifecycle", "memory limit report mismatch"))
		return false;

	// 9. Timeout report
	{
		ScopedCerrSilence silence;
		c.setMaxManagedMemory(4 * 1024 * 1024);
		c.setLimitOpcodeCount(UINT32_MAX);
		c.setExecutionTimeoutMs(25);
		bool ok = c.compileAndRun("to.atl", "var i = 0\nwhile (i < 100000000) { i = i + 1 }");
		if (!assertTrue(!ok, "testExecutionReportLifecycle", "timeout should fail")) return false;
	}
	auto rTo = c.getExecutionReport();
	if (!assertTrue(rTo.terminationReason == TerminationReason::ExecutionTimeout &&
	                rTo.errorCode.value_or("") == "AL_LIMIT_TIMEOUT" &&
	                rTo.limit.value_or(0) == 25,
	                "testExecutionReportLifecycle", "timeout report mismatch"))
		return false;

	// 10. Compiler reuse + detailed metrics + GC count
	c.setExecutionTimeoutMs(0);
	c.setCollectDetailedMetrics(true);
	if (!assertTrue(c.compileAndRun("reuse.atl", "val a = 123\nprintln(a)"), "testExecutionReportLifecycle", "reuse failed"))
		return false;
	c.collectGarbage();
	auto rReuse = c.getExecutionReport();
	if (!assertTrue(rReuse.success && rReuse.gcTimeMs.has_value() && rReuse.nativeExecutionTimeMs.has_value(),
	                "testExecutionReportLifecycle", "detailed metrics missing on reuse"))
		return false;

	return true;
}

static bool testNativeCallLimitsComprehensive() {
	using Autolang::TerminationReason;

	auto makeCompiler = [](int &createCount, int &readCount, int &aliasCount, int &throwCount, bool shouldThrow = false) {
		auto c = std::make_unique<Autolang::ACompiler>();
		ANativeMap funcs;
		funcs["create_order"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&createCount](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++createCount;
			    return n.createInt(createCount);
		    }));
		funcs["read_item"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&readCount](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++readCount;
			    return n.createInt(readCount);
		    }));
		funcs["alias_fn"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&aliasCount](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++aliasCount;
			    return n.createInt(aliasCount);
		    }));
		funcs["maybe_throw"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&throwCount, shouldThrow](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++throwCount;
			    if (shouldThrow) {
				    n.throwException("boom");
				    return nullptr;
			    }
			    return n.createInt(throwCount);
		    }));
		c->registerBuiltInLibrary(
		    "biz/order",
		    R"(
class Order {
	@native("create_order")
	static fun create(): Int
	@native("create_order")
	static fun create(tag: String): Int
	@native("read_item")
	fun read(): Int
}
@native("alias_fn")
fun aliasOne(): Int
@native("alias_fn")
fun aliasTwo(): Int
@native("maybe_throw")
fun maybeThrow(): Int
)",
		    Autolang::LibraryConfig(true),
		    funcs);
		return c;
	};

	// 1. Unlimited default + stdlib println not counted against host native calls
	{
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setCollectDetailedMetrics(true);
		bool ok = c.compileAndRun("u.atl", R"(
			println("hello")
			println("world")
			val a = Order.create()
			val b = Order.create()
			val c = Order.create()
		)");
		if (!assertTrue(ok && cc == 3, "testNativeCallLimits", "unlimited failed")) return false;
		auto rep = c.getExecutionReport();
		if (!assertTrue(rep.nativeCallCount == 3 && rep.rejectedNativeCallCount == 0,
		                "testNativeCallLimits", "stdlib should not be counted in host nativeCallCount"))
			return false;
	}

	// 2. Limit = 0 forbids first call with NO side effect
	{
		ScopedCerrSilence silence;
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setMaxNativeCalls(0);
		bool ok = c.compileAndRun("z.atl", "val a = Order.create()");
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && cc == 0 && rep.terminationReason == TerminationReason::NativeCallLimitExceeded &&
		                rep.nativeCallCount == 0 && rep.rejectedNativeCallCount == 1 &&
		                rep.errorCode.value_or("") == "AL_LIMIT_NATIVE_CALL",
		                "testNativeCallLimits", "limit 0 failed"))
			return false;
	}

	// 3. Per-function limit = 3 + overload sharing + try/catch cannot swallow
	{
		ScopedCerrSilence silence;
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setNativeFunctionLimit("Order.create", 3);
		bool ok = c.compileAndRun("pf.atl", R"(
			val a = Order.create()
			val b = Order.create("x")
			val d = Order.create()
			try {
				val e = Order.create()
			} catch (ex) {
				println("should not catch")
			}
			val f = Order.create()
		)");
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && cc == 3 && rep.terminationReason == TerminationReason::NativeCallLimitExceeded &&
		                rep.function.value_or("") == "Order.create" &&
		                rep.limit.value_or(0) == 3 &&
		                rep.rejectedNativeCallCount == 1,
		                "testNativeCallLimits", "per-function/overload/try-catch failed"))
			return false;
	}

	// 4. Global + per-function coexisting
	{
		ScopedCerrSilence silence;
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setMaxNativeCalls(3);
		c.setNativeFunctionLimit("Order.create", 5);
		bool ok = c.compileAndRun("gp.atl", R"(
			val o = Order()
			val a = Order.create()
			val b = o.read()
			val d = Order.create()
			val e = o.read()
		)");
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && (cc + rc) == 3 && rep.nativeCallCount == 3 &&
		                rep.rejectedNativeCallCount == 1 &&
		                rep.terminationReason == TerminationReason::NativeCallLimitExceeded,
		                "testNativeCallLimits", "global+per-function failed"))
			return false;
	}

	// 5. Alias sharing same ANativeFunctionData*
	{
		ScopedCerrSilence silence;
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setNativeFunctionLimit("aliasOne", 2);
		bool ok = c.compileAndRun("al.atl", R"(
			val a = aliasOne()
			val b = aliasTwo()
			val d = aliasOne()
		)");
		if (!assertTrue(!ok && ac == 2, "testNativeCallLimits", "alias sharing failed, ac=" + std::to_string(ac)))
			return false;
	}

	// 6. Callback throwing exception still counts
	{
		ScopedCerrSilence silence;
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc, true);
		auto &c = *cp;
		c.setMaxNativeCalls(1);
		bool ok = c.compileAndRun("th.atl", R"(
			try { maybeThrow() } catch (e) {}
			try { maybeThrow() } catch (e) {}
		)");
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && tc == 1 && rep.terminationReason == TerminationReason::NativeCallLimitExceeded,
		                "testNativeCallLimits", "throwing callback count failed"))
			return false;
	}

	// 7. Unknown function name in nativeFunctionLimits fails fast (never silently ignored)
	{
		int cc = 0, rc = 0, ac = 0, tc = 0;
		auto cp = makeCompiler(cc, rc, ac, tc);
		auto &c = *cp;
		c.setNativeFunctionLimit("Order.nonExistentTypo", 2);
		bool ok = c.compileAndRun("typo.atl", "val a = 1");
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && rep.errorCode.value_or("") == "AL_NATIVE_NOT_FOUND",
		                "testNativeCallLimits", "typo in nativeFunctionLimits should fail with AL_NATIVE_NOT_FOUND"))
			return false;
	}

	// 8. Reuse & isolation between compiler instances
	{
		int cc1 = 0, rc1 = 0, ac1 = 0, tc1 = 0;
		int cc2 = 0, rc2 = 0, ac2 = 0, tc2 = 0;
		auto c1p = makeCompiler(cc1, rc1, ac1, tc1);
		auto c2p = makeCompiler(cc2, rc2, ac2, tc2);
		auto &c1 = *c1p;
		auto &c2 = *c2p;
		c1.setMaxNativeCalls(1);
		c2.setMaxNativeCalls(5);
		{
			ScopedCerrSilence silence;
			if (!assertTrue(!c1.compileAndRun("i1.atl", "Order.create()\nOrder.create()"),
			                "testNativeCallLimits", "c1 should fail at 2"))
				return false;
		}
		if (!assertTrue(c2.compileAndRun("i2.atl", "Order.create()\nOrder.create()\nOrder.create()"),
		                "testNativeCallLimits", "c2 should succeed with 3"))
			return false;
		// Reuse c1
		if (!assertTrue(c1.compileAndRun("i1b.atl", "Order.create()"),
		                "testNativeCallLimits", "c1 reuse should succeed with 1"))
			return false;
	}

	return true;
}

static bool testApiSchemaExport() {
	int sideEffectCount = 0;
	Autolang::ACompilerConfig cfg;
#ifndef NO_INCLUDE_LIBS_HTTP
	cfg.addStdHttp = false;
#endif
	Autolang::ACompiler c(cfg);
	ANativeMap funcs;
	funcs["get_order"] = Autolang::ANativeFunctionData(
	    ANativeLambdaFunction([&sideEffectCount](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
		    ++sideEffectCount;
		    return n.createNull();
	    }));
	funcs["secret_fn"] = funcs["get_order"];
	c.registerBuiltInLibrary(
	    "business/order",
	    R"(
@description("Đơn hàng hệ thống \"v1\"")
class Order {
	var id: Int
	private var secretToken: String
	@description("Lấy đơn hàng theo mã")
	@native("get_order")
	static fun getOrder(id: Int, includeItems: Bool = false): Order?
	@native("get_order")
	static fun getOrder(code: String): Map<String, Array<Int?>>?
	@native("secret_fn")
	private fun internalReset(): Void
}
enum OrderStatus {
	PENDING,
	PAID
}
)",
	    Autolang::LibraryConfig(false),
	    funcs);

	if (!assertTrue(c.compile("schema_load.atl", "@import(\"business/order\")"),
	                "testApiSchemaExport", "failed to load library metadata"))
		return false;

	Autolang::ApiSchemaOptions opts;
	opts.includeBuiltins = false;
	opts.includeStandardLibrary = false;
	opts.includeNativeLibraries = true;
	opts.includeDocumentation = true;
	opts.includePrivate = false;

	std::string json1 = c.exportApiSchema(opts);
	std::string json2 = c.exportApiSchema(opts);
	if (!assertTrue(json1 == json2, "testApiSchemaExport", "JSON output must be deterministic")) return false;
	if (!assertTrue(sideEffectCount == 0, "testApiSchemaExport", "export must never execute callbacks")) return false;

	auto parsed = nlohmann::json::parse(json1);
	if (!assertTrue(parsed["schemaVersion"] == 1, "testApiSchemaExport", "schemaVersion must be 1")) return false;
	if (!assertTrue(parsed["libraries"].size() == 1, "testApiSchemaExport", "expected 1 library")) return false;
	auto &lib = parsed["libraries"][0];
	if (!assertTrue(lib["name"] == "business/order", "testApiSchemaExport", "library name mismatch")) return false;

	// Private member & method must be filtered out
	std::string dump = parsed.dump();
	if (!assertTrue(dump.find("secretToken") == std::string::npos, "testApiSchemaExport", "private property leaked")) return false;
	if (!assertTrue(dump.find("internalReset") == std::string::npos, "testApiSchemaExport", "private method leaked")) return false;
	// Unicode & JSON escaping preserved
	if (!assertTrue(dump.find("Lấy đơn hàng theo mã") != std::string::npos, "testApiSchemaExport", "Unicode doc missing")) return false;

	// Markdown & Compact formats
	std::string md = c.exportApiMarkdown(opts);
	std::string compact = c.exportCompactSchema(opts);
	if (!assertTrue(md.find("# business/order") != std::string::npos &&
	                md.find("getOrder(id: Int, includeItems: Bool = ...): Order?") != std::string::npos,
	                "testApiSchemaExport", "markdown format mismatch"))
		return false;
	if (!assertTrue(compact.find("business/order") != std::string::npos &&
	                compact.find("static getOrder(id:Int,includeItems:Bool=...):Order?") != std::string::npos &&
	                compact.find("Map<String,Array<Int?>>?") != std::string::npos,
	                "testApiSchemaExport", "compact format mismatch: " + compact))
		return false;

	// includePrivate = true reveals private items
	opts.includePrivate = true;
	std::string withPriv = c.exportApiSchema(opts);
	if (!assertTrue(withPriv.find("secretToken") != std::string::npos &&
	                withPriv.find("internalReset") != std::string::npos,
	                "testApiSchemaExport", "includePrivate=true did not include private items"))
		return false;

	// Disabled std/http must not appear
	Autolang::ApiSchemaOptions stdOpts;
	stdOpts.includeBuiltins = false;
	stdOpts.includeStandardLibrary = true;
	stdOpts.includeNativeLibraries = false;
	std::string stdJson = c.exportApiSchema(stdOpts);
	if (!assertTrue(stdJson.find("std/http") == std::string::npos, "testApiSchemaExport", "disabled std/http appeared"))
		return false;

	// Empty filter
	Autolang::ApiSchemaOptions emptyOpts;
	emptyOpts.libraries = {"does/not/exist"};
	auto emptyParsed = nlohmann::json::parse(c.exportApiSchema(emptyOpts));
	if (!assertTrue(emptyParsed["libraries"].empty(), "testApiSchemaExport", "expected empty libraries"))
		return false;

	return true;
}

static bool testStructuredDiagnostics() {
	Autolang::ACompiler c;

	// 1. Type mismatch + expected/actual + structured range
	{
		ScopedCerrSilence silence;
		c.compile("tm.atl", "val a: Int = \"hello\"");
	}
	auto diags = c.getStructuredDiagnostics();
	if (!assertTrue(!diags.empty(), "testStructuredDiagnostics", "expected diagnostic")) return false;
	auto j = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertTrue(j.is_array() && !j.empty(), "testStructuredDiagnostics", "expected non-empty JSON array")) return false;
	auto &d0 = j[0];
	if (!assertTrue(d0["code"] == "AL_TYPE_MISMATCH" && d0["category"] == "type" && d0["phase"] == "compile" &&
	                d0["range"]["start"]["line"] == 1 && d0["range"]["start"]["column"] >= 1,
	                "testStructuredDiagnostics", "type mismatch structured JSON mismatch: " + d0.dump()))
		return false;

	// 2. Unicode position accuracy (UTF-8 multi-byte chars inside string before symbol)
	{
		ScopedCerrSilence silence;
		c.compile("uni.atl", "val greeting = \"xin chào\"\nprintln(\"tên: \" + missingSym)");
	}
	auto ju = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertTrue(!ju.empty() && ju[0]["range"]["start"]["line"] == 2 &&
	                ju[0]["range"]["start"]["column"] == 19 &&
	                ju[0]["code"] == "AL_SYMBOL_NOT_FOUND",
	                "testStructuredDiagnostics", "unicode diagnostic mismatch: " + ju.dump()))
		return false;

	// 2b. Non-ASCII identifier produces AL_LEX_INVALID_CHAR
	{
		ScopedCerrSilence silence;
		c.compile("lex_uni.atl", "val tên = 1");
	}
	auto jl = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertTrue(!jl.empty() && jl[0]["code"] == "AL_LEX_INVALID_CHAR" &&
	                jl[0]["category"] == "lex" && jl[0]["phase"] == "lex",
	                "testStructuredDiagnostics", "lex unicode diagnostic mismatch: " + jl.dump()))
		return false;

	// 3. Compiler reuse after compile error + runtime error diagnostic
	{
		ScopedCerrSilence silence;
		c.compileAndRun("rt.atl", "var d = 0\nval x = 5 / d");
	}
	auto jrt = nlohmann::json::parse(c.getStructuredDiagnosticsJson());
	if (!assertTrue(!jrt.empty() && jrt.back()["phase"] == "runtime" &&
	                jrt.back()["code"] == "AL_RUNTIME_DIVISION_BY_ZERO",
	                "testStructuredDiagnostics", "runtime diagnostic mismatch: " + jrt.dump()))
		return false;

	// 4. Clean run yields empty diagnostics
	if (!assertTrue(c.compileAndRun("ok.atl", "val ok = 1 + 2"), "testStructuredDiagnostics", "reuse failed"))
		return false;
	if (!assertTrue(c.getStructuredDiagnostics().empty(), "testStructuredDiagnostics", "expected empty diagnostics after clean run"))
		return false;

	return true;
}

static bool testCancellationToken() {
	using Autolang::TerminationReason;

	// 1. Pre-cancelled explicit token stops before executing callback
	{
		ScopedCerrSilence silence;
		int called = 0;
		Autolang::ACompiler c;
		ANativeMap funcs;
		funcs["ping"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&called](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++called;
			    return n.createInt(called);
		    }));
		c.registerBuiltInLibrary("t/ping", "@native(\"ping\")\nfun ping(): Int", Autolang::LibraryConfig(true), funcs);
		auto tok = c.createCancellationToken();
		tok.cancel();
		bool ok = c.compileAndRun("pre.atl", "ping()", tok);
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && called == 0 && rep.terminationReason == TerminationReason::Cancelled &&
		                rep.errorCode.value_or("") == "AL_CANCELLED",
		                "testCancellationToken", "pre-cancelled token failed"))
			return false;
	}

	// 2. Cancel tight loop from another thread (with watchdog)
	{
		ScopedCerrSilence silence;
		Autolang::ACompiler c;
		c.setLimitOpcodeCount(UINT32_MAX);
		c.setExecutionTimeoutMs(5000); // watchdog
		auto tok = c.createCancellationToken();
		std::atomic<bool> done{false};
		std::thread canceller([&]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(15));
			tok.cancel();
		});
		bool ok = c.compileAndRun("loop.atl", R"(
			var i = 0
			try {
				while (i < 1000000000) {
					i = i + 1
				}
			} catch (e) {
				while (i < 1000000000) {
					i = i + 1
				}
			}
		)", tok);
		done.store(true);
		canceller.join();
		auto rep = c.getExecutionReport();
		if (!assertTrue(!ok && rep.terminationReason == TerminationReason::Cancelled &&
		                rep.errorCode.value_or("") == "AL_CANCELLED",
		                "testCancellationToken", "loop cancellation failed: " +
		                    std::string(Autolang::terminationReasonToString(rep.terminationReason))))
			return false;

		// Reuse after cancellation (with fresh execution)
		c.setExecutionTimeoutMs(0);
		if (!assertTrue(c.compileAndRun("after.atl", "val a = 7 * 6"),
		                "testCancellationToken", "reuse after cancel failed"))
			return false;
	}

	// 3. Cancel between native calls + independent compiler instances
	{
		ScopedCerrSilence silence;
		int countA = 0, countB = 0;
		Autolang::ACompiler a, b;
		auto tokA = a.createCancellationToken();
		ANativeMap fa, fb;
		fa["step"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&countA, &tokA](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++countA;
			    if (countA == 2) tokA.cancel();
			    return n.createInt(countA);
		    }));
		fb["step"] = Autolang::ANativeFunctionData(
		    ANativeLambdaFunction([&countB](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
			    ++countB;
			    return n.createInt(countB);
		    }));
		a.registerBuiltInLibrary("t/s", "@native(\"step\")\nfun step(): Int", Autolang::LibraryConfig(true), fa);
		b.registerBuiltInLibrary("t/s", "@native(\"step\")\nfun step(): Int", Autolang::LibraryConfig(true), fb);
		bool okA = a.compileAndRun("a.atl", "step()\nstep()\nstep()\nstep()", tokA);
		bool okB = b.compileAndRun("b.atl", "step()\nstep()\nstep()\nstep()");
		if (!assertTrue(!okA && countA == 2 && a.getExecutionReport().terminationReason == TerminationReason::Cancelled,
		                "testCancellationToken", "cancel between native calls failed"))
			return false;
		if (!assertTrue(okB && countB == 4, "testCancellationToken", "independent compiler B affected by A cancel"))
			return false;
	}

	// 4. Token lifetime outlives compiler + multiple cancel() calls
	{
		Autolang::CancellationToken orphan;
		{
			Autolang::ACompiler temp;
			orphan = temp.createCancellationToken();
			temp.requestCancel();
			temp.requestCancel();
			temp.resetCancel();
		}
		orphan.cancel();
		if (!assertTrue(orphan.isCancelled(), "testCancellationToken", "orphan token lifetime check failed"))
			return false;
	}

	return true;
}

void runRuntimeIntelligenceTests(size_t &totalCount, size_t &passedCount) {
	auto run = [&](const char *name, const std::function<bool()> &fn) {
		++totalCount;
		if (fn()) {
			std::cout << "Passed " << name << "\n";
			++passedCount;
		} else {
			std::cerr << "Failed " << name << "\n";
		}
	};
	run("testExecutionReportLifecycle", testExecutionReportLifecycle);
	run("testNativeCallLimitsComprehensive", testNativeCallLimitsComprehensive);
	run("testApiSchemaExport", testApiSchemaExport);
	run("testStructuredDiagnostics", testStructuredDiagnostics);
	run("testCancellationToken", testCancellationToken);
}

} // namespace AutolangTests
