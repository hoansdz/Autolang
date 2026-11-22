import os
import sys
import subprocess
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    os.add_dll_directory(r"D:\mingw64\bin")

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P10_DIR = os.path.abspath(os.path.join(PROJECT_ROOT, "build_p10"))

# Ensure build_p10 is first in sys.path
sys.path.insert(0, PYD_P10_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P10_DIR.lower()), (
    f"Must load autolang from {PYD_P10_DIR}, but got {autolang.__file__}"
)


def _run_in_subprocess(code: str):
    """Run code compilation/execution in a separate process to detect crashes (segfaults)."""
    script = f"""import os, sys
if os.path.exists(r"D:\\mingw64\\bin"):
    os.add_dll_directory(r"D:\\mingw64\\bin")
sys.path.insert(0, r"{PYD_P10_DIR}")
import autolang

source = '''{code}'''
c = autolang.ACompiler()
c.setOnError(lambda msg: None)
ok = c.compileAndRun("sub_test.al", source)
if not ok or c.hasCompilerError():
    sys.exit(42)  # Normal compile error
if c.hasException():
    sys.exit(43)  # Runtime exception
out = c.getOutput().strip()
print(out)
sys.exit(0)
"""
    res = subprocess.run(
        [sys.executable, "-c", script],
        capture_output=True,
        text=True,
    )
    return res


# ---------------------------------------------------------------------------
# Lỗi 1: Segfault khi `return` một lambda `{| ... |}` trong hàm không khai kiểu
# ---------------------------------------------------------------------------


def test_p10_bug1_untyped_lambda_no_crash():
    """1a. return {| y | x + y } trong hàm không khai kiểu trả về không được segfault."""
    code = """
fun f(x: Int) {
    return {| y | x + y }
}
"""
    res = _run_in_subprocess(code)
    # Status code 139 (SIGSEGV) or 3221225477 (0xC0000005) must NEVER happen
    assert res.returncode != 139, "Must not segfault with exit 139"
    assert res.returncode != 3221225477, "Must not segfault with 0xC0000005"
    assert res.returncode == 42, f"Expected clean compile error (exit 42), got {res.returncode}"


def test_p10_bug1_typed_lambda_in_void_no_crash():
    """1b. return { y: Int -> x + y } trong hàm void không được segfault."""
    code = """
fun f(x: Int) {
    return { y: Int -> x + y }
}
"""
    res = _run_in_subprocess(code)
    assert res.returncode != 139
    assert res.returncode != 3221225477
    assert res.returncode == 42, f"Expected clean compile error, got {res.returncode}"


def test_p10_bug1_non_capturing_lambda_in_void_no_crash():
    """1c. return { 42 } trong hàm void không được segfault."""
    code = """
fun f() {
    return { 42 }
}
"""
    res = _run_in_subprocess(code)
    assert res.returncode != 139
    assert res.returncode != 3221225477
    assert res.returncode == 42, f"Expected clean compile error, got {res.returncode}"


def test_p10_bug1_class_method_untyped_lambda_no_crash():
    """1d. return lambda trong method của class không khai kiểu trả về không được segfault."""
    code = """
class C {
    fun f(x: Int) {
        return {| y | x + y }
    }
}
"""
    res = _run_in_subprocess(code)
    assert res.returncode != 139
    assert res.returncode != 3221225477
    assert res.returncode == 42, f"Expected clean compile error, got {res.returncode}"


def test_p10_bug1_valid_closure_call():
    """1e. val g = f(1) rồi gọi g(2) in ra 3."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
fun f(x: Int): (Int) -> Int {
    return {| y | x + y }
}
val g = f(1)
println(g(2))
"""
    res = compiler.compileAndRun("test_p10_call.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "3", f"Expected '3', got: '{out}'"


def test_p10_bug1_valid_class_method_closure_call():
    """1f. Gọi closure trả về từ method của class."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
class C {
    fun f(x: Int): (Int) -> Int {
        return {| y | x + y }
    }
}
val c = C()
val g = c.f(10)
println(g(20))
"""
    res = compiler.compileAndRun("test_p10_class_call.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "30", f"Expected '30', got: '{out}'"


# ---------------------------------------------------------------------------
# Lỗi 2: "Expression branch must return a value" khi khối if/when kết thúc bằng lambda
# ---------------------------------------------------------------------------


def test_p10_bug2_if_ending_with_map():
    """2a. if kết thúc bằng listOf(1).map { a -> a } trả về [1]."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
val y = if (true) {
    listOf(1).map { a -> a }
} else {
    listOf(2)
}
println(y)
"""
    res = compiler.compileAndRun("test_p10_if_map.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "[1]", f"Expected '[1]', got: '{out}'"


def test_p10_bug2_when_ending_with_map():
    """2b. when kết thúc bằng listOf(1).map { a -> a } trả về [1]."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
val x = 1
val y = when (x) {
    1 -> { listOf(1).map { a -> a } }
    else -> listOf(2)
}
println(y)
"""
    res = compiler.compileAndRun("test_p10_when_map.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "[1]", f"Expected '[1]', got: '{out}'"


def test_p10_bug2_variable_with_map():
    """2c. z.map { a -> a } khi z là biến trong if."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
val z = listOf(1)
val y = if (true) {
    z.map { a -> a }
} else {
    listOf(2)
}
println(y)
"""
    res = compiler.compileAndRun("test_p10_var_map.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "[1]", f"Expected '[1]', got: '{out}'"


def test_p10_bug2_lambda_before_last_expression():
    """2d. lambda nằm ở câu lệnh trước biểu thức cuối."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    source = """
val y = if (true) {
    val q = listOf(1).map { a -> a }
    q
} else {
    listOf(2)
}
println(y)
"""
    res = compiler.compileAndRun("test_p10_before_map.al", source)
    assert res is True, "compileAndRun must succeed"
    assert not compiler.hasException(), "must not have exception"
    out = compiler.getOutput().strip()
    assert out == "[1]", f"Expected '[1]', got: '{out}'"


def test_p10_bug2_branch_without_return_value_rejected():
    """2e. Nhánh biểu thức thật sự không trả giá trị vẫn phải bị báo lỗi."""
    compiler = autolang.ACompiler()
    compiler.clearOutput()
    compiler.setOnError(lambda msg: None)
    source = """
val y = if (true) {
    println(1)
} else {
    2
}
"""
    res = compiler.compileAndRun("test_p10_invalid_branch.al", source)
    assert res is False or compiler.hasError(), "Branch without return value must be rejected"
