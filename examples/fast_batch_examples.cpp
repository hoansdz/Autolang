#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#include "Autolang.hpp"
#include "frontend/ProgramHandle.hpp"
#include <iostream>
#include <vector>

int main() {
	using namespace Autolang;
	ACompiler compiler;

	// 1. Formula Engine (Fast Scalar)
	auto formulaProg = compiler.compileProgram(
	    "fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }");
	auto fnCalc = formulaProg->getFunction("calculate");
	auto single = fnCalc->callFastFloat2(199.5, 3.0, true);
	std::cout << "Formula single: " << single.value.floatVal << "\n";

	// 2. Discount Engine (Batch 10,000 items via numeric columns)
	const size_t N = 10000;
	std::vector<double> prices(N);
	std::vector<int32_t> qtys(N);
	for (size_t i = 0; i < N; ++i) {
		prices[i] = 10.0 + double(i % 100);
		qtys[i] = int32_t((i % 5) + 1);
	}
	std::vector<NumericColumnInput> cols(2);
	cols[0].name = "price"; cols[0].kind = NumericColumnKind::Float64; cols[0].f64Data = prices.data(); cols[0].length = N;
	cols[1].name = "quantity"; cols[1].kind = NumericColumnKind::Int32; cols[1].i32Data = qtys.data(); cols[1].length = N;
	auto numBatch = fnCalc->callBatchColumns(cols);
	std::cout << "Numeric batch 10k success=" << numBatch.summary.success
	          << " timeMs=" << numBatch.summary.totalExecutionTimeMs
	          << " sample[0]=" << numBatch.f64Values[0] << "\n";

	// 3. Business Rule Engine with mixed valid/invalid batch
	auto ruleProg = compiler.compileProgram(
	    "fun divCheck(a: Int, b: Int): Int { return a / b }");
	auto fnDiv = ruleProg->getFunction("divCheck");
	BatchExecutionOptions opts;
	opts.continueOnError = true;
	auto errBatch = fnDiv->callBatch({
	    {RuntimeValue::makeInt(100), RuntimeValue::makeInt(4)},
	    {RuntimeValue::makeInt(100), RuntimeValue::makeInt(0)},
	    {RuntimeValue::makeInt(90), RuntimeValue::makeInt(3)},
	}, opts);
	std::cout << "Error handling batch: ok=" << errBatch.summary.successCount
	          << " failed=" << errBatch.summary.failedCount << "\n";
	return 0;
}
