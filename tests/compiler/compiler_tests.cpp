#include "test_support.hpp"

namespace AutolangTests {

void runCompilerTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		Autolang::ACompiler apiCompiler;
		std::string capturedError;
		apiCompiler.setOnError([&](std::string_view err) {
			capturedError = std::string(err);
		});
		bool compileFail = apiCompiler.compileSource("val a: Int = \"invalid string\"");
		bool errorRecorded = !compileFail && !apiCompiler.getLastError().empty() && !capturedError.empty();

		apiCompiler.reset();
		bool ran = apiCompiler.runSource("val x = 10 + 20");

		apiCompiler.reset();
		int hostCalled = 0;
		ANativeMap customNatives;
		customNatives["hostAdd"] = Autolang::ANativeFunctionData([&](NativeFuncInData) -> Autolang::AObject* {
			hostCalled++;
			return notifier.createInt(100);
		});
		bool hostRan = apiCompiler.runSource("@native(\"hostAdd\") fun hostAdd(): Int\nval res = hostAdd()", "main.atl", Autolang::LibraryConfig(), customNatives);

		if (errorRecorded && ran && hostRan && hostCalled == 1) {
			passedCount++;
			std::cout << "Passed testCompilerConvenienceApi\n";
		} else {
			std::cerr << "Failed testCompilerConvenienceApi: errorRecorded=" << errorRecorded
			          << " ran=" << ran << " hostRan=" << hostRan << " hostCalled=" << hostCalled
			          << " exception=" << apiCompiler.getException()
			          << " lastError=" << apiCompiler.getLastError() << "\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler strictTestCompiler;
		strictTestCompiler.setLimitOpcodeCount(1000000);
		strictTestCompiler.setMaxManagedMemory(1024 * 1024);
		strictTestCompiler.setOnError([](std::string_view) {});

		bool allPassed = true;

		struct StrictCase {
			const char *name;
			const char *code;
		};

		StrictCase cases[] = {
			{"uninit_class_member", "class StrictBox {\nval name: String\nconstructor(n: String) { this.name = n }\n}"},
			{"val_reassign_local", "fun testLocal(): Void {\nval x = 10\nx = 20\n}"},
			{"val_reassign_member", "class ValMember(val v: Int)\nfun testMem(m: ValMember): Void {\nm.v = 20\n}"},
			{"float_to_int_assign", "fun testFloat(): Void {\nvar a: Int = 10\na = 3.14\n}"},
			{"for_without_parentheses", "fun testFor(): Void {\nvar sum = 0\nfor i in 1..5 {\nsum += i\n}\n}"}
		};

		for (const auto &c : cases) {
			// In strict mode (true): must fail compilation
			{
				Autolang::ACompiler strictComp;
				strictComp.setOnError([](std::string_view) {});
				strictComp.setStrictMode(true);
				bool strictSuccess = strictComp.compileSource(c.code);
				if (strictSuccess) {
					std::cerr << "Strict mode rule failed: Expected compilation failure in strict mode for '" << c.name << "' but it succeeded.\n";
					allPassed = false;
				}
			}

			// In relaxed mode (false): must compile successfully
			{
				Autolang::ACompiler relaxedComp;
				relaxedComp.setOnError([](std::string_view) {});
				relaxedComp.setStrictMode(false);
				bool relaxedSuccess = relaxedComp.compileSource(c.code);
				if (!relaxedSuccess) {
					std::cerr << "Strict mode rule failed: Expected success in non-strict mode for '" << c.name
					          << "' but got error: " << relaxedComp.getLastError() << "\n";
					allPassed = false;
				}
			}
		}

		if (allPassed) {
			passedCount++;
			std::cout << "Passed testStrictModeDualRules\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler availCompiler;
		bool ok = true;
		if (availCompiler.isAvailableGlobalVariable("g_test_var")) ok = false;
		availCompiler.compileSource("val g_test_var = 123;\nfun myHelper(): Void {}\n");

		if (!availCompiler.isAvailableClass("String") || !availCompiler.isAvailableClass("Int") ||
		    !availCompiler.isAvailableClass("Array") || !availCompiler.isAvailableClass("Map")) {
			ok = false;
		}
		if (availCompiler.isAvailableClass("NonExistentClassXYZ")) ok = false;
		if (!availCompiler.isAvailableType("Int") || !availCompiler.isAvailableType("Int?") ||
		    !availCompiler.isAvailableType("String?") || !availCompiler.isAvailableType("Array<Int>")) {
			ok = false;
		}
		if (availCompiler.isAvailableType("NonExistentTypeXYZ")) ok = false;
		if (!availCompiler.isAvailableFunction("println") || !availCompiler.isAvailableFunction("print") ||
		    !availCompiler.isAvailableFunction("range")) {
			ok = false;
		}
		if (availCompiler.isAvailableFunction("non_existent_func_xyz")) ok = false;
		if (!availCompiler.isAvailableGlobalVariable("g_test_var")) ok = false;
		if (availCompiler.isAvailableGlobalVariable("local_var")) ok = false;
		if (!availCompiler.isAvailableFunction("myHelper")) ok = false;

		if (ok) {
			passedCount++;
			std::cout << "Passed testAvailabilityApis\n";
		} else {
			std::cerr << "Failed testAvailabilityApis: availability checks returned unexpected results.\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler compiler;
		bool ok = true;

		// 1. Single letter class names colliding with stdlib generic parameters (Bug 2)
		const char *classTest = R"###(
class A(val x: Int)
class B(val y: String)
class C(val z: Double)
class T(val flag: Bool)

val a = A(42)
val b = B("hello")
val c = C(3.14)
val t = T(true)

val p = Pair(a.x, b.y)
val tr = Triple(a.x, b.y, c.z)
val arr: Array<T> = [t]

assert(p.first == 42, "Pair with class A")
assert(p.second == "hello", "Pair with class B")
assert(tr.first == 42 && tr.second == "hello" && tr.third == 3.14, "Triple with A, B, C")
assert(arr[0].flag == true, "Array with class T")
)###";
		bool compClass = compiler.compile("test_single_letter_classes.al", classTest);
		if (!compClass || compiler.hasError()) {
			ok = false;
			std::cerr << "Compilation failed for single letter classes A, B, C, T\n";
		} else {
			try {
				compiler.run();
			} catch (const std::exception &e) {
				ok = false;
				std::cerr << "Execution exception for single letter classes: " << e.what() << "\n";
			}
		}

		// 2. Scope functions with non-function arguments must fail compilation (Bug 1)
		const std::vector<std::string> invalidScopeCodes = {
			"val k = 5\nval m = k.let(5)",
			"val k = 5\nval m = k.also(5)",
			"val k = 5\nval m = k.apply(5)",
			"val k = 5\nval m = k.takeIf(5)",
			"val k = 5\nval m = k.takeUnless(5)",
			"val k = 5\nval m = k.run(5)",
			"val k = 5\nval m = with(k, 5)",
			"val k = 5\nval m = k.takeIf { 5 }",
		};

		compiler.setOnError([](std::string_view) {});
		for (const auto &code : invalidScopeCodes) {
			compiler.refresh();
			bool comp = compiler.compile("test_invalid_scope.al", code.c_str());
			if (comp && !compiler.hasError()) {
				ok = false;
				std::cerr << "Expected compile error for non-function scope argument but got success: " << code << "\n";
			}
		}
		compiler.setOnError(nullptr);

		// 3. Valid scope functions should succeed
		const char *validScopeCode = R"###(
val k = 5
val m1 = k.let { it * 2 }
val m2 = k.also { it }
val m3 = k.apply { }
val m4 = k.run { it + 10 }
val m5 = k.takeIf { it > 0 }
val m6 = k.takeUnless { it < 0 }
assert(m1 == 10 && m2 == 5 && m3 == 5 && m4 == 15 && m5 == 5 && m6 == 5, "valid scope functions")
)###";
		compiler.refresh();
		bool compValid = compiler.compile("test_valid_scope.al", validScopeCode);
		if (!compValid || compiler.hasError()) {
			ok = false;
			std::cerr << "Compilation failed for valid scope functions\n";
		} else {
			try {
				compiler.run();
			} catch (const std::exception &e) {
				ok = false;
				std::cerr << "Execution exception for valid scope functions: " << e.what() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testSingleLetterClassesAndScopeFunctionsValidation\n";
		} else {
			std::cerr << "Failed testSingleLetterClassesAndScopeFunctionsValidation\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesOk[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)))\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(g(1)), 2)\n    println(p.first)\n}\n",
			"fun main() {\n    val p = Pair(listOf(maxOf(1, 2)), 2)\n    println(p.first)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(1), g(2))\n    println(p.first)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val f: () -> Any = { listOf(g(1)) }\n    println(f())\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mutableListOf(g(1))\n    println(a)\n}\n",
			"fun main() {\n    val a: Any = listOf(maxOf(1, 2))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = setOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n",
			"fun main() {\n    val a: Any = listOf(1)\n    println(a)\n}\n",
			"fun main() {\n    println(listOf(1))\n}\n",
			"fun main() {\n    val p = Pair(listOf(1), 2)\n    println(p.first)\n}\n",
			"fun main() {\n    val a: Any = listOf(minOf(1, 2))\n    val b: Any = listOf(abs(-5))\n}\n",
			"fun gs(): String = \"hi\"\nfun gb(): Bool = true\nfun gl(): List<Int> = listOf(1, 2)\nfun main() {\n    val a: Any = listOf(gs())\n    val b: Any = listOf(gb())\n    val c: Any = listOf(gl())\n}\n",
			"fun main() {\n    val s = \"hello\"\n    val a: Any = listOf(s.length)\n    val xs = listOf(1, 2)\n    val b: Any = listOf(xs.size)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mapOf(g(1) to \"a\")\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = arrayOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any? = listOf(g(1))\n    println(a)\n}\n",
			"fun consume(x: Any) {}\nfun g(x: Int): Int = x\nfun main() {\n    consume(listOf(g(1)))\n}\n",
			"fun g(x: Int): Int = x\nfun main() { val a = listOf(g(1)) }\n",
			"fun g(x: Int): Int = x\nfun main() { val p = Pair(g(1), 2) }\n",
			"fun g(x: Int): Int = x\nfun main() { val xs = listOf(g(1)); val p = Pair(xs, 2) }\n",
			"fun g(x: Int): Int = x\nfun main() { val ll = listOf(listOf(g(1))) }\n",
			"fun main() { val a: Any = 1 }\n"
		};

		for (size_t i = 0; i < sizeof(casesOk) / sizeof(casesOk[0]); i++) {
			auto res = comp.checkScript(casesOk[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P15: Case " << i << " expected compile success but failed\n";
			}
		}

		const char *casesFail[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: List<String> = listOf(g(1))\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val p: Pair<Int, Int> = Pair(listOf(g(1)), 2)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)).first.length)\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesFail) / sizeof(casesFail[0]); i++) {
			auto res = comp.checkScript(casesFail[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P15: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP15GenInfer\n";
		} else {
			std::cerr << "Failed testP15GenInfer\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesFail[] = {
			"fun f() {\n    return listOf(1)\n}\n",
			"fun f(): Unit {\n    return listOf(1)\n}\n",
			"fun f() {\n    return setOf(1)\n}\n",
			"fun f() {\n    return arrayOf(1)\n}\n",
			"fun f(): Int {\n    return listOf(1)\n}\n",
			"fun f(): String = listOf(1)\n",
			"fun main() {\n    val x: Int = if (true) listOf(1) else 1\n}\n",
			"fun main() {\n    val f: () -> Int = { listOf(1) }\n}\n",
			"fun f(): Int = if (true) listOf(1) else 2\n",
			"fun main() {\n    val x: Int = when (1) {\n        1 -> listOf(1)\n        else -> 2\n    }\n}\n",
			"fun f(): Int {\n    return mapOf(1 to 2)\n}\n",
			"fun f(): Int {\n    return mutableListOf(1)\n}\n",
			"fun f(): Int {\n    return mutableSetOf(1)\n}\n",
			"fun f(): Int {\n    return mutableMapOf(1 to 2)\n}\n",
			"fun g(x: Int): Int = x\nfun f() {\n    return listOf(g(1))\n}\n",
			"fun main() {\n    var x = 1\n    x = listOf(1)\n}\n",
			"fun k(x: Int) {}\nfun main() {\n    k(listOf(1))\n}\n",
			"fun main() {\n    val xs: List<String> = listOf(listOf(1))\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesFail) / sizeof(casesFail[0]); i++) {
			auto res = comp.checkScript(casesFail[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P15b: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		const char *casesPass[] = {
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = if (true) listOf(g(1)) else 1\n    println(a)\n}\n",
			"fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n",
			"fun main() {\n    val a: List<Int> = if (true) listOf(1) else listOf(2)\n    println(a.size)\n}\n",
			"fun main() {\n    val f: () -> Any = { listOf(1) }\n    println(f())\n}\n"
		};

		for (size_t i = 0; i < sizeof(casesPass) / sizeof(casesPass[0]); i++) {
			auto res = comp.checkScript(casesPass[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P15b: Case " << i << " expected compile success but failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP15bCollectionTypeChecking\n";
		} else {
			std::cerr << "Failed testP15bCollectionTypeChecking\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		const char *casesPassP16[] = {
			// Issue A: expression body reading inferred global var
			"val c = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g() = c\nfun main() { println(g()) }\n",
			"val c = 1\nclass A {\n    fun m(): Int = c\n}\nfun main() { println(A().m()) }\n",
			"val c = 1\nfun g(x: Int): Int = c\nfun main() { println(g(1)) }\n",
			"val c = 1\nfun g(): Int = c * 2\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = c + 1\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = if (c > 0) c else 0\nfun main() { println(g()) }\n",
			"var c = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 2.5\nfun g(): Double = c\nfun main() { println(g()) }\n",
			"val c = listOf(1, 2)\nfun g(): List<Int> = c\nfun main() { println(g().size) }\n",
			"val c = listOf(1, 2)\nfun g(): Int = c.size\nfun main() { println(g()) }\n",
			"val c = \"a\".length\nfun g(): Int = c * 2\nfun main() { println(g()) }\n",
			// Issue B: script function shadowing built-in overload
			"fun max(a: Int, b: Int): Int = if (a > b) a + 100 else b + 100\nfun main() { println(max(1, 2)) }\n",
			"fun min(a: Int, b: Int): Int = if (a < b) a - 100 else b - 100\nfun main() { println(min(3, 4)) }\n",
			"fun maxOf(a: Int, b: Int): Int = a + b\nfun main() { println(maxOf(3, 4)) }\n",
			"fun minOf(a: Int, b: Int): Int = a * b\nfun main() { println(minOf(3, 4)) }\n",
			"fun sqrt(x: Int): Int = x * x\nfun main() { println(sqrt(3)) }\n",
			"fun sum(xs: List<Int>): Int = 12\nfun main() { println(sum(listOf(1, 2, 3))) }\n",
			"fun max(a: Int, b: Int, c: Int): Int = a + b + c\nfun main() { println(max(1, 2)) }\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16) / sizeof(casesPassP16[0]); i++) {
			auto res = comp.checkScript(casesPassP16[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16: Case " << i << " expected compile success but failed\n";
			}
		}

		const char *casesFailP16[] = {
			// Issue A invalid cases
			"val c = \"a\"\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c: Int? = 1\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): String = c\nfun main() { println(g()) }\n",
			"val c = listOf(1)\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Int = c.length\nfun main() { println(g()) }\n",
			"val c = 1.5\nfun g(): Int = c\nfun main() { println(g()) }\n",
			"val c = true\nfun g(): String = c\nfun main() { println(g()) }\n",
			"val c = 1\nfun g(): Unit = c\n",
			// Issue B invalid cases: duplicate script functions
			"fun max(a: Int, b: Int): Int = a\nfun max(a: Int, b: Int): Int = b\nfun main() { println(max(1, 2)) }\n",
			"fun max(a: Int, b: Int): Int = a\nfun main() { max(1, \"x\") }\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16) / sizeof(casesFailP16[0]); i++) {
			auto res = comp.checkScript(casesFailP16[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16GlobalVarAndOverload\n";
		} else {
			std::cerr << "Failed testP16GlobalVarAndOverload\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesFailP16b[] = {
			"val a = Array { it }\n",
			"val a = listOf { it }\n",
			"val a = Array(3) { it }\n",
			"val a = List { it }\n",
			"val a = mapOf { it }\n",
			"println(Array { it })\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16b) / sizeof(casesFailP16b[0]); i++) {
			auto res = comp.checkScript(casesFailP16b[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16b: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		const char *casesPassP16b[] = {
			"val a = Array { 1 }\n",
			"val a = Array()\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16b) / sizeof(casesPassP16b[0]); i++) {
			auto res = comp.checkScript(casesPassP16b[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16b: Expected compile success for valid case " << i << " but failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16bTrailingLambdaNoCrash\n";
		} else {
			std::cerr << "Failed testP16bTrailingLambdaNoCrash\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesPassP17[] = {
			"class S<T> { val items = mutableListOf<T>() }\nval s = S<Int>()\n",
			"class S<T> { val items = listOf<T>() }\nval s = S<Int>()\n",
			"class S<T> { val items = ArrayList<T>() }\nval s = S<Int>()\n",
			"class S<K, V> { val m = mutableMapOf<K, V>() }\nval s = S<String, Int>()\n",
			"class S<T> { fun f() { val xs = mutableListOf<T>(); println(xs.size) } }\nS<Int>().f()\n",
			"fun <T> mk(): MutableList<T> = mutableListOf<T>()\nval a = mk<Int>()\nprintln(a)\n",
			"class Stack<T> { private val items = mutableListOf<T>()\nfun push(x: T) { items.add(x) }\nfun pop(): T? = if (items.isEmpty()) null else items.removeAt(items.size - 1) }\nval s = Stack<Int>()\ns.push(1)\nprintln(s.pop())\n",
			"class S<T> { val items = mutableListOf<T>() }\nval s1 = S<Int>()\nval s2 = S<String>()\n",
			"class S<T> { val items = mutableListOf<T>() }\n",
			"class S<T> { val items: MutableList<T> = mutableListOf() }\nval s = S<Int>()\n",
			"class Box<T>\nclass S<T> { val b = Box<T>() }\nval s = S<Int>()\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP17) / sizeof(casesPassP17[0]); i++) {
			auto res = comp.checkScript(casesPassP17[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P17: Expected compile success for valid case " << i << " but failed: "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
			}
		}

		const char *casesFailP17[] = {
			"val a = mutableListOf<Q>()\n",
			"class S<T> { val x: Int = mutableListOf<T>() }\nval s = S<Int>()\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP17) / sizeof(casesFailP17[0]); i++) {
			auto res = comp.checkScript(casesFailP17[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P17: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP17BuiltinGenericCallInGenericClassOrFunc\n";
		} else {
			std::cerr << "Failed testP17BuiltinGenericCallInGenericClassOrFunc\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		const char *casesPassP16c[] = {
			"val pair = 1 to 2\nval (x, y) = pair\n",
			"val p = Pair(1, 2)\nval (x, y) = p\nprintln(x)\n",
			"val t = Triple(1, 2, 3)\nval (a, b, c) = t\n",
			"val xs = listOf(1, 2)\nval (a, b) = xs\n",
			"val (a, b) = \"A\" to 1\nval pair = 1 to 2\nval (x, y) = pair\nval (first, _, third) = [10, 20, 30]\n",
			"fun main() {\nval pair = 1 to 2\nval (x, y) = pair\n}\n",
			"val m = mapOf(\"a\" to 1, \"b\" to 2)\nfor ((k, v) in m) {\nprintln(k)\n}\n",
			"val nested = (1 to 2) to 3\nval (pair, three) = nested\nval (x, y) = pair\nprintln(x)\n",
			"val pair = 1 to 2\nfun test() {\n    val (x, y) = pair\n    println(x)\n}\ntest()\n",
			"val pair = 1 to 2\nval (x, y) = pair\nfun foo(): Int = x\n"
		};

		for (size_t i = 0; i < sizeof(casesPassP16c) / sizeof(casesPassP16c[0]); i++) {
			auto res = comp.checkScript(casesPassP16c[i]);
			if (!res.ok) {
				ok = false;
				std::cerr << "P16c: Expected compile success for valid case " << i << " but failed: "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
			}
		}

		const char *casesFailP16c[] = {
			"val n = 1\nval (a, b) = n\n",
			"val xs = listOf(null)\nprintln(xs[0].length)\n"
		};

		for (size_t i = 0; i < sizeof(casesFailP16c) / sizeof(casesFailP16c[0]); i++) {
			auto res = comp.checkScript(casesFailP16c[i]);
			if (res.ok) {
				ok = false;
				std::cerr << "P16c: Expected compile error for invalid case " << i << " but succeeded\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP16cGlobalDestructureWithoutType\n";
		} else {
			std::cerr << "Failed testP16cGlobalDestructureWithoutType\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		bool ok = true;

		struct CyclicCase {
			const char *name;
			const char *code;
			bool requireCyclicMessage;
		};

		CyclicCase failCases[] = {
			{
				"self_empty",
				"class Square extends Square {}\n",
				true
			},
			{
				"self_ctor_method",
				"class Square extends Square {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"    fun area(): Int { return 0 }\n"
				"}\n",
				true
			},
			{
				"self_no_constructor",
				"@no_constructor class Square extends Square {\n"
				"    fun area(): Int { return 0 }\n"
				"}\n",
				true
			},
			{
				"self_typealias",
				"typealias SquareAlias = Square\n"
				"class Square extends SquareAlias {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n",
				true
			},
			{
				"cycle_2_no_ctor",
				"class A extends B {}\n"
				"class B extends A {}\n",
				false
			},
			{
				"cycle_2_ctor_method",
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n",
				true
			},
			{
				"cycle_3_ctor_method",
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends C {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n"
				"class C extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 3 }\n"
				"}\n",
				true
			},
			{
				"cycle_rho_ctor_method",
				"class D extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 4 }\n"
				"}\n"
				"class A extends B {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 1 }\n"
				"}\n"
				"class B extends A {\n"
				"    constructor() { super() }\n"
				"    fun ping(): Int { return 2 }\n"
				"}\n",
				true
			},
			{
				"generic_self",
				"class Box<T> extends Box<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val b = Box<Int>()\n",
				true
			},
			{
				"generic_cycle_2",
				"class GA<T> extends GB<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"class GB<T> extends GA<T> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val a = GA<Int>()\n",
				true
			},
			{
				"generic_recursive_super",
				"class GR<T> extends GR<Array<T>> {\n"
				"    constructor() { super() }\n"
				"}\n"
				"val r = GR<Int>()\n",
				true
			}
		};

		for (const auto &c : failCases) {
			auto res = comp.checkScript(c.code);
			if (res.ok || res.diagnostics.empty()) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected compile error with diagnostics for '" << c.name << "'\n";
				continue;
			}
			if (c.requireCyclicMessage) {
				bool hasCyclicMsg = false;
				for (const auto &diag : res.diagnostics) {
					if (diag.message.find("Cyclic inheritance") != std::string::npos) {
						hasCyclicMsg = true;
						break;
					}
				}
				if (!hasCyclicMsg) {
					ok = false;
					std::cerr << "CyclicInheritance: Expected 'Cyclic inheritance' message for '" << c.name
					          << "', got '" << res.diagnostics[0].message << "'\n";
				}
			}
		}

		// Reflection traversal safety after a failed cyclic compile
		{
			Autolang::ACompiler reflCycleComp;
			reflCycleComp.setOnError([](std::string_view) {});
			bool compiledCycle = reflCycleComp.compileSource(
			    "class A extends B {\n"
			    "    constructor() { super() }\n"
			    "    fun ping(): Int { return 1 }\n"
			    "}\n"
			    "class B extends A {\n"
			    "    constructor() { super() }\n"
			    "    fun ping(): Int { return 2 }\n"
			    "}\n");
			if (compiledCycle) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected compileSource to fail for 2-class cycle\n";
			}
			uint32_t aId = reflCycleComp.getTypeId("A");
			if (aId != UINT32_MAX) {
				auto members = reflCycleComp.getMembersForType("A");
				uint32_t cnt = reflCycleComp.getMemberCountByType(aId);
				uint32_t pingId = reflCycleComp.getMemberIdByType(aId, "ping");
				(void)members;
				(void)cnt;
				(void)pingId;
			}
		}

		const char *validMultilevel =
			"class Animal {\n"
			"    val name: String\n"
			"    constructor(n: String) {\n"
			"        this.name = n\n"
			"    }\n"
			"    fun speak(): String { return \"...\" }\n"
			"    fun kind(): String { return \"animal\" }\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"class Dog extends Animal {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Woof\" }\n"
			"    @override\n"
			"    fun kind(): String { return \"dog\" }\n"
			"}\n"
			"class Puppy extends Dog {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Yip\" }\n"
			"    @override\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"val a: Animal = Animal(\"A\")\n"
			"val d: Animal = Dog(\"D\")\n"
			"val p: Animal = Puppy(\"P\")\n"
			"val p2: Puppy = Puppy(\"Milo\")\n"
			"assert(a.speak() == \"...\")\n"
			"assert(d.speak() == \"Woof\")\n"
			"assert(p.speak() == \"Yip\")\n"
			"assert(d.kind() == \"dog\")\n"
			"assert(p.kind() == \"dog\")\n"
			"assert(p.legs() == 4)\n"
			"assert(p2.name == \"Milo\")\n";

		const char *validForwardMultilevel =
			"class Puppy extends Dog {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Yip\" }\n"
			"    @override\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"class Dog extends Animal {\n"
			"    constructor(n: String) {\n"
			"        super(n)\n"
			"    }\n"
			"    @override\n"
			"    fun speak(): String { return \"Woof\" }\n"
			"    @override\n"
			"    fun kind(): String { return \"dog\" }\n"
			"}\n"
			"class Animal {\n"
			"    val name: String\n"
			"    constructor(n: String) {\n"
			"        this.name = n\n"
			"    }\n"
			"    fun speak(): String { return \"...\" }\n"
			"    fun kind(): String { return \"animal\" }\n"
			"    fun legs(): Int { return 4 }\n"
			"}\n"
			"val a: Animal = Animal(\"A\")\n"
			"val d: Animal = Dog(\"D\")\n"
			"val p: Animal = Puppy(\"P\")\n"
			"val p2: Puppy = Puppy(\"Milo\")\n"
			"assert(a.speak() == \"...\")\n"
			"assert(d.speak() == \"Woof\")\n"
			"assert(p.speak() == \"Yip\")\n"
			"assert(d.kind() == \"dog\")\n"
			"assert(p.kind() == \"dog\")\n"
			"assert(p.legs() == 4)\n"
			"assert(p2.name == \"Milo\")\n";

		for (const char *src : {validMultilevel, validForwardMultilevel}) {
			auto checkRes = comp.checkScript(src);
			if (!checkRes.ok) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected valid multilevel inheritance to checkScript pass: "
				          << (checkRes.diagnostics.empty() ? "" : checkRes.diagnostics[0].message) << "\n";
			}
			Autolang::ACompiler runComp;
			runComp.setLimitOpcodeCount(1000000);
			runComp.setMaxManagedMemory(1024 * 1024);
			if (!runComp.compileSource(src)) {
				ok = false;
				std::cerr << "CyclicInheritance: Expected valid multilevel inheritance to compile: "
				          << runComp.getLastError() << "\n";
			} else {
				runComp.run();
				if (runComp.hasException()) {
					ok = false;
					std::cerr << "CyclicInheritance: Runtime exception in multilevel inheritance: "
					          << runComp.getException() << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testCyclicAndMultilevelInheritance\n";
		} else {
			std::cerr << "Failed testCyclicAndMultilevelInheritance\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		comp.setShowWarnings(false);
		std::string allErrors;
		comp.setOnError([&](std::string_view err) {
			if (!allErrors.empty()) allErrors += "\n";
			allErrors += err;
		});
		bool ok = true;

		const char *preloadScript =
			"@import(\"std/date\")\n"
			"@import(\"std/http\")\n"
			"@import(\"std/json\")\n"
			"@import(\"std/math\")\n"
			"@import(\"std/regex\")\n"
			"@import(\"std/time\")\n";

		if (!comp.compile("init_preload.al", "")) {
			ok = false;
			std::cerr << "GenericTypealiasCast: init_preload failed: " << allErrors << "\n";
		}

		for (int round = 0; round < 5 && ok; ++round) {
			const char *okScripts[] = {
				"fun f() {\n}\n",
				"fun fX(v: Int) {\n}\n",
				"fun f(v: Int) {\n}\n"
			};
			for (const char *s : okScripts) {
				allErrors.clear();
				if (!comp.compile("reflection_preload.al", preloadScript) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: preload failed: " << allErrors << "\n";
					break;
				}
				allErrors.clear();
				if (!comp.compile("script.al", s) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: valid script failed: " << allErrors << "\n";
					break;
				}
			}

			const char *badScripts[] = {
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: AdaaiProbeClass = adaaiProbeArgR!!\n"
				"}\n",
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: Int = adaaiProbeArgR\n"
				"}\n",
				"class AdaaiProbeClass\n"
				"fun adaaiProbeArg(x: Any) {\n"
				"    val adaaiProbeArgR = x as? List\n"
				"    val z: Int? = adaaiProbeArgR\n"
				"}\n"
			};
			for (size_t idx = 0; idx < sizeof(badScripts) / sizeof(badScripts[0]); ++idx) {
				allErrors.clear();
				if (!comp.compile("reflection_preload.al", preloadScript) || comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: preload before bad failed: " << allErrors << "\n";
					break;
				}
				allErrors.clear();
				bool compiled = comp.compile("script.al", badScripts[idx]);
				if (compiled || !comp.hasError()) {
					ok = false;
					std::cerr << "GenericTypealiasCast: expected error for bare 'as? List' case " << idx << "\n";
					break;
				}
				if (allErrors.find("expects") == std::string::npos ||
				    allErrors.find("type argument") == std::string::npos ||
				    allErrors.find("found 'Int'") != std::string::npos) {
					ok = false;
					std::cerr << "GenericTypealiasCast: unexpected error message for case " << idx
					          << ": " << allErrors << "\n";
					break;
				}
			}
		}

		const char *otherGenericAliases[] = {
			"fun f(x: Any) { val n = x as List }\n",
			"fun f(x: Any) { val n = x is List }\n",
			"fun f(x: Any) { val n = x as? MutableList }\n",
			"fun f(x: Any) { val n = x as? HashMap }\n",
			"fun f(x: Any) { val n = x as? Optional }\n"
		};
		for (const char *code : otherGenericAliases) {
			allErrors.clear();
			if (comp.compile("alias_err.al", code) || !comp.hasError()) {
				ok = false;
				std::cerr << "GenericTypealiasCast: expected compile error for: " << code << "\n";
			} else if (allErrors.find("expects") == std::string::npos) {
				ok = false;
				std::cerr << "GenericTypealiasCast: expected 'expects' in error, got: " << allErrors << "\n";
			}
		}

		const char *validAliases =
			"typealias MyAlias = Int\n"
			"typealias MyArr = Array<Int>\n"
			"fun f(x: Any): Int? {\n"
			"    val a = x as? IntArray\n"
			"    val b = x as? Double\n"
			"    val c = x as? MyAlias\n"
			"    val d = x as? MyArr\n"
			"    if (a != null && d != null) return d.size()\n"
			"    return c\n"
			"}\n"
			"assert(f(42) == 42)\n"
			"assert(f([1, 2, 3]) == 3)\n";
		allErrors.clear();
		if (!comp.compileAndRun("valid_aliases.al", validAliases) || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "GenericTypealiasCast: valid non-generic typealiases failed: " << allErrors << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGenericTypealiasCastAfterRefresh\n";
		} else {
			std::cerr << "Failed testGenericTypealiasCastAfterRefresh\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct InheritSiblingCase {
			const char *name;
			const char *code;
		};
		const std::vector<InheritSiblingCase> cases = {
			{
				"sibling_override_basic_before_pro",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
assert(BasicPlan().limit() == 100, "BasicPlan().limit() must be 100")
)###"
			},
			{
				"sibling_override_both_calls",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val b = BasicPlan()
val p = ProPlan()
assert(b.limit() == 100, "BasicPlan limit must be 100")
assert(p.limit() == 500, "ProPlan limit must be 500")
assert(ProPlan().limit() == 500, "ProPlan temp limit must be 500")
assert(BasicPlan().limit() == 100, "BasicPlan temp limit must be 100")
)###"
			},
			{
				"sibling_override_array_polymorphism",
				R"###(
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val plans: Array<Plan> = [BasicPlan(), ProPlan(), Plan()]
assert(plans[0].limit() == 100, "plans[0] BasicPlan must be 100")
assert(plans[1].limit() == 500, "plans[1] ProPlan must be 500")
assert(plans[2].limit() == 100, "plans[2] Plan must be 100")
var total = 0
for (item in plans) {
    total += item.limit()
}
assert(total == 700, "sum of polymorphic limits must be 700")
)###"
			},
			{
				"sibling_override_three_subclasses_orders",
				R"###(
class BaseA {
    fun value(): Int = 10
}
class PlainA1 extends BaseA {
    constructor() { super() }
}
class OverA extends BaseA {
    constructor() { super() }
    override fun value(): Int = 99
}
class PlainA2 extends BaseA {
    constructor() { super() }
}

class BaseB {
    fun value(): Int = 20
}
class PlainB1 extends BaseB {
    constructor() { super() }
}
class PlainB2 extends BaseB {
    constructor() { super() }
}
class OverB extends BaseB {
    constructor() { super() }
    override fun value(): Int = 88
}

class BaseC {
    fun value(): Int = 30
}
class OverC extends BaseC {
    constructor() { super() }
    override fun value(): Int = 77
}
class PlainC1 extends BaseC {
    constructor() { super() }
}
class PlainC2 extends BaseC {
    constructor() { super() }
}

assert(PlainA1().value() == 10 && OverA().value() == 99 && PlainA2().value() == 10, "order plain-over-plain")
assert(PlainB1().value() == 20 && PlainB2().value() == 20 && OverB().value() == 88, "order plain-plain-over")
assert(OverC().value() == 77 && PlainC1().value() == 30 && PlainC2().value() == 30, "order over-plain-plain")
)###"
			},
			{
				"multilevel_vtable_no_slot_collision",
				R"###(
class A {
    fun f(): Int = 1
    fun g(): Int = 10
}
class B extends A {
    constructor() { super() }
    override fun f(): Int = 2
    fun bOnly(): Int = 20
}
class B1 extends B {
    constructor() { super() }
    override fun bOnly(): Int = 21
}
class B2 extends B {
    constructor() { super() }
}
class C extends A {
    constructor() { super() }
    override fun g(): Int = 30
}
val arr: Array<A> = [A(), B(), B1(), B2(), C()]
assert(arr[0].f() == 1 && arr[0].g() == 10, "A virtuals")
assert(arr[1].f() == 2 && arr[1].g() == 10, "B virtuals")
assert(arr[2].f() == 2 && arr[2].g() == 10, "B1 virtuals")
assert(arr[3].f() == 2 && arr[3].g() == 10, "B2 virtuals")
assert(arr[4].f() == 1 && arr[4].g() == 30, "C virtuals")
val bs: Array<B> = [B(), B1(), B2()]
assert(bs[0].bOnly() == 20 && bs[1].bOnly() == 21 && bs[2].bOnly() == 20, "B hierarchy bOnly virtuals")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "InheritSiblingOverride failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testInheritSiblingOverride\n";
		} else {
			std::cerr << "Failed testInheritSiblingOverride\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct GenericConcreteReturnCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		const std::vector<GenericConcreteReturnCase> cases = {
			{
				"indices_int_then_string_loop",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
for (k in a.indices()) {
    println(k)
}
for (i in d.indices()) {
    println(i)
}
)###",
				"0\n1\n0\n1\n"
			},
			{
				"indices_string_then_int_inference",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
val x = d.indices()
val y = a.indices()
println(x.size() + y.size())
)###",
				"4\n"
			},
			{
				"indices_string_then_int_loop",
				R"###(
val d = ["R", "U"]
val a = [1, 2]
for (i in d.indices()) {
    println(i)
}
for (k in a.indices()) {
    println(k)
}
)###",
				"0\n1\n0\n1\n"
			},
			{
				"indices_nested_loops",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
for (k in a.indices()) {
    for (i in d.indices()) {
        println("$k:$i")
    }
}
)###",
				"0:0\n0:1\n1:0\n1:1\n"
			},
			{
				"indices_in_function_with_array_int_param",
				R"###(
fun sumIndices(arr: Array<Int>): Int {
    var total = 0
    for (k in arr.indices()) {
        total += k
    }
    val idx = arr.indices()
    return total + idx.size()
}
val a = [10, 20, 30]
val d = ["R", "U"]
val s1 = sumIndices(a)
var s2 = 0
for (i in d.indices()) {
    s2 += i
}
val di = d.indices()
println(s1 + s2 + di.size())
)###",
				"9\n"
			},
			{
				"indices_int_string_float_same_script",
				R"###(
val a = [1, 2]
val d = ["R", "U"]
val f = [1.5, 2.5, 3.5]
val ia = a.indices()
val id = d.indices()
val ifl = f.indices()
var sum = 0
for (i in a.indices()) { sum += i }
for (i in d.indices()) { sum += i }
for (i in f.indices()) { sum += i }
println("${ia.size()} ${id.size()} ${ifl.size()} $sum")
)###",
				"2 2 3 5\n"
			},
			{
				"stdlib_and_user_generic_concrete_returns",
				R"###(
class Box<T>(val v: T) {
    fun nums(): Array<Int> = [1, 2]
    fun emptyNums(): Array<Int> {
        return []
    }
    fun info(): Map<String, Int> = mapOf("a" to 1)
}
val b1 = Box<Int>(1)
val b2 = Box<String>("a")
val bn1 = b1.nums()
val bn2 = b2.nums()
val be1 = b1.emptyNums()
val be2 = b2.emptyNums()
val bm1 = b1.info()
val bm2 = b2.info()
assert(bn1.size() + bn2.size() == 4, "Box.nums() must work across specializations")
assert(be1.size() + be2.size() == 0, "Box.emptyNums() must infer [] from Array<Int>")
assert(bm1.size() + bm2.size() == 2, "Box.info() must work across specializations")

val p1 = Pair<Int, Int>(1, 2)
val p2 = Pair<String, String>("a", "b")
val pl1 = p1.toList()
val pl2 = p2.toList()
assert(pl1.size() + pl2.size() == 4, "Pair.toList() must work across specializations")

val t1 = Triple<Int, Int, Int>(1, 2, 3)
val t2 = Triple<String, String, String>("a", "b", "c")
val tl1 = t1.toList()
val tl2 = t2.toList()
assert(tl1.size() + tl2.size() == 6, "Triple.toList() must work across specializations")

val m1 = mapOf("a" to 1, "b" to 2)
val m2 = mapOf(1 to "x", 2 to "y")
val mk1 = m1.keys()
val mk2 = m2.keys()
val mv1 = m1.values()
val mv2 = m2.values()
val me1 = m1.entries()
val me2 = m2.entries()
val ml1 = m1.toList()
val ml2 = m2.toList()
assert(mk1.size() + mk2.size() + mv1.size() + mv2.size() == 8, "Map keys/values must work")
assert(me1.size() + me2.size() + ml1.size() + ml2.size() == 8, "Map entries/toList must work")

val s1 = setOf(3, 1, 2)
val s2 = setOf("b", "a")
val sa1 = s1.toArray()
val sa2 = s2.toArray()
val sl1 = s1.toList()
val sl2 = s2.toList()
val ss1 = s1.sorted()
val ss2 = s2.sorted()
assert(sa1.size() + sa2.size() + sl1.size() + sl2.size() + ss1.size() + ss2.size() == 15, "Set methods must work")

val arr1 = [10, 20, 30]
val arr2 = ["x", "y", "z"]
val as1 = arr1.toSet()
val as2 = arr2.toSet()
val ac1 = arr1.chunked(2)
val ac2 = arr2.chunked(2)
val aw1 = arr1.withIndex()
val aw2 = arr2.withIndex()
val az1 = arr1.zipWithNext()
val az2 = arr2.zipWithNext()
val ap1 = arr1.partition { it > 15 }
val ap2 = arr2.partition { it == "x" }
val slc1 = arr1.slice(arr1.indices())
val slc2 = arr2.slice(arr2.indices())
assert(as1.size() + as2.size() == 6, "Array.toSet must work")
assert(ac1.size() + ac2.size() == 4, "Array.chunked must work")
assert(aw1.size() + aw2.size() == 6, "Array.withIndex must work")
assert(az1.size() + az2.size() == 4, "Array.zipWithNext must work")
assert(ap1.first.size() + ap2.first.size() == 3, "Array.partition must work")
assert(slc1.size() + slc2.size() == 6, "Array.slice(indices()) must work")
println("OK")
)###",
				"OK\n"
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
			// Normalize CRLF if any
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "GenericConcreteReturn failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGenericConcreteReturnTypes\n";
		} else {
			std::cerr << "Failed testGenericConcreteReturnTypes\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const std::string missingRetCode =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun test(bag: Bag?): Int {\n"
		    "\n"
		    "val _adaai_p13_v = bag?.items ?: []\n"
		    "\n"
		    "}\n";

		// 1. typeOf on local val and on Elvis expression inside missing-return body
		auto tLocal = comp.typeOf(missingRetCode, 5, 17);
		if (!tLocal.has_value() || tLocal->name != "Array" || tLocal->nullable ||
		    tLocal->inputs.size() != 1 || tLocal->inputs[0].name != "It" || tLocal->inputs[0].nullable) {
			ok = false;
			std::cerr << "MissingReturn typeOf(5, 17) expected Array<It>, got "
			          << (tLocal.has_value() ? tLocal->name : "<null>") << "\n";
		}

		auto tElvis = comp.typeOf(missingRetCode, 5, 37);
		if (!tElvis.has_value() || tElvis->name != "Array" || tElvis->nullable ||
		    tElvis->inputs.size() != 1 || tElvis->inputs[0].name != "It" || tElvis->inputs[0].nullable) {
			ok = false;
			std::cerr << "MissingReturn typeOf(5, 37) expected Array<It>, got "
			          << (tElvis.has_value() ? tElvis->name : "<null>") << "\n";
		}

		// 2. scopeAt and getScriptSymbols inside/on missing-return script
		auto sc = comp.scopeAt(missingRetCode, 6, 1);
		bool foundBagParam = false;
		bool foundLocalV = false;
		for (const auto &v : sc) {
			if (v.name == "bag" && v.type.name == "Bag" && v.type.nullable) {
				foundBagParam = true;
			}
			if (v.name == "_adaai_p13_v" && v.type.name == "Array" && !v.type.nullable &&
			    v.type.inputs.size() == 1 && v.type.inputs[0].name == "It") {
				foundLocalV = true;
			}
		}
		if (!foundBagParam || !foundLocalV) {
			ok = false;
			std::cerr << "MissingReturn scopeAt missing expected vars (bag=" << foundBagParam
			          << ", _adaai_p13_v=" << foundLocalV << ")\n";
		}

		auto syms = comp.getScriptSymbols(missingRetCode);
		if (!syms.has_value()) {
			ok = false;
			std::cerr << "MissingReturn getScriptSymbols returned null\n";
		} else {
			bool foundIt = false, foundBag = false, foundTest = false;
			for (const auto &c : syms->classes) {
				if (c.name == "It") foundIt = true;
				if (c.name == "Bag") foundBag = true;
			}
			for (const auto &f : syms->functions) {
				if (f.name == "test") foundTest = true;
			}
			if (!foundIt || !foundBag || !foundTest) {
				ok = false;
				std::cerr << "MissingReturn getScriptSymbols missing symbols\n";
			}
		}

		// 3. checkScript still reports missing return unchanged
		auto chkMissingOnly = comp.checkScript(missingRetCode);
		if (chkMissingOnly.ok || chkMissingOnly.diagnostics.size() != 1) {
			ok = false;
			std::cerr << "MissingReturn checkScript expected 1 diagnostic, got "
			          << chkMissingOnly.diagnostics.size() << "\n";
		} else {
			const auto &d = chkMissingOnly.diagnostics[0];
			if (d.line != 3 || d.col != 1 || d.code != "SYNTAX" ||
			    d.message != "Function test is missing a return statement") {
				ok = false;
				std::cerr << "MissingReturn checkScript diagnostic mismatch: line=" << d.line
				          << " col=" << d.col << " code=" << d.code << " msg=" << d.message << "\n";
			}
		}

		// 4. Loop variable & smart cast inside missing-return body
		const std::string loopCode =
		    "data class It(val pid: String)\n"
		    "fun test(its: Array<It>): Int {\n"
		    "    for (item in its) {\n"
		    "        val e = item\n"
		    "    }\n"
		    "}\n";
		auto tLoopDecl = comp.typeOf(loopCode, 3, 14);
		auto tLoopUse = comp.typeOf(loopCode, 4, 21);
		if (!tLoopDecl.has_value() || tLoopDecl->name != "It" || tLoopDecl->nullable ||
		    !tLoopUse.has_value() || tLoopUse->name != "It" || tLoopUse->nullable) {
			ok = false;
			std::cerr << "MissingReturn loop variable typeOf failed\n";
		}

		const std::string smartCastCode =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun test(bag: Bag?): Int {\n"
		    "    if (bag != null) {\n"
		    "        val items = bag.items\n"
		    "    }\n"
		    "}\n";
		auto tSmartItems = comp.typeOf(smartCastCode, 5, 18);
		auto tSmartBag = comp.typeOf(smartCastCode, 5, 24);
		if (!tSmartItems.has_value() || tSmartItems->name != "Array" ||
		    tSmartItems->inputs.size() != 1 || tSmartItems->inputs[0].name != "It" ||
		    !tSmartBag.has_value() || tSmartBag->name != "Bag" || tSmartBag->nullable) {
			ok = false;
			std::cerr << "MissingReturn smart cast typeOf failed\n";
		}

		// 5. checkScript reports BOTH missing return AND body diagnostic (Elvis mismatch)
		const std::string elvisErrMissingRet =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun get(bag: Bag?): Array<It> {\n"
		    "    val x: Array<It> = bag?.items ?: 5\n"
		    "}\n";
		const std::string elvisErrUnit =
		    "data class It(val pid: String)\n"
		    "class Bag(val items: Array<It>)\n"
		    "fun get(bag: Bag?) {\n"
		    "    val x: Array<It> = bag?.items ?: 5\n"
		    "}\n";
		auto chkElvisMissing = comp.checkScript(elvisErrMissingRet);
		auto chkElvisUnit = comp.checkScript(elvisErrUnit);
		if (chkElvisMissing.ok || chkElvisUnit.ok ||
		    chkElvisUnit.diagnostics.size() != 1 ||
		    chkElvisMissing.diagnostics.size() != 2) {
			ok = false;
			std::cerr << "MissingReturn + Elvis error count mismatch: missing="
			          << chkElvisMissing.diagnostics.size()
			          << " unit=" << chkElvisUnit.diagnostics.size() << "\n";
		} else {
			const auto &d0 = chkElvisMissing.diagnostics[0];
			const auto &d1 = chkElvisMissing.diagnostics[1];
			const auto &du = chkElvisUnit.diagnostics[0];
			if (d0.line != 3 || d0.col != 1 || d0.code != "SYNTAX" ||
			    d0.message != "Function get is missing a return statement" ||
			    d1.line != du.line || d1.col != du.col ||
			    d1.endLine != du.endLine || d1.endCol != du.endCol ||
			    d1.code != du.code || d1.message != du.message) {
				ok = false;
				std::cerr << "MissingReturn + Elvis diagnostics mismatch\n";
			}
		}

		// 6. checkScript reports BOTH missing return AND body diagnostic (type mismatch)
		const std::string assignErrMissingRet =
		    "fun get(): Int {\n"
		    "    val y: Int = \"a\"\n"
		    "}\n";
		const std::string assignErrUnit =
		    "fun get() {\n"
		    "    val y: Int = \"a\"\n"
		    "}\n";
		auto chkAssignMissing = comp.checkScript(assignErrMissingRet);
		auto chkAssignUnit = comp.checkScript(assignErrUnit);
		if (chkAssignMissing.ok || chkAssignUnit.ok ||
		    chkAssignUnit.diagnostics.size() != 1 ||
		    chkAssignMissing.diagnostics.size() != 2) {
			ok = false;
			std::cerr << "MissingReturn + Int=String error count mismatch: missing="
			          << chkAssignMissing.diagnostics.size()
			          << " unit=" << chkAssignUnit.diagnostics.size() << "\n";
		} else {
			const auto &d0 = chkAssignMissing.diagnostics[0];
			const auto &d1 = chkAssignMissing.diagnostics[1];
			const auto &du = chkAssignUnit.diagnostics[0];
			if (d0.line != 1 || d0.col != 1 || d0.code != "SYNTAX" ||
			    d0.message != "Function get is missing a return statement" ||
			    d1.line != du.line || d1.col != du.col ||
			    d1.endLine != du.endLine || d1.endCol != du.endCol ||
			    d1.code != du.code || d1.message != du.message) {
				ok = false;
				std::cerr << "MissingReturn + Int=String diagnostics mismatch\n";
			}
		}

		// getScriptSymbols still returns null when body has a real semantic error
		if (comp.getScriptSymbols(assignErrMissingRet).has_value()) {
			ok = false;
			std::cerr << "MissingReturn + body error getScriptSymbols expected null\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testTypeOfMissingReturn\n";
		} else {
			std::cerr << "Failed testTypeOfMissingReturn\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const std::string decls =
		    "class P { val id: String = \"a\"; val keeperId: String = \"k\" }\n"
		    "val n = 1\n";
		auto hasName = [](const std::vector<Autolang::VarMeta> &vars, const char *name) {
			for (const auto &v : vars)
				if (v.name == name)
					return true;
			return false;
		};
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			const std::string code = decls +
			                         "when {\n"
			                         "    n == 0 -> {\n"
			                         "        val t: P? = P()\n"
			                         "        println(t)\n"
			                         "    }\n"
			                         "    else -> {\n"
			                         "        val u = P()\n"
			                         "        println(u)\n"
			                         "    }\n"
			                         "}\n";
			auto inFirst = comp.scopeAt(code, 6, 9);
			auto inElse = comp.scopeAt(code, 10, 9);
			if (!hasName(inFirst, "t") || !hasName(inElse, "u") || hasName(inElse, "t")) {
				ok = false;
				std::cerr << "WhenBranchScope: scopeAt t(first)=" << hasName(inFirst, "t")
				          << " u(else)=" << hasName(inElse, "u") << " t(else)=" << hasName(inElse, "t") << "\n";
			}
		}
		{
			// Unknown member followed by `?:`: completions repair the line and
			// must still find the type of the branch local `t`
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			const std::string code = decls +
			                         "when {\n"
			                         "    n == 0 -> {\n"
			                         "        val t: P? = P()\n"
			                         "        val z = t?.penId ?: \"\"\n";
			comp.analyze("input.al", code);
			auto items = comp.getCompletions("input.al", 6, 20);
			bool hasKeeper = false;
			for (const auto &it : items)
				if (it.label == "keeperId")
					hasKeeper = true;
			if (!hasKeeper) {
				ok = false;
				std::cerr << "WhenBranchScope: completions after `t?.` in a when branch miss keeperId ("
				          << items.size() << " items)\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testWhenBranchScope\n";
		} else {
			std::cerr << "Failed testWhenBranchScope\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		const std::string whenCode =
		    "val s = \"ab\"\n"
		    "val q = \"a\"\n"
		    "val r = when (s) {\n"
		    "    \"${q}b\" -> 1\n"
		    "    else -> 2\n"
		    "}\n"
		    "val s2 = \"xy\"\n"
		    "val r2 = when (s2) {\n"
		    "    \"${q}b\" -> 1\n"
		    "    \"${q}c\", \"x${\"y\"}\" -> 3\n"
		    "    else -> 2\n"
		    "}\n"
		    "val n = 3\n"
		    "val r3 = when (n) {\n"
		    "    1 + 2 -> 10\n"
		    "    else -> 20\n"
		    "}\n"
		    "println(\"${r} ${r2} ${r3}\")\n";

		auto chk = comp.checkScript(whenCode);
		if (!chk.ok || !chk.diagnostics.empty()) {
			ok = false;
			std::cerr << "WhenTemplate checkScript failed\n";
			for (const auto &d : chk.diagnostics) {
				std::cerr << "  " << d.line << ":" << d.col << " " << d.message << "\n";
			}
		}

		comp.refresh();
		std::ostringstream captured;
		std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
		bool ran = comp.compileAndRun("when_template.al", whenCode.c_str());
		std::cerr.rdbuf(oldCerr);
		std::string actualOut = captured.str();
		actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
		if (!ran || comp.hasError() || comp.hasException() || actualOut != "1 3 10\n") {
			ok = false;
			std::cerr << "WhenTemplate run failed: ran=" << ran << " out=" << actualOut << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testWhenTemplateCondition\n";
		} else {
			std::cerr << "Failed testWhenTemplateCondition\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::vector<std::string> errors;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });
		comp.setShowWarnings(false);

		struct InvalidClassValCase {
			const char *name;
			const char *code;
			uint32_t expectedLine;
			uint32_t expectedCol;
			const char *expectedClass;
		};

		const std::vector<InvalidClassValCase> invalidCases = {
		    {"user_class_val", "class Patron(val id: String)\nval p = Patron\nprintln(\"after\")", 2, 9, "Patron"},
		    {"builtin_math_val", "val m = Math\nprintln(\"after\")", 1, 9, "Math"},
		    {"array_literal", "class Patron(val id: String)\nval a = [Patron]\nprintln(\"after\")", 2, 10, "Patron"},
		    {"return_stmt", "class Patron(val id: String)\nfun f(): Any { return Patron }\nf()", 2, 23, "Patron"},
		    {"lambda_body", "class Patron(val id: String)\nval f = { Patron }", 2, 11, "Patron"},
		    {"call_arg", "class Patron(val id: String)\nprintln(Patron)", 2, 9, "Patron"},
		    {"pair_operand", "class Patron(val id: String)\nval p = Patron to 1", 2, 9, "Patron"},
		    {"scope_fun", "class Patron(val id: String)\nPatron.let { 1 }", 2, 1, "Patron"},
		};

		for (const auto &tc : invalidCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.size() != 1) {
				ok = false;
				std::cerr << "ClassAsValue checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			} else {
				const auto &d = chk.diagnostics[0];
				if (d.line != tc.expectedLine || d.col != tc.expectedCol ||
				    d.message.find(tc.expectedClass) == std::string::npos ||
				    d.message.find("cannot be used as a value") == std::string::npos) {
					ok = false;
					std::cerr << "ClassAsValue diag mismatch for " << tc.name
					          << ": line=" << d.line << " col=" << d.col
					          << " msg=" << d.message << "\n";
				}
			}

			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("class_as_value.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "ClassAsValue compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException()
				          << " exc=" << comp.getException() << "\n";
			}
			if (errors.empty() || errors[0].find("cannot be used as a value") == std::string::npos) {
				ok = false;
				std::cerr << "ClassAsValue compileAndRun missing readable error for " << tc.name << "\n";
			}
		}

		// Valid class usages must still compile and run
		const char *validCode = R"###(
class Patron(val id: String)
class C {
    static fun f(): Int = 42
}
val floored = Math.floor(1.5)
val staticVal = C.f()
val p = Patron("a")
val x: Any = p
val isPatron = x is Patron
val asPatron = x as Patron
val arr: Array<Patron> = []
arr.push(p)
assert(floored == 1.0, "Math.floor(1.5)")
assert(staticVal == 42, "C.f()")
assert(p.id == "a", "Patron ctor")
assert(isPatron, "x is Patron")
assert(asPatron.id == "a", "x as Patron")
assert(arr.size() == 1 && arr[0].id == "a", "Array<Patron>")
)###";
		comp.refresh();
		errors.clear();
		auto validChk = comp.checkScript(validCode);
		if (!validChk.ok || !validChk.diagnostics.empty()) {
			ok = false;
			std::cerr << "ClassAsValue valid checkScript failed\n";
		}
		comp.refresh();
		errors.clear();
		bool validRan = comp.compileAndRun("class_as_value_valid.al", validCode);
		if (!validRan || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "ClassAsValue valid run failed\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testClassAsValueRejected\n";
		} else {
			std::cerr << "Failed testClassAsValueRejected\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::vector<std::string> errors;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });
		comp.setShowWarnings(false);

		struct ValidUnitCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};

		const std::vector<ValidUnitCase> validUnitCases = {
		    {"when_else_unit",
		     "val ch = 1\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln(\"ok\")",
		     "1\nok\n"},
		    {"when_else_unit_taken",
		     "val ch = 3\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_branch_1_unit",
		     "val ch = 1\nwhen (ch) {\n    1 -> Unit\n    else -> println(2)\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_fn",
		     "fun f(x: Int) {\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_block",
		     "if (true) {\n    val ch = 2\n    when (ch) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_lambda",
		     "val f: (Int) -> Unit = { x ->\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"when_last_in_inferred_lambda",
		     "val f = { x: Int ->\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln(\"ok\")",
		     "ok\n"},
		    {"if_else_stmt_unit",
		     "val c = true\nif (c) Unit else println(1)\nprintln(\"ok\")",
		     "ok\n"},
		    {"if_block_stmt_unit",
		     "val c = true\nif (c) { Unit }\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_implicit",
		     "fun f() {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_declared_unit",
		     "fun f(): Unit {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"return_unit_declared_void",
		     "fun f(): Void {\n    return Unit\n}\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"expr_fn_unit",
		     "fun f() = Unit\nf()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_unit_typed",
		     "val g: () -> Unit = { Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_unit_inferred",
		     "val g = { Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		    {"lambda_return_unit",
		     "val g: () -> Unit = { return Unit }\ng()\nprintln(\"ok\")",
		     "ok\n"},
		};

		for (const auto &tc : validUnitCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (!chk.ok || !chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Unit valid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}

			comp.refresh();
			errors.clear();
			std::ostringstream oss;
			auto *oldBuf = std::cerr.rdbuf(oss.rdbuf());
			bool ran = comp.compileAndRun("unit_valid.al", tc.code);
			std::cerr.rdbuf(oldBuf);
			std::string actualOut = oss.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "Unit valid run failed for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " exc=" << comp.getException() << "\n";
			} else if (actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "Unit valid output mismatch for " << tc.name
				          << ": got=[" << actualOut << "] expected=[" << tc.expectedOut << "]\n";
			}
		}

		struct InvalidUnitCase {
			const char *name;
			const char *code;
		};
		const std::vector<InvalidUnitCase> invalidUnitCases = {
		    {"val_unit", "val u = Unit\nprintln(u)"},
		    {"any_unit", "val x: Any = Unit"},
		    {"println_unit", "println(Unit)"},
		    {"array_unit", "val a = [Unit]"},
		    {"return_unit_any", "fun f(): Any { return Unit }\nprintln(f())"},
		    {"return_unit_int", "fun f(): Int { return Unit }"},
		    {"unit_let", "Unit.let { 1 }"},
		    {"lambda_any_return_unit", "val g: () -> Any = { return Unit }"},
		    {"void_class_as_val", "val v = Void"},
		};
		for (const auto &tc : invalidUnitCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.size() != 1) {
				ok = false;
				std::cerr << "Unit invalid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}
			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("unit_invalid.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException() || errors.empty()) {
				ok = false;
				std::cerr << "Unit invalid compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnitExpressionAndRejection\n";
		} else {
			std::cerr << "Failed testUnitExpressionAndRejection\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		std::vector<std::string> errors;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) { errors.emplace_back(msg); });

		struct ThrowValidCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		const std::vector<ThrowValidCase> validThrowCases = {
		    {"throw_any_expr_body",
		     "fun h(): Any = throw Exception(\"a\")\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n"
		     "println(\"ok\")\n",
		     "caught\nok\n"},
		    {"throw_any_return",
		     "fun h(): Any {\n"
		     "    return throw Exception(\"a\")\n"
		     "}\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n"
		     "println(\"ok\")\n",
		     "caught\nok\n"},
		    {"throw_try_any_expr_body",
		     "fun h(): Any = try { throw Exception(\"a\") } catch (e: Exception) { throw Exception(\"b\") }\n"
		     "try {\n"
		     "    h()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_elvis",
		     "val s: String? = null\n"
		     "try {\n"
		     "    val t = s ?: throw Exception(\"x\")\n"
		     "    println(t)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_elvis_if",
		     "val x: Int? = null\n"
		     "try {\n"
		     "    val t: Int = x ?: if (true) throw Exception(\"x\") else throw Exception(\"y\")\n"
		     "    println(t)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_call_arg_any",
		     "fun f(x: Any) { println(x) }\n"
		     "try {\n"
		     "    f(throw Exception(\"a\"))\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_closure_return_any",
		     "val f: () -> Any = { return throw Exception(\"a\") }\n"
		     "try {\n"
		     "    f()\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_closure_return_int",
		     "val f: () -> Int = { return throw Exception(\"a\") }\n"
		     "try {\n"
		     "    println(f())\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_pair",
		     "try {\n"
		     "    val p = 1 to throw Exception(\"a\")\n"
		     "    println(p)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_array",
		     "try {\n"
		     "    val a = [throw Exception(\"a\")]\n"
		     "    println(a)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_array_typed_any",
		     "try {\n"
		     "    val a: Array<Any> = [throw Exception(\"a\")]\n"
		     "    println(a)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_set",
		     "try {\n"
		     "    val s: Set<Any> = setOf(throw Exception(\"a\"))\n"
		     "    println(s)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_map",
		     "try {\n"
		     "    val m: Map<Any, Any> = mapOf(1 to throw Exception(\"a\"))\n"
		     "    println(m)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_implicit_conv",
		     "class Box {\n"
		     "    val v: Any = 0\n"
		     "    @implicit constructor(v: Any) { this.v = v }\n"
		     "}\n"
		     "fun g(b: Box) { println(b.v) }\n"
		     "try {\n"
		     "    g(throw Exception(\"a\"))\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		    {"throw_implicit_conv_return",
		     "class Box {\n"
		     "    val v: Any = 0\n"
		     "    @implicit constructor(v: Any) { this.v = v }\n"
		     "}\n"
		     "fun g(): Box = throw Exception(\"a\")\n"
		     "try {\n"
		     "    println(g().v)\n"
		     "} catch (e: Exception) {\n"
		     "    println(\"caught\")\n"
		     "}\n",
		     "caught\n"},
		};

		for (const auto &tc : validThrowCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (!chk.ok || !chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Throw valid checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}

			comp.refresh();
			errors.clear();
			std::ostringstream oss;
			auto *oldBuf = std::cerr.rdbuf(oss.rdbuf());
			bool ran = comp.compileAndRun("throw_valid.al", tc.code);
			std::cerr.rdbuf(oldBuf);
			std::string actualOut = oss.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "Throw valid run failed for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " exc=" << comp.getException() << "\n";
			} else if (actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "Throw valid output mismatch for " << tc.name
				          << ": got=[" << actualOut << "] expected=[" << tc.expectedOut << "]\n";
			}
		}

		struct ThrowRejectedCase {
			const char *name;
			const char *code;
		};
		const std::vector<ThrowRejectedCase> rejectedCases = {
		    {"return_q_any", "fun q() {}\nfun p(): Any {\n    return q()\n}\nprintln(p())\n"},
		    {"throw_int_expr_body", "fun h(): Int = throw Exception(\"a\")\n"},
		    {"throw_int_return", "fun h(): Int {\n    return throw Exception(\"a\")\n}\n"},
		    {"call_q_any", "fun q() {}\nfun f(x: Any) { println(x) }\nf(q())\n"},
		    {"pair_q", "fun q() {}\nval p = 1 to q()\n"},
		    {"array_q", "fun q() {}\nval a = [q()]\n"},
		    {"set_q", "fun q() {}\nval s = setOf(q())\n"},
		    {"map_q", "fun q() {}\nval m = mapOf(1 to q())\n"},
		    {"elvis_q", "fun q() {}\nval x: Int? = null\nval t = x ?: q()\n"},
		    {"closure_q_any", "fun q() {}\nval g: () -> Any = { return q() }\n"},
		};
		for (const auto &tc : rejectedCases) {
			comp.refresh();
			errors.clear();
			auto chk = comp.checkScript(tc.code);
			if (chk.ok || chk.diagnostics.empty()) {
				ok = false;
				std::cerr << "Throw/Void reject checkScript failed for " << tc.name
				          << ": ok=" << chk.ok << " diags=" << chk.diagnostics.size() << "\n";
			}
			comp.refresh();
			errors.clear();
			bool ran = comp.compileAndRun("throw_reject.al", tc.code);
			if (ran || !comp.hasError() || comp.hasException() || errors.empty()) {
				ok = false;
				std::cerr << "Throw/Void reject compileAndRun unexpected state for " << tc.name
				          << ": ran=" << ran << " hasError=" << comp.hasError()
				          << " hasExc=" << comp.hasException() << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testThrowExpressionAndVoidRejection\n";
		} else {
			std::cerr << "Failed testThrowExpressionAndVoidRejection\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct Case {
			const char *name;
			const char *code;
			bool valid;
		};
		const Case cases[] = {
		    {"forEach when(it)", "val xs = [1, 2]\nxs.forEach { when (it) {\n} }\nassert(xs.size() == 2)\n", true},
		    {"forEach when", "val xs = [1, 2]\nxs.forEach { when {\n} }\nassert(xs.size() == 2)\n", true},
		    {"lambda variable", "val f = { x: Int -> when (x) {\n} }\nf(1)\n", true},
		    {"nested lambda", "val xs = [1]\nxs.forEach { xs.forEach { when (it) {\n} } }\n", true},
		    {"class method", "class A {\nfun go(xs: Array<Int>) {\nxs.forEach { when (it) {\n} }\n}\n}\nA().go([1, 2])\n", true},
		    {"plain statement", "val x = 1\nwhen (x) {\n}\nassert(x == 1)\n", true},
		};
		for (const auto &c : cases) {
			Autolang::ACompiler checker;
			checker.setOnError([](std::string_view) {});
			auto res = checker.checkScript(c.code);
			if (res.ok != c.valid) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] check " << c.name << ": "
				          << (res.diagnostics.empty() ? "" : res.diagnostics[0].message) << "\n";
				continue;
			}
			Autolang::ACompiler runner;
			runner.setOnError([](std::string_view) {});
			if (runner.compileAndRun("empty_when.atl", c.code) != c.valid || runner.hasException()) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] run " << c.name << "\n";
			}
		}
		// Chỗ cần giá trị: không được sập, kết quả giống lambda rỗng hoặc có chẩn đoán
		for (const char *code : {"val y = [1].map { when (it) {\n} }\n",
		                         "val g = { x: Int -> Int when (x) {\n} }\n",
		                         "fun f(x: Int): Int {\nreturn when (x) {\n}\n}\n",
		                         "val f = { x: Int -> return when (x) {\n} }\n"}) {
			Autolang::ACompiler checker;
			checker.setOnError([](std::string_view) {});
			auto res = checker.checkScript(code);
			if (!res.ok && res.diagnostics.empty()) {
				ok = false;
				std::cerr << "FAIL [testEmptyWhenInLambda] no diagnostic for: " << code << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testEmptyWhenInLambda\n";
		} else {
			std::cerr << "Failed testEmptyWhenInLambda\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		auto fail = [&](const char *what) {
			ok = false;
			std::cerr << "FAIL [testStringTableRewind] " << what << "\n";
		};
		StringArena arena;
		uint32_t first = arena.push_back("first");
		auto mark = arena.mark();
		for (int round = 0; round < 3; ++round) {
			std::vector<uint32_t> ids;
			for (int k = 0; k < 3000; ++k) ids.push_back(arena.push_back("item " + std::to_string(k)));
			uint32_t large = arena.push_back(std::string(20000, 'z'));
			for (int k = 0; k < 3000; ++k) {
				if (std::string(arena.get(ids[k])) != "item " + std::to_string(k)) { fail("text after rewind"); break; }
			}
			if (std::string(arena.get(large)) != std::string(20000, 'z')) fail("large text");
			arena.rewind(mark);
			if (arena.pageCount() > 2) fail("pages kept after rewind");
			if (std::string(arena.get(first)) != "first") fail("text before mark");
		}
		StringArena empty;
		auto start = empty.mark();
		empty.push_back("a");
		empty.rewind(start);
		if (std::string(empty.get(empty.push_back("b"))) != "b") fail("rewind to empty");

		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.checkScript("val warm = 1\n");
		comp.refresh();
		size_t names = comp.parserContext.lexerString.size();
		size_t pages = comp.parserContext.stringArena.pageCount();
		for (int k = 0; k < 60; ++k) {
			std::string name = "name_" + std::to_string(k) + std::string(400, 'n');
			if (!comp.checkScript("val " + name + " = 1\nprintln(" + name + ")\n").ok) fail("valid script rejected");
			comp.checkPartialScript("val part_" + name + " = (");
			comp.refresh();
		}
		if (comp.parserContext.lexerString.size() != names) fail("names kept after refresh");
		if (comp.parserContext.lexerStringMap.size() != names) fail("name map differs from names");
		if (comp.parserContext.stringArena.pageCount() > pages + 1) fail("arena grows after refresh");

		if (ok) {
			passedCount++;
			std::cout << "Passed testStringTableRewind\n";
		} else {
			std::cerr << "Failed testStringTableRewind\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		auto check = [&](const std::string &argument, uint32_t col) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			auto result = comp.checkScript(
			    "class P(val n: Int) {\n"
			    "  fun up(): Int { return n }\n"
			    "}\n"
			    "fun h(f: (Int) -> Int): Int { return f(1) }\n"
			    "class R extends P {\n"
			    "  val k = 7\n"
			    "  static fun g(): Int { return 9 }\n"
			    "  constructor(nn: Int) {\n"
			    "    super(" + argument + ")\n"
			    "  }\n"
			    "}\n");
			bool good = col == 0 ? result.ok
			                     : !result.ok && !result.diagnostics.empty() &&
			                           result.diagnostics[0].line == 9 &&
			                           result.diagnostics[0].col == col;
			if (!good) {
				ok = false;
				std::cerr << "FAIL [testThisBeforeSuper] " << argument << "\n";
			}
		};
		for (const char *argument : {"nn", "k", "this.k + nn", "g()", "h({ x -> x + k + nn })"})
			check(argument, 0);
		check("n", 11);
		check("up()", 11);
		check("nn + n", 16);
		check("h({ x -> x + n })", 24);
		if (ok) {
			passedCount++;
			std::cout << "Passed testThisBeforeSuper\n";
		} else {
			std::cerr << "Failed testThisBeforeSuper\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct PositionCase {
			const char *code;
			uint32_t line, col;
		};
		// An error points at the token that caused it, not at the start of its line
		const std::vector<PositionCase> cases = {
		    {"val a = 1\nprintln(\"váy \"SV01\"\")", 2, 15},
		    {"val a = 1\nval b = a +* 2", 2, 12},
		    {"val a = 1\nval b = \"abc", 2, 9},
		    {"val a = 1 /* abc", 1, 11},
		    {"val a = 1\nprintln(a a)", 2, 11},
		    {"val a = 1\ntry { println(a) }", 2, 1},
		    {"val a = 1\nval s = when (a) {\n    1 -> 2\n}", 2, 9},
		    {"class A {}\nclass A {}", 2, 7},
		    {"val a: Int? = null\nval b = 2\nprintln(b * a)", 3, 13},
		    {"val a: Int? = null\nval b = 2\nprintln(a * b)", 3, 9},
		    {"val a: Int? = null\nval b: Int = a", 2, 14},
		};
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		for (const auto &c : cases) {
			auto res = comp.checkScript(c.code);
			if (!res.ok && !res.diagnostics.empty() && res.diagnostics[0].line == c.line && res.diagnostics[0].col == c.col) continue;
			ok = false;
			std::cerr << "Error position: expected " << c.line << ":" << c.col;
			if (!res.diagnostics.empty())
				std::cerr << ", got " << res.diagnostics[0].line << ":" << res.diagnostics[0].col << " " << res.diagnostics[0].message;
			std::cerr << "\n" << c.code << "\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testErrorPositions\n";
		} else {
			std::cerr << "Failed testErrorPositions\n";
		}
	}

	{
		totalCount++;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.compileAndRun("main.al", "fun check(n: Int): Int {\n    if (n > 1) {\n        throw Exception(\"too big\")\n    }\n    return n\n}\ncheck(5)\n");
		const auto &info = comp.getExceptionInfo();
		if (info && info->line == 3 && info->stackTrace.size() == 2 && info->stackTrace[1].line == 7) {
			passedCount++;
			std::cout << "Passed testThrowLineAtBlockEnd\n";
		} else {
			std::cerr << "Failed testThrowLineAtBlockEnd: line " << (info ? info->line : 0) << "\n";
		}
	}

}

} // namespace AutolangTests
