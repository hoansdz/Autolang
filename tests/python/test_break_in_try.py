"""'break'/'continue' rời khối try: gỡ phần bắt lỗi và chạy 'finally' trước khi nhảy."""

import pytest

import autolang

CASES: dict[str, tuple[str, str]] = {
    "break_then_throw": (
        'fun f() { for (i in 1..<5) { try { if (i == 1) { break } } catch (e: Exception) { println("sai") } }\n throw Exception("t") }\n'
        'try { f() } catch (e: Exception) { println("EX") }',
        "EX\n",
    ),
    "continue_then_throw": (
        'fun f() { for (i in 1..<3) { try { if (i == 1) { continue }\n println(i) } catch (e: Exception) { println("sai") } }\n throw Exception("t") }\n'
        'try { f() } catch (e: Exception) { println("EX") }',
        "2\nEX\n",
    ),
    "while_break": (
        'fun f() { var i = 0\n while (i < 3) { i = i + 1\n try { break } catch (e: Exception) { println("sai") } }\n throw Exception("t") }\n'
        'try { f() } catch (e: Exception) { println("EX") }',
        "EX\n",
    ),
    "nested_try": (
        'fun f() { for (i in 1..<5) { try { try { break } catch (e: Exception) { println("sai1") } } catch (e: Exception) { println("sai2") } }\n throw Exception("t") }\n'
        'try { f() } catch (e: Exception) { println("EX") }',
        "EX\n",
    ),
    "outer_try_kept": (
        'fun f() { try { for (i in 1..<5) { try { break } catch (e: Exception) { println("sai") } }\n throw Exception("t") } catch (e: Exception) { println("dung") } }\nf()',
        "dung\n",
    ),
    "finally_before_break": (
        'fun f() { for (i in 1..<5) { try { break } finally { println("fin") } }\n println("xong")\n throw Exception("t") }\n'
        'try { f() } catch (e: Exception) { println("EX") }',
        "fin\nxong\nEX\n",
    ),
    "finally_before_continue": (
        'fun f() { for (i in 1..<4) { try { if (i == 2) { continue }\n println("t${i}") } finally { println("f${i}") } }\n println("xong") }\nf()',
        "t1\nf1\nf2\nt3\nf3\nxong\n",
    ),
    "nested_finally": (
        'fun f() { for (i in 1..<4) { try { try { break } finally { println("a") } } finally { println("b") } }\n println("xong") }\nf()',
        "a\nb\nxong\n",
    ),
    "from_catch": (
        'fun f() { for (i in 1..<4) { try { throw Exception("x") } catch (e: Exception) { println("c${i}")\n if (i == 2) { break }\n continue } finally { println("f${i}") } }\n println("xong") }\nf()',
        "c1\nf1\nc2\nf2\nxong\n",
    ),
    "from_finally": (
        'fun f() { for (i in 1..<4) { try { throw Exception("x") } finally { println("f${i}")\n if (i == 2) { break }\n continue } }\n println("xong") }\nf()',
        "f1\nf2\nxong\n",
    ),
    "inner_break_outer_return": (
        'fun f(): Int { for (i in 1..<4) { try { for (j in 1..<4) { try { if (j == 2) { break } } finally { println("j${j}") } }\n if (i == 2) { return i } } finally { println("i${i}") } }\n return 9 }\nprintln(f())',
        "j1\nj2\ni1\nj1\nj2\ni2\n2\n",
    ),
    "throw_in_finally": (
        'fun f() { for (i in 1..<4) { try { break } finally { throw Exception("trong") } } }\ntry { f() } catch (e: Exception) { println(e.message) }\nprintln("ok")',
        "trong\nok\n",
    ),
    "loop_in_catch": (
        'try { throw Exception("n") } catch (e: Exception) { for (i in 1..<3) { try { continue } finally { println("f") } } }\nprintln("ok")',
        "f\nf\nok\n",
    ),
    "break_inside_outer_finally_only": (
        'fun f() { try { for (i in 1..<3) { break }\n println("sau") } finally { println("F") } }\nf()',
        "sau\nF\n",
    ),
    "closure": (
        'val g = { x: Int -> for (i in 1..<5) { try { if (i == x) { break } } catch (e: Exception) { println("sai") } finally { println("f${i}") } } }\n'
        'try { g(2)\n throw Exception("q") } catch (e: Exception) { println("q") }',
        "f1\nf2\nq\n",
    ),
    "endless_loop_sum": (
        "fun f(n: Int): Int { var i = 0\n var s = 0\n while (true) { i = i + 1\n try { if (i % 2 == 0) { continue }\n if (i > n) { break }\n s = s + i } finally { s = s + 100 } }\n return s }\nprintln(f(5))",
        "709\n",
    ),
}


@pytest.mark.parametrize("name", CASES)
def test_break_in_try(name: str) -> None:
    code, expected = CASES[name]
    compiler = autolang.ACompiler()
    compiler.setOnError(lambda message: None)
    compiler.setShowWarnings(False)
    compiler.compile("i.al", "")
    compiler.clearOutput()
    compiler.compileAndRun(path="s.al", data=code)
    assert not compiler.hasCompilerError() and not compiler.hasException()
    assert (compiler.getOutput() or "").replace("\r\n", "\n") == expected
