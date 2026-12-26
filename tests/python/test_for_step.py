"""'continue' trong 'for (khởi tạo; điều kiện; bước)' vẫn chạy phần bước."""

import pytest

import autolang

CASES: dict[str, tuple[str, str]] = {
    "continue": ("for (var i = 0; i < 4; i++) { if (i == 1) { continue }\n println(i) }", "0\n2\n3\n"),
    "break": ("for (var i = 0; i < 4; i++) { if (i == 2) { break }\n println(i) }", "0\n1\n"),
    "no_condition": ("for (var i = 0; ; i++) { if (i < 3) { continue }\n println(i)\n break }", "3\n"),
    "no_step": ("for (var i = 0; i < 3; ) { i = i + 1\n if (i == 2) { continue }\n println(i) }", "1\n3\n"),
    "nested": (
        "fun f() { for (var i = 0; i < 3; i = i + 1) { for (var j = 0; j < 3; j = j + 1) { if (j == i) { continue }\n println(i * 10 + j) } } }\nf()",
        "1\n2\n10\n12\n20\n21\n",
    ),
    "generic": (
        "fun <T> f(x: T, n: Int) { for (var i = 0; i < n; i = i + 1) { if (i == 1) { continue }\n println(\"${x}${i}\") } }\nf<String>(\"a\", 3)\nf<Int>(7, 3)",
        "a0\na2\n70\n72\n",
    ),
    "try_finally": (
        'fun f() { for (var i = 0; i < 3; i = i + 1) { try { if (i == 1) { continue }\n println("t${i}") } finally { println("f${i}") } } }\nf()',
        "t0\nf0\nf1\nt2\nf2\n",
    ),
    "linked_nodes": (
        "class N(var v: Int, var next: N?) {}\nfun f(h: N?) { for (var n: N? = h; n != null; n = n!.next) { if (n!.v == 2) { continue }\n println(n!.v) } }\nf(N(1, N(2, N(3, null))))",
        "1\n3\n",
    ),
}


@pytest.mark.parametrize("name", CASES)
def test_for_step(name: str) -> None:
    code, expected = CASES[name]
    compiler = autolang.ACompiler()
    compiler.setOnError(lambda message: None)
    compiler.setShowWarnings(False)
    compiler.setLimitOpcodeCount(200_000)
    compiler.compile("i.al", "")
    compiler.clearOutput()
    compiler.compileAndRun(path="s.al", data=code)
    assert (compiler.getOutput() or "").replace("\r\n", "\n") == expected
    assert not compiler.hasCompilerError() and not compiler.hasException()
