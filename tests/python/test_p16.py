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
PYD_P16_DIR = os.environ.get("AUTOLANG_PYD_DIR") or os.path.abspath(os.path.join(PROJECT_ROOT, "build_p16"))

sys.path.insert(0, PYD_P16_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P16_DIR.lower()), (
    f"Must load autolang from {PYD_P16_DIR}, but got {autolang.__file__}"
)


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


# Issue A: Inferred global var in expression body
def test_issue_a_simple_return():
    code = "val c = 1\nfun g(): Int = c\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "1"


def test_issue_a_inferred_return_type():
    code = "val c = 1\nfun g() = c\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "1"


def test_issue_a_class_method():
    code = "val c = 1\nclass A {\n    fun m(): Int = c\n}\nprintln(A().m())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "1"


def test_issue_a_binary_multiply():
    code = "val c = 1\nfun g(): Int = c * 2\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_binary_add():
    code = "val c = 1\nfun g(): Int = c + 1\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_if_expr():
    code = "val c = 1\nfun g(): Int = if (c > 0) c else 0\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "1"


def test_issue_a_call_maxof():
    code = "val c = 1\nfun g(): Int = maxOf(c, 2)\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_list_size():
    code = "val c = listOf(1, 2)\nfun g(): Int = c.size\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_list_return():
    code = "val c = listOf(1, 2)\nfun g(): List<Int> = c\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "[1, 2]"


def test_issue_a_var_global():
    code = "var c = 1\nfun g(): Int = c * 2\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_string_length():
    code = "val c = \"a\".length\nfun g(): Int = c * 2\nprintln(g())\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_a_invalid_type_mismatch():
    code = "val c = \"a\"\nfun g(): Int = c\nprintln(g())\n"
    ok, _ = run_code(code)
    assert not ok, "Expected compile error for String assigned to Int return type"


def test_issue_a_invalid_nullable():
    code = "val c: Int? = 1\nfun g(): Int = c\nprintln(g())\n"
    ok, _ = run_code(code)
    assert not ok, "Expected compile error for nullable Int? returned from non-null Int function"


def test_issue_a_invalid_string_return_type():
    code = "val c = 1\nfun g(): String = c\nprintln(g())\n"
    ok, _ = run_code(code)
    assert not ok, "Expected compile error for Int assigned to String return type"


# Issue B: Script function shadowing built-in overload
def test_issue_b_shadow_max():
    code = "fun max(a: Int, b: Int): Int = if (a > b) a + 100 else b + 100\nprintln(max(1, 2))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "102"


def test_issue_b_shadow_min():
    code = "fun min(a: Int, b: Int): Int = if (a < b) a - 100 else b - 100\nprintln(min(3, 4))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "-97"


def test_issue_b_shadow_maxof():
    code = "fun maxOf(a: Int, b: Int): Int = a + b\nprintln(maxOf(3, 4))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "7"


def test_issue_b_shadow_minof():
    code = "fun minOf(a: Int, b: Int): Int = a * b\nprintln(minOf(3, 4))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "12"


def test_issue_b_shadow_sqrt():
    code = "fun sqrt(x: Int): Int = x * x\nprintln(sqrt(3))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "9"


def test_issue_b_shadow_sum_list():
    code = "fun sum(xs: List<Int>): Int {\n    var s = 0\n    for (x in xs) {\n        s += x\n    }\n    return s * 2\n}\nprintln(sum(listOf(1, 2, 3)))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "12"


def test_issue_b_different_signature_falls_back_to_builtin():
    code = "fun max(a: Int, b: Int, c: Int): Int = a + b + c\nprintln(max(1, 2))\n"
    ok, out = run_code(code)
    assert ok, "Expected compile and run success"
    assert out == "2"


def test_issue_b_invalid_duplicate_script_functions():
    code = "fun max(a: Int, b: Int): Int = a\nfun max(a: Int, b: Int): Int = b\nprintln(max(1, 2))\n"
    ok, _ = run_code(code)
    assert not ok, "Two script functions with identical signature must be ambiguous"
