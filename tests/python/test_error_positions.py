"""An error points at the token that caused it, not at the start of its line."""

import pytest

import autolang

# (code, line, column, start of the text the error points at)
SYNTAX = [
    ('val a = 1\nprintln("váy "SV01"")', 2, 15, "SV01"),
    ("val a = 1\nval b = a +* 2", 2, 12, "*"),
    ('val a = 1\nval b = "abc', 2, 9, '"'),
    ('val a = "x${1}y', 1, 9, '"'),
    ("val a = 1\nval 5x = 2", 2, 6, "x"),
    ("val a = 1\nprintln(a a)", 2, 11, "a"),
    ("val a = 1\nfor (i of 1..3) { println(i) }", 2, 8, "of"),
    ("val a = 0x", 1, 9, "0"),
    ("val a = 'ab'", 1, 9, "'"),
    ('val a = "x\\qy"', 1, 11, "\\"),
    ("val a = 1 /* abc", 1, 11, "/*"),
    ("val a = 1 val b = 2", 1, 11, "val"),
    ("val a = 1\ntry { println(a) }", 2, 1, "try"),
    ("val a = 1\nval s = when (a) {\n    1 -> 2\n}", 2, 9, "when"),
    ("val a = 1\nval s = if (a > 1) 2", 2, 9, "if"),
    ("fun f(x: Int): Int {\n    println(x)\n}\nf(1)", 1, 1, "fun"),
    ("class A {}\nclass A {}", 2, 7, "A"),
]

NULLABLE = [
    ("val a: Int? = null\nval b = 2\nprintln(b * a)", 3, 13, "a"),
    ("val a: Int? = null\nval b = 2\nprintln(a * b)", 3, 9, "a"),
    ("val a: Int? = null\nval b = 2\nprintln(b < a)", 3, 13, "a"),
    (
        "class Order(val qty: Int)\nval order: Order? = null\nval price = 5\n"
        "println(price * order?.qty)",
        4,
        17,
        "order",
    ),
    ("val a: Int? = null\nval b: Int = a", 2, 14, "a"),
]


@pytest.mark.parametrize("code,line,col,text", SYNTAX + NULLABLE)
def test_first_error_position(code: str, line: int, col: int, text: str) -> None:
    assert code.split("\n")[line - 1][col - 1 :].startswith(text)
    result = autolang.ACompiler().checkScript(code)
    assert result["ok"] is False
    first = result["diagnostics"][0]
    assert (first["line"], first["col"]) == (line, col), first


@pytest.mark.parametrize("code,line,col,text", SYNTAX + NULLABLE)
def test_error_range_is_not_empty(code: str, line: int, col: int, text: str) -> None:
    first = autolang.ACompiler().checkScript(code)["diagnostics"][0]
    assert (first["endLine"], first["endCol"]) > (first["line"], first["col"])


def test_position_does_not_leak_from_a_previous_script() -> None:
    comp = autolang.ACompiler()
    code, line, col, _ = SYNTAX[1]
    comp.checkScript("val abc = 1\nval def = (abc +* 3)")
    first = comp.checkScript(code)["diagnostics"][0]
    assert (first["line"], first["col"]) == (line, col)
