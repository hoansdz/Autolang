import os
import sys
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    os.add_dll_directory(r"D:\mingw64\bin")

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P15_DIR = os.environ.get("AUTOLANG_PYD_DIR") or os.path.abspath(os.path.join(PROJECT_ROOT, "build_p15_geninfer"))

sys.path.insert(0, PYD_P15_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P15_DIR.lower()), (
    f"Must load autolang from {PYD_P15_DIR}, but got {autolang.__file__}"
)


def test_reproduction_case_1():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 1 failed: {res['diagnostics']}"


def test_reproduction_case_2():
    code = "fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)))\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 2 failed: {res['diagnostics']}"


def test_reproduction_case_3():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(g(1)), 2)\n    println(p.first)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 3 failed: {res['diagnostics']}"


def test_reproduction_case_4():
    code = "fun main() {\n    val p = Pair(listOf(maxOf(1, 2)), 2)\n    println(p.first)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 4 failed: {res['diagnostics']}"


def test_reproduction_case_5():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(1), g(2))\n    println(p.first)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 5 failed: {res['diagnostics']}"


def test_reproduction_case_6():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val f: () -> Any = { listOf(g(1)) }\n    println(f())\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 6 failed: {res['diagnostics']}"


def test_reproduction_case_7():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mutableListOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 7 failed: {res['diagnostics']}"


def test_reproduction_case_8():
    code = "fun main() {\n    val a: Any = listOf(maxOf(1, 2))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 8 failed: {res['diagnostics']}"


def test_reproduction_case_9():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = setOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 9 failed: {res['diagnostics']}"


def test_reproduction_case_10():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 10 failed: {res['diagnostics']}"


def test_reproduction_case_11():
    code = "fun main() {\n    val a: Any = listOf(1)\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 11 failed: {res['diagnostics']}"


def test_reproduction_case_12():
    code = "fun main() {\n    println(listOf(1))\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 12 failed: {res['diagnostics']}"


def test_reproduction_case_13():
    code = "fun main() {\n    val p = Pair(listOf(1), 2)\n    println(p.first)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 13 failed: {res['diagnostics']}"


def test_variants_stdlib_math_functions():
    # minOf, abs
    code = "fun main() {\n    val a: Any = listOf(minOf(1, 2))\n    val b: Any = listOf(abs(-5))\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"minOf/abs failed: {res['diagnostics']}"


def test_variants_script_functions_return_types():
    # String, Bool, List<Int>
    code = (
        "fun gs(): String = \"hi\"\n"
        "fun gb(): Bool = true\n"
        "fun gl(): List<Int> = listOf(1, 2)\n"
        "fun main() {\n"
        "    val a: Any = listOf(gs())\n"
        "    val b: Any = listOf(gb())\n"
        "    val c: Any = listOf(gl())\n"
        "}\n"
    )
    res = autolang.checkScript(code)
    assert res["ok"], f"script functions return types failed: {res['diagnostics']}"


def test_variants_method_calls():
    # .length, .size
    code = (
        "fun main() {\n"
        "    val s = \"hello\"\n"
        "    val a: Any = listOf(s.length)\n"
        "    val xs = listOf(1, 2)\n"
        "    val b: Any = listOf(xs.size)\n"
        "}\n"
    )
    res = autolang.checkScript(code)
    assert res["ok"], f"method calls failed: {res['diagnostics']}"


def test_variants_mapof():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = mapOf(g(1) to \"a\")\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"mapOf failed: {res['diagnostics']}"


def test_variants_arrayof():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = arrayOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"arrayOf failed: {res['diagnostics']}"


def test_variants_nullable_any():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any? = listOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Any? failed: {res['diagnostics']}"


def test_variants_script_function_param_any():
    code = "fun consume(x: Any) {}\nfun g(x: Int): Int = x\nfun main() {\n    consume(listOf(g(1)))\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"consume(Any) failed: {res['diagnostics']}"


def test_preserved_existing_valid_cases():
    cases = [
        "fun g(x: Int): Int = x\nfun main() { val a = listOf(g(1)) }\n",
        "fun g(x: Int): Int = x\nfun main() { val p = Pair(g(1), 2) }\n",
        "fun g(x: Int): Int = x\nfun main() { val xs = listOf(g(1)); val p = Pair(xs, 2) }\n",
        "fun g(x: Int): Int = x\nfun main() { val ll = listOf(listOf(g(1))) }\n",
        "fun main() { val a: Any = 1 }\n",
    ]
    for c in cases:
        res = autolang.checkScript(c)
        assert res["ok"], f"Existing valid case failed: {c} -> {res['diagnostics']}"


def test_must_fail_invalid_cases():
    # 1. val a: List<String> = listOf(g(1)) -> Type mismatch
    r1 = autolang.checkScript("fun g(x: Int): Int = x\nfun main() {\n    val a: List<String> = listOf(g(1))\n}\n")
    assert not r1["ok"], "Expected type mismatch for List<String> = listOf(Int)"

    # 2. val p: Pair<Int, Int> = Pair(listOf(g(1)), 2) -> Type mismatch
    r2 = autolang.checkScript("fun g(x: Int): Int = x\nfun main() {\n    val p: Pair<Int, Int> = Pair(listOf(g(1)), 2)\n}\n")
    assert not r2["ok"], "Expected type mismatch for Pair<Int, Int> = Pair(List<Int>, Int)"

    # 3. println(listOf(g(1)).first.length) -> Int does not have .length
    r3 = autolang.checkScript("fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)).first.length)\n}\n")
    assert not r3["ok"], "Expected member error for Int.length"
