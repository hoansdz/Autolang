#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#include "Autolang.hpp"
#include "frontend/ProgramHandle.hpp"
#include "shared/RuntimeValue.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
static size_t getPrivateBytes() {
	PROCESS_MEMORY_COUNTERS info;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info))) {
		return info.PagefileUsage;
	}
	return 0;
}
#else
static size_t getPrivateBytes() { return 0; }
#endif

using Clock = std::chrono::steady_clock;

struct Stat {
	double medianMs = 0.0;
	double p95Ms = 0.0;
	double minMs = 0.0;
	double maxMs = 0.0;
};

static Stat computeStat(std::vector<double> samples) {
	if (samples.empty()) return {};
	std::sort(samples.begin(), samples.end());
	Stat s;
	s.minMs = samples.front();
	s.maxMs = samples.back();
	size_t n = samples.size();
	s.medianMs = (n % 2 == 0) ? 0.5 * (samples[n / 2 - 1] + samples[n / 2]) : samples[n / 2];
	size_t p95Idx = static_cast<size_t>(std::ceil(0.95 * static_cast<double>(n))) - 1;
	if (p95Idx >= n) p95Idx = n - 1;
	s.p95Ms = samples[p95Idx];
	return s;
}

template <typename Fn>
static Stat measureBatch(int rounds, int batch, Fn &&fn) {
	for (int w = 0; w < std::min(batch, 10); ++w) fn();
	std::vector<double> samples;
	samples.reserve(rounds);
	for (int r = 0; r < rounds; ++r) {
		auto t0 = Clock::now();
		for (int i = 0; i < batch; ++i) fn();
		auto t1 = Clock::now();
		samples.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count() / double(batch));
	}
	return computeStat(std::move(samples));
}

template <typename Fn>
static double totalMs(Fn &&fn) {
	auto t0 = Clock::now();
	fn();
	return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

static void printStat(std::ostream &os, const std::string &name, const Stat &s, bool comma = true) {
	os << "    \"" << name << "\": {\"medianMs\": " << std::fixed << std::setprecision(6)
	   << s.medianMs << ", \"p95Ms\": " << s.p95Ms
	   << ", \"minMs\": " << s.minMs << ", \"maxMs\": " << s.maxMs << "}"
	   << (comma ? "," : "") << "\n";
}

int main(int argc, char **argv) {
	using namespace Autolang;
	std::string outPath = (argc > 1) ? argv[1] : "benchmarks/results/fast-execution-after-native.json";

	const std::string tinyExpr = "val x = 1 + 2 * 3";
	const std::string formulaSrc = R"(
		fun calculate(price: Float, quantity: Int): Float {
			return price * quantity.toFloat()
		}
	)";
	const std::string addSrc = R"(
		fun add(a: Int, b: Int): Int {
			return a + b
		}
	)";
	const std::string runInputSrc = R"(
		val total = price * quantity.toFloat()
	)";
	const std::string runEntrySrc = R"(
		fun total(): Float { return price * quantity.toFloat() }
	)";

	ACompiler compiler;
	compiler.setOnError([](std::string_view) {});
	compiler.compileAndRun("warm.atl", tinyExpr.c_str());

	auto progTiny = compiler.compileProgram(tinyExpr);
	auto progFormula = compiler.compileProgram(formulaSrc);
	auto fnCalc = progFormula->getFunction("calculate");
	auto progAdd = compiler.compileProgram(addSrc);
	auto fnAdd = progAdd->getFunction("add");

	ProgramCompileOptions inOpts;
	inOpts.inputs = {
	    {"price", "Float", true, std::nullopt},
	    {"quantity", "Int", true, std::nullopt},
	};
	inOpts.entryPoint = "total";
	auto progRun = compiler.compileProgram(runEntrySrc, inOpts);

	std::vector<RuntimeValue> calcArgs = {RuntimeValue::makeFloat(150.0), RuntimeValue::makeInt(3)};
	std::vector<RuntimeValue> addArgs = {RuntimeValue::makeInt(10), RuntimeValue::makeInt(20)};
	std::map<std::string, RuntimeValue> runInputs = {
	    {"price", RuntimeValue::makeFloat(150.0)},
	    {"quantity", RuntimeValue::makeInt(3)},
	};

	// Verify correctness checksums
	auto vCheck = fnCalc->callFastFloat2(150.0, 3.0, true);
	if (!vCheck.success || vCheck.value.floatVal != 450.0) {
		std::cerr << "FAIL: callFastFloat2 returned unexpected value\n";
		return 1;
	}
	auto vAdd = fnAdd->callFastInt2(10, 20);
	if (!vAdd.success || vAdd.value.intVal != 30) {
		std::cerr << "FAIL: callFastInt2 returned unexpected value\n";
		return 1;
	}

	auto sCompileTiny = measureBatch(30, 200, [&]() { compiler.compile("t.atl", tinyExpr.c_str()); });
	auto sRunTiny = measureBatch(30, 500, [&]() { auto r = progTiny->run(); (void)r; });
	auto sRunTinyVal = measureBatch(30, 500, [&]() { auto r = progTiny->runValue(); (void)r; });
	auto sRunInputs = measureBatch(30, 500, [&]() { auto r = progRun->run(runInputs); (void)r; });
	auto sRunInputsVal = measureBatch(30, 500, [&]() { auto r = progRun->runValue(runInputs); (void)r; });
	auto sCallFull = measureBatch(30, 500, [&]() { auto r = progFormula->call("calculate", calcArgs); (void)r; });
	auto sCallVal = measureBatch(30, 500, [&]() { auto r = progFormula->callValue("calculate", calcArgs); (void)r; });
	auto sHandleFull = measureBatch(30, 500, [&]() { auto r = fnCalc->call(calcArgs); (void)r; });
	auto sHandleVal = measureBatch(30, 500, [&]() { auto r = fnCalc->callValue(calcArgs); (void)r; });
	auto sHandleFastF = measureBatch(30, 500, [&]() { auto r = fnCalc->callFastFloat2(150.0, 3.0, true); (void)r; });
	auto sHandleFastI = measureBatch(30, 500, [&]() { auto r = fnAdd->callFastInt2(10, 20); (void)r; });

	// Dry run benchmark
	ACompiler dryCompiler;
	dryCompiler.setOnError([](std::string_view) {});
	ANativeMap natives;
	natives["fetch_item"] = ANativeFunctionData(ANativeLambdaFunction(
	    [](NativeFuncInData) -> AObject * { return notifier.createInt(42); }));
	dryCompiler.registerBuiltInLibrary(
	    "host/bench",
	    "@native(\"fetch_item\")\nfun fetchItem(): Int",
	    LibraryConfig(true, true, true),
	    natives);
	NativeFunctionMetadata meta;
	meta.capabilities = {"bench.read"};
	meta.hasCapabilitiesDeclared = true;
	meta.effects = {SideEffect::ExternalCall};
	meta.hasEffectsDeclared = true;
	dryCompiler.registerNativeMetadata("fetchItem", meta);
	dryCompiler.setCapabilityPolicy(CapabilityPolicy{true, true, {"bench.read"}});
	ProgramCompileOptions drCompOpts;
	drCompOpts.entryPoint = "work";
	auto progDry = dryCompiler.compileProgram("fun work(): Int { return fetchItem() }", drCompOpts);
	NativeMockEntry mock;
	mock.kind = MockKind::JsonValue;
	mock.jsonValue = "7";
	ProgramDryRunOptions drOpts;
	drOpts.strict = true;
	drOpts.includeTrace = false;
	drOpts.mocks["fetchItem"] = mock;
	auto sDryRun = measureBatch(30, 200, [&]() { auto r = progDry->dryRun({}, drOpts); (void)r; });

	// Batch & numeric columns matrix: 1, 10, 100, 1000, 10000
	std::ofstream out(outPath);
	out << "{\n  \"timings\": {\n";
	printStat(out, "compileTiny", sCompileTiny);
	printStat(out, "programRunTiny", sRunTiny);
	printStat(out, "programRunTinyValue", sRunTinyVal);
	printStat(out, "programRunInputs", sRunInputs);
	printStat(out, "programRunInputsValue", sRunInputsVal);
	printStat(out, "programCallFormula", sCallFull);
	printStat(out, "programCallFormulaValue", sCallVal);
	printStat(out, "functionHandleCallFormula", sHandleFull);
	printStat(out, "functionHandleCallFormulaValue", sHandleVal);
	printStat(out, "functionHandleFastFloat2", sHandleFastF);
	printStat(out, "functionHandleFastInt2", sHandleFastI);
	printStat(out, "programDryRun", sDryRun, false);
	out << "  },\n  \"batchMatrixMs\": {\n";

	size_t memBeforeBatch = getPrivateBytes();
	double checksumTotal = 0.0;
	const std::vector<size_t> sizes = {1, 10, 100, 1000, 10000};
	for (size_t si = 0; si < sizes.size(); ++si) {
		size_t N = sizes[si];
		std::vector<std::vector<RuntimeValue>> argsBatch(N);
		std::vector<std::map<std::string, RuntimeValue>> inputsBatch(N);
		std::vector<double> prices(N);
		std::vector<int32_t> qtys(N);
		double expectedSum = 0.0;
		for (size_t i = 0; i < N; ++i) {
			double p = double((i % 100) + 1) * 1.5;
			int32_t q = int32_t((i % 10) + 1);
			prices[i] = p;
			qtys[i] = q;
			expectedSum += p * double(q);
			argsBatch[i] = {RuntimeValue::makeFloat(p), RuntimeValue::makeInt(q)};
			inputsBatch[i] = {{"price", RuntimeValue::makeFloat(p)}, {"quantity", RuntimeValue::makeInt(q)}};
		}
		BatchExecutionOptions bOpts;
		bOpts.continueOnError = false;
		bOpts.resultMode = ExecutionResultMode::ValueOnly;

		double tCompileAndRun = (N <= 1000) ? totalMs([&]() {
			for (size_t i = 0; i < N; ++i) compiler.compileAndRun("m.atl", formulaSrc.c_str());
		}) : -1.0;
		double tRunFull = totalMs([&]() {
			for (size_t i = 0; i < N; ++i) { auto r = progRun->run(inputsBatch[i]); (void)r; }
		});
		double tRunVal = totalMs([&]() {
			for (size_t i = 0; i < N; ++i) { auto r = progRun->runValue(inputsBatch[i]); (void)r; }
		});
		double tHandleFull = totalMs([&]() {
			for (size_t i = 0; i < N; ++i) { auto r = fnCalc->call(argsBatch[i]); (void)r; }
		});
		double tHandleVal = totalMs([&]() {
			for (size_t i = 0; i < N; ++i) { auto r = fnCalc->callValue(argsBatch[i]); (void)r; }
		});
		double tHandleFast = totalMs([&]() {
			for (size_t i = 0; i < N; ++i) { auto r = fnCalc->callFastFloat2(prices[i], double(qtys[i]), true); (void)r; }
		});

		BatchExecutionResult bRunRes;
		double tRunBatch = totalMs([&]() {
			bRunRes = progRun->runBatch(inputsBatch, bOpts);
		});
		BatchExecutionResult bCallRes;
		double tCallBatch = totalMs([&]() {
			bCallRes = fnCalc->callBatch(argsBatch, bOpts);
		});

		std::vector<NumericColumnInput> cols(2);
		cols[0].name = "price";
		cols[0].kind = NumericColumnKind::Float64;
		cols[0].f64Data = prices.data();
		cols[0].length = N;
		cols[1].name = "quantity";
		cols[1].kind = NumericColumnKind::Int32;
		cols[1].i32Data = qtys.data();
		cols[1].length = N;
		NumericBatchResult numRes;
		double tNumBatch = totalMs([&]() {
			numRes = fnCalc->callBatchColumns(cols, bOpts);
		});

		double actualSum = 0.0;
		for (double v : numRes.f64Values) actualSum += v;
		checksumTotal += actualSum;
		if (!bRunRes.summary.success || !bCallRes.summary.success || !numRes.summary.success ||
		    std::abs(actualSum - expectedSum) > 1e-6) {
			std::cerr << "FAIL checksum/success at N=" << N << " got=" << actualSum << " exp=" << expectedSum << "\n";
			return 1;
		}

		out << "    \"" << N << "\": {"
		    << "\"compileAndRun\": " << std::fixed << std::setprecision(4) << tCompileAndRun
		    << ", \"runFull\": " << tRunFull
		    << ", \"runValue\": " << tRunVal
		    << ", \"handleFull\": " << tHandleFull
		    << ", \"handleValue\": " << tHandleVal
		    << ", \"handleFastFloat2\": " << tHandleFast
		    << ", \"runBatch\": " << tRunBatch
		    << ", \"callBatch\": " << tCallBatch
		    << ", \"numericBatch\": " << tNumBatch
		    << "}" << (si + 1 < sizes.size() ? "," : "") << "\n";
	}
	size_t memAfterBatch = getPrivateBytes();
	out << "  },\n  \"memory\": {\n";
	out << "    \"privateBeforeBatchBytes\": " << memBeforeBatch << ",\n";
	out << "    \"privateAfterBatchBytes\": " << memAfterBatch << ",\n";
	out << "    \"checksum\": " << std::fixed << std::setprecision(2) << checksumTotal << "\n";
	out << "  },\n  \"reuseCounters\": {\n";
	auto c = progFormula->getCounters();
	out << "    \"lexCount\": " << c.lexCount << ",\n";
	out << "    \"parseCount\": " << c.parseCount << ",\n";
	out << "    \"codegenCount\": " << c.codegenCount << ",\n";
	out << "    \"batchExecutionCount\": " << c.batchExecutionCount << ",\n";
	out << "    \"batchItemCount\": " << c.batchItemCount << "\n";
	out << "  }\n}\n";
	out.close();

	std::cout << "Native fast execution benchmark written to " << outPath << "\n";
	std::cout << "  compileTiny median:       " << sCompileTiny.medianMs << " ms\n";
	std::cout << "  programRunTiny median:    " << sRunTiny.medianMs << " ms (value: " << sRunTinyVal.medianMs << " ms)\n";
	std::cout << "  programCallFormula med:   " << sCallFull.medianMs << " ms (value: " << sCallVal.medianMs << " ms)\n";
	std::cout << "  functionHandle median:    " << sHandleFull.medianMs << " ms (value: " << sHandleVal.medianMs << " ms, fastFloat2: " << sHandleFastF.medianMs << " ms, fastInt2: " << sHandleFastI.medianMs << " ms)\n";
	std::cout << "  programDryRun median:     " << sDryRun.medianMs << " ms\n";
	return 0;
}
