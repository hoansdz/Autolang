"""The operand stack and the locals must survive an exception caught mid-expression or a finally block."""

import autolang
import pytest


def _run(code: str) -> str:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errors: list[str] = []
    c.setOnError(lambda msg: errors.append(msg))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    c.compileAndRun(path="script.al", data=code)
    assert not c.hasCompilerError(), errors
    output = (c.getOutput() or "").replace("\r\n", "\n")
    assert not c.hasException(), output
    return output


CASES: dict[str, tuple[str, str]] = {
    "s1": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): Int {
 try {
 val a = two(111, boom(1))
 } catch (e: Exception) {
 }
 return 7
}
fun g(p: Int): Int { return p - f() }
println(g(100))
""",
        """93
""",
    ),
    "s2": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): Int {
 try {
 val a = [111, boom(1)]
 } catch (e: Exception) {
 }
 return 7
}
fun g(p: Int): Int { return p - f() }
println(g(100))
""",
        """93
""",
    ),
    "s3": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun g(p: Int): Int { return p - (try { 50 + boom(1) } catch (e: Exception) { 7 }) }
println(g(100))
""",
        """93
""",
    ),
    "s4": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun g(p: Int): Int { return two(p, (try { two(50, boom(1)) } catch (e: Exception) { 7 })) }
println(g(100))
""",
        """107
""",
    ),
    "s5": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): String {
 var s = ""
 for (i in 0..<3) {
 try {
 s += "a" + "b" + boom(1)
 } catch (e: Exception) {
 s += "c"
 }
 }
 return s
}
println("x" + f())
""",
        """xccc
""",
    ),
    "s6": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): Int {
 var n = 0
 for (i in 0..<2000) {
 try {
 n += two(5, boom(1))
 } catch (e: Exception) {
 n += 1
 }
 }
 return n
}
println(1 + f())
""",
        """2001
""",
    ),
    "s7": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): Int {
 try {
 return two(3, boom(1))
 } finally {
 println("f")
 }
}
fun g(p: Int): Int {
 return p - (try { f() } catch (e: Exception) { 7 })
}
println(g(100))
""",
        """f
93
""",
    ),
    "s8": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
val c = {
 try {
 val a = two(111, boom(1))
 } catch (e: Exception) {
 }
 7
}
fun g(p: Int): Int { return p - c() }
println(g(100))
""",
        """93
""",
    ),
    "s9": (
        """fun boom(x: Int): Int {
 if (x > 0) { throw Exception("z") }
 return x
}
fun two(a: Int, b: Int): Int { return a + b }
fun f(): Int {
 try {
 val a = two(111, 5 / boom(0))
 } catch (e: Exception) {
 }
 return 7
}
fun g(p: Int): Int { return p - f() }
println(g(100))
""",
        """93
""",
    ),
    "fin_param": (
        """class P(var n: Int) {}
fun f(p: P): P {
 try {
 return p
 } finally {
 println(p.n)
 }
}
println(f(P(3)).n)
""",
        """3
3
""",
    ),
    "fin_closure": (
        """class P(var n: Int) {}
fun f(p: P): P {
 try {
 return p
 } finally {
 val c = { p.n + 1 }
 println(c())
 }
}
println(f(P(3)).n)
""",
        """4
3
""",
    ),
    "fin_local": (
        """fun f(): Int {
 var x = 5
 try {
 return x
 } finally {
 x += 1
 println(x)
 }
}
println(f())
""",
        """6
5
""",
    ),
    "fin_str": (
        """fun f(): String {
 var s = "a"
 try {
 return s
 } finally {
 s += "b"
 println(s)
 }
}
println(f())
""",
        """ab
a
""",
    ),
    "fin_float": (
        """fun f(): Float {
 var x = 1.5
 try {
 return x
 } finally {
 x *= 2.0
 println(x)
 }
}
println(f())
""",
        """3.000000
1.500000
""",
    ),
    "fin_list": (
        """fun f(): Array<Int> {
 val l = [1]
 try {
 return l
 } finally {
 l.add(2)
 }
}
println(f())
""",
        """[1, 2]
""",
    ),
    "fin_null": (
        """class P(var n: Int) {}
fun f(p: P?): P? {
 try {
 return p
 } finally {
 println(p == null)
 }
}
println(f(null) == null)
""",
        """true
true
""",
    ),
    "fin_catch": (
        """fun f(x: Int): Int {
 try {
 return x
 } catch (e: Exception) {
 return 0
 }
}
println(f(4))
""",
        """4
""",
    ),
    "fin_nested": (
        """fun f(x: Int): Int {
 try {
 try {
 return x
 } finally {
 println(x + 1)
 }
 } finally {
 println(x + 2)
 }
}
println(f(1))
""",
        """2
3
1
""",
    ),
    "fin_throw": (
        """fun f(x: Int): Int {
 try {
 return x
 } finally {
 throw Exception("n" + x)
 }
}
try {
 println(f(1))
} catch (e: Exception) {
 println(e.message)
}
println(2)
""",
        """n1
2
""",
    ),
    "fin_loop": (
        """fun f(x: Int): Int {
 try {
 return x
 } finally {
 x.toString()
 }
}
var t = 0
for (i in 0..<2000) { t += f(1) }
println(t)
""",
        """2000
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_exception_stack(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
