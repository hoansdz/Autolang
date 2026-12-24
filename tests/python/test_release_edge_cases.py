"""Các ca biên của việc giải phóng: gán trường và ném/bắt lỗi nhiều lần không được làm tăng bộ nhớ."""

from __future__ import annotations

from typing import Any

import autolang
import pytest

HEADER: str = """
class In(var v: Int) {
    var link: In? = null
}
var k = 0
fun bad(n: Int): In {
    if (n > 0) { throw Exception("m" + n.toString()) }
    return In(1)
}
"""
OBJECT: str = "class H {\n    var o: In = In(0)\n}\nval hh = H()"

# tên: (khai báo, thân của step(), kết quả mong đợi)
CASES: dict[str, tuple[str, str, str]] = {
    "new value reads the old one": (OBJECT, "hh.o = In(1)\nhh.o = In(hh.o.v + 1)\nreturn hh.o.v.toString()", "2"),
    "new value replaces the same field": (
        OBJECT + "\nfun mk(): In {\n    hh.o = In(5)\n    return In(6)\n}",
        "hh.o = mk()\nreturn hh.o.v.toString()", "6"),
    "field replaced while it is an argument": (
        OBJECT + "\nfun swap(): Int {\n    hh.o = In(9)\n    return 1\n}\nfun use(a: In, b: Int): Int { return a.v + b }",
        "hh.o = In(3)\nreturn use(hh.o, swap()).toString()", "4"),
    "field replaced while its method runs": (
        "class P(var v: Int) {\n    fun go(): Int {\n        hh.p = P(100)\n        val j = P(55)\n        return this.v\n    }\n}\n"
        "class H {\n    var p: P = P(0)\n}\nval hh = H()",
        "hh.p = P(4)\nreturn hh.p.go().toString()", "4"),
    "chain": (OBJECT, "val a = In(1)\na.link = In(2)\nhh.o = a\nhh.o = In(4)\nreturn hh.o.v.toString()", "4"),
    "pop the head": (
        "class H {\n    var head: In? = null\n}\nval hh = H()",
        "val a = In(1)\na.link = In(2)\nhh.head = a\nval h = hh.head\nif (h != null) { hh.head = h.link }\n"
        "val g = hh.head\nif (g == null) { return \"null\" }\nreturn g.v.toString()", "2"),
    "cycle": (OBJECT, "val a = In(1)\nval b = In(2)\na.link = b\nb.link = a\nhh.o = a\nhh.o = In(3)\nreturn hh.o.v.toString()", "3"),
    "inherited field": (
        "class B {\n    var o: In = In(0)\n}\nclass D extends B {\n    constructor() {\n        super()\n    }\n    fun put(x: Int) { this.o = In(x) }\n}\nval hh = D()",
        "hh.put(1)\nhh.o = In(2)\nhh.put(3)\nreturn hh.o.v.toString()", "3"),
    "generic class": (
        "class Box<T>(var x: T) {\n    fun put(n: T) { this.x = n }\n}\nval hh = Box<In>(In(0))",
        "hh.x = In(1)\nhh.put(In(2))\nreturn hh.x.v.toString()", "2"),
    "function field": (
        "class H {\n    var f: (Int) -> Int = { x: Int -> x }\n}\nval hh = H()",
        "val a = In(k)\nhh.f = { x: Int -> x + a.v }\nhh.f = { x: Int -> x + 1 + a.v - a.v }\nreturn hh.f(1).toString()", "2"),
    "assigned inside a lambda": (OBJECT, "val go = { x: Int -> hh.o = In(x) }\ngo(1)\ngo(2)\nreturn hh.o.v.toString()", "2"),
    "swap two fields": (
        "class H {\n    var a: In = In(0)\n    var b: In = In(0)\n}\nval hh = H()",
        "hh.a = In(1)\nhh.b = In(2)\nval t = hh.a\nhh.a = hh.b\nhh.b = t\nreturn hh.a.v.toString() + hh.b.v.toString()", "21"),
    "map field": (
        "class H {\n    var m: Map<String, In> = Map<String, In>()\n}\nval hh = H()",
        'hh.m = Map<String, In>()\nhh.m["a"] = In(1)\nhh.m["a"] = In(2)\nreturn hh.m.size().toString()', "1"),
    "nested path": (
        "class M {\n    var o: In = In(0)\n}\nclass H {\n    var m: M = M()\n}\nval hh = H()",
        "hh.m.o = In(1)\nhh.m = M()\nhh.m.o = In(3)\nreturn hh.m.o.v.toString()", "3"),
    "throw and catch": ("", 'try { throw Exception("x") } catch (e) { return e.message }\nreturn "no"', "x"),
    "caught without a use": ("", "try { bad(1) } catch (e) { k = k }\nreturn \"x\"", "x"),
    "assignment that throws keeps the old value": (
        OBJECT, "hh.o = In(5)\ntry { hh.o = bad(1) } catch (e) { k = k }\nreturn hh.o.v.toString()", "5"),
    "rethrow": ("", "try {\n    try { bad(1) } catch (e) { throw e }\n} catch (e2) { return e2.message }\nreturn \"no\"", "m1"),
    "throw another one from catch": (
        "", 'try {\n    try { bad(1) } catch (e) { throw Exception(e.message + "b") }\n} catch (e2) { return e2.message }\nreturn "no"', "m1b"),
    "finally": (
        "", 'var r = ""\ntry {\n    try { bad(2) } finally { r += "f" }\n} catch (e) { r += e.message }\nreturn r', "fm2"),
    "exception kept after catch": (
        "var keep: Exception? = null\nfun hold() {\n    try { bad(3) } catch (e) { keep = e }\n}",
        'hold()\nval j = In(9)\nval z = keep\nif (z == null) { return "null" }\nreturn z.message', "m3"),
    "thrown by the machine": ("", "val z = k - k\ntry { println(1 / z) } catch (e) { return \"caught\" }\nreturn \"no\"", "caught"),
    "thrown through a lambda": ("", "val f = { x: Int -> bad(x).v }\ntry { f(4) } catch (e) { return e.message }\nreturn \"no\"", "m4"),
}


def build(name: str) -> Any:
    declarations, body, _ = CASES[name]
    program: str = (
        HEADER + declarations + "\nfun step(): String {\nk += 1\n" + body + "\n}\n"
        'fun many(times: Int): String {\n    var r = ""\n    for (i in 0..<times) { r = step() }\n    return r\n}\n'
    )
    compiler: Any = autolang.ACompiler()
    compiler.setKeepAliveAfterRun(True)
    assert compiler.compileAndRun("main.al", program), compiler.getOutput()
    return compiler


@pytest.mark.parametrize("name", list(CASES))
def test_repeating_does_not_grow_memory(name: str) -> None:
    compiler: Any = build(name)
    expected: str = CASES[name][2]
    assert compiler.callFunction("many", 10) == expected
    compiler.collectGarbage()
    before: int = compiler.getCurrentManagedMemory()
    assert compiler.callFunction("many", 5000) == expected
    compiler.collectGarbage()
    assert compiler.getCurrentManagedMemory() <= before + 256


def test_uncaught_exceptions_in_host_calls_are_released() -> None:
    compiler: Any = autolang.ACompiler()
    compiler.setKeepAliveAfterRun(True)
    assert compiler.compileAndRun("main.al", HEADER + "fun h(n: Int): Int { return bad(n).v }\n"), compiler.getOutput()

    def fail(times: int) -> None:
        for _ in range(times):
            with pytest.raises(Exception, match="m1"):
                compiler.callFunction("h", 1)

    fail(10)
    compiler.collectGarbage()
    before: int = compiler.getCurrentManagedMemory()
    fail(2000)
    compiler.collectGarbage()
    assert compiler.getCurrentManagedMemory() <= before + 256
    assert compiler.callFunction("h", 0) == 1
