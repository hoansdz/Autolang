import os
import sys
import subprocess
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    os.add_dll_directory(r"D:\mingw64\bin")

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P12_DIR = os.path.abspath(os.path.join(PROJECT_ROOT, "build_p12"))

# Ensure build_p12 is first in sys.path
sys.path.insert(0, PYD_P12_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P12_DIR.lower()), (
    f"Must load autolang from {PYD_P12_DIR}, but got {autolang.__file__}"
)


def _verify_script_subprocess(code: str, timeout: int = 30):
    """Chay phan tich tinh (compile only) trong subprocess voi timeout."""
    script = f"""import os, sys
if os.path.exists(r"D:\\mingw64\\bin"):
    os.add_dll_directory(r"D:\\mingw64\\bin")
sys.path.insert(0, r"{PYD_P12_DIR}")
import autolang

source = '''{code}'''
c = autolang.ACompiler()
c.setOnError(lambda msg: None)
ok = c.compile("verify_test.al", source)
if not ok or c.hasCompilerError():
    sys.exit(42)  # Loi bien dich
sys.exit(0)  # Bien dich thanh cong
"""
    try:
        res = subprocess.run(
            [sys.executable, "-c", script],
            capture_output=True,
            text=True,
            timeout=timeout,
        )
        return res
    except subprocess.TimeoutExpired:
        pytest.fail(f"verify_script treo qua thoi gian cho phep ({timeout}s)")


def _run_script_subprocess(code: str, timeout: int = 30):
    """Bien dich va chay VM trong subprocess voi timeout."""
    script = f"""import os, sys
if os.path.exists(r"D:\\mingw64\\bin"):
    os.add_dll_directory(r"D:\\mingw64\\bin")
sys.path.insert(0, r"{PYD_P12_DIR}")
import autolang

source = '''{code}'''
c = autolang.ACompiler()
c.setOnError(lambda msg: None)
ok = c.compileAndRun("run_test.al", source)
if not ok or c.hasCompilerError():
    sys.exit(42)  # Loi bien dich
if c.hasException():
    sys.exit(43)  # Loi thuc thi
sys.exit(0)  # Chay thanh cong
"""
    try:
        res = subprocess.run(
            [sys.executable, "-c", script],
            capture_output=True,
            text=True,
            timeout=timeout,
        )
        return res
    except subprocess.TimeoutExpired:
        pytest.fail(f"run_script treo qua thoi gian cho phep ({timeout}s)")


# 1. Cac ca loi bat buoc phai bien dich thanh cong
@pytest.mark.parametrize(
    "code,desc",
    [
        ("fun f(xs: List<Int>) { xs.forEach { val y = xs } }", "forEach val y = xs"),
        ("fun f(xs: List<Int>) { xs.forEach { println(\"a$xs\") } }", "forEach println a$xs"),
        ("fun f(xs: List<Int>) { xs.forEach { val y = xs.toString() } }", "forEach val y = xs.toString()"),
        ("fun f(xs: List<Int>) { xs.forEach { val y = \"a\"\nprintln(xs) } }", "forEach two lines"),
        ("fun f(xs: List<Int>) { val n = 1\nxs.forEach { val y = \"a$n\" } }", "forEach outer n"),
        ("fun f(xs: List<Int>) { xs.map { val y = \"a$xs\" } }", "map val y = a$xs"),
    ],
)
def test_p12_mandatory_cases_must_compile(code, desc):
    res = _verify_script_subprocess(code)
    assert res.returncode == 0, f"Mandatory case '{desc}' failed to compile: {res.stderr}"


# 2. Cac ca giu nguyen bien dich duoc (khong bi regression)
@pytest.mark.parametrize(
    "code,desc",
    [
        ("fun f(xs: List<Int>) { xs.forEach { val y = \"a$it\" } }", "forEach with it"),
        ("fun f(xs: List<Int>) { xs.forEach { x -> val y = \"a$xs\" } }", "forEach explicit param"),
        ("fun f(xs: List<Int>) { xs.forEach { val y = \"a\" } }", "forEach no outer"),
        ("fun f(xs: List<Int>) { val y = \"a$xs\" }", "val y outside"),
    ],
)
def test_p12_existing_cases_must_remain_valid(code, desc):
    res = _verify_script_subprocess(code)
    assert res.returncode == 0, f"Existing case '{desc}' failed to compile: {res.stderr}"


# 3. Cac ca thu them bat buoc phai bien dich thanh cong
@pytest.mark.parametrize(
    "code,desc",
    [
        ("fun f(xs: List<Int>) { val g: (Int) -> Unit = { println(xs) } }", "val g: (Int) -> Unit = { println(xs) }"),
        ("fun h(f: (Int) -> Int) {}; fun f() { val n = 1; h { n } }", "fun h(f: (Int) -> Int) then h { n }"),
        ("fun f(xs: List<Int>) { run { xs.size } }", "run { xs.size }"),
        ("fun f(xs: List<Int>) { xs.filter { xs.size > 1 } }", "xs.filter { xs.size > 1 }"),
        ("fun f(xs: List<Int>, ys: List<Int>) { xs.forEach { ys.forEach { println(xs) } } }", "nested forEach capture xs"),
    ],
)
def test_p12_additional_required_cases_must_compile(code, desc):
    res = _verify_script_subprocess(code)
    assert res.returncode == 0, f"Additional case '{desc}' failed to compile: {res.stderr}"


# 4. Cac ca phai van bao loi bien dich
@pytest.mark.parametrize(
    "code,desc",
    [
        ("fun f() { val g: () -> Unit = { println(it) } }", "it in 0-param closure"),
        ("fun f(xs: List<Int>) { xs.forEach { a, b, c -> println(xs) } }", "forEach with 3 params mismatch"),
        ("fun f(xs: List<Int>) { xs.map { a, b -> println(xs) } }", "map with 2 params mismatch"),
    ],
)
def test_p12_invalid_cases_must_fail(code, desc):
    res = _verify_script_subprocess(code)
    assert res.returncode == 42, f"Invalid case '{desc}' should fail compilation, but got returncode {res.returncode}"


# 5. Runtime execution tests
def test_p12_runtime_execution_all():
    code = """
val xs = [10, 20]
var sum = 0
xs.forEach { val y = xs; sum += y.size }
assert(sum == 4, "forEach capture xs sum == 4")

val ys = [1, 2]
var nestedCount = 0
xs.forEach { ys.forEach { nestedCount += xs.size } }
assert(nestedCount == 8, "nested forEach count == 8")

val mapped = xs.map { xs.size }
assert(mapped.size == 2 && mapped[0] == 2 && mapped[1] == 2, "map capture xs")

fun h(f: (Int) -> Int): Int {
    return f(5)
}
val n = 100
val hRes = h { n }
assert(hRes == 100, "h { n } == 100")

val filtered = xs.filter { xs.size > 1 }
assert(filtered.size == 2, "filter size == 2")

val rVal = run { xs.size }
assert(rVal == 2, "run size == 2")

var gFlag = 0
val g: (Int) -> Unit = { gFlag += xs.size }
g(42)
assert(gFlag == 2, "g closure call flag == 2")
"""
    res = _run_script_subprocess(code)
    assert res.returncode == 0, f"Runtime execution failed with code {res.returncode}: {res.stderr}"
