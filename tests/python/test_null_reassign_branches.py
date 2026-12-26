"""Biến 'T?' đang được ép thành 'T' rồi gán lại bằng if/when/try có nhánh null."""

import itertools

import pytest

import autolang

EXPRESSIONS: dict[str, str] = {
    "if": "if (c) {%s} else {%s}",
    "if_parens": "(if (c) { %s } else { %s })",
    "when": "when { c -> %s\n else -> %s }",
    "try": 'try { if (!c) { throw Exception("x") }\n %s } catch (e: Exception) { %s }',
}
CONTEXTS: dict[str, str] = {
    "plain": "var v: Int? = i\n v = %s",
    "inside_null": "var v: Int? = i\n if (v == null) { v = %s }",
    "inside_not_null": 'var v: Int? = 3\n if (v != null) { v = %s\n return "v=${v}/${v ?: 9}" }',
    "after_guard": 'var v: Int? = 3\n if (v == null) { return "z" }\n v = %s',
    "else_branch": "var v: Int? = i\n if (v != null) { } else { v = %s }",
    "field": "val b = B(3)\n if (b.v != null) { b.v = %s }\n val v = b.v",
}


def run(code: str) -> tuple[str, bool]:
    compiler = autolang.ACompiler()
    compiler.setOnError(lambda message: None)
    compiler.setShowWarnings(False)
    compiler.compile("i.al", "")
    compiler.clearOutput()
    compiler.compileAndRun(path="s.al", data=code)
    failed = compiler.hasCompilerError() or compiler.hasException()
    return (compiler.getOutput() or "").replace("\r\n", "\n"), failed


@pytest.mark.parametrize("taken", [True, False])
@pytest.mark.parametrize("branches", [("100", "null"), ("null", "100")])
@pytest.mark.parametrize(("context", "expression"), itertools.product(CONTEXTS, EXPRESSIONS))
def test_branch_value(context: str, expression: str, branches: tuple[str, str], taken: bool) -> None:
    value = branches[0] if taken else branches[1]
    body = CONTEXTS[context] % (EXPRESSIONS[expression] % branches)
    code = (
        "class B(var v: Int?) {}\nfun f(c: Bool, i: Int?): String { " + body
        + '\n return "v=${v}/${v ?: 9}" }\nprintln(f(' + str(taken).lower() + ", null))"
    )
    assert run(code) == (f"v={value}/{'9' if value == 'null' else value}\n", False)


@pytest.mark.parametrize(
    ("code", "expected"),
    [
        ("class B(var v: Int?) { fun g(): Int { if (v != null) { v = null\n return v ?: 9 }\n return 1 } }\nprintln(B(3).g())", "9\n"),
        ("class B(var v: Int?) {}\nfun g(b: B): Int { if (b.v != null) { b.v = null\n return b.v ?: 9 }\n return 1 }\nprintln(g(B(3)))", "9\n"),
        ("var v: Int? = 3\nfun h() { v = null }\nfun g(): Int { if (v != null) { h()\n return v ?: 9 }\n return 1 }\nprintln(g())", "9\n"),
        ("fun g(): Int { var v: Int? = 3\n if (v != null) { val k = { -> v = null }\n k()\n return v ?: 9 }\n return 1 }\nprintln(g())", "9\n"),
        ("fun g(a: Int?): Int { if (a != null) { val s: Int = a ?: 9\n return s + a }\n return 1 }\nprintln(g(4))", "8\n"),
        ('fun g(): Int { var v: String? = "ab"\n if (v != null) { v = null\n return v?.length() ?: 9 }\n return 1 }\nprintln(g())', "9\n"),
    ],
)
def test_elvis_after_reassign(code: str, expected: str) -> None:
    assert run(code) == (expected, False)
