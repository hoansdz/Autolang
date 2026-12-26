"""Control flow, smart casts, defaults, collections and scoping in small programs"""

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
    "safe_chain": (
        """class A(var b: B?) {}
class B(var c: C?) {}
class C(val n: Int) {}
val a = A(B(null))
println(a.b?.c?.n ?: -1)
a.b = B(C(4))
println(a.b?.c?.n ?: -1)
""",
        """-1
4
""",
    ),
    "and_cast": (
        """fun f(a: Int?, b: Int?): Int { if (a != null && b != null) { return a + b }
 return 0 }
println(f(1, 2) + f(null, 2))
""",
        """3
""",
    ),
    "or_cast": (
        """fun f(a: Int?, b: Int?): Int { if (a == null || b == null) { return -1 }
 return a * b }
println(f(3, 4))
println(f(null, 4))
""",
        """12
-1
""",
    ),
    "and_use": (
        """fun f(a: String?): Bool { return a != null && a.length() > 2 }
println(f("abc"))
println(f(null))
""",
        """true
false
""",
    ),
    "or_use": (
        """fun f(a: String?): Bool { return a == null || a.length() > 2 }
println(f("a"))
println(f(null))
""",
        """false
true
""",
    ),
    "while_break": (
        """var i = 0
while (true) { i++
 if (i == 3) { continue }
 if (i > 5) { break } }
println(i)
""",
        """6
""",
    ),
    "nested_brk": (
        """var c = 0
for (i in 0..<4) { for (j in 0..<4) { if (j == i) { break }
 c++ } }
println(c)
""",
        """6
""",
    ),
    "step": (
        """for (i in 0..10 step 5) { print("${i};") }
println("")
""",
        """0;5;10;
""",
    ),
    "down": (
        """for (i in 3 downTo 1) { print("${i}") }
println("")
""",
        """321
""",
    ),
    "when1": (
        """fun f(x: Int): String { return when (x) { 1 -> "a"
 2, 3 -> "b"
 else -> "c" } }
println(f(1) + f(3) + f(9))
""",
        """abc
""",
    ),
    "when2": (
        """fun f(x: Int): String { return when { x < 0 -> "n"
 x == 0 -> "z"
 else -> "p" } }
println(f(-1) + f(0) + f(1))
""",
        """nzp
""",
    ),
    "smart_is": (
        """class A { constructor() {} }
class B extends A { val k = 5
 constructor() { super() } }
fun f(a: A): Int { if (a is B) { return a.k }
 return 0 }
println(f(B()) + f(A()))
""",
        """5
""",
    ),
    "default": (
        """fun f(a: Int, b: Int = 2, c: Int = 3): Int { return a * 100 + b * 10 + c }
println(f(1))
println(f(1, 5))
println(f(1, c = 9))
""",
        """123
153
129
""",
    ),
    "static_cnt": (
        """class C { static var n = 0
 constructor() { C.n += 1 } }
C()
C()
println(C.n)
""",
        """2
""",
    ),
    "ext": (
        """fun String.sh(): String { return this + "!" }
println("a".sh().sh())
""",
        """a!!
""",
    ),
    "op_prec": (
        """println(2 + 3 * 4 - 10 / 3)
println((2 + 3) * 4 % 7)
println(-2 * -3)
println(!(1 > 2) && true)
""",
        """11
6
6
true
""",
    ),
    "intdiv": (
        """println(-7 / 2)
println(-7 % 2)
""",
        """-3
-1
""",
    ),
    "cmpd": (
        """var a = 10
a -= 3
a *= 2
a /= 4
a %= 2
println(a)
""",
        """1
""",
    ),
    "arr2d": (
        """val g = [[1, 2], [3, 4]]
g[1][0] = 9
println(g[1][0] + g[0][1])
println(g)
""",
        """11
[[1, 2], [9, 4]]
""",
    ),
    "arrset": (
        """val a = [1, 2, 3]
a[0] += 5
a[2]++
println(a)
""",
        """[6, 2, 4]
""",
    ),
    "mapinc": (
        """val m = mutableMapOf<String, Int>()
for (w in ["a", "b", "a"]) { m[w] = (m[w] ?: 0) + 1 }
println(m["a"] ?: 0)
println(m["b"] ?: 0)
""",
        """2
1
""",
    ),
    "alias": (
        """val a = [1]
val b = a
b.add(2)
println(a.size())
""",
        """2
""",
    ),
    "strcmp": (
        """println("a" == "a")
println("a" != "b")
val x = "a" + "b"
println(x == "ab")
""",
        """true
true
true
""",
    ),
    "shadow": (
        """val x = 1
fun f(): Int { val x = 2
 return x }
println(f() + x)
""",
        """3
""",
    ),
    "param_shadow": (
        """class A(val n: Int) { fun f(n: Int): Int { return this.n * 10 + n } }
println(A(1).f(2))
""",
        """12
""",
    ),
    "lambda_ret": (
        """val f = { x: Int -> if (x > 0) "p" else "n" }
println(f(1) + f(-1))
""",
        """pn
""",
    ),
    "chain": (
        """println([5, 3, 8, 1].filter { |x| x > 2 }.map { |x| x * 2 }.sorted())
""",
        """[6, 10, 16]
""",
    ),
    "enumv": (
        """enum Ek { A, B }
val e = Ek.B
println(e == Ek.B)
println(when (e) { Ek.A -> 1
 Ek.B -> 2
 else -> 3 })
""",
        """true
2
""",
    ),
    "typealias": (
        """typealias F = (Int) -> Int
fun ap(f: F, x: Int): Int { return f(x) }
println(ap({ x -> x + 1 }, 2))
""",
        """3
""",
    ),
    "lateglob": (
        """fun g(): Int { return z }
val z = 4
println(g())
""",
        """4
""",
    ),
    "cyc": (
        """class A { var o: A? = null
 constructor() {} }
for (i in 0..<3000) { val a = A()
 val b = A()
 a.o = b
 b.o = a }
println("ok")
""",
        """ok
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_basic_programs(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
