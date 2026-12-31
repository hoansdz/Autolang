#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#include "Autolang.hpp"
#include "frontend/ProgramHandle.hpp"
#include "shared/RuntimeValue.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace Autolang;

static void expect(bool cond, const char *msg) {
	if (!cond) {
		std::cerr << "FAIL: " << msg << "\n";
		std::exit(1);
	}
}

int main() {
	ACompiler compiler;
	compiler.setOnError([](std::string_view) {});

	// 1. Fast Execution Equivalence vs Full Execution
	auto progCalc = compiler.compileProgram(
	    "fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }\n"
	    "fun add(a: Int, b: Int): Int { return a + b }\n"
	    "fun div(a: Int, b: Int): Int { return a / b }\n"
	    "fun retNull(): Int? { return null }\n"
	    "fun retVoid() { val x = 1 }\n"
	    "fun greet(s: String): String { return \"hi \" + s }\n");
	expect(progCalc != nullptr, "compile progCalc");

	auto fnCalc = progCalc->getFunction("calculate");
	auto fnAdd = progCalc->getFunction("add");
	auto fnDiv = progCalc->getFunction("div");
	auto fnNull = progCalc->getFunction("retNull");
	auto fnVoid = progCalc->getFunction("retVoid");
	auto fnGreet = progCalc->getFunction("greet");

	auto fullRes = fnCalc->call({RuntimeValue::makeFloat(12.5), RuntimeValue::makeInt(4)});
	auto valRes = fnCalc->callValue({RuntimeValue::makeFloat(12.5), RuntimeValue::makeInt(4)});
	auto fastRes = fnCalc->callFastFloat2(12.5, 4.0, true);
	expect(fullRes.success && valRes.success && fastRes.success, "calc calls succeed");
	expect(std::abs(fullRes.value.floatVal - 50.0) < 1e-9, "full calc 50");
	expect(std::abs(valRes.value.floatVal - 50.0) < 1e-9, "val calc 50");
	expect(std::abs(fastRes.value.floatVal - 50.0) < 1e-9, "fast calc 50");

	// Int64 precision
	int64_t maxI64 = std::numeric_limits<int64_t>::max() - 10;
	auto bigRes = fnAdd->callFastInt2(maxI64, 10);
	expect(bigRes.success && bigRes.value.intVal == std::numeric_limits<int64_t>::max(), "INT64_MAX exact");

	// Null vs Void vs Error distinction
	auto rNull = fnNull->callValue();
	expect(rNull.success && rNull.value.isNull(), "valid null succeeds with Null kind");
	auto rVoid = fnVoid->callValue();
	expect(rVoid.success && rVoid.value.isVoid(), "valid void succeeds with Void kind");
	auto rErr = fnDiv->callFastInt2(10, 0);
	expect(!rErr.success && rErr.errorCode == "AL_RUNTIME_DIVISION_BY_ZERO", "div0 fails with AL_RUNTIME_DIVISION_BY_ZERO");

	// String fast path
	auto rGreet = fnGreet->callValue({RuntimeValue::makeString("AutoLang")});
	expect(rGreet.success && rGreet.value.stringVal == "hi AutoLang", "string greet matches");

	// 2. Batch Execution Equivalence & Ordering
	std::vector<std::vector<RuntimeValue>> calcBatch = {
	    {RuntimeValue::makeFloat(100.0), RuntimeValue::makeInt(2)},
	    {RuntimeValue::makeFloat(200.0), RuntimeValue::makeInt(3)},
	    {RuntimeValue::makeFloat(300.0), RuntimeValue::makeInt(4)},
	};
	auto bRes = fnCalc->callBatch(calcBatch);
	expect(bRes.summary.success && bRes.summary.totalCount == 3 &&
	           bRes.summary.successCount == 3 && bRes.summary.failedCount == 0,
	       "batch calc summary ok");
	expect(bRes.results[0].value.floatVal == 200.0 &&
	           bRes.results[1].value.floatVal == 600.0 &&
	           bRes.results[2].value.floatVal == 1200.0,
	       "batch calc ordered values");

	// Empty batch
	auto bEmpty = fnCalc->callBatch({});
	expect(bEmpty.summary.success && bEmpty.summary.totalCount == 0, "empty batch ok");

	// 3. Batch Isolation (counter MUST be 1, 1, 1 — NOT 1, 2, 3)
	ProgramCompileOptions isoOpts;
	isoOpts.inputs = {{"delta", "Int", true, std::nullopt}};
	auto progIso = compiler.compileProgram(
	    "var counter = 0\ncounter = counter + delta\nprintln(counter)", isoOpts);
	BatchExecutionOptions isoBatchOpts;
	isoBatchOpts.captureOutput = true;
	auto bIso = progIso->runBatch({
	    {{"delta", RuntimeValue::makeInt(1)}},
	    {{"delta", RuntimeValue::makeInt(1)}},
	    {{"delta", RuntimeValue::makeInt(1)}},
	}, isoBatchOpts);
	expect(bIso.summary.success, "isolation batch ok");
	for (int i = 0; i < 3; ++i) {
		expect(bIso.results[i].output.find("1") != std::string::npos, "each item starts with fresh counter=0");
	}

	// 4. Error Policies: Stop on Error vs Continue on Error
	std::vector<std::vector<RuntimeValue>> divBatch = {
	    {RuntimeValue::makeInt(10), RuntimeValue::makeInt(2)},
	    {RuntimeValue::makeInt(10), RuntimeValue::makeInt(0)},
	    {RuntimeValue::makeInt(20), RuntimeValue::makeInt(4)},
	};
	BatchExecutionOptions stopOpts;
	stopOpts.continueOnError = false;
	auto bStop = fnDiv->callBatch(divBatch, stopOpts);
	expect(!bStop.summary.success && bStop.summary.successCount == 1 &&
	           bStop.summary.failedCount == 1 && bStop.summary.skippedCount == 1 &&
	           bStop.results[2].skipped,
	       "stop-on-error marks trailing item skipped");

	BatchExecutionOptions contOpts;
	contOpts.continueOnError = true;
	auto bCont = fnDiv->callBatch(divBatch, contOpts);
	expect(!bCont.summary.success && bCont.summary.successCount == 2 &&
	           bCont.summary.failedCount == 1 && bCont.summary.skippedCount == 0 &&
	           bCont.results[0].value.intVal == 5 && bCont.results[2].value.intVal == 5,
	       "continue-on-error runs remaining valid items");

	// 5. Fatal cancellation stops batch EVEN with continueOnError = true
	auto tok = CancellationToken::create();
	tok.cancel();
	BatchExecutionOptions cancelOpts;
	cancelOpts.continueOnError = true;
	cancelOpts.cancelToken = tok;
	auto bCancel = fnCalc->callBatch(calcBatch, cancelOpts);
	expect(!bCancel.summary.success && bCancel.summary.cancelled &&
	           bCancel.summary.cancelledCount == 3 && bCancel.summary.successCount == 0,
	       "cancelled token stops entire batch");

	// 6. Total opcode budget stops batch across items even with continueOnError = true
	BatchExecutionOptions opOpts;
	opOpts.continueOnError = true;
	opOpts.totalOpcodeBudget = 20; // each call uses ~14 opcodes, so 2nd item must stop
	auto bOp = fnCalc->callBatch(calcBatch, opOpts);
	expect(!bOp.summary.success &&
	           bOp.summary.terminationReason == TerminationReason::OpcodeLimitExceeded,
	       "total opcode budget enforced across batch items");

	// 7. Numeric Columnar Batch
	std::vector<double> prices = {100.0, 200.0, 300.0};
	std::vector<int32_t> qtys = {2, 3, 4};
	std::vector<NumericColumnInput> cols(2);
	cols[0].name = "price";
	cols[0].kind = NumericColumnKind::Float64;
	cols[0].f64Data = prices.data();
	cols[0].length = 3;
	cols[1].name = "quantity";
	cols[1].kind = NumericColumnKind::Int32;
	cols[1].i32Data = qtys.data();
	cols[1].length = 3;
	auto nRes = fnCalc->callBatchColumns(cols);
	expect(nRes.summary.success && nRes.f64Values[0] == 200.0 &&
	           nRes.f64Values[1] == 600.0 && nRes.f64Values[2] == 1200.0,
	       "numeric column batch values match");

	// 8. Validate-all-before-run rejects bad batch with zero executions
	ProgramCompileOptions valOpts;
	valOpts.inputs = {{"x", "Int", true, std::nullopt}};
	auto progVal = compiler.compileProgram("val y = x + 1", valOpts);
	BatchExecutionOptions preValOpts;
	preValOpts.validateAllBeforeRun = true;
	auto bPre = progVal->runBatch({
	    {{"x", RuntimeValue::makeInt(1)}},
	    {{"x", RuntimeValue::makeString("bad")}},
	}, preValOpts);
	expect(!bPre.summary.success && bPre.summary.completedCount == 0 &&
	           bPre.summary.errorCode == "AL_INPUT_TYPE_MISMATCH",
	       "validateAllBeforeRun rejects before side effects");

	// 9. Compilation reuse counters stay at 1 after batch
	auto counters = progCalc->getCounters();
	expect(counters.lexCount == 1 && counters.parseCount == 1 && counters.codegenCount == 1,
	       "zero re-lex/re-parse/re-codegen after fast and batch execution");

	// 10. Multi-program isolation interleaved
	auto progA = compiler.compileProgram("fun f(x: Int): Int { return x + 100 }");
	auto progB = compiler.compileProgram("fun f(x: Int): Int { return x * 10 }");
	auto fA = progA->getFunction("f");
	auto fB = progB->getFunction("f");
	expect(fA->callFastInt2(1, 0).success == false, "wrong arg count rejected on fast path");
	auto bA = progA->callBatch("f", {{RuntimeValue::makeInt(1)}, {RuntimeValue::makeInt(2)}});
	auto bB = progB->callBatch("f", {{RuntimeValue::makeInt(3)}, {RuntimeValue::makeInt(4)}});
	if (!bA.summary.success || bA.results.size() != 2 || bA.results[0].value.intVal != 101 || bA.results[1].value.intVal != 102) {
		std::cerr << "bA diag: ok=" << bA.summary.success << " err=" << bA.summary.errorCode << " msg=" << bA.summary.errorMessage
		          << " sz=" << bA.results.size();
		if (!bA.results.empty()) std::cerr << " r0=" << bA.results[0].value.intVal << " r0err=" << bA.results[0].errorCode << " " << bA.results[0].errorMessage;
		std::cerr << "\n";
	}
	if (!bB.summary.success || bB.results.size() != 2 || bB.results[0].value.intVal != 30 || bB.results[1].value.intVal != 40) {
		std::cerr << "bB diag: ok=" << bB.summary.success << " err=" << bB.summary.errorCode << " msg=" << bB.summary.errorMessage
		          << " sz=" << bB.results.size();
		if (!bB.results.empty()) std::cerr << " r0=" << bB.results[0].value.intVal << " r0err=" << bB.results[0].errorCode << " " << bB.results[0].errorMessage;
		std::cerr << "\n";
	}
	expect(bA.results[0].value.intVal == 101 && bA.results[1].value.intVal == 102, "progA isolated");
	expect(bB.results[0].value.intVal == 30 && bB.results[1].value.intVal == 40, "progB isolated");

	// 11. Disposed program / handle returns explicit error
	progCalc->dispose();
	auto dispRes = fnCalc->callFastFloat2(1.0, 2.0, true);
	expect(!dispRes.success && dispRes.errorCode == "AL_PROGRAM_DISPOSED", "disposed handle returns AL_PROGRAM_DISPOSED");

	std::cout << "ALL_FAST_AND_BATCH_EXECUTION_TESTS_PASSED\n";
	return 0;
}
