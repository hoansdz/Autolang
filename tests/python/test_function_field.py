"""Gọi trường kiểu hàm qua đối tượng (`hh.f(2)`) và kiểm kiểu đối số khi gọi hàm đối tượng."""

from __future__ import annotations

from typing import Any

import autolang
import pytest

DECLARATIONS: str = """
class In(var v: Int) {}
class Sub extends In {
    constructor(w: Int) {
        super(w)
    }
}
class Box<T>(var f: (T) -> T) {}
class H {
    var f: (Int) -> Int = { x: Int -> x }
    var two: (Int, String) -> String = { a: Int, b: String -> b + a.toString() }
    var say: () -> Void = { -> println("said") }
    var obj: (In) -> In = { i: In -> In(i.v + 1) }
    fun viaThis(): Int { return this.f(3) }
    fun viaName(): Int { return f(4) + this.f(5) }
    fun other(o: H): Int { return o.f(1) + this.f(1) }
    fun inLambda(): Int {
        val g = { x: Int -> this.f(x) + f(x) }
        return g(2)
    }
}
class W {
    var h: H = H()
}
fun make(): H {
    println("made")
    return H()
}
fun viaParam(h: H): Int { return h.f(6) }
fun checked(h: H?): Int {
    if (h == null) { return -1 }
    return h.f(8)
}
val hh = H()
val o = H()
o.f = { x: Int -> x + 100 }
"""


def run(code: str) -> tuple[bool, str]:
    compiler: Any = autolang.ACompiler()
    ran: bool = bool(compiler.compileAndRun("main.al", DECLARATIONS + code))
    return ran, (compiler.getOutput() or "").replace("\r\n", "\n").strip()


@pytest.mark.parametrize(("code", "expected"), [
    ("println(hh.f(2))", "2"),
    ("println(o.f(2))", "102"),
    ('println(hh.two(1, "b"))', "b1"),
    ("hh.say()", "said"),
    ("println(hh.obj(In(4)).v)", "5"),
    ("println(hh.viaThis())", "3"),
    ("println(hh.viaName())", "9"),
    ("println(hh.other(o))", "102"),
    ("println(hh.inLambda())", "4"),
    ("println(viaParam(o))", "106"),
    ("println(checked(o) + checked(null))", "107"),
    ("val w = W()\nw.h = o\nprintln(w.h.f(1))", "101"),
    ("println(make().f(9))", "made\n9"),
    ('val b = Box<String>({ x: String -> x + "!" })\nprintln(b.f("hey"))', "hey!"),
    ("val xs = [hh, o]\nprintln(xs[1].f(1))", "101"),
    ("var t = 0\nfor (i in 0..<5) { t += o.f(i) }\nprintln(t)", "510"),
    ("val g = { x: Int -> o.f(x) }\nprintln(g(1))", "101"),
    ("println(hh.f(hh.f(1) + o.f(1)))", "102"),
])
def test_calling_a_function_field(code: str, expected: str) -> None:
    ran, output = run(code)
    assert ran, output
    assert output == expected


@pytest.mark.parametrize(("code", "message"), [
    ("println(hh.f(1, 2))", "expects 1 argument but 2 were given"),
    ('println(hh.f("a"))', "At argument 1 expected Int but String found"),
    ("fun q(h: H?): Int { return h.f(2) }", "nullable value"),
    ("fun q(h: H?): Int? { return h?.f(2) }", "Cannot call function field 'f' with '?.'"),
    ("class P {\n    private var f: (Int) -> Int = { x: Int -> x }\n}\nprintln(P().f(1))", "private"),
])
def test_wrong_calls_to_a_function_field_are_rejected(code: str, message: str) -> None:
    ran, output = run(code)
    assert not ran
    assert message in output


@pytest.mark.parametrize(("code", "message"), [
    ('val f: (Int) -> Int = { x: Int -> x }\nprintln(f("a"))', "At argument 1 expected Int but String found"),
    ("val f: (In) -> Int = { x: In -> x.v }\nprintln(f(5))", "At argument 1 expected In but Int found"),
    ('val f: ((Int) -> Int, In) -> Int = { g: (Int) -> Int, x: In -> g(x.v) }\nprintln(f({ y: Int -> y }, "abc"))',
     "At argument 2 expected In but String found"),
    ("val d: ((Int, Int) -> Int) -> Int = { g: (Int, Int) -> Int -> g(1, 2) }\nval one = { a: Int -> a }\nprintln(d(one))",
     "Type mismatch: expected '(Int, Int)->Int' but found '(Int)->Int'"),
    ("val f: (Sub) -> Int = { x: Sub -> x.v }\nprintln(f(In(1)))", "At argument 1 expected Sub but In found"),
])
def test_arguments_of_a_function_object_are_type_checked(code: str, message: str) -> None:
    ran, output = run(code)
    assert not ran
    assert message in output


@pytest.mark.parametrize(("code", "expected"), [
    ("val f: (Float) -> Float = { x: Float -> x * 2.0 }\nprintln(f(3) == 6.0)", "true"),
    ('val f: (Any) -> String = { x: Any -> "any" }\nprintln(f("s"))', "any"),
    ("val f: (Int?) -> Int = { x: Int? -> x ?? 9 }\nprintln(f(null) + f(4))", "13"),
    ("val f: ((Int) -> Int, Float) -> Bool = { g: (Int) -> Int, x: Float -> x == 1.0 }\nprintln(f({ y: Int -> y }, 1))", "true"),
    ("val f: (Array<Int>) -> Int = { x: Array<Int> -> x.size() }\nprintln(f([1, 2, 3]) + f([]))", "3"),
    ("val f: (In) -> Int = { x: In -> x.v }\nprintln(f(Sub(5)))", "5"),
])
def test_arguments_that_convert_are_accepted(code: str, expected: str) -> None:
    ran, output = run(code)
    assert ran, output
    assert output == expected
