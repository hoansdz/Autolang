"""Everyday syntax: precedence, shadowing, named arguments, loops, classes."""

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
    "chain_nl": (
        """val s = [3, 1, 2]
 .map { |x| x * 2 }
 .filter { |x| x > 2 }
 .joinToString("-")
println(s)
""",
        """6-4
""",
    ),
    "nested_interp": (
        """val m = mapOf("a" to 1)
println("v=${m["a"] ?: 0} ${"in ${1 + 1}"}")
""",
        """v=1 in 2
""",
    ),
    "interp_if": (
        """val a = 3
println("${if (a > 2) "big" else "small"}!")
""",
        """big!
""",
    ),
    "interp_call": (
        """fun g(s: String): String { return s + s }
println("${g("x")}${g("y")}")
""",
        """xxyy
""",
    ),
    "raw_str": (
        """val a = 1
println(\"\"\"a "q" ${a} b\"\"\")
""",
        """a "q" 1 b
""",
    ),
    "esc": (
        """println("a\\tb\\\\c\\"d")
""",
        """a	b\\c"d
""",
    ),
    "prec1": (
        """println(1 + 2 * 3 - 4 / 2)
""",
        """5
""",
    ),
    "prec2": (
        """println(1 + 2 == 3 && 4 > 3 || false)
""",
        """true
""",
    ),
    "prec3": (
        """println(-2 * 3 + 10 % 4)
""",
        """-4
""",
    ),
    "prec4": (
        """val a: Int? = null
println(1 + (a ?: 2) * 3)
""",
        """7
""",
    ),
    "prec5": (
        """println(!(1 > 2) && 2 > 1)
""",
        """true
""",
    ),
    "neg_div": (
        """println(-7 / 2)
println(-7 % 3)
""",
        """-3
-1
""",
    ),
    "shadow1": (
        """val x = 1
fun f(x: Int): Int { return x + 1 }
println(f(5) + x)
""",
        """7
""",
    ),
    "shadow2": (
        """val x = 1
val f = { x: Int -> x * 2 }
println(f(4))
println(x)
""",
        """8
1
""",
    ),
    "shadow3": (
        """fun f(): Int {
 var s = 0
 for (i in 0..<3) { val t = i
 s += t }
 for (i in 0..<2) { val t = i * 10
 s += t }
 return s
}
println(f())
""",
        """13
""",
    ),
    "shadow4": (
        """class A(val n: Int) {
 fun f(n: Int): Int { return this.n * 10 + n }
}
println(A(3).f(4))
""",
        """34
""",
    ),
    "named": (
        """fun f(a: Int, b: Int = 5, c: String = "z"): String { return "${a}${b}${c}" }
println(f(1))
println(f(1, c = "q"))
println(f(a = 2, b = 3))
println(f(c = "w", a = 9))
""",
        """15z
15q
23z
95w
""",
    ),
    "comment": (
        """// c1
val a = 1 /* mid */ + 2 // end
/* multi
 line */
println(a)
""",
        """3
""",
    ),
    "semi": (
        """val a = 1; val b = 2; println(a + b)
""",
        """3
""",
    ),
    "op_nl": (
        """val a = 1 +
 2 +
 3
println(a)
""",
        """6
""",
    ),
    "and_nl": (
        """val a = true &&
 false
println(a)
""",
        """false
""",
    ),
    "elvis_nl": (
        """val m: String? = null
val s = m
 ?: "d"
println(s)
""",
        """d
""",
    ),
    "if_noblock": (
        """fun f(a: Int): Int {
 if (a > 1) return 5
 return 6
}
println(f(2) * 10 + f(1))
""",
        """56
""",
    ),
    "while_break": (
        """var i = 0
while (true) {
 i += 1
 if (i == 3) { continue }
 if (i > 5) { break }
}
println(i)
""",
        """6
""",
    ),
    "nested_loop": (
        """var c = 0
for (i in 0..<4) {
 for (j in 0..<4) {
 if (j == 2) { break }
 if (i == 1) { continue }
 c += 1
 }
}
println(c)
""",
        """6
""",
    ),
    "step": (
        """var s = ""
for (i in 10 downTo 1 step 3) { s += "${i} " }
println(s)
""",
        """10 7 4 1 
""",
    ),
    "recursion": (
        """fun fib(n: Int): Int { if (n < 2) { return n }
 return fib(n - 1) + fib(n - 2) }
println(fib(15))
""",
        """610
""",
    ),
    "mutual": (
        """fun ev(n: Int): Bool { if (n == 0) { return true }
 return od(n - 1) }
fun od(n: Int): Bool { if (n == 0) { return false }
 return ev(n - 1) }
println(ev(10))
""",
        """true
""",
    ),
    "poly": (
        """class A { constructor() {}
 fun n(): String { return "A" }
 fun hi(): String { return "hi " + n() } }
class B extends A { constructor() { super() }
 override fun n(): String { return "B" } }
val l: Array<A> = [A(), B()]
println(l.map { |x| x.hi() }.joinToString(","))
""",
        """hi A,hi B
""",
    ),
    "isas": (
        """class A { constructor() {} }
class B extends A { constructor() { super() }
 val k = 7 }
val a: A = B()
if (a is B) { println(a.k) }
println((a as B).k)
""",
        """7
7
""",
    ),
    "enum": (
        """enum C { RED, GREEN }
val c = C.GREEN
println(when (c) { C.RED -> "r"
 C.GREEN -> "g"
 else -> "?" })
""",
        """g
""",
    ),
    "ext": (
        """fun String.twice(): String { return this + this }
println("ab".twice().twice())
""",
        """abababab
""",
    ),
    "static": (
        """class U { constructor() {}
 static fun f(a: Int): Int { return a * 2 } }
println(U.f(4))
""",
        """8
""",
    ),
    "fnparam": (
        """fun ap(f: (Int) -> Int, x: Int): Int { return f(f(x)) }
println(ap({ x -> x + 3 }, 1))
""",
        """7
""",
    ),
    "retclo": (
        """fun add(n: Int): (Int) -> Int { return { x: Int -> x + n } }
println(add(2)(5))
""",
        """7
""",
    ),
    "counter": (
        """fun mk(): () -> Int {
 var c = 0
 return { c += 1
 c }
}
val a = mk()
val b = mk()
a()
a()
println(a() * 10 + b())
""",
        """31
""",
    ),
    "matrix": (
        """val g = [[1, 2], [3, 4]]
g[1][0] = 9
var s = 0
for (row in g) { for (v in row) { s += v } }
println(s)
""",
        """16
""",
    ),
    "map_nested": (
        """val m = mutableMapOf<String, Array<Int>>()
for (w in ["ab", "c", "ad"]) {
 val k = w.substring(0, 1)
 val l = m[k] ?: []
 l.add(w.length())
 m[k] = l
}
println(m["a"]?.size() ?: 0)
""",
        """2
""",
    ),
    "safe_chain": (
        """class A(var b: B?) {}
class B(var s: String?) {}
val x: A? = A(B(null))
println(x?.b?.s?.length() ?: -1)
println(A(B("abc")).b?.s?.length() ?: -1)
""",
        """-1
3
""",
    ),
    "compound": (
        """var a = 10
a -= 3
a *= 4
a /= 5
a %= 3
println(a)
""",
        """2
""",
    ),
    "idx_comp": (
        """val l = [1, 2]
l[1] += 5
l[0] *= 3
println(l[0] * 10 + l[1])
""",
        """37
""",
    ),
    "fld_comp": (
        """class A(var n: Int) {}
val a = A(2)
a.n += 3
a.n *= 2
println(a.n)
""",
        """10
""",
    ),
    "intfloat": (
        """println(3 / 2)
println(3.0 / 2)
println(3 * 0.5)
println(7.toFloat() / 2)
""",
        """1
1.500000
1.500000
3.500000
""",
    ),
    "try_val": (
        """fun p(s: String): Int { return try { if (s == "x") { throw Exception("b") }
 1 } catch (e: Exception) { -1 } finally { print("f") } }
println(p("x"))
println(p("y"))
""",
        """f-1
f1
""",
    ),
    "destruct_arr": (
        """val (a, b) = [4, 5]
println(a * b)
""",
        """20
""",
    ),
    "genclass": (
        """class Box<T>(var v: T) {
 fun map<R>(f: (T) -> R): Box<R> { return Box<R>(f(v)) }
}
println(Box<Int>(4).map<String>({ x -> "v${x}" }).v)
""",
        """v4
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_syntax_cases(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
