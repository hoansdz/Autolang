"""Return inference for closures with multiple exits."""
import pytest

import autolang


def compile_and_run(source: str) -> tuple[bool, str]:
    compiler = autolang.ACompiler()
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.setLimitOpcodeCount(20_000_000)
    compiler.compileAndRun(path="t.al", data=source)
    return compiler.hasCompilerError(), compiler.getOutput()


@pytest.mark.parametrize("body, expected", [
    ('if (p > 1) { return "a" }\n"b"', "a\nb"),
    ('if (p > 1) { return "a" } else { return "b" }', "a\nb"),
    ('if (p > 1) { return 1 }\ntry { 2 } catch (e: Exception) { 3 }', "1\n2"),
    ('when (p) {\n2 -> { return "two" }\nelse -> { println("other") }\n}\n"no"', "two\nother\nno"),
    ('try { if (p > 1) { return "a" } } finally { println("done") }\n"b"', "done\na\ndone\nb"),
    ("for (x in [1, 2]) { return x }\n7", "1\n1"),
    ("if (p > 1) { return p }\nnull", "2\nnull"),
    ('try { if (p > 1) { return "a" } } catch (e: Exception) { return "c" }\n"b"', "a\nb"),
    ('if (p > 1) { return }\nprintln("ok")', "ok"),
])
def test_inferred_exit(body, expected):
    calls = "f(2)\nf(0)" if expected == "ok" else "println(f(2))\nprintln(f(0))"
    error, output = compile_and_run(f"val f = {{ p: Int ->\n{body}\n}}\n{calls}")
    assert not error, output
    assert output.strip() == expected


@pytest.mark.parametrize("body", [
    'if (p > 1) { return "a" }\n1',
    'if (p > 1) { return 1 }\n"b"',
    "if (p > 1) { return }\n2",
    "if (p > 1) { return 2 }",
    'if (p > 1) { return 2 }\nprintln("none")',
])
def test_incompatible_exit(body):
    error, output = compile_and_run(f"val f = {{ p: Int ->\n{body}\n}}\nf(2)")
    assert error, output


def test_exits_in_generic_calls_and_nested_closures():
    error, output = compile_and_run('''val f = { x: Int ->
  if (x > 0) { return 1 }
  2.5 }
println(f(1) + f(0))
class Box<T>(val v: T) {
  fun conv<R>(g: (T) -> R): R { return g(v) }
}
println(Box<Int>(4).conv { |x|
  if (x > 3) { return "gt" }
  "le" })
val arr = { x: Int ->
  if (x > 0) { return [1, 2] }
  [3] }
println([5, 6].map { |x|
  if (x == 5) { return arr(1).map { |y|
    if (y == 1) { return "q" }
    "r" }.joinToString("") }
  "z" }.joinToString("|"))
val e = { x: Int ->
  val y = if (x > 0) { 1 } else { return 9 }
  y + 1 }
println(e(1) * 10 + e(0))
[1, 2, 3].forEach { |x|
  if (x == 2) { return }
  println(x) }
''')
    assert not error, output
    assert output.split() == ["3.500000", "gt", "qr|z", "29", "1", "3"]
