import os
import sys
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    os.add_dll_directory(r"D:\mingw64\bin")

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P14_DIR = os.environ.get("AUTOLANG_PYD_DIR") or os.path.abspath(os.path.join(PROJECT_ROOT, "build_p14_leadop"))

sys.path.insert(0, PYD_P14_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")
assert os.path.abspath(autolang.__file__).lower().startswith(PYD_P14_DIR.lower()), (
    f"Must load autolang from {PYD_P14_DIR}, but got {autolang.__file__}"
)


def test_ca1_fun_main_int_and_bool():
    code = "fun main() {\n    val n = 1\n        && true\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], "Ca 1: '1 && true' must produce a compile error"
    assert len(res["diagnostics"]) > 0
    diag = res["diagnostics"][0]
    msg = diag["message"].lower()
    assert "and" in msg or "cannot use" in msg
    assert "int" in msg and "bool" in msg


def test_ca2_toplevel_int_and_bool():
    code = "val n = 1\n    && true\n"
    res = autolang.checkScript(code)
    assert not res["ok"], "Ca 2: top-level '1 && true' must produce a compile error"
    assert len(res["diagnostics"]) > 0
    diag = res["diagnostics"][0]
    msg = diag["message"].lower()
    assert "and" in msg or "cannot use" in msg
    assert "int" in msg and "bool" in msg


def test_ca3_call_leading_plus():
    code = "fun main() {\n    val xs = listOf(1)\n    val n = xs.first\n        + 1\n    println(n)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 3: xs.first + 1 must be accepted as line continuation: {res['diagnostics']}"


def test_ca4_var_leading_or():
    code = "fun main() {\n    val b = true\n    val c = b\n        || false\n    println(c)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 4: b || false must be accepted: {res['diagnostics']}"


def test_ca5_int_leading_mul():
    code = "fun main() {\n    val n = 1\n    * 2\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Ca 5: 1 * 2 must be accepted: {res['diagnostics']}"


def test_ca6_call_leading_and():
    code = "fun main() {\n    println(1)\n    && true\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], "Ca 6: println(1) && true must produce a compile error (Void && Bool)"
    assert len(res["diagnostics"]) > 0
    diag = res["diagnostics"][0]
    msg = diag["message"].lower()
    assert "void" in msg and "bool" in msg


def test_variants_logical_type_errors():
    compiler = autolang.ACompiler()

    # 1 || true -> Int || Bool error
    r1 = compiler.checkScript("fun main() {\n    val n = 1\n        || true\n}\n")
    assert not r1["ok"]
    assert "int" in r1["diagnostics"][0]["message"].lower()

    # true && 1 -> Bool && Int error
    r2 = compiler.checkScript("fun main() {\n    val n = true\n        && 1\n}\n")
    assert not r2["ok"]
    assert "bool" in r2["diagnostics"][0]["message"].lower()

    # true || 1 -> Bool || Int error
    r3 = compiler.checkScript("fun main() {\n    val n = true\n        || 1\n}\n")
    assert not r3["ok"]
    assert "bool" in r3["diagnostics"][0]["message"].lower()

    # 1.0 && true -> Float && Bool error
    r4 = compiler.checkScript("fun main() {\n    val n = 1.0\n        && true\n}\n")
    assert not r4["ok"]
    assert "float" in r4["diagnostics"][0]["message"].lower()

    # 'a' && true -> Char && Bool error
    r5 = compiler.checkScript("fun main() {\n    val n = 'a'\n        && true\n}\n")
    assert not r5["ok"]
    assert "char" in r5["diagnostics"][0]["message"].lower()

    # "str" && true -> String && Bool error
    r6 = compiler.checkScript("fun main() {\n    val n = \"str\"\n        && true\n}\n")
    assert not r6["ok"]
    assert "string" in r6["diagnostics"][0]["message"].lower()

    # null && true -> Null && Bool error
    r7 = compiler.checkScript("fun main() {\n    val n = null\n        && true\n}\n")
    assert not r7["ok"]
    assert "null" in r7["diagnostics"][0]["message"].lower()


def test_variants_valid_leading_operators():
    compiler = autolang.ACompiler()

    valid_cases = [
        ("file level mul", "val n = 1\n    * 2\n"),
        ("div", "fun main() {\n    val n = 1\n        / 2\n}\n"),
        ("mod", "fun main() {\n    val n = 1\n        % 2\n}\n"),
        ("eqeq", "fun main() {\n    val n = 1\n        == 2\n}\n"),
        ("lt", "fun main() {\n    val n = 1\n        < 2\n}\n"),
        ("elvis", "fun main() {\n    val n = 1\n        ?: 2\n}\n"),
        ("range", "fun main() {\n    val n = 1\n        .. 2\n}\n"),
        ("return expr plus", "fun f(): Int {\n    return 1\n        + 2\n}\n"),
        ("return expr mul", "fun f(): Int {\n    return 1\n        * 2\n}\n"),
        ("call continuation", "fun f(): Int = 1\nfun main() {\n    val x = f()\n        + 2\n}\n"),
    ]

    for name, code in valid_cases:
        res = compiler.checkScript(code)
        assert res["ok"], f"Expected valid continuation for '{name}', but got diagnostics: {res['diagnostics']}"


def test_variants_unconnectable_statements_syntax_error():
    compiler = autolang.ACompiler()

    syntax_cases = [
        ("bare return &&", "fun f() {\n    return\n    && true\n}\n"),
        ("bare return *", "fun f() {\n    return\n    * 2\n}\n"),
        ("break &&", "fun main() {\n    while (true) {\n        break\n        && true\n    }\n}\n"),
        ("continue &&", "fun main() {\n    while (true) {\n        continue\n        && true\n    }\n}\n"),
    ]

    for name, code in syntax_cases:
        res = compiler.checkScript(code)
        assert not res["ok"], f"Expected syntax error for '{name}', but compilation succeeded"
        assert len(res["diagnostics"]) > 0, f"Expected diagnostic for '{name}'"
        diag = res["diagnostics"][0]
        assert diag["line"] > 0, f"Expected valid line for '{name}', got {diag['line']}"
        assert diag["col"] > 0, f"Expected valid col for '{name}', got {diag['col']}"
