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
#include <numeric>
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
	// Warm-up
	for (int w = 0; w < std::min(batch, 5); ++w) fn();
	std::vector<double> samples;
	samples.reserve(rounds);
	for (int r = 0; r < rounds; ++r) {
		auto t0 = Clock::now();
		for (int i = 0; i < batch; ++i) fn();
		auto t1 = Clock::now();
		double ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / static_cast<double>(batch);
		samples.push_back(ms);
	}
	return computeStat(std::move(samples));
}

template <typename Fn>
static double measureTotalMs(int runs, Fn &&fn) {
	auto t0 = Clock::now();
	for (int i = 0; i < runs; ++i) fn();
	auto t1 = Clock::now();
	return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

static void printStatJson(std::ostream &os, const std::string &key, const Stat &s, bool comma) {
	os << "    \"" << key << "\": {"
	   << "\"medianMs\": " << std::fixed << std::setprecision(5) << s.medianMs
	   << ", \"p95Ms\": " << s.p95Ms
	   << ", \"minMs\": " << s.minMs
	   << ", \"maxMs\": " << s.maxMs << "}" << (comma ? "," : "") << "\n";
}

int main(int argc, char **argv) {
	using namespace Autolang;
	std::string outPath = (argc > 1) ? argv[1] : "benchmarks/results/program-after.json";

	const std::string tinyExpr = "val x = 1 + 2 * 3";
	const std::string formulaSrc = R"(
		fun calculate(price: Float, quantity: Int): Float {
			return price * quantity.toFloat()
		}
	)";
	const std::string ruleSrc = R"(
		fun approve(amount: Float, level: Int): Bool {
			return amount < 10000.0 || level >= 5
		}
	)";
	const std::string runInputSrc = R"(
		val total = price * quantity.toFloat()
	)";
	const std::string collSrc = R"(
		fun sumArr(xs: Array<Int>): Int {
			var s = 0
			for (x in xs) { s = s + x }
			return s
		}
	)";

	ACompiler compiler;
	compiler.setOnError([](std::string_view) {});

	// Warm baseline
	compiler.compileAndRun("warm.atl", tinyExpr.c_str());

	auto sCompileTiny = measureBatch(25, 200, [&]() {
		compiler.compile("t.atl", tinyExpr.c_str());
	});
	auto sCompileAndRunTiny = measureBatch(25, 100, [&]() {
		compiler.compileAndRun("t.atl", tinyExpr.c_str());
	});

	auto sCompileProgram = measureBatch(25, 100, [&]() {
		auto p = compiler.compileProgram(formulaSrc);
		if (p) p->dispose();
	});

	auto progTiny = compiler.compileProgram(tinyExpr);
	auto sRunTiny = measureBatch(25, 500, [&]() {
		progTiny->run();
	});

	ProgramCompileOptions inOpts;
	inOpts.inputs = {
	    {"price", "Float", true, std::nullopt},
	    {"quantity", "Int", true, std::nullopt},
	};
	auto progPrim = compiler.compileProgram(runInputSrc, inOpts);
	std::map<std::string, RuntimeValue> primInputs = {
	    {"price", RuntimeValue::makeFloat(150.0)},
	    {"quantity", RuntimeValue::makeInt(3)},
	};
	auto sRunPrimInputs = measureBatch(25, 500, [&]() {
		progPrim->run(primInputs);
	});

	auto progFormula = compiler.compileProgram(formulaSrc);
	std::vector<RuntimeValue> calcArgs = {RuntimeValue::makeFloat(150.0), RuntimeValue::makeInt(3)};
	auto sCallFormula = measureBatch(25, 500, [&]() {
		auto r = progFormula->call("calculate", calcArgs);
		(void)r;
	});

	auto fnCalc = progFormula->getFunction("calculate");
	auto sFnHandle = measureBatch(25, 500, [&]() {
		auto r = fnCalc->call(calcArgs);
		(void)r;
	});

	auto progColl = compiler.compileProgram(collSrc);
	std::vector<RuntimeValue> arrElems;
	for (int i = 0; i < 16; ++i) arrElems.push_back(RuntimeValue::makeInt(i + 1));
	std::vector<RuntimeValue> collArgs = {RuntimeValue::makeArray(std::move(arrElems))};
	auto sCallColl = measureBatch(25, 200, [&]() {
		auto r = progColl->call("sumArr", collArgs);
		(void)r;
	});

	// Native metadata binding & dry run (with host native function + capability + mock)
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
	dryCompiler.allowCapability("bench.read");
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

	// Warm dry run once to populate NativeBindingIndex
	auto drWarm = progDry->dryRun({}, drOpts);
	bool drOk = drWarm.success && drWarm.value.intVal == 7;
	auto sDryRunProgram = measureBatch(25, 200, [&]() {
		auto r = progDry->dryRun({}, drOpts);
		(void)r;
	});

	std::map<std::string, NativeMockEntry> mockMap = {{"fetchItem", mock}};
	auto sBindMetaWarm = measureBatch(25, 1000, [&]() {
		dryCompiler.bindNativeMetadataAndMocks(&mockMap);
	});

	// Run matrix: 1 / 10 / 100 / 1000 / 10000
	auto matrixCompileAndRun = [&](int n) {
		return measureTotalMs(n, [&]() {
			compiler.compileAndRun("m.atl", formulaSrc.c_str());
		});
	};
	auto matrixCompileAndRunProg = [&](int n) {
		return measureTotalMs(n, [&]() {
			auto r = progFormula->run();
			(void)r;
		});
	};
	auto matrixCall = [&](int n) {
		return measureTotalMs(n, [&]() {
			auto r = progFormula->call("calculate", calcArgs);
			(void)r;
		});
	};
	auto matrixHandle = [&](int n) {
		return measureTotalMs(n, [&]() {
			auto r = fnCalc->call(calcArgs);
			(void)r;
		});
	};

	// Memory measurement: 1 compiler + 100 programs
	size_t memBefore100 = getPrivateBytes();
	size_t snapshotTotalBytes = 0;
	std::vector<std::shared_ptr<ProgramHandle>> progs;
	progs.reserve(100);
	for (int i = 0; i < 100; ++i) {
		std::string src = "fun fn" + std::to_string(i) + "(x: Int): Int { return x + " + std::to_string(i) + " }";
		auto p = compiler.compileProgram(src);
		if (p) {
			snapshotTotalBytes += p->snapshot.estimatedBytes();
			progs.push_back(std::move(p));
		}
	}
	size_t memAfter100 = getPrivateBytes();
	double avgProgramDeltaBytes = progs.empty() ? 0.0 : (double(memAfter100 - memBefore100) / double(progs.size()));
	double avgSnapshotBytes = progs.empty() ? 0.0 : (double(snapshotTotalBytes) / double(progs.size()));
	progs.clear();

	// Output JSON
	std::ofstream out(outPath);
	out << "{\n";
	out << "  \"correctness\": {\n";
	out << "    \"dryRunOk\": " << (drOk ? "true" : "false") << ",\n";
	out << "    \"lexCountAfterBench\": " << progFormula->getCounters().lexCount << ",\n";
	out << "    \"parseCountAfterBench\": " << progFormula->getCounters().parseCount << ",\n";
	out << "    \"codegenCountAfterBench\": " << progFormula->getCounters().codegenCount << ",\n";
	out << "    \"nativeBindingRebuilds\": " << dryCompiler.getNativeBindingIndexRebuildCount() << ",\n";
	out << "    \"nativeBindingFastHits\": " << dryCompiler.getNativeBindingFastHitCount() << "\n";
	out << "  },\n";
	out << "  \"memory\": {\n";
	out << "    \"programsCount\": 100,\n";
	out << "    \"avgPrivateDeltaBytes\": " << std::fixed << std::setprecision(1) << avgProgramDeltaBytes << ",\n";
	out << "    \"avgSnapshotEstimatedBytes\": " << avgSnapshotBytes << "\n";
	out << "  },\n";
	out << "  \"timings\": {\n";
	printStatJson(out, "compileTiny", sCompileTiny, true);
	printStatJson(out, "compileAndRunTiny", sCompileAndRunTiny, true);
	printStatJson(out, "compileProgramFormula", sCompileProgram, true);
	printStatJson(out, "programRunTiny", sRunTiny, true);
	printStatJson(out, "programRunPrimInputs", sRunPrimInputs, true);
	printStatJson(out, "programCallFormula", sCallFormula, true);
	printStatJson(out, "functionHandleCallFormula", sFnHandle, true);
	printStatJson(out, "programCallCollection", sCallColl, true);
	printStatJson(out, "programDryRun", sDryRunProgram, true);
	printStatJson(out, "bindNativeMetadataWarm", sBindMetaWarm, false);
	out << "  },\n";
	out << "  \"matrixTotalMs\": {\n";
	for (int runs : {1, 10, 100, 1000, 10000}) {
		bool last = (runs == 10000);
		out << "    \"" << runs << "\": {"
		    << "\"compileAndRun\": " << std::fixed << std::setprecision(4) << matrixCompileAndRun(runs)
		    << ", \"compileProgramRun\": " << matrixCompileAndRunProg(runs)
		    << ", \"programCall\": " << matrixCall(runs)
		    << ", \"functionHandle\": " << matrixHandle(runs)
		    << "}" << (last ? "" : ",") << "\n";
	}
	out << "  }\n";
	out << "}\n";
	out.close();

	std::cout << "Benchmark written to " << outPath << "\n";
	std::cout << "  compileTiny median:         " << sCompileTiny.medianMs << " ms\n";
	std::cout << "  programRunTiny median:      " << sRunTiny.medianMs << " ms\n";
	std::cout << "  programRunPrimInputs med:   " << sRunPrimInputs.medianMs << " ms\n";
	std::cout << "  programCallFormula median:  " << sCallFormula.medianMs << " ms\n";
	std::cout << "  functionHandle median:      " << sFnHandle.medianMs << " ms\n";
	std::cout << "  programDryRun median:       " << sDryRunProgram.medianMs << " ms\n";
	std::cout << "  bindNativeMetadataWarm med: " << sBindMetaWarm.medianMs << " ms\n";
	std::cout << "  avgSnapshotEstimatedBytes:  " << avgSnapshotBytes << " B\n";
	return 0;
}
