import os
import sys
import subprocess
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    os.add_dll_directory(r"D:\mingw64\bin")

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P11_DIR = os.path.abspath(os.path.join(PROJECT_ROOT, "build_p11"))

# Ensure build_p11 is first in sys.path
sys.path.insert(0, PYD_P11_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P11_DIR.lower()), (
    f"Must load autolang from {PYD_P11_DIR}, but got {autolang.__file__}"
)


def _verify_script_subprocess(code: str, timeout: int = 30):
    """Chay phan tich tinh (compile only, khong chay VM) trong subprocess voi timeout."""
    script = f"""import os, sys
if os.path.exists(r"D:\\mingw64\\bin"):
    os.add_dll_directory(r"D:\\mingw64\\bin")
sys.path.insert(0, r"{PYD_P11_DIR}")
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
sys.path.insert(0, r"{PYD_P11_DIR}")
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


# ---------------------------------------------------------------------------
# Loi 1: Segfault khi ten ham truyen cho tham so generic tran
# ---------------------------------------------------------------------------


def test_p11_bug1_generic_param_function_value_no_segfault():
    """Loi 1: k(g) khong duoc segfault; bien dich va thuc thi binh thuong voi k<Function>."""
    code = """
fun g(): Int {
    return 1
}
fun <T> k(x: T) {
    println(1)
}
k(g)
"""
    res = _verify_script_subprocess(code)
    # Khong duoc co ma loi Segfault (139 / 3221225477)
    assert res.returncode != 139, "Loi 1: Phai khong bi segfault (exit 139)"
    assert res.returncode != 3221225477, "Loi 1: Phai khong bi segfault (exit 0xc0000005)"
    # Tuân theo yeu cau: bien dich duoc do ngon ngu cho phep T = Function
    assert res.returncode == 0, f"Loi 1: Bien dich hop le thanh cong, nhan duoc: {res.returncode}"


# ---------------------------------------------------------------------------
# Loi 2: Treo vo han khi ten ham lam toan hang
# ---------------------------------------------------------------------------


def test_p11_bug2_function_in_binary_operator_no_hang():
    """Loi 2: val n = g + 1 khong duoc treo vo han, tra loi bien dich sach se."""
    code = """
fun g(): Int {
    return 1
}
val n = g + 1
"""
    res = _verify_script_subprocess(code)
    assert res.returncode != 139
    assert res.returncode != 3221225477
    assert res.returncode == 42, f"Loi 2: Phai tra loi bien dich sach se (exit 42), nhan duoc: {res.returncode}"


# ---------------------------------------------------------------------------
# Loi 3: Treo vo han khi ten ham lam doi so cua contains
# ---------------------------------------------------------------------------


def test_p11_bug3_function_in_contains_no_hang():
    """Loi 3: [1, 2].contains(g) khong duoc treo vo han, tra loi bien dich sach se."""
    code = """
fun g(x: Int): Int {
    return x
}
val b = [1, 2].contains(g)
"""
    res = _verify_script_subprocess(code)
    assert res.returncode != 139
    assert res.returncode != 3221225477
    assert res.returncode == 42, f"Loi 3: Phai tra loi bien dich sach se (exit 42), nhan duoc: {res.returncode}"


# ---------------------------------------------------------------------------
# Cac ca lan can: toan tu va loi goi ham tren Function
# ---------------------------------------------------------------------------


@pytest.mark.parametrize(
    "snippet,name",
    [
        ("fun g(): Int { return 1 }; val b = (g == g)", "g == g"),
        ("fun g(): Int { return 1 }; val b = g - 1", "g - 1"),
        ("fun g(): Int { return 1 }; val b = -g", "-g"),
        ("fun g(): Int { return 1 }; val b = !g", "!g"),
        ("fun g(x: Int): Int { return x }; val idx = [1, 2].indexOf(g)", "indexOf(g)"),
        ("val m = mutableListOf(1); fun g(): Int { return 1 }; val r = m.remove(g)", "mutableListOf.remove(g)"),
    ],
)
def test_p11_neighboring_error_cases_no_hang_no_crash(snippet, name):
    """Cac toan tu khong hop le phai tra loi bien dich sach se, khong treo/sap."""
    res = _verify_script_subprocess(snippet)
    assert res.returncode != 139, f"{name}: khong duoc segfault (exit 139)"
    assert res.returncode != 3221225477, f"{name}: khong duoc segfault (exit 0xc0000005)"
    assert res.returncode == 42, f"{name}: phai bao loi bien dich sach se (exit 42), nhan {res.returncode}"


def test_p11_neighboring_valid_generic_cases():
    """listOf(g).contains(g), k(listOf(g)), k(::g) va \"a\" + g phai bien dich thanh cong."""
    code = """
fun g(): Int {
    return 1
}
val s = "a" + g
fun <T> k(x: T) {
    println(1)
}
k(::g)
fun <T> kList(x: List<T>) {
    println(1)
}
kList(listOf(g))
val c = listOf(g).contains(g)
"""
    res = _run_script_subprocess(code)
    assert res.returncode == 0, f"Cac ca lan can hop le phai thanh cong, nhan {res.returncode}"


# ---------------------------------------------------------------------------
# Cac ca dang dung phai giu nguyen ket qua
# ---------------------------------------------------------------------------


def test_p11_existing_valid_cases():
    """Cac ca hop le phai bien dich va thuc thi thanh cong."""
    code = """
fun g(): Int {
    return 1
}
val h = g
val arr = [g]
val lst = listOf(g)
println("${g}")
val x: () -> Int = g
fun k(f: () -> Int) {
    assert(f() == 1, "k(g)")
}
k(g)
fun gFilter(x: Int): Boolean {
    return x > 1
}
val resFilter = [1, 2].filter(gFilter)
assert(resFilter.size == 1 && resFilter[0] == 2, "filter(g)")
fun gFold(a: Int, b: Int): Int {
    return a + b
}
val resFold = [1, 2].fold(0, gFold)
assert(resFold == 3, "fold(0, g)")
"""
    res = _run_script_subprocess(code)
    assert res.returncode == 0, f"Cac ca hop le phai thanh cong, nhan {res.returncode}"


@pytest.mark.parametrize(
    "snippet,name",
    [
        ("fun g(): Int { return 1 }; fun k(x: Int) {}; k(g)", "k(x: Int) goi voi g"),
        ("fun g(): Int { return 1 }; println(::g)", "println(::g)"),
        ("fun g(): Int { return 1 }; val n: Int = g", "val n: Int = g"),
        ("fun g(): Int { return 1 }; fun f(): Int { return g }", "fun f(): Int { return g }"),
        ("fun g(x: Int): Int { return x }; val res = [1, 2].filter(g)", "filter voi g tra ve Int"),
    ],
)
def test_p11_existing_invalid_cases(snippet, name):
    """Cac ca loi theo dac ta phai bi tu choi bien dich."""
    res = _verify_script_subprocess(snippet)
    assert res.returncode == 42, f"{name}: phai bi tu choi bien dich (exit 42), nhan {res.returncode}"


# ---------------------------------------------------------------------------
# Ghi nhan them ve map, forEach va k(f: (T) -> T)
# ---------------------------------------------------------------------------


def test_p11_additional_observations():
    """Kiem tra cac ca ghi nhan them xem co bi crash/treo khong."""
    # 1. [1, 2].map(g) voi fun g(x: Int): Int
    code_map = """
fun g(x: Int): Int { return x }
val res = [1, 2].map(g)
"""
    res_map = _verify_script_subprocess(code_map)
    assert res_map.returncode in (0, 42), "map(g) khong duoc treo hoac crash"

    # 2. [1, 2].forEach(g) voi fun g(x: Int)
    code_foreach = """
fun g(x: Int) {}
[1, 2].forEach(g)
"""
    res_foreach = _verify_script_subprocess(code_foreach)
    assert res_foreach.returncode in (0, 42), "forEach(g) khong duoc treo hoac crash"

    # 3. fun <T> k(f: (T) -> T) roi k(g)
    code_generic_closure = """
fun g(x: Int): Int { return x }
fun <T> k(f: (T) -> T) {}
k(g)
"""
    res_generic_closure = _verify_script_subprocess(code_generic_closure)
    assert res_generic_closure.returncode in (0, 42), "k(f: (T) -> T) khong duoc treo hoac crash"
