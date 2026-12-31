#include "test_support.hpp"

namespace AutolangTests {

void runRegressionTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		bool ok = true;

		// 1. P8 Minimal case: when branch with less-than condition
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val a = 1
val t = 50
val r = when {
    a < t -> "LT"
    else -> "GE"
}
assert(r == "LT", "when branch a < t")
)###";
			bool res = comp.compileAndRun("test_p8_minimal.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling minimal when case: " << comp.getLastError() << "\n";
			}
		}

		// 2. P8 when branch with nullable and logical OR, plus C14 benchmark scenario
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
fun getProfileId(name: String): Int? {
    if (name == "Alice") return 123
    return null
}
fun getProfileScore(id: Int): Int? {
    if (id == 123) return 40
    return null
}

val stepIdResult = getProfileId("Alice")
val stepScoreResult = if (stepIdResult != null) getProfileScore(stepIdResult) else null
val thresholdScore = 50
val finalResult = when {
    stepIdResult == null -> "NO_PROFILE"
    stepScoreResult == null || stepScoreResult < thresholdScore -> "FAIL"
    else -> "PASS"
}
assert(finalResult == "FAIL", "C14 finalResult == FAIL")
)###";
			bool res = comp.compileAndRun("test_p8_c14.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling C14 case: " << comp.getLastError() << "\n";
			}
		}

		// 3. P8 if (a < t), a < t && t > a, and println(a < t)
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val a = 1
val t = 50
val rIf = if (a < t) "YES" else "NO"
assert(rIf == "YES", "if a < t")

val rLogic = a < t && t > a
assert(rLogic == true, "a < t && t > a")

fun helperCheck(v: Bool): Bool = v
assert(helperCheck(a < t) == true, "call with a < t")
)###";
			bool res = comp.compileAndRun("test_p8_casual.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling casual cases: " << comp.getLastError() << "\n";
			}
		}

		// 4. P8 Existing generic constructs must remain fully functional
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
typealias IntList = Array<Int>
class Box<T, R>(val item: T, val tag: R)
class NumBox<T extends Box<Int, String>, R>(val box: T, val extra: R)

fun <T> idGeneric(x: T): T = x

val arr = Array<Int>()
arr.push(42)
assert(arr[0] == 42, "Array<Int>()")

val map = Map<String, Array<Int>>()
map["key"] = arr
assert(map["key"] != null && map["key"]![0] == 42, "Map<String, Array<Int>>()")

val s = Set<String>()
s.add("autolang")
assert(s.has("autolang"), "Set<String>()")

val b = Box<Int, String>(10, "tag")
assert(b.item == 10 && b.tag == "tag", "Box<T, R>")

val nb = NumBox<Box<Int, String>, Bool>(b, true)
assert(nb.box.item == 10 && nb.extra == true, "NumBox with extends")

val genericCallRes = idGeneric<Int>(99)
assert(genericCallRes == 99, "idGeneric<Int>")

val idAliased: IntList = [1, 2, 3]
assert(idAliased.size() == 3, "typealias IntList")
)###";
			bool res = comp.compileAndRun("test_p8_generics.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P8: Failed compiling generics case: " << comp.getLastError() << "\n";
			}
		}

		// 5. P8 Syntax error robustness: must return false with error message, no crash
		{
			const std::vector<std::string> syntaxErrorCodes = {
				"val x = Array<Int>",                    // Standalone generic type without constructor
				"val y = when {\n    a < < -> 1\n}",      // Malformed operator inside when condition
				"val z = if (a < ) 1 else 2",             // Incomplete comparison in if condition
				"val bad = 10 < < 20",                    // Consecutive less-than operators
			};

			for (const auto &badCode : syntaxErrorCodes) {
				Autolang::ACompiler comp;
				comp.setOnError([](std::string_view) {});
				bool res = comp.compileAndRun("test_syntax_error.al", badCode.c_str());
				if (res != false) {
					ok = false;
					std::cerr << "P8: Expected compileAndRun to return false for syntax error: " << badCode << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP8LessThanAmbiguityAndNoCrash\n";
		} else {
			std::cerr << "Failed testP8LessThanAmbiguityAndNoCrash\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		// 1. P9 Minimal case: if condition with safe call and elvis in parentheses
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val r = "ab"
var m: String? = null
if (r.length > (m?.length ?: 0)) {
    m = r
}
assert(m == "ab", "P9 minimal if with parentheses")
)###";
			bool res = comp.compileAndRun("test_p9_minimal.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running minimal case with parens\n";
			}
		}

		// 2. P9 Minimal case: without parentheses
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val r = "ab"
var m: String? = null
if (r.length > m?.length ?: 0) {
    m = r
}
assert(m == "ab", "P9 minimal if without parentheses")
)###";
			bool res = comp.compileAndRun("test_p9_minimal_no_paren.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running minimal case without parens\n";
			}
		}

		// 3. P9 Loop over street names to find longest
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
val streets = ["Le Loi", "Hai Ba Trung", "Ba Dinh"]
var longest: String? = null
for (s in streets) {
    if (longest == null || s.length > (longest?.length ?: 0)) {
        longest = s
    }
}
assert(longest == "Hai Ba Trung", "P9 longest street name")
)###";
			bool res = comp.compileAndRun("test_p9_street_loop.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running street loop\n";
			}
		}

		// 4. P9 while loop with safe call
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
var x: String? = "a"
var count = 0
while ((x?.length ?: 0) < 3) {
    x = x + "a"
    count = count + 1
}
assert(count == 2 && x == "aaa", "P9 while with safe call")
)###";
			bool res = comp.compileAndRun("test_p9_while_safe.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running while with safe call\n";
			}
		}

		// 5. P9 when condition with safe call
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
var s: String? = "hello"
val res = when {
    (s?.length ?: 0) > 3 -> "LONG"
    else -> "SHORT"
}
assert(res == "LONG", "P9 when with safe call")
)###";
			bool res = comp.compileAndRun("test_p9_when_safe.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running when with safe call\n";
			}
		}

		// 6. P9 Safe call chaining, ?.let, and elvis return
		{
			Autolang::ACompiler comp;
			const char *code = R"###(
class Item(val score: Int?)
class Wrapper(val item: Item?)

val w: Wrapper? = Wrapper(Item(10))
val score = w?.item?.score ?: 0
assert(score == 10, "P9 safe call chain")

val letRes = w?.item?.let { it.score ?: 0 } ?: -1
assert(letRes == 10, "P9 safe call let")

fun testElvisReturn(arg: String?): Int {
    val len = arg?.length ?: return -1
    return len
}
assert(testElvisReturn(null) == -1, "P9 elvis return on null")
assert(testElvisReturn("test") == 4, "P9 elvis return with value")
)###";
			bool res = comp.compileAndRun("test_p9_chain_and_elvis.al", code);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Failed compiling/running chain and elvis\n";
			}
		}

		// 7. P9 VM crash does not corrupt compiler (recovery test on same compiler instance)
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			// First run: crash via runtime division by zero
			const char *crashCode = R"###(
var zero = 0
val x = 100 / zero
)###";
			bool crashRes = false;
			{
				AutolangTests::ScopedCerrSilence silence;
				crashRes = comp.compileAndRun("test_crash.al", crashCode);
			}
			if (crashRes != false || !comp.hasException()) {
				ok = false;
				std::cerr << "P9: Expected crash run to fail with hasException == true\n";
			}

			// Second run on the EXACT same compiler instance
			const char *okCode = R"###(
val res = 1 + 2
assert(res == 3, "1 + 2 == 3")
)###";
			bool okRes = comp.compileAndRun("test_ok.al", okCode);
			if (!okRes || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P9: Recovery run failed on reused compiler instance\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP9SafeCallInConditionAndVMRecovery\n";
		} else {
			std::cerr << "Failed testP9SafeCallInConditionAndVMRecovery\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// 1. Untyped/typed lambda return in void/untyped function must fail compilation without crash
		const char *p10ErrCodes[] = {
			"fun f(x: Int) {\n    return {| y | x + y }\n}\n",
			"fun f(x: Int) {\n    return { y: Int -> x + y }\n}\n",
			"fun f() {\n    return { 42 }\n}\n",
			"class C {\n    fun f(x: Int) {\n        return {| y | x + y }\n    }\n}\n"
		};
		for (size_t i = 0; i < sizeof(p10ErrCodes) / sizeof(p10ErrCodes[0]); ++i) {
			comp.refresh();
			bool res = comp.compile("test_p10_bug1.al", p10ErrCodes[i]);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P10: Expected compile error on lambda return in void function index " << i << "\n";
			}
		}

		// Valid closure call
		{
			comp.refresh();
			const char *codeValid = R"###(
fun f(x: Int): (Int) -> Int {
    return {| y | x + y }
}
val g = f(10)
assert(g(20) == 30, "P10 top-level closure call")

class Cls {
    fun f(x: Int): (Int) -> Int {
        return {| y | x + y }
    }
}
val obj = Cls()
val h = obj.f(100)
assert(h(50) == 150, "P10 class method closure call")
)###";
			bool res = comp.compileAndRun("test_p10_bug1_call.al", codeValid);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed valid closure call\n";
			}
		}

		// 2. If/when branch expressions with map
		{
			comp.refresh();
			const char *codeIf = R"###(
val y = if (true) {
    listOf(1).map { a -> a }
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 if branch map lambda")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_if.al", codeIf);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed if expression ending with map\n";
			}
		}

		{
			comp.refresh();
			const char *codeWhen = R"###(
val x = 1
val y = when (x) {
    1 -> { listOf(1).map { a -> a } }
    else -> listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 when branch map lambda")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_when.al", codeWhen);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed when expression ending with map\n";
			}
		}

		{
			comp.refresh();
			const char *codeVar = R"###(
val z = listOf(1)
val y = if (true) {
    z.map { a -> a }
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 var z map in if")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_var.al", codeVar);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed var z map in if\n";
			}
		}

		{
			comp.refresh();
			const char *codeBefore = R"###(
val y = if (true) {
    val q = listOf(1).map { a -> a }
    q
} else {
    listOf(2)
}
assert(y.size == 1 && y[0] == 1, "P10 statement before last expression")
)###";
			bool res = comp.compileAndRun("test_p10_bug2_before.al", codeBefore);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P10: Failed statement before last expression\n";
			}
		}

		{
			comp.refresh();
			const char *codeNoVal = R"###(
val y = if (true) {
    println(1)
} else {
    2
}
)###";
			bool res = comp.compile("test_p10_bug2_noval.al", codeNoVal);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P10: Expected rejection on if-branch truly without return value\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP10LambdaReturnAndIfBranchExpressions\n";
		} else {
			std::cerr << "Failed testP10LambdaReturnAndIfBranchExpressions\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		{
			comp.refresh();
			const char *code1 = "fun g(): Int {\n    return 1\n}\nfun <T> k(x: T) {\n    println(1)\n}\nk(g)\n";
			bool res = comp.compile("test_p11_bug1.al", code1);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on generic k(g)\n";
			}
		}

		{
			comp.refresh();
			const char *codeColon = "fun g(): Int {\n    return 1\n}\nfun <T> k(x: T) {\n    println(1)\n}\nk(::g)\n";
			bool res = comp.compile("test_p11_colon.al", codeColon);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on generic k(::g)\n";
			}
		}

		{
			comp.refresh();
			const char *code2 = "fun g(): Int {\n    return 1\n}\nval n = g + 1\n";
			bool res = comp.compile("test_p11_bug2.al", code2);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on g + 1\n";
			}
		}

		{
			comp.refresh();
			const char *code3 = "fun g(x: Int): Int {\n    return x\n}\nval b = [1, 2].contains(g)\n";
			bool res = comp.compile("test_p11_bug3.al", code3);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on [1, 2].contains(g)\n";
			}
		}

		// Neighbor errors
		const char *neighborErrCodes[] = {
			"fun g(): Int { return 1 }; val b = (g == g)",
			"fun g(): Int { return 1 }; val b = g - 1",
			"fun g(): Int { return 1 }; val b = -g",
			"fun g(): Int { return 1 }; val b = !g",
			"fun g(x: Int): Int { return x }; val idx = [1, 2].indexOf(g)",
			"val m = mutableListOf(1); fun g(): Int { return 1 }; val r = m.remove(g)"
		};
		for (const auto &code : neighborErrCodes) {
			comp.refresh();
			bool res = comp.compile("test_p11_neighbor_err.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected compile error on: " << code << "\n";
			}
		}

		// Neighbor valid
		{
			comp.refresh();
			const char *codeNeighborValid = "fun g(): Int { return 1 }\nval s = \"a\" + g\nfun <T> k(x: List<T>) { println(1) }\nk(listOf(g))\nval c = listOf(g).contains(g)\n";
			bool res = comp.compile("test_p11_neighbor_valid.al", codeNeighborValid);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected success on \"a\" + g, k(listOf(g)) and listOf(g).contains(g)\n";
			}
		}

		// Existing valid
		{
			comp.refresh();
			const char *codeExistingValid = R"###(
fun g(): Int { return 1 }
val h = g
val arr = [g]
val lst = listOf(g)
assert("${g}".length > 0, "function string interpolation")
val x: () -> Int = g
fun k(f: () -> Int) { assert(f() == 1, "f() == 1") }
k(g)
fun gFilter(x: Int): Boolean { return x > 1 }
val resFilter = [1, 2].filter(gFilter)
assert(resFilter.size == 1 && resFilter[0] == 2, "filter(g)")
fun gFold(a: Int, b: Int): Int { return a + b }
val resFold = [1, 2].fold(0, gFold)
assert(resFold == 3, "fold(0, g)")
)###";
			bool res = comp.compileAndRun("test_p11_existing_valid.al", codeExistingValid);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P11: Existing valid cases must succeed\n";
			}
		}

		// Existing invalid
		const char *existingErrCodes[] = {
			"fun g(): Int { return 1 }; fun k(x: Int) {}; k(g)",
			"fun g(): Int { return 1 }; println(::g)",
			"fun g(): Int { return 1 }; val n: Int = g",
			"fun g(): Int { return 1 }; fun f(): Int { return g }",
			"fun g(x: Int): Int { return x }; val res = [1, 2].filter(g)"
		};
		for (const auto &code : existingErrCodes) {
			comp.refresh();
			bool res = comp.compile("test_p11_existing_err.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P11: Expected rejection on existing invalid: " << code << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP11FunctionAsValueNoCrashAndGenericInference\n";
		} else {
			std::cerr << "Failed testP11FunctionAsValueNoCrashAndGenericInference\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const char *mandatoryCodes[] = {
			"fun f(xs: List<Int>) { xs.forEach { val y = xs } }",
			"fun f(xs: List<Int>) { xs.forEach { println(\"a$xs\") } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = xs.toString() } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a\"\nprintln(xs) } }",
			"fun f(xs: List<Int>) { val n = 1\nxs.forEach { val y = \"a$n\" } }",
			"fun f(xs: List<Int>) { xs.map { val y = \"a$xs\" } }"
		};
		for (const auto &code : mandatoryCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_mandatory.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on mandatory case: " << code << "\n";
			}
		}

		const char *existingCodes[] = {
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a$it\" } }",
			"fun f(xs: List<Int>) { xs.forEach { x -> val y = \"a$xs\" } }",
			"fun f(xs: List<Int>) { xs.forEach { val y = \"a\" } }",
			"fun f(xs: List<Int>) { val y = \"a$xs\" }"
		};
		for (const auto &code : existingCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_existing.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on existing case: " << code << "\n";
			}
		}

		const char *additionalCodes[] = {
			"fun f(xs: List<Int>) { val g: (Int) -> Unit = { println(xs) } }",
			"fun h(f: (Int) -> Int) {}; fun f() { val n = 1; h { n } }",
			"fun f(xs: List<Int>) { run { xs.size } }",
			"fun f(xs: List<Int>) { xs.filter { xs.size > 1 } }",
			"fun f(xs: List<Int>, ys: List<Int>) { xs.forEach { ys.forEach { println(xs) } } }"
		};
		for (const auto &code : additionalCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_additional.al", code);
			if (!res || comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation success on additional case: " << code << "\n";
			}
		}

		const char *invalidCodes[] = {
			"fun f() { val g: () -> Unit = { println(it) } }",
			"fun f(xs: List<Int>) { xs.forEach { a, b, c -> println(xs) } }",
			"fun f(xs: List<Int>) { xs.map { a, b -> println(xs) } }"
		};
		for (const auto &code : invalidCodes) {
			comp.refresh();
			bool res = comp.compile("test_p12_invalid.al", code);
			if (res && !comp.hasError()) {
				ok = false;
				std::cerr << "P12: Expected compilation error on invalid case: " << code << "\n";
			}
		}

		{
			comp.refresh();
			const char *runtimeCode = R"###(
val xs = [1, 2]
var sum = 0
xs.forEach { val y = xs; sum += y.size }
assert(sum == 4, "p12 runtime forEach capture xs")

val ys = [10, 20]
var nestedCount = 0
xs.forEach { ys.forEach { nestedCount += xs.size } }
assert(nestedCount == 8, "p12 runtime nested forEach")

val mapped = xs.map { xs.size }
assert(mapped.size == 2 && mapped[0] == 2 && mapped[1] == 2, "p12 runtime map capture xs")

fun h(f: (Int) -> Int): Int {
    return f(5)
}
val n = 100
val hRes = h { n }
assert(hRes == 100, "p12 runtime h { n }")

val filtered = xs.filter { xs.size > 1 }
assert(filtered.size == 2, "p12 runtime filter")

val rVal = run { xs.size }
assert(rVal == 2, "p12 runtime run")

var gFlag = 0
val g: (Int) -> Unit = { gFlag += xs.size }
g(42)
assert(gFlag == 2, "p12 runtime g closure call")
)###";
			bool res = comp.compileAndRun("test_p12_runtime.al", runtimeCode);
			if (!res || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "P12: Failed runtime execution test\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP12ImplicitItWithOuterCapture\n";
		} else {
			std::cerr << "Failed testP12ImplicitItWithOuterCapture\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// Ca 1: fun main() {\n    val n = 1\n        && true\n}\n (khong segfault, loi kieu Int && Bool)
		{
			const char *code1 = "fun main() {\n    val n = 1\n        && true\n}\n";
			auto res = comp.checkScript(code1);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 1 expected compile error for 1 && true but succeeded\n";
			}
		}

		// Ca 2: val n = 1\n    && true\n (khong segfault, loi kieu cap file)
		{
			const char *code2 = "val n = 1\n    && true\n";
			auto res = comp.checkScript(code2);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 2 expected compile error for top-level 1 && true but succeeded\n";
			}
		}

		// Ca 3: fun main() {\n    val xs = listOf(1)\n    val n = xs.first\n        + 1\n    println(n)\n}\n (chap nhan, noi dong truoc)
		{
			const char *code3 = "fun main() {\n    val xs = listOf(1)\n    val n = xs.first\n        + 1\n    println(n)\n}\n";
			auto res = comp.checkScript(code3);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 3 expected compile success for xs.first + 1 but got error\n";
			}
		}

		// Ca 4: fun main() {\n    val b = true\n    val c = b\n        || false\n    println(c)\n}\n (chap nhan)
		{
			const char *code4 = "fun main() {\n    val b = true\n    val c = b\n        || false\n    println(c)\n}\n";
			auto res = comp.checkScript(code4);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 4 expected compile success for b || false but got error\n";
			}
		}

		// Ca 5: fun main() {\n    val n = 1\n    * 2\n}\n (chap nhan 1 * 2)
		{
			const char *code5 = "fun main() {\n    val n = 1\n    * 2\n}\n";
			auto res = comp.checkScript(code5);
			if (!res.ok) {
				ok = false;
				std::cerr << "P14: Ca 5 expected compile success for 1 * 2 but got error\n";
			}
		}

		// Ca 6: fun main() {\n    println(1)\n    && true\n}\n (loi Void && Bool, khong segfault)
		{
			const char *code6 = "fun main() {\n    println(1)\n    && true\n}\n";
			auto res = comp.checkScript(code6);
			if (res.ok) {
				ok = false;
				std::cerr << "P14: Ca 6 expected compile error for println(1) && true but succeeded\n";
			}
		}

		// Bien the: cac toan tu ||, *, /, %, ==, <, ?:, .. dau dong
		{
			// 1 || true -> error Int || Bool
			auto rOr = comp.checkScript("fun main() {\n    val n = 1\n        || true\n}\n");
			if (rOr.ok) { ok = false; std::cerr << "P14: expected error for 1 || true\n"; }

			// true && 1 -> error Bool && Int
			auto rAndInt = comp.checkScript("fun main() {\n    val n = true\n        && 1\n}\n");
			if (rAndInt.ok) { ok = false; std::cerr << "P14: expected error for true && 1\n"; }

			// true || 1 -> error Bool || Int
			auto rOrInt = comp.checkScript("fun main() {\n    val n = true\n        || 1\n}\n");
			if (rOrInt.ok) { ok = false; std::cerr << "P14: expected error for true || 1\n"; }

			// 1 / 2, 1 % 2, 1 == 2, 1 < 2, 1 ?: 2, 1 .. 2 -> compile success
			auto rDiv = comp.checkScript("fun main() {\n    val n = 1\n        / 2\n}\n");
			if (!rDiv.ok) { ok = false; std::cerr << "P14: expected success for 1 / 2\n"; }

			auto rMod = comp.checkScript("fun main() {\n    val n = 1\n        % 2\n}\n");
			if (!rMod.ok) { ok = false; std::cerr << "P14: expected success for 1 % 2\n"; }

			auto rEq = comp.checkScript("fun main() {\n    val n = 1\n        == 2\n}\n");
			if (!rEq.ok) { ok = false; std::cerr << "P14: expected success for 1 == 2\n"; }

			auto rLt = comp.checkScript("fun main() {\n    val n = 1\n        < 2\n}\n");
			if (!rLt.ok) { ok = false; std::cerr << "P14: expected success for 1 < 2\n"; }

			auto rElvis = comp.checkScript("fun main() {\n    val n = 1\n        ?: 2\n}\n");
			if (!rElvis.ok) { ok = false; std::cerr << "P14: expected success for 1 ?: 2\n"; }

			auto rRange = comp.checkScript("fun main() {\n    val n = 1\n        .. 2\n}\n");
			if (!rRange.ok) { ok = false; std::cerr << "P14: expected success for 1 .. 2\n"; }

			// Cap file: val n = 1 * 2
			auto rFileMul = comp.checkScript("val n = 1\n    * 2\n");
			if (!rFileMul.ok) { ok = false; std::cerr << "P14: expected success for file level 1 * 2\n"; }

			// Sau return co bieu thuc
			auto rRetExpr = comp.checkScript("fun f(): Int {\n    return 1\n        + 2\n}\n");
			if (!rRetExpr.ok) { ok = false; std::cerr << "P14: expected success for return 1 + 2\n"; }

			// Sau return khong co bieu thuc (cau lenh khong the noi) -> loi cu phap co dong/cot
			auto rRetBare = comp.checkScript("fun f() {\n    return\n    && true\n}\n");
			if (rRetBare.ok || rRetBare.diagnostics.empty() || rRetBare.diagnostics[0].line == 0) {
				ok = false;
				std::cerr << "P14: expected syntax error with line/col for bare return && true\n";
			}

			// Sau break (cau lenh khong the noi) -> loi cu phap co dong/cot
			auto rBreak = comp.checkScript("fun main() {\n    while (true) {\n        break\n        && true\n    }\n}\n");
			if (rBreak.ok || rBreak.diagnostics.empty() || rBreak.diagnostics[0].line == 0) {
				ok = false;
				std::cerr << "P14: expected syntax error with line/col for break && true\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP14LeadOp\n";
		} else {
			std::cerr << "Failed testP14LeadOp\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const char *bad[] = {
			"val c = undefinedFn(1)\nval n = c ?: 1\n",
			"val c = undefinedFn(1)\nval n = c ?: \"\"\nprintln(n)\n",
			"val c = undefinedFn(1)\nval d = c\nval n = d ?: 1\n",
		};
		for (const char *code : bad) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto res = comp.checkScript(code);
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisUntypedGlobal: expected compile error for: " << code << "\n";
			}
		}
		// Valid globals with `?:` still compile and infer their type
		const char *good[] = {
			"val c: Int? = null\nval n = c ?: 1\nprintln(n + 1)\n",
			"val c: String? = \"a\"\nval n = c ?: \"b\"\nprintln(n.length())\n",
		};
		for (const char *code : good) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto res = comp.checkScript(code);
			if (!res.ok) {
				ok = false;
				std::cerr << "ElvisUntypedGlobal: expected success for: " << code << "\n";
			}
		}
		// getCompletions repairs `c.x ?: 1` into `c ?: 1` and compiles it
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			comp.checkScript("val c = undefinedFn(1)\nval n = c.x ?: 1\n", "input.al");
			(void)comp.getCompletions("input.al", 2, 11);
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testElvisUntypedGlobalNoCrash\n";
		} else {
			std::cerr << "Failed testElvisUntypedGlobalNoCrash\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const char *decls =
		    "class Repo {\n"
		    "    val label: String = \"r\"\n"
		    "    static fun listItems(): Array<Int> { return [1] }\n"
		    "    static fun searchItems(q: String): Array<Int> { return [2] }\n"
		    "    fun getItem(id: Int): Int { return id }\n"
		    "}\n";
		struct Case {
			const char *call;
			const char *mustHave;
			const char *mustNot[3];
		};
		const Case cases[] = {
		    {"val x = Repo.getItems(1)\n", "listItems", {"Repo", "getItem", "label"}},
		    {"val x = Repo?.getItems(1)\n", "listItems", {"Repo", "getItem", "label"}},
		    {"val r = Repo()\nval x = r.getItems(1)\n", "getItem", {"Repo", nullptr, nullptr}},
		};
		for (const Case &c : cases) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			std::string code = std::string(decls) + c.call;
			auto res = comp.checkScript(code);
			const Autolang::Diagnostic *hit = nullptr;
			for (const auto &d : res.diagnostics)
				if (d.code == "OVERLOAD_NOT_FOUND") hit = &d;
			if (!hit) {
				ok = false;
				std::cerr << "MemberSuggest: no OVERLOAD_NOT_FOUND for: " << c.call << "\n";
				continue;
			}
			const auto &s = hit->suggestions;
			if (std::find(s.begin(), s.end(), c.mustHave) == s.end()) {
				ok = false;
				std::cerr << "MemberSuggest: missing '" << c.mustHave << "' for: " << c.call << "\n";
			}
			for (const char *bad : c.mustNot) {
				if (bad && std::find(s.begin(), s.end(), bad) != s.end()) {
					ok = false;
					std::cerr << "MemberSuggest: unexpected '" << bad << "' for: " << c.call << "\n";
				}
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testMemberCallSuggestionsReachable\n";
		} else {
			std::cerr << "Failed testMemberCallSuggestionsReachable\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct MemberIndexCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		std::vector<MemberIndexCase> cases = {
			{
				"map_entry_value_index",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
for (e in m.entries) {
    val v = e.value
    println(v[0])
    println(e.value[1])
}
)###",
				"x\ny\n"
			},
			{
				"map_entry_key_array_index",
				R"###(
val m = mutableMapOf<Array<Int>, String>()
m[[10, 20]] = "ok"
for (e in m.entries) {
    println(e.key[0])
    println(e.key[1])
}
)###",
				"10\n20\n"
			},
			{
				"pair_first_second_index",
				R"###(
val p = Pair<Array<Int>, Array<Int>>([10, 20], [30, 40])
println(p.first[0])
println(p.second[1])
)###",
				"10\n40\n"
			},
			{
				"generic_box_item_index",
				R"###(
class Box<T>(val item: T) {}
val b = Box<Array<String>>(["hello", "world"])
println(b.item[0])
println(b.item[1])
val b2 = Box([100, 200])
println(b2.item[1])
)###",
				"hello\nworld\n200\n"
			},
			{
				"chained_member_index",
				R"###(
class C(val c: Array<Int>) {}
class B(val b: C) {}
val a = B(C([7, 8, 9]))
println(a.b.c[0])
println(a.b.c[2])
)###",
				"7\n9\n"
			},
			{
				"member_index_assignment",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
for (e in m.entries) {
    e.value[1] = "z"
    println(e.value[0])
    println(e.value[1])
}
val arr = m[1]
if (arr != null) {
    println(arr[1])
}
class Box<T>(val item: T) {}
val box = Box<Array<Int>>([10, 20])
box.item[0] += 5
println(box.item[0])
)###",
				"x\nz\nz\n15\n"
			},
			{
				"member_index_method_call",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["hello", "world!"]
for (e in m.entries) {
    println(e.value[0].length())
    println(e.value[1].length())
}
)###",
				"5\n6\n"
			},
			{
				"map_entries_chained_index",
				R"###(
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["x", "y"]
println(m.entries[0].value[1])
)###",
				"y\n"
			},
			{
				"member_index_nested_and_this",
				R"###(
class MatrixBox(val grid: Array<Array<Int>>, val arr: Array<String>) {
    fun secondArr(): String {
        return this.arr[1]
    }
}
val b = MatrixBox([[1, 2], [3, 4]], ["p", "q"])
println(b.grid[0][1])
b.grid[0][1] = 99
println(b.grid[0][1])
println(b.secondArr())
val m = mutableMapOf<Int, Array<String>>()
m[1] = ["a", "b"]
for (e in m.entries) {
    println("${e.value[0]}:${e.value[1]}")
}
)###",
				"2\n99\nq\na:b\n"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			std::ostringstream captured;
			std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
			bool ran = false;
			try {
				ran = comp.compileAndRun(tc.name, tc.code);
			} catch (...) {
				std::cerr.rdbuf(oldCerr);
				throw;
			}
			std::cerr.rdbuf(oldCerr);

			std::string actualOut = captured.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "MemberIndex failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testMemberIndex\n";
		} else {
			std::cerr << "Failed testMemberIndex\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct IndexIncDecCase {
			const char *name;
			const char *code;
			const char *expectedOut;
			bool expectCompileError;
			const char *expectedErrSubstr;
		};
		std::vector<IndexIncDecCase> cases = {
			{
				"repro_bug_cells",
				R"###(
var cells: Array<Int> = [1, 2, 3]
cells[1]++
println(cells)
cells[1] += 1
println(cells)
var i = 0
cells[i]--
println(cells)
)###",
				"[1, 3, 3]\n[1, 4, 3]\n[0, 4, 3]\n",
				false,
				nullptr
			},
			{
				"statement_prefix_and_postfix_consecutive_lines",
				R"###(
var a: Array<Int> = [10, 20, 30]
var i = 1
a[i]++
println(a)
a[i]--
println(a)
++a[i]
println(a)
--a[i]
println(a)
++a[0]
--a[2]
println(a)
)###",
				"[10, 21, 30]\n[10, 20, 30]\n[10, 21, 30]\n[10, 20, 30]\n[11, 20, 29]\n",
				false,
				nullptr
			},
			{
				"expression_values_old_and_new",
				R"###(
var a: Array<Int> = [10, 20, 30]
val x = a[0]++
val y = ++a[0]
val u = a[1]--
val v = --a[1]
println("$x $y $u $v")
println(a)
val z = a[0]++ + ++a[0]
println(z)
println(a[0]++)
println(++a[0])
println(a)
)###",
				"10 12 20 18\n[12, 18, 30]\n26\n14\n16\n[16, 18, 30]\n",
				false,
				nullptr
			},
			{
				"member_and_method_index_incdec",
				R"###(
class Box(var arr: Array<Int>, var cells: Array<Int>) {
    fun step(): Unit {
        cells[1]++
        this.arr[1]++
        ++cells[0]
        --this.arr[2]
        println("${cells[0]} ${cells[1]} ${this.arr[1]} ${this.arr[2]}")
    }
}
val obj = Box([5, 10, 15], [1, 2, 3])
obj.arr[1]++
++obj.arr[1]
println(obj.arr)
obj.step()
println(obj.arr)
println(obj.cells)
)###",
				"[5, 12, 15]\n2 3 13 14\n[5, 13, 14]\n[2, 3, 3]\n",
				false,
				nullptr
			},
			{
				"nested_2d_array_incdec",
				R"###(
var grid: Array<Array<Int>> = [[1, 2], [3, 4]]
grid[0][1]++
println(grid[0][1])
val prev = grid[0][1]++
val next = ++grid[0][1]
grid[1][0]--
--grid[1][0]
println("$prev $next ${grid[0]} ${grid[1]}")
)###",
				"3\n3 5 [1, 5] [1, 4]\n",
				false,
				nullptr
			},
			{
				"side_effect_single_evaluation",
				R"###(
var arrHits = 0
var idxHits = 0
val data: Array<Int> = [100, 200, 300]
fun getArr(): Array<Int> {
    arrHits++
    return data
}
fun getIdx(): Int {
    idxHits++
    return 1
}
getArr()[getIdx()]++
val oldV = getArr()[getIdx()]++
val newV = ++getArr()[getIdx()]
var k = 0
data[k++]++
println("$arrHits $idxHits $oldV $newV $k $data")
)###",
				"3 3 201 203 1 [101, 203, 300]\n",
				false,
				nullptr
			},
			{
				"loop_1000_rounds_sum",
				R"###(
var a: Array<Int> = [0, 0, 0, 0]
for (r in 0..<1000) {
    a[r % 4]++
}
var sum = 0
for (v in a) {
    sum += v
}
println("$sum $a")
)###",
				"1000 [250, 250, 250, 250]\n",
				false,
				nullptr
			},
			{
				"float_array_incdec",
				R"###(
var f: Array<Float> = [1.5, 2.5]
f[0]++
++f[0]
f[1]--
--f[1]
println(f)
val oldF = f[0]++
val newF = ++f[0]
println(oldF)
println(newF)
println(f)
)###",
				"[3.5, 0.5]\n3.500000\n5.500000\n[5.5, 0.5]\n",
				false,
				nullptr
			},
			{
				"mutable_map_force_non_null_incdec",
				R"###(
val m = mutableMapOf<String, Int>()
m["k"] = 10
val snap = m["k"]!
m["k"]!++
println("${snap} ${m["k"]!}")
val oldV = m["k"]!++
val newV = ++m["k"]!
m["k"]!--
--m["k"]!
println("$oldV $newV ${m["k"]!}")
)###",
				"10 11\n11 13 11\n",
				false,
				nullptr
			},
			{
				"mutable_map_nullable_rejected",
				R"###(
val m = mutableMapOf<String, Int>()
m["k"] = 10
m["k"]++
)###",
				"",
				true,
				"nullable"
			},
			{
				"plain_vars_and_fields_incdec",
				R"###(
var g = 5
class Counter(var count: Int) {
    fun bump(): Unit {
        this.count++
        ++this.count
        println(this.count)
    }
}
var x = 1
x++
++x
x--
println("$g $x")
g++
--g
val c = Counter(10)
c.count++
c.bump()
val oldC = c.count--
val newC = --c.count
println("$g $oldC $newC ${c.count}")
)###",
				"5 2\n13\n5 13 11 11\n",
				false,
				nullptr
			},
			{
				"closure_capture_indexed_incdec",
				R"###(
var a: Array<Int> = [1, 2, 3]
val fn = {
    a[0]++
    ++a[1]
    a[2]--
}
fn()
fn()
println(a)
)###",
				"[3, 4, 1]\n",
				false,
				nullptr
			},
			{
				"non_writable_index_rejected",
				R"###(
val s = "abc"
s[0]++
)###",
				"",
				true,
				nullptr
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			std::ostringstream captured;
			std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
			bool ran = false;
			try {
				ran = comp.compileAndRun(tc.name, tc.code);
			} catch (...) {
				std::cerr.rdbuf(oldCerr);
				throw;
			}
			std::cerr.rdbuf(oldCerr);

			std::string actualOut = captured.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (tc.expectCompileError) {
				std::string lowErrs = errs;
				std::transform(lowErrs.begin(), lowErrs.end(), lowErrs.begin(), ::tolower);
				bool hasSub = !tc.expectedErrSubstr || (lowErrs.find(tc.expectedErrSubstr) != std::string::npos);
				if (ran || !comp.hasError() || !hasSub) {
					ok = false;
					std::cerr << "IndexIncDec expected compile error failed [" << tc.name << "]:\n"
					          << "  ran: " << ran << ", hasError: " << comp.hasError() << "\n"
					          << "  errs: " << errs << "\n";
				}
			} else {
				if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
					ok = false;
					std::cerr << "IndexIncDec failed [" << tc.name << "]:\n"
					          << "  errs: " << errs << "\n"
					          << "  expected: " << tc.expectedOut << "\n"
					          << "  actual:   " << actualOut << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testIndexIncDec\n";
		} else {
			std::cerr << "Failed testIndexIncDec\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) {
			ok = false;
			std::cerr << "AuditRegression error: " << msg << "\n";
		});

		ANativeMap probeNatives;
		probeNatives["sum6"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **args, size_t argSize) -> Autolang::AObject * {
			if (argSize != 6) {
				notifier.throwException("sum6 expected 6 args");
				return nullptr;
			}
			int64_t total = 0;
			for (size_t idx = 0; idx < 6; ++idx) {
				total += args[idx]->i;
			}
			return notifier.createInt(total);
		};
		probeNatives["make_boxed_ints"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **, size_t) -> Autolang::AObject * {
			ClassId retId = notifier.callFrame->func->returnId;
			Autolang::AObject *arr = notifier.createArray(retId, Autolang::DefaultClass::anyClassId);
			notifier.arrayAdd(arr, notifier.createInt(10));
			notifier.arrayAdd(arr, notifier.createInt(20));
			notifier.arrayAdd(arr, notifier.createInt(30));
			return arr;
		};
		probeNatives["fail_if_neg"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **args, size_t) -> Autolang::AObject * {
			int64_t v = args[0]->i;
			if (v < 0) {
				notifier.throwException("neg:" + std::to_string(v));
				return nullptr;
			}
			return notifier.createInt(v * 2);
		};
		probeNatives["managed_mem"] = +[](Autolang::ANotifier &notifier, Autolang::AObject **, size_t) -> Autolang::AObject * {
			return notifier.createInt(static_cast<int64_t>(notifier.getCurrentManagedMemory()));
		};

		comp.registerBuiltInLibrary(
		    "audit_probe",
		    R"###(
@native("sum6") fun sum6(a: Int, b: Int, c: Int, d: Int, e: Int, f: Int): Int
@native("make_boxed_ints") fun make_boxed_ints(): Array<Int>
@native("fail_if_neg") fun fail_if_neg(x: Int): Int
@native("managed_mem") fun managed_mem(): Int
)###",
		    Autolang::LibraryConfig(true),
		    probeNatives);

		const char *script = R"###(
class BigDto(val a: Int, val b: Int, val c: Int, val d: Int, val e: Int, val f: Int)

// 1. Cross 256-slot StackAllocator chunk boundary with native & data_constructor
fun deepCross(n: Int): Int {
    val v0 = n
    val v1 = n + 1
    val v2 = n + 2
    val v3 = n + 3
    val v4 = n + 4
    val v5 = n + 5
    val v6 = n + 6
    val v7 = n + 7
    val v8 = n + 8
    val v9 = n + 9
    val s = sum6(v0, v1, v2, v3, v4, v5)
    assert(s == 6 * n + 15, "sum6 across stack chunk")
    val dto = BigDto(v0, v1, v2, v3, v4, v5)
    assert(dto.a + dto.b + dto.c + dto.d + dto.e + dto.f == 6 * n + 15, "BigDto across stack chunk")
    if (n <= 0) {
        return v6 + v7 + v8 + v9
    }
    return s + deepCross(n - 1)
}
val totalCross = deepCross(45)
assert(totalCross > 0, "deepCross completed")

// 2. FunctionObject calling native functions (success + exception)
val fn: (Int) -> Int = ::fail_if_neg
assert(fn(7) == 14, "native FunctionObject call")
var caught = ""
try {
    fn(-5)
    assert(false, "should throw from native FunctionObject")
} catch (e: Exception) {
    caught = e.message
}
assert(caught == "neg:-5", "native FunctionObject exception caught")
val sumFn = ::sum6
assert(sumFn(1, 2, 3, 4, 5, 6) == 21, "sum6 via FunctionObject")

// 3. AObjectEqualable on Set<Any> & Map<Any, Int>
val s1 = "ab" + "cd"
val s2 = "a" + "bcd"
val setAny: Set<Any> = setOf<Any>(s1)
assert(setAny.contains(s2), "Set<Any> string value equality")
setAny.add(s2)
assert(setAny.size() == 1, "Set<Any> deduplicates equal dynamic strings")

val d1 = BigDto(1, 2, 3, 4, 5, 6)
val d2 = BigDto(1, 2, 3, 4, 5, 6)
val mAny = mutableMapOf<Any, Int>()
mAny[d1] = 100
mAny[d2] = 200
assert(mAny.size() == 2, "Map<Any, Int> keeps distinct instances")
assert(mAny[d1] == 100 && mAny[d2] == 200, "Map<Any, Int> lookup distinct instances")

// 4. Memory leak checks for pop/removeAt/shift/range/array minus
fun testCycle(mode: Int) {
    var i = 0
    while (i < 20) {
        if (mode == 0) {
            val arr: Array<String> = []
            var j = 0
            while (j < 10) {
                arr.add("item_" + i + "_" + j)
                j = j + 1
            }
        } else if (mode == 1) {
            val arr: Array<String> = ["a", "b", "c", "d", "e", "f"]
            val p1 = arr.pop()
            assert(p1 != null, "p1")
            arr.pop()
            val r1 = arr.removeAt(0)
            assert(r1 != null, "r1")
            arr.removeAt(0)
            val s1 = arr.shift()
            assert(s1 != null, "s1")
            arr.shift()
        } else if (mode == 2) {
            val r = range(0, 100)
            assert(r.size() == 100, "range size")
        } else {
            val a: Array<Int> = [1, 2, 3, 4, 5]
            val diff = a - [2, 4]
            assert(diff.size() == 3, "minus size")
        }
        i = i + 1
    }
}
var mMode = 0
while (mMode < 4) {
    testCycle(mMode)
    val m0 = managed_mem()
    testCycle(mMode)
    val m1 = managed_mem()
    testCycle(mMode)
    val m2 = managed_mem()
    assert((m2 - m1) == (m1 - m0), "managed memory leak in mode " + mMode + ": " + m0 + " -> " + m1 + " -> " + m2)
    mMode = mMode + 1
}

// 5. Mixed unboxed/boxed array plus & minus
val boxed = make_boxed_ints()
val unboxed: Array<Int> = [1, 20, 40]
val c1 = unboxed + boxed
assert(c1.size() == 6 && c1[0] == 1 && c1[3] == 10 && c1[5] == 30, "unboxed + boxed")
val c2 = boxed + unboxed
assert(c2.size() == 6 && c2[0] == 10 && c2[3] == 1 && c2[5] == 40, "boxed + unboxed")
val diffUnboxed = unboxed - boxed
assert(diffUnboxed.size() == 2 && diffUnboxed[0] == 1 && diffUnboxed[1] == 40, "unboxed - boxed")
val diffBoxed = boxed - unboxed
assert(diffBoxed.size() == 2 && diffBoxed[0] == 10 && diffBoxed[1] == 30, "boxed - unboxed")
)###";

		bool ran = comp.compileAndRun("audit_regression.al", script);
		if (!ran || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "AuditRegression failed: ran=" << ran
			          << " hasError=" << comp.hasError()
			          << " exc=" << comp.getException() << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testAuditFixesRegression\n";
		} else {
			std::cerr << "Failed testAuditFixesRegression\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. CRLF + Vietnamese identifier: must NOT drop UTF-8 bytes and report "Unknown token nL"
		{
			std::string src = "val x = 1\r\nval bi\xE1\xBA\xBFnL\xE1\xBB\x97i = 2";
			auto res = comp.checkScript(src, "unicode_vn.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 1 failed: expected diagnostic error\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.message.find("nL") != std::string::npos) {
					ok = false;
					std::cerr << "Unicode test 1 failed: split UTF-8 identifier into '" << d.message << "'\n";
				}
				if (d.line != 2 || d.col != 7 || d.endCol != 8) {
					ok = false;
					std::cerr << "Unicode test 1 failed: wrong span line=" << d.line
					          << " col=" << d.col << " endCol=" << d.endCol
					          << " msg=" << d.message << "\n";
				}
				if (d.file != "unicode_vn.atl") {
					ok = false;
					std::cerr << "Unicode test 1 failed: wrong file=" << d.file << "\n";
				}
			}
		}

		// 2. Emoji outside BMP (4 UTF-8 bytes = 1 code point)
		{
			Autolang::ACompiler emojiComp;
			std::string src = "val \xF0\x9F\x9A\x80 = 1";
			auto res = emojiComp.checkScript(src, "emoji.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 2 failed: expected diagnostic error for emoji\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.line != 1 || d.col != 5 || d.endCol != 6) {
					ok = false;
					std::cerr << "Unicode test 2 failed: wrong emoji span line=" << d.line
					          << " col=" << d.col << " endCol=" << d.endCol
					          << " msg=" << d.message << " file=" << d.file
					          << " srcLen=" << src.size() << "\n";
				}
			}
		}

		// 3. Combining character (e + U+0301)
		{
			std::string src = "val e\xCC\x81 = 1";
			auto res = comp.checkScript(src, "combining.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 3 failed: expected diagnostic error for combining char\n";
			}
		}

		// 4. Tab + LF + lexical error at EOF
		{
			std::string src = "val a = 1\n\tval b = \xC3\xA9";
			auto res = comp.checkScript(src, "eof.atl");
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unicode test 4 failed: expected diagnostic error at EOF\n";
			} else if (res.diagnostics[0].line != 2) {
				ok = false;
				std::cerr << "Unicode test 4 failed: expected line 2, got " << res.diagnostics[0].line << "\n";
			}
		}

		// 5. Multiple lexical errors on the same line
		{
			std::string src = "val a = \xC3\xA9 \xC3\xA0";
			auto res = comp.checkScript(src, "multi_err.atl");
			if (res.diagnostics.size() < 2) {
				ok = false;
				std::cerr << "Unicode test 5 failed: expected >= 2 diagnostics on same line, got "
				          << res.diagnostics.size() << "\n";
			}
		}

		// 6. Multiline raw string with Vietnamese and emoji should compile cleanly
		{
			std::string src = "val s = \"\"\"Xin ch\xC3\xA0o\nTh\xE1\xBA\xBF gi\xE1\xBB\x9Bi \xF0\x9F\x9A\x80\"\"\"";
			auto res = comp.checkScript(src, "raw_unicode.atl");
			if (!res.ok) {
				ok = false;
				std::cerr << "Unicode test 6 failed: raw multiline unicode string should succeed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnicodeLexicalDiagnostics\n";
		} else {
			std::cerr << "Failed testUnicodeLexicalDiagnostics\n";
		}
	}

}

} // namespace AutolangTests
