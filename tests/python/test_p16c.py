import os
import sys
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    try:
        os.add_dll_directory(r"D:\mingw64\bin")
    except Exception:
        pass

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_DIR = os.environ.get("AUTOLANG_PYD_DIR") or os.path.abspath(os.path.join(PROJECT_ROOT, "build_p16c"))

sys.path.insert(0, PYD_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")


def run_code(code: str) -> tuple[bool, str]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip()
    return ok, out


# Reproduction cases for P16c: destructuring untyped global variables

def test_p16c_destructure_global_pair_to():
    code = """val pair = 1 to 2
val (x, y) = pair
"""
    ok, _ = run_code(code)
    assert ok, "Destructuring global untyped pair created with 'to' must be valid"


def test_p16c_destructure_global_pair_constructor():
    code = """val p = Pair(1, 2)
val (x, y) = p
println(x)
"""
    ok, out = run_code(code)
    assert ok, "Destructuring global untyped Pair(1, 2) must be valid"
    assert "1" in out, f"Expected 1 in output, got: {out}"


def test_p16c_destructure_global_triple():
    code = """val t = Triple(1, 2, 3)
val (a, b, c) = t
"""
    ok, _ = run_code(code)
    assert ok, "Destructuring global untyped Triple must be valid"


def test_p16c_destructure_global_listof():
    code = """val xs = listOf(1, 2)
val (a, b) = xs
"""
    ok, _ = run_code(code)
    assert ok, "Destructuring global untyped listOf must be valid"


def test_p16c_destructure_multi_cases():
    code = """val (a, b) = "A" to 1
val pair = 1 to 2
val (x, y) = pair
val (first, _, third) = [10, 20, 30]
"""
    ok, _ = run_code(code)
    assert ok, "Multiple destructuring statements at file scope must be valid"


def test_p16c_in_main_function():
    code = """fun main() {
    val pair = 1 to 2
    val (x, y) = pair
}
"""
    ok, _ = run_code(code)
    assert ok, "Destructuring inside main function must remain valid"


def test_p16c_for_map_destructuring():
    code = """val m = mapOf("a" to 1, "b" to 2)
for ((k, v) in m) {
    println(k)
}
"""
    ok, _ = run_code(code)
    assert ok, "for ((k, v) in map) must remain valid"


def test_p16c_nested_destructure():
    code = """val nested = (1 to 2) to 3
val (pair, three) = nested
val (x, y) = pair
println(x)
"""
    ok, out = run_code(code)
    assert ok, "Nested global destructuring must be valid"
    assert "1" in out, f"Expected 1 in output, got: {out}"


def test_p16c_in_function_accessing_global():
    code = """val pair = 1 to 2
fun test() {
    val (x, y) = pair
    println(x)
}
test()
"""
    ok, out = run_code(code)
    assert ok, "Function destructuring global pair must be valid"
    assert "1" in out, f"Expected 1 in output, got: {out}"


def test_p16c_function_reading_global_target():
    code = """val pair = 1 to 2
val (x, y) = pair
fun foo(): Int = x
println(foo())
"""
    ok, out = run_code(code)
    assert ok, "Function reading global destructuring target must be valid"
    assert "1" in out, f"Expected 1 in output, got: {out}"


# Must remain invalid cases

def test_p16c_invalid_not_destructurable():
    code = """val n = 1
val (a, b) = n
"""
    ok, _ = run_code(code)
    assert not ok, "Destructuring non-destructurable Int must fail"


def test_p16c_invalid_null_element_access():
    code = """val xs = listOf(null)
println(xs[0].length)
"""
    ok, _ = run_code(code)
    assert not ok, "Calling length on nullable element without check must fail"


def test_p16c_invalid_array_it_no_args():
    code = "val a = Array { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = Array { it } must remain invalid without crash"


def test_p16c_invalid_listof_it_no_args():
    code = "val a = listOf { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = listOf { it } must remain invalid without crash"
