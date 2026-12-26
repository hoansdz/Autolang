"""Small whole programs mixing classes, generics, closures, exceptions and collections"""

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
    "thr_init": (
        """fun chk(n: Int): Int { if (n < 0) { throw Exception("neg") }
 return n }
class A(val n: Int) { val k = chk(n) }
val r = try { A(-1).k } catch (e: Exception) { println(e.message)
 0 }
println(r + A(4).k)
""",
        """neg
4
""",
    ),
    "thr_filter": (
        """var c = 0
for (i in 0..<50) { try { [1, 2, 3].filter { |x| if (x == 3) { throw Exception("q") }
 true } } catch (e: Exception) { c += 1 } }
println(c)
""",
        """50
""",
    ),
    "thr_sort": (
        """val l = [3, 1, 2]
try { l.sortedBy { |x| if (x == 2) { throw Exception("s") }
 x } } catch (e: Exception) { println(e.message) }
println(l)
""",
        """s
[3, 1, 2]
""",
    ),
    "thr_nested": (
        """fun a(): Int { try { throw Exception("1") } catch (e: Exception) { throw Exception(e.message + "2") } finally { print("f") }
 return 0 }
try { a() } catch (e: Exception) { println(e.message) }
""",
        """f12
""",
    ),
    "fin_order": (
        """fun f(): String { var s = ""
 for (i in 0..<3) { try { if (i == 1) { throw Exception("e") }
 s += "t" } catch (e: Exception) { s += "c" } finally { s += "f" } }
 return s }
println(f())
""",
        """tfcftf
""",
    ),
    "gen_inh": (
        """class A<T>(val v: T) { fun get(): T { return v } }
class B extends A<Int> { constructor() { super(5) } }
println(B().get() + 1)
""",
        """6
""",
    ),
    "gen_inh2": (
        """class A<T> { val l: Array<T> = []
 constructor() {}
 fun add(t: T) { l.add(t) }
 fun n(): Int { return l.size() } }
class B<T> extends A<T> { constructor() { super() }
 fun two(t: T) { add(t)
 add(t) } }
val b = B<String>()
b.two("x")
println(b.n())
println(b.l[1])
""",
        """2
x
""",
    ),
    "gen_static": (
        """class P<K, V>(val k: K, val v: V) { fun swap(): P<V, K> { return P<V, K>(v, k) } }
val p = P<Int, String>(1, "a").swap()
println("${p.k}${p.v}")
""",
        """a1
""",
    ),
    "stack_cls": (
        """class St<T> { val d: Array<T> = []
 constructor() {}
 fun push(t: T) { d.add(t) }
 fun pop(): T? { if (d.isEmpty()) { return null }
 return d.removeAt(d.size() - 1) } }
val s = St<Int>()
s.push(1)
s.push(2)
println(s.pop() ?: 0)
println(s.pop() ?: 0)
println(s.pop() ?: -1)
""",
        """2
1
-1
""",
    ),
    "linked": (
        """class N(val v: Int, var nx: N?) {}
var h: N? = null
for (i in 0..<5) { h = N(i, h) }
var s = 0
var c = h
while (c != null) { s = s * 10 + c.v
 c = c.nx }
println(s)
""",
        """43210
""",
    ),
    "tree": (
        """class T(val v: Int) { var l: T? = null
 var r: T? = null
 fun ins(x: Int) { if (x < v) { val a = l
 if (a == null) { l = T(x) } else { a.ins(x) } } else { val b = r
 if (b == null) { r = T(x) } else { b.ins(x) } } }
 fun walk(o: Array<Int>) { l?.walk(o)
 o.add(v)
 r?.walk(o) } }
val t = T(5)
for (x in [3, 8, 1, 4, 9]) { t.ins(x) }
val o: Array<Int> = []
t.walk(o)
println(o)
""",
        """[1, 3, 4, 5, 8, 9]
""",
    ),
    "clo_this": (
        """class C(var n: Int) { fun inc(): () -> Int { return { n += 1
 n } } }
val c = C(1)
val f = c.inc()
f()
println(f() * 10 + c.n)
""",
        """33
""",
    ),
    "clo_list": (
        """val fs: Array<() -> Int> = []
fun fill() { for (i in 0..<3) { val k = i
 fs.add({ k * k }) } }
fill()
println(fs.map { |f| f() }.joinToString(","))
""",
        """0,1,4
""",
    ),
    "clo_rec": (
        """class R { constructor() {}
 var f: ((Int) -> Int)? = null }
println("k")
""",
        """k
""",
    ),
    "clo_nest3": (
        """fun a(x: Int): (Int) -> ((Int) -> Int) { return { y: Int -> { z: Int -> x * 100 + y * 10 + z } } }
println(a(1)(2)(3))
""",
        """123
""",
    ),
    "clo_mut2": (
        """fun f(): Int { var a = 0
 val i = { a += 1 }
 val d = { a *= 2 }
 i()
 i()
 d()
 i()
 return a }
println(f())
""",
        """5
""",
    ),
    "fold": (
        """println([1, 2, 3].fold(10) { |a, x| a + x })
""",
        """16
""",
    ),
    "reduce": (
        """println([1, 2, 3].reduce { |a, x| a * 10 + x })
""",
        """123
""",
    ),
    "group": (
        """val g = ["a", "bb", "cc"].groupBy { |s| s.length() }
println(g[2]?.size() ?: 0)
""",
        """2
""",
    ),
    "anyall": (
        """println([1, 2].any { |x| x > 1 })
println([1, 2].all { |x| x > 1 })
""",
        """true
false
""",
    ),
    "mapnull": (
        """val m = mapOf("a" to 1)
val v = m["b"]
println(if (v == null) "none" else "some")
""",
        """none
""",
    ),
    "str_ops": (
        """val s = " Ab,c "
println(s.trim().toUpperCase())
println(s.trim().split(",").size())
println("abc".contains("bc"))
println("a-b".replace("-", "+"))
""",
        """AB,C
2
true
a+b
""",
    ),
    "conv": (
        """println("12".toInt() + 1)
println("x".toIntOrNull() ?: -1)
println(12.toString() + "!")
""",
        """13
-1
12!
""",
    ),
    "ifnull2": (
        """class U(val n: String?, val a: Int?) {}
fun d(u: U?): String { if (u == null) { return "0" }
 val n = u.n ?: return "1"
 return n }
println(d(null) + d(U(null, 1)) + d(U("z", 1)))
""",
        """01z
""",
    ),
    "early": (
        """fun f(l: Array<Int>): Int { for (x in l) { if (x > 2) { return x } }
 return -1 }
println(f([1, 3, 5]))
println(f([]))
""",
        """3
-1
""",
    ),
    "ret_in_try": (
        """fun f(): Int { for (i in 0..<5) { try { if (i == 3) { return i } } finally { print(".") } }
 return 9 }
println(f())
""",
        """....3
""",
    ),
    "set_op": (
        """val s = mutableSetOf(1, 2)
s.add(2)
s.add(3)
s.remove(1)
println(s.size())
println(s.contains(3))
""",
        """2
true
""",
    ),
    "opt_arg": (
        """fun f(a: Int?, b: String = "k"): String { return "${a ?: 0}${b}" }
println(f(null) + f(3, "z"))
""",
        """0k3z
""",
    ),
    "bigint": (
        """println(9223372036854775807)
println(2147483647 + 1)
""",
        """9223372036854775807
2147483648
""",
    ),
    "float_fmt": (
        """println(0.1 + 0.2)
println(1e3)
println(10.0 / 4)
""",
        """0.300000
1000.000000
2.500000
""",
    ),
    "while_cond": (
        """var a: Int? = 3
var s = 0
while (a != null) { s += a
 a = if (a > 1) a - 1 else null }
println(s)
""",
        """6
""",
    ),
    "cast_fail": (
        """class A { constructor() {} }
class B extends A { constructor() { super() } }
val a = A()
println((a as? B) == null)
""",
        """true
""",
    ),
    "gen_clo_arr": (
        """fun <T> pick(l: Array<T>, p: (T) -> Bool): T? { for (x in l) { if (p(x)) { return x } }
 return null }
println(pick<Int>([1, 5, 7], { x -> x > 3 }) ?: 0)
println(pick<String>(["a"], { s -> s == "b" }) ?: "-")
""",
        """5
-
""",
    ),
    "memo": (
        """val m = mutableMapOf<Int, Int>()
fun fb(n: Int): Int { if (n < 2) { return n }
 val c = m[n]
 if (c != null) { return c }
 val v = fb(n - 1) + fb(n - 2)
 m[n] = v
 return v }
println(fb(60))
""",
        """1548008755920
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_mixed_programs(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
