"""A block inside a closure has its own scope, as a block inside a function."""
import pytest

import autolang


def compile_and_run(source: str) -> tuple[bool, str]:
    compiler = autolang.ACompiler()
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.setLimitOpcodeCount(20_000_000)
    compiler.compileAndRun(path="t.al", data=source)
    return compiler.hasCompilerError(), compiler.getOutput()


def indent(body: str) -> str:
    return "\n".join("    " + line for line in body.split("\n"))


# The body reads the parameter p = 3 and returns an Int
WRAPPERS: dict[str, str] = {
    "function": "fun f(p: Int): Int {{\n{body}\n}}\nprintln(f(3))",
    "closure": "val f = {{ p: Int ->\n{body}\n}}\nprintln(f(3))",
    "closure_in_function": (
        "fun g(): Int {{\n val f = {{ p: Int ->\n{body}\n }}\n return f(3)\n}}\nprintln(g())"),
    "nested_closure": (
        "val o = {{ q: Int ->\n val f = {{ p: Int ->\n{body}\n }}\n f(q)\n}}\nprintln(o(3))"),
    "implicit_it": "println([3].map({{\n val p = it\n{body}\n}})[0])",
    "generic_function": (
        "fun <T> g(t: T): Int {{\n val f = {{ p: Int ->\n{body}\n }}\n return f(3)\n}}\n"
        'println(g<Int>(1))\nprintln(g<String>("a"))'),
    "method": (
        "class C(var k: Int) {{\n fun g(): Int {{\n  val f = {{ p: Int ->\n{body}\n  }}\n"
        "  return f(k)\n }}\n}}\nprintln(C(3).g())"),
    "generic_class": (
        "class C<T>(var k: T) {{\n fun g(): Int {{\n  val f = {{ p: Int ->\n{body}\n  }}\n"
        "  return f(3)\n }}\n}}\nprintln(C<Int>(1).g())"),
}

# name -> (statements, value of the last expression)
BODIES: dict[str, tuple[str, int]] = {
    "two_loops": (
        "var n = 0\nfor (x in [1, 2]) {\n n += x\n}\nfor (x in [3, 4]) {\n n += x * p\n}", 24),
    "loop_in_loop": (
        "var n = 0\nfor (x in [1, 2]) {\n for (y in [10, 20]) {\n  n += x * y\n }\n}", 90),
    "same_name_in_inner_loop": (
        "var n = 0\nfor (x in [1, 2]) {\n for (x in [10, 20]) {\n  n += x\n }\n n += x\n}", 63),
    "loops_over_variables": (
        "var n = 0\nval a = [1, 2]\nval s = setOf(5)\nval m = mapOf(\"a\" to 7)\n"
        "for (x in a) {\n n += x\n}\nfor (x in s) {\n n += x\n}\n"
        "for (k, v in m) {\n n += v\n}\nfor (k, v in m) {\n n += v\n}", 22),
    "loops_over_ranges": (
        "var n = 0\nfor (i in 0..<p) {\n n += i\n}\nfor (i in 0..p) {\n n += i\n}", 9),
    "c_style_loops": (
        "var n = 0\nfor (var i = 0; i < p; i++) {\n n += i\n}\nfor (var i = 0; i < 5; i++) {\n n += i\n}", 13),
    "local_in_each_branch": (
        "var n = 0\nif (p > 2) {\n val t = p * 2\n n += t\n} else {\n val t = 100\n n += t\n}\n"
        "if (p > 1) {\n val t = 1\n n += t\n}", 7),
    "block_hides_outer": (
        "var n = 0\nval t = 1\nif (p > 2) {\n val t = 50\n n += t\n}\nn += t", 51),
    "block_hides_parameter": (
        "var n = 0\nif (p > 2) {\n val p = 50\n n += p\n}\nn += p", 53),
    "local_in_loops": (
        "var n = 0\nfor (x in [1, 2]) {\n val t = x * 2\n n += t\n}\nwhile (n < 20) {\n val t = 5\n n += t\n}", 21),
    "try_blocks": (
        "var n = 0\ntry {\n val t = 1\n n += t\n throw Exception(\"a\")\n} catch (e: Exception) {\n"
        " val t = 10\n for (x in [1, 2]) {\n  n += x * t\n }\n} finally {\n val t = 100\n n += t\n}\n"
        "try {\n throw Exception(\"b\")\n} catch (e: Exception) {\n n += 1000\n}\nval z = 5\nn += z", 1136),
    "closures_in_two_loops": (
        "var n = 0\nfor (x in [1, 2]) {\n val h = { y: Int -> x * y }\n n += h(p)\n}\n"
        "for (x in [3]) {\n val h = { y: Int -> x + y }\n n += h(p)\n}", 15),
    "values_stay_apart": (
        "var n = 0\nval a = \"ab\"\nfor (x in [\"c\", \"d\"]) {\n val s = a + x\n n += s.length()\n}\n"
        "for (x in [1]) {\n val s = [x, 2]\n n += s.size()\n}\nval b = \"xyz\"\nn += a.length() + b.length()", 13),
}


@pytest.mark.parametrize("wrapper", WRAPPERS)
@pytest.mark.parametrize("name", BODIES)
def test_same_result_as_in_a_function(name: str, wrapper: str) -> None:
    body, value = BODIES[name]
    last = "return n" if wrapper == "function" else "n"
    failed, output = compile_and_run(WRAPPERS[wrapper].format(body=indent(body + "\n" + last)))
    assert not failed, output
    assert output == f"{value}\n" * (2 if wrapper == "generic_function" else 1)


def test_name_after_the_block_is_the_captured_one() -> None:
    source = (
        "fun g(): Int {\n val t = 7\n val f = { p: Int ->\n  var n = 0\n  if (p > 0) {\n   val t = 100\n"
        "   n += t\n  }\n  n += t\n  n\n }\n return f(1)\n}\nprintln(g())")
    assert compile_and_run(source) == (False, "107\n")


OUT_OF_SCOPE: dict[str, str] = {
    "if": "if (p > 0) {\n val inner = 1\n}\nprintln(inner)",
    "for": "for (inner in [1]) {\n println(inner)\n}\nprintln(inner)",
    "for_body": "for (x in [1]) {\n val inner = x\n}\nprintln(inner)",
    "catch": "try {\n println(1)\n} catch (inner: Exception) {\n println(2)\n}\nprintln(inner)",
}


@pytest.mark.parametrize("name", OUT_OF_SCOPE)
@pytest.mark.parametrize("wrapper", ["function", "closure"])
def test_not_visible_after_the_block(name: str, wrapper: str) -> None:
    head = "fun f(p: Int) {" if wrapper == "function" else "val f = { p: Int ->"
    failed, output = compile_and_run(f"{head}\n{indent(OUT_OF_SCOPE[name])}\n}}\nf(1)")
    assert failed
    assert "inner" in output


@pytest.mark.parametrize("wrapper", ["function", "closure"])
def test_same_block_still_rejects_a_second_declaration(wrapper: str) -> None:
    head = "fun f(p: Int) {" if wrapper == "function" else "val f = { p: Int ->"
    failed, output = compile_and_run(f"{head}\n if (p > 0) {{\n  val a = 1\n  val a = 2\n }}\n}}\nf(1)")
    assert failed
    assert "Redefinition of variable 'a'" in output


# A loop is never the value of the closure or branch around it, so neither is
# the last statement of its body
LOOPS: dict[str, tuple[str, int]] = {
    "while": ("while (n < 4) {\n n++\n}", 4),
    "while_true": ("while (true) {\n n++\n if (n == 3) {\n  break\n }\n}", 3),
    "for": ("for (x in [1, 2, 3]) {\n n += x\n}", 6),
    "for_call_last": ("val s = setOf(1, 2, 3)\nfor (x in [1, 2]) {\n n++\n s.remove(x)\n}\nn += s.size()", 3),
    "c_style": ("for (var i = 0; i < 5; i++) {\n if (i == 2) {\n  continue\n }\n n += i\n}", 8),
    "nested": ("for (x in [1, 2]) {\n var i = 0\n while (i < 3) {\n  n += x\n  i++\n }\n}", 9),
}
VALUES: dict[str, str] = {
    "closure": "val f = {{ p: Int ->\n var n = 0\n{body}\n n\n}}\nprintln(f(1))",
    "if": "val v = if (1 < 2) {{\n var n = 0\n{body}\n n\n}} else {{\n 0\n}}\nprintln(v)",
    "when": "val v = when (3) {{\n 3 -> {{\n  var n = 0\n{body}\n  n\n }}\n else -> 0\n}}\nprintln(v)",
    "try": "val v = try {{\n var n = 0\n{body}\n n\n}} catch (e: Exception) {{\n 0\n}}\nprintln(v)",
    "if_in_closure": ("val f = {{ p: Int ->\n if (p > 0) {{\n  var n = 0\n{body}\n  n\n }} else {{\n  0\n }}\n}}\n"
                      "println(f(1))"),
}


@pytest.mark.parametrize("name", LOOPS)
@pytest.mark.parametrize("wrapper", VALUES)
def test_loop_before_the_value(name: str, wrapper: str) -> None:
    body, value = LOOPS[name]
    failed, output = compile_and_run(VALUES[wrapper].format(body=indent(body)))
    assert not failed, output
    assert output == f"{value}\n"


def test_loop_as_the_whole_closure() -> None:
    source = "var n = 0\nval f = { p: Int ->\n while (n < p) {\n  n++\n }\n}\nf(4)\nprintln(n)"
    assert compile_and_run(source) == (False, "4\n")


def test_return_from_a_loop_in_a_closure() -> None:
    source = (
        "val f: (Int) -> String = { p: Int ->\n for (x in [1, 2, 3]) {\n  if (x == p) {\n   return \"hit\"\n  }\n }\n"
        " \"none\"\n}\nprintln(f(3) + f(9))")
    assert compile_and_run(source) == (False, "hitnone\n")


@pytest.mark.parametrize("inner", ["if (a > 1) {\n return 3\n}", "for (x in [1, 2]) {\n if (x == a) {\n  return 3\n }\n}"])
def test_return_in_the_middle_of_an_expression(inner: str) -> None:
    # The pending 1000 has to leave the stack, whatever the number of arguments
    source = (
        f"fun f(a: Int, b: Int): Int {{\n return 1000 + if (a > b) {{\n{indent(inner)}\n  5\n }} else {{\n  6\n }}\n}}\n"
        "var s = 0\nfor (var k = 0; k < 3000; k++) {\n s += f(2, 1)\n}\nprintln(s)\nprintln(f(0, 1))\nprintln(f(5, 9))")
    assert compile_and_run(source) == (False, "9000\n1006\n1006\n")


def test_return_through_finally_with_arguments() -> None:
    source = (
        "fun f(a: Int): Int {\n return 1000 + if (a > 0) {\n  try {\n   if (a > 1) {\n    return a\n   }\n  } finally {\n"
        "   print(\"f\")\n  }\n  5\n } else {\n  6\n }\n}\n"
        "var s = 0\nfor (i in 0..3) {\n s += f(i)\n}\nprintln(s)")
    assert compile_and_run(source) == (False, "fff2016\n")
