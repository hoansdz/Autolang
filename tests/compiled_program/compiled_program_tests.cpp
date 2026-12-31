#include "test_support.hpp"
#include "shared/RuntimeValue.hpp"
#include <cassert>
#include <cmath>
#include <functional>
#include <iostream>
#include <string>

namespace AutolangTests {

static void runCpCase(const std::string &name, size_t &totalCount,
                      size_t &passedCount, const std::function<bool()> &fn) {
	++totalCount;
	bool ok = false;
	try {
		ok = fn();
	} catch (const std::exception &e) {
		std::cerr << "[CompiledProgram] Exception in '" << name << "': " << e.what() << "\n";
		ok = false;
	}
	if (ok) {
		++passedCount;
		std::cout << "Passed [CompiledProgram] " << name << "\n" << std::flush;
	} else {
		std::cerr << "Failed [CompiledProgram] " << name << "\n" << std::flush;
	}
}

void runCompiledProgramTests(size_t &totalCount, size_t &passedCount) {
	using namespace Autolang;

	runCpCase("compile_once_run_many_isolated_state", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram(R"(
			var counter = 0
			counter = counter + 1
			println(counter)
		)");
		if (!prog) return false;
		for (int i = 0; i < 5; ++i) {
			auto res = prog->run();
			if (!res.success) return false;
			if (res.output.find('1') == std::string::npos) return false;
			if (res.output.find('2') != std::string::npos) return false;
		}
		const auto &c = prog->getCounters();
		return c.lexCount == 1 && c.parseCount == 1 && c.codegenCount == 1 &&
		       c.runCount == 5 && c.snapshotSkipCount >= 4;
	});

	runCpCase("multiple_programs_interleaved_ABA", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto progA = compiler.compileProgram(
		    "fun calc(x: Int): Int { return x + 10 }",
		    ProgramCompileOptions{});
		auto progB = compiler.compileProgram(
		    "fun calc(x: Int): Int { return x * 3 }",
		    ProgramCompileOptions{});
		if (!progA || !progB) return false;

		auto r1 = progA->call("calc", {RuntimeValue::makeInt(5)});
		auto r2 = progB->call("calc", {RuntimeValue::makeInt(5)});
		auto r3 = progA->call("calc", {RuntimeValue::makeInt(7)});
		auto r4 = progB->call("calc", {RuntimeValue::makeInt(7)});
		return r1.success && r1.value.isInt() && r1.value.intVal == 15 &&
		       r2.success && r2.value.isInt() && r2.value.intVal == 15 &&
		       r3.success && r3.value.isInt() && r3.value.intVal == 17 &&
		       r4.success && r4.value.isInt() && r4.value.intVal == 21;
	});

	runCpCase("typed_inputs_formula_engine", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		ProgramCompileOptions opts;
		opts.inputs = {
		    {"price", "Float", true, std::nullopt},
		    {"quantity", "Int", true, std::nullopt},
		};
		auto prog = compiler.compileProgram(R"(
			val total = price * quantity.toFloat()
			println(total)
		)", opts);
		if (!prog) return false;
		auto r1 = prog->run({
		    {"price", RuntimeValue::makeFloat(100.5)},
		    {"quantity", RuntimeValue::makeInt(3)},
		});
		auto r2 = prog->run({
		    {"price", RuntimeValue::makeFloat(250.0)},
		    {"quantity", RuntimeValue::makeInt(4)},
		});
		return r1.success && r1.output.find("301.5") != std::string::npos &&
		       r2.success && r2.output.find("1000") != std::string::npos;
	});

	runCpCase("typed_input_validation_errors", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		ProgramCompileOptions opts;
		opts.inputs = {
		    {"price", "Float", true, std::nullopt},
		    {"count", "Int", true, std::nullopt},
		    {"note", "String?", false, std::nullopt},
		};
		auto prog = compiler.compileProgram("println(count)", opts);
		if (!prog) return false;

		// Missing required input
		auto rMissing = prog->run({{"price", RuntimeValue::makeFloat(10.0)}});
		if (rMissing.success || rMissing.errorCode != "AL_INPUT_MISSING") return false;

		// Wrong type (String where Int expected)
		auto rType = prog->run({
		    {"price", RuntimeValue::makeFloat(10.0)},
		    {"count", RuntimeValue::makeString("123")},
		});
		if (rType.success || rType.errorCode != "AL_INPUT_TYPE_MISMATCH") return false;

		// Extra unknown input (strictInputs=true)
		auto rExtra = prog->run({
		    {"price", RuntimeValue::makeFloat(10.0)},
		    {"count", RuntimeValue::makeInt(2)},
		    {"extra", RuntimeValue::makeBool(true)},
		});
		if (rExtra.success || rExtra.errorCode != "AL_INPUT_VALIDATION_ERROR") return false;

		// Null allowed on nullable optional input
		auto rOk = prog->run({
		    {"price", RuntimeValue::makeFloat(10.0)},
		    {"count", RuntimeValue::makeInt(2)},
		    {"note", RuntimeValue::makeNull()},
		});
		return rOk.success && rOk.output.find('2') != std::string::npos;
	});

	runCpCase("typed_input_nullable_first", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		ProgramCompileOptions opts;
		opts.inputs = {
		    {"price", "Float", true, std::nullopt},
		    {"count", "Int", true, std::nullopt},
		    {"note", "String?", false, std::nullopt},
		};
		auto prog = compiler.compileProgram("println(count)", opts);
		if (!prog) return false;
		auto rOk = prog->run({
		    {"price", RuntimeValue::makeFloat(10.0)},
		    {"count", RuntimeValue::makeInt(2)},
		    {"note", RuntimeValue::makeNull()},
		});
		return rOk.success && rOk.output.find('2') != std::string::npos;
	});

	runCpCase("invalid_input_declarations_rejected", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		ProgramCompileOptions dup;
		dup.inputs = {{"x", "Int", true, std::nullopt}, {"x", "Int", true, std::nullopt}};
		if (compiler.compileProgram("println(x)", dup) != nullptr) return false;

		ProgramCompileOptions badName;
		badName.inputs = {{"class", "Int", true, std::nullopt}};
		if (compiler.compileProgram("println(1)", badName) != nullptr) return false;

		ProgramCompileOptions badType;
		badType.inputs = {{"x", "NoSuchTypeXYZ", true, std::nullopt}};
		if (compiler.compileProgram("println(x)", badType) != nullptr) return false;

		return true;
	});

	runCpCase("typed_output_primitives_null_void", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram(R"(
			fun getInt(): Int { return 42 }
			fun getFloat(): Float { return 3.5 }
			fun getBool(): Bool { return true }
			fun getString(): String { return "hello" }
			fun getNull(): String? { return null }
			fun getVoid() { val a = 1 }
		)");
		if (!prog) return false;

		auto ri = prog->call("getInt");
		auto rf = prog->call("getFloat");
		auto rb = prog->call("getBool");
		auto rs = prog->call("getString");
		auto rn = prog->call("getNull");
		auto rv = prog->call("getVoid");

		return ri.success && ri.value.kind == RuntimeValueKind::Int && ri.value.intVal == 42 &&
		       rf.success && rf.value.kind == RuntimeValueKind::Float && std::fabs(rf.value.floatVal - 3.5) < 1e-9 &&
		       rb.success && rb.value.kind == RuntimeValueKind::Bool && rb.value.boolVal &&
		       rs.success && rs.value.kind == RuntimeValueKind::String && rs.value.stringVal == "hello" &&
		       rn.success && rn.value.kind == RuntimeValueKind::Null &&
		       rv.success && rv.value.kind == RuntimeValueKind::Void;
	});

	runCpCase("typed_io_collections_array_map_set", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram(R"(
			fun sumArray(xs: Array<Int>): Int {
				var s = 0
				for (x in xs) {
					s = s + x
				}
				return s
			}
			fun makeArray(a: Int, b: Int): Array<Int> {
				return [a, b, a + b]
			}
			fun readScore(scores: Map<String, Int>, key: String): Int {
				val v = scores[key]
				if (v != null) {
					return v
				}
				return -1
			}
		)");
		if (!prog) return false;

		auto arrIn = RuntimeValue::makeArray(
		    {RuntimeValue::makeInt(10), RuntimeValue::makeInt(20), RuntimeValue::makeInt(30)});
		auto rSum = prog->call("sumArray", {arrIn});
		if (!rSum.success || rSum.value.intVal != 60) return false;

		auto rMake = prog->call("makeArray", {RuntimeValue::makeInt(3), RuntimeValue::makeInt(4)});
		if (!rMake.success || rMake.value.kind != RuntimeValueKind::Array ||
		    rMake.value.arrayVal.size() != 3 || rMake.value.arrayVal[2].intVal != 7) {
			return false;
		}

		auto mapIn = RuntimeValue::makeMap({
		    {RuntimeValue::makeString("alice"), RuntimeValue::makeInt(95)},
		    {RuntimeValue::makeString("bob"), RuntimeValue::makeInt(82)},
		});
		auto rScore = prog->call("readScore", {mapIn, RuntimeValue::makeString("alice")});
		return rScore.success && rScore.value.intVal == 95;
	});

	runCpCase("function_handle_skips_name_lookup", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram(R"(
			fun calculate(price: Float, quantity: Int): Float {
				return price * quantity.toFloat()
			}
		)");
		if (!prog) return false;

		auto fn = prog->getFunction("calculate");
		if (!fn || !fn->isValid()) return false;

		for (int i = 1; i <= 100; ++i) {
			auto r = fn->call({RuntimeValue::makeFloat(10.0), RuntimeValue::makeInt(i)});
			if (!r.success || std::fabs(r.value.floatVal - 10.0 * i) > 1e-9) return false;
		}
		const auto &c = prog->getCounters();
		return c.lexCount == 1 && c.parseCount == 1 && c.codegenCount == 1 &&
		       c.functionHandleCallCount == 100 && c.functionNameLookupCount == 0;
	});

	runCpCase("named_args_and_overloads", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram(R"(
			fun combine(a: Int, b: Int): Int { return a + b }
			fun combine(a: String, b: String): String { return a + b }
			fun sub(minuend: Int, subtrahend: Int): Int { return minuend - subtrahend }
		)");
		if (!prog) return false;

		auto rInt = prog->call("combine", {RuntimeValue::makeInt(3), RuntimeValue::makeInt(4)});
		auto rStr = prog->call("combine", {RuntimeValue::makeString("hi "), RuntimeValue::makeString("ai")});
		auto rNamed = prog->callNamed("sub", {
		    {"subtrahend", RuntimeValue::makeInt(3)},
		    {"minuend", RuntimeValue::makeInt(10)},
		});
		return rInt.success && rInt.value.intVal == 7 &&
		       rStr.success && rStr.value.stringVal == "hi ai" &&
		       rNamed.success && rNamed.value.intVal == 7;
	});

	runCpCase("dry_run_then_real_run_with_mock_isolation", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		int realCalls = 0;
		ANativeMap natives;
		natives["fetch_val"] = ANativeFunctionData(ANativeLambdaFunction(
		    [&](NativeFuncInData) -> AObject * {
			    ++realCalls;
			    return notifier.createInt(999);
		    }));
		compiler.registerBuiltInLibrary(
		    "host/order",
		    "@native(\"fetch_val\")\nfun fetchVal(): Int",
		    LibraryConfig(true, true, true),
		    natives);
		NativeFunctionMetadata meta;
		meta.capabilities = {"order.read"};
		meta.hasCapabilitiesDeclared = true;
		meta.effects = {SideEffect::ExternalCall};
		meta.hasEffectsDeclared = true;
		compiler.registerNativeMetadata("fetchVal", meta);
		compiler.allowCapability("order.read");

		ProgramCompileOptions opts;
		opts.entryPoint = "runOrder";
		auto prog = compiler.compileProgram(R"(
			fun runOrder(): Int {
				return fetchVal()
			}
		)", opts);
		if (!prog) return false;

		ProgramDryRunOptions drOpts;
		drOpts.strict = true;
		drOpts.includeTrace = true;
		NativeMockEntry mock;
		mock.kind = MockKind::JsonValue;
		mock.jsonValue = "123";
		drOpts.mocks["fetchVal"] = mock;

		auto preview = prog->dryRun({}, drOpts);
		if (!preview.success || !preview.simulated || preview.value.intVal != 123 || realCalls != 0) {
			return false;
		}

		// Real run afterwards must NOT reuse mock
		auto real = prog->run();
		return real.success && real.value.intVal == 999 && realCalls == 1;
	});

	runCpCase("native_binding_index_fast_hits_and_capabilities", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		int calls = 0;
		ANativeMap natives;
		natives["secret_op"] = ANativeFunctionData(ANativeLambdaFunction(
		    [&](NativeFuncInData) -> AObject * {
			    ++calls;
			    return notifier.createInt(7);
		    }));
		compiler.registerBuiltInLibrary(
		    "host/sec",
		    "@native(\"secret_op\")\nfun secretOp(): Int",
		    LibraryConfig(true, true, true),
		    natives);
		NativeFunctionMetadata meta;
		meta.capabilities = {"sec.run"};
		meta.hasCapabilitiesDeclared = true;
		meta.effects = {SideEffect::ExternalCall};
		meta.hasEffectsDeclared = true;
		compiler.registerNativeMetadata("secretOp", meta);

		CapabilityPolicy policy;
		policy.enabled = true;
		policy.strict = true;
		policy.allow("sec.run");
		compiler.setCapabilityPolicy(policy);

		auto prog = compiler.compileProgram("fun go(): Int { return secretOp() }");
		if (!prog) return false;

		for (int i = 0; i < 20; ++i) {
			auto r = prog->call("go");
			if (!r.success || r.value.intVal != 7) return false;
		}
		// Revoking capability immediately denies on the SAME compiled program
		CapabilityPolicy revoked;
		revoked.enabled = true;
		revoked.strict = true;
		compiler.setCapabilityPolicy(revoked);

		auto rDenied = prog->call("go");
		if (rDenied.success || rDenied.errorCode != "AL_CAPABILITY_DENIED") return false;
		return calls == 20 && compiler.getNativeBindingFastHitCount() >= 19;
	});

	runCpCase("disposal_and_compiler_lifetime_safety", totalCount, passedCount, [&]() {
		std::shared_ptr<ProgramHandle> prog;
		std::shared_ptr<ProgramFunctionHandle> fn;
		{
			ACompiler temp;
			temp.setOnError([](std::string_view) {});
			prog = temp.compileProgram("fun inc(x: Int): Int { return x + 1 }");
			if (!prog) return false;
			fn = prog->getFunction("inc");
			if (!fn || !fn->isValid()) return false;
		} // temp compiler destroyed BEFORE program & function handle!

		if (prog->isValid() || fn->isValid()) return false;
		auto rProg = prog->run();
		auto rFn = fn->call({RuntimeValue::makeInt(1)});
		if (rProg.success || rProg.errorCode != "AL_COMPILER_DISPOSED") return false;
		if (rFn.success || rFn.errorCode != "AL_COMPILER_DISPOSED") return false;

		// Double dispose must be safe
		fn->dispose();
		fn->dispose();
		prog->dispose();
		prog->dispose();
		return true;
	});

	runCpCase("invalidation_on_kotlin_compat_change", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram("fun f(): Int { return 1 }");
		if (!prog || !prog->isValid()) return false;

		compiler.setKotlinCompat(false);
		if (prog->isValid()) return false;
		auto res = prog->call("f");
		return !res.success && res.errorCode == "AL_PROGRAM_INVALIDATED";
	});

	runCpCase("compile_once_1000_runs_zero_reparse", totalCount, passedCount, [&]() {
		ACompiler compiler;
		compiler.setOnError([](std::string_view) {});
		auto prog = compiler.compileProgram("fun add(a: Int, b: Int): Int { return a + b }");
		if (!prog) return false;
		auto fn = prog->getFunction("add");
		if (!fn) return false;

		for (int i = 0; i < 1000; ++i) {
			auto r = fn->call({RuntimeValue::makeInt(i), RuntimeValue::makeInt(i * 2)});
			if (!r.success || r.value.intVal != i * 3) return false;
		}
		const auto &c = prog->getCounters();
		return c.lexCount == 1 && c.parseCount == 1 && c.codegenCount == 1 &&
		       c.functionHandleCallCount == 1000 && c.functionNameLookupCount == 0;
	});
}

} // namespace AutolangTests
