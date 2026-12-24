"""Code cut off before its closing brackets is an error, whatever strictMode says."""

import pytest

import autolang

CUT_OFF = [
    "fun f(): Int {\n    return 1\n",
    "val x = 3\nif (x > 1) {\n    println(x)\n",
    "class A {\n    val x = 1\n",
    "println([1, 2, 3]",
]


@pytest.mark.parametrize("strict", [False, True])
@pytest.mark.parametrize("code", CUT_OFF)
def test_missing_bracket_is_an_error(code, strict):
    comp = autolang.ACompiler()
    comp.setStrictMode(strict)
    assert comp.checkScript(code)["ok"] is False


@pytest.mark.parametrize("code", CUT_OFF[:3])
def test_partial_check_still_accepts_open_blocks(code):
    comp = autolang.ACompiler()
    result = comp.checkPartialScript(code)
    assert result["state"] == "checked" and result["ok"] is True


def test_completions_inside_an_open_block():
    code = "fun f() {\n    val total = 1\n    tot"
    labels = {c["label"] for c in autolang.ACompiler().getCompletions(code, 3, 8)}
    assert "total" in labels


@pytest.mark.parametrize("strict", [False, True])
def test_signature_help_inside_an_open_call(strict):
    comp = autolang.ACompiler()
    comp.setStrictMode(strict)
    code = "fun area(width: Int, height: Int): Int {\n    return width * height\n}\narea(2, "
    result = comp.getSignatureHelp(code, 4, 9)
    assert len(result["signatures"]) == 1
    assert result["activeParameter"] == 1


@pytest.mark.parametrize(
    ("code", "line", "col"),
    [("val x = 3\nif (x > 1) {\n    println(x)\n", 2, 12), ("println((1 + 2)", 1, 8)],
)
def test_error_points_at_the_open_bracket(code, line, col):
    diagnostics = autolang.ACompiler().checkScript(code)["diagnostics"]
    assert (line, col) in [(d["line"], d["col"]) for d in diagnostics if "but not found" in d["message"]]


def test_exact_syntax_error_comes_before_the_missing_bracket():
    first = autolang.ACompiler().checkScript("fun f( {}\n")["diagnostics"][0]
    assert (first["line"], first["col"]) == (1, 8)
