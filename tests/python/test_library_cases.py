"""Everyday use of the language and its standard library."""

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
    "inh_field": (
        """class A(var x: Int) {
 fun g(): Int { return x }
}
class B extends A {
 var y: Int = 5
 constructor() { super(2) }
 @override
 fun g(): Int { return x * y }
}
val a: A = B()
println(a.g())
a.x = 4
println(a.g())
""",
        """10
20
""",
    ),
    "inh_list": (
        """class A(var x: Int) {
 fun g(): String { return "A" }
}
class B extends A {
 constructor(n: Int) { super(n) }
 @override
 fun g(): String { return "B" + x }
}
val l: Array<A> = [A(1), B(2), A(3)]
println(l.map { |a| a.g() }.joinToString("-"))
""",
        """A-B2-A
""",
    ),
    "is_cast": (
        """class A(var x: Int) {}
class B extends A {
 constructor(n: Int) { super(n) }
 fun only(): Int { return x + 100 }
}
fun f(a: A): Int {
 if (a is B) {
 return a.only()
 }
 return a.x
}
println(f(B(1)))
println(f(A(1)))
""",
        """101
1
""",
    ),
    "when_is": (
        """class A(var x: Int) {}
class B extends A {
 constructor(n: Int) { super(n) }
 fun only(): Int { return x + 100 }
}
fun f(a: A): Int {
 return when (a) {
 is B -> a.only()
 else -> a.x
 }
}
println(f(B(1)))
println(f(A(1)))
""",
        """101
1
""",
    ),
    "clo_this": (
        """class C(var n: Int) {
 fun inc(): () -> Int {
 return {
 n += 1
 n
 }
 }
}
val c = C(5)
val i = c.inc()
i()
println(i())
println(c.n)
""",
        """7
7
""",
    ),
    "clo_param_clo": (
        """fun ap(f: (Int) -> Int, g: (Int) -> Int, x: Int): Int {
 return g(f(x))
}
var k = 2
println(ap({ x: Int -> x * k }, { x: Int -> x + k }, 5))
""",
        """12
""",
    ),
    "clo_ret_clo": (
        """fun add(a: Int): (Int) -> (Int) -> Int {
 return { b: Int -> { c: Int -> a * 100 + b * 10 + c } }
}
println(add(1)(2)(3))
""",
        """123
""",
    ),
    "fold_cap": (
        """fun f(): Int {
 var calls = 0
 val s = [1, 2, 3].fold(0) { |a, b|
 calls += 1
 a + b
 }
 return s * 10 + calls
}
println(f())
""",
        """63
""",
    ),
    "sort_cap": (
        """fun f(): String {
 var sign = -1
 val l = [3, 1, 2].sortedBy { |x| x * sign }
 return l.joinToString(",")
}
println(f())
""",
        """3,2,1
""",
    ),
    "map_mut": (
        """val m = mutableMapOf("a" to 1)
m["b"] = 2
m["a"] = (m["a"] ?: 0) + 10
m.remove("b")
println(m.size())
println(m["a"])
""",
        """1
11
""",
    ),
    "set_ops": (
        """val s = mutableSetOf(1, 2, 2, 3)
s.add(3)
s.remove(1)
println(s.size())
println(s.contains(2))
""",
        """2
true
""",
    ),
    "str_ops": (
        """val s = "Xin chào"
println(s.length())
println(s.uppercase())
println(s.substring(0, 3))
println(s.contains("chào"))
""",
        """8
XIN CHÀO
Xin
true
""",
    ),
    "exc_nested": (
        """fun f(n: Int): Int {
 try {
 if (n == 1) { throw Exception("one") }
 try {
 throw Exception("in")
 } catch (e: Exception) {
 println(e.message)
 throw Exception("out")
 }
 } catch (e: Exception) {
 println(e.message)
 return 5
 }
}
println(f(1))
println(f(2))
""",
        """one
5
in
out
5
""",
    ),
    "exc_cap": (
        """fun f(): String {
 var log = ""
 val c = { m: String -> log = log + m }
 try {
 c("a")
 throw Exception("x")
 } catch (e: Exception) {
 c("b")
 } finally {
 c("c")
 }
 return log
}
println(f())
""",
        """abc
""",
    ),
    "exc_loop": (
        """fun f(): Int {
 var n = 0
 for (i in 0..<10) {
 try {
 if (i % 2 == 0) { throw Exception("e") }
 n += i
 } catch (e: Exception) {
 continue
 }
 }
 return n
}
println(f())
""",
        """25
""",
    ),
    "custom_exc": (
        """class MyE extends Exception {
 constructor(m: String) { super(m) }
}
try {
 throw MyE("boo")
} catch (e: MyE) {
 println(e.message)
}
""",
        """boo
""",
    ),
    "static_cnt": (
        """class C {
 static var n: Int = 0
 static fun hit(): Int {
 n += 1
 return n
 }
}
C.hit()
println(C.hit())
println(C.n)
""",
        """2
2
""",
    ),
    "safe_chain": (
        """class N(var v: Int, var next: N?) {}
fun sum(n: N?): Int {
 var c = n
 var s = 0
 while (c != null) {
 s += c.v
 c = c.next
 }
 return s
}
println(sum(N(1, N(2, N(3, null)))))
""",
        """6
""",
    ),
    "list_link": (
        """class N(var v: Int, var next: N?) {}
fun rev(n: N?): N? {
 var p: N? = null
 var c = n
 while (c != null) {
 val nx = c.next
 c.next = p
 p = c
 c = nx
 }
 return p
}
val r = rev(N(1, N(2, N(3, null))))
println(r?.v)
println(r?.next?.next?.v)
println(r?.next?.next?.next?.v)
""",
        """3
1
null
""",
    ),
    "shadow": (
        """fun f(): Int {
 val x = 1
 if (true) {
 val x = 2
 println(x)
 }
 return x
}
println(f())
""",
        """2
1
""",
    ),
    "rec_fib": (
        """fun fib(n: Int): Int {
 if (n < 2) { return n }
 return fib(n - 1) + fib(n - 2)
}
println(fib(20))
""",
        """6765
""",
    ),
    "lbl_nested": (
        """fun f(): Int {
 var c = 0
 for (i in 0..<5) {
 for (j in 0..<5) {
 if (j == 3) { break }
 if (j == 1) { continue }
 c += 1
 }
 }
 return c
}
println(f())
""",
        """10
""",
    ),
    "int_math": (
        """println(-7 / 2)
println(-7 % 3)
println(7 % -3)
println(1 + 2 * 3 - 4 / 2)
println((1 + 2) * 3)
""",
        """-3
-1
1
5
9
""",
    ),
    "generic_cls": (
        """class Box<T>(var v: T) {
 fun map<R>(f: (T) -> R): Box<R> {
 return Box<R>(f(v))
 }
}
println(Box<Int>(3).map<String>({ x: Int -> "n" + x }).v)
""",
        """n3
""",
    ),
    "generic_cap": (
        """fun rep<T>(x: T, n: Int): Array<T> {
 val l = mutableListOf<T>()
 var i = 0
 val add = { l.add(x) }
 while (i < n) {
 add()
 i += 1
 }
 return l
}
println(rep<String>("a", 3).joinToString(""))
""",
        """aaa
""",
    ),
    "ext_fun": (
        """fun Int.twice(): Int { return this * 2 }
fun String.shout(): String { return this + "!" }
println(4.twice())
println("hi".shout())
""",
        """8
hi!
""",
    ),
    "named_def": (
        """fun f(a: Int, b: Int = 2, c: Int = 3): Int { return a * 100 + b * 10 + c }
println(f(1))
println(f(1, c = 9))
println(f(b = 5, a = 4))
""",
        """123
129
453
""",
    ),
    "op_over": (
        """class V(val x: Int) {
 operator fun plus(o: V): V { return V(x + o.x) }
}
println((V(1) + V(2)).x)
""",
        """3
""",
    ),
    "groupby": (
        """val g = ["a", "bb", "cc"].groupBy { |s| s.length() }
println(g[2]?.size())
println(g[3]?.size())
""",
        """2
null
""",
    ),
    "elvis_throw": (
        """fun f(x: Int?): Int {
 val y = x ?: throw Exception("nil")
 return y + 1
}
println(f(1))
try {
 f(null)
} catch (e: Exception) {
 println(e.message)
}
""",
        """2
nil
""",
    ),
    "arr2d": (
        """val g = [[1, 2], [3, 4]]
g[1][0] = 9
g[0][1] += 5
println(g[1][0] + g[0][1])
println(g)
""",
        """16
[[1, 7], [9, 4]]
""",
    ),
    "d_types": (
        """val a: Any = 5
if (a is Int) {
 println(a + 1)
}
val b: Any = "s"
println(b is String)
println(b is Int)
println((b as String).length())
""",
        """6
true
false
1
""",
    ),
    "safe_cast": (
        """val a: Any = 5
val s = a as? String
println(s ?: "no")
val i = a as? Int
println(i ?: 0)
""",
        """no
5
""",
    ),
    "take_drop": (
        """val l = [1, 2, 3, 4]
println(l.take(2))
println(l.drop(3))
println(l.first())
println(l.last())
println(l.reversed())
""",
        """[1, 2]
[4]
1
4
[4, 3, 2, 1]
""",
    ),
    "any_all": (
        """val l = [1, 2, 3]
println(l.any { |x| x > 2 })
println(l.all { |x| x > 2 })
println(l.none { |x| x > 5 })
println(l.count { |x| x > 1 })
""",
        """true
false
true
2
""",
    ),
    "sumof": (
        """println([1, 2, 3].sum())
println([1, 2, 3].sumOf { |x| x * 2 })
println([3, 9, 2].maxOrNull())
println([3, 9, 2].minOrNull())
""",
        """6
12
9
2
""",
    ),
    "index": (
        """val l = ["a", "b"]
println(l.indexOf("b"))
println(l.indexOf("z"))
println(l.getOrNull(7))
println(l.contains("a"))
""",
        """1
-1
null
true
""",
    ),
    "oob": (
        """val l = [1]
try {
 println(l[3])
} catch (e: Exception) {
 println("caught")
}
println("go on")
""",
        """caught
go on
""",
    ),
    "div0": (
        """fun f(a: Int, b: Int): Int { return a / b }
try {
 println(f(1, 0))
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "npe": (
        """class P(var n: Int) {}
fun f(p: P?): Int { return p!.n }
try {
 println(f(null))
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "badcast": (
        """val a: Any = 5
try {
 println(a as String)
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "parse": (
        """println("12".toInt() + 1)
println("x".toIntOrNull())
println("1.5".toFloat() * 2)
println(5.toString() + "a")
""",
        """13
null
3.000000
5a
""",
    ),
    "fl_int": (
        """println(7.0 / 2)
println(7 / 2.0)
println(2.9.toInt())
println(1 == 1.0)
""",
        """3.500000
3.500000
2
true
""",
    ),
    "bigmul": (
        """println(1000000 * 1000000)
println(9223372036854775807)
""",
        """1000000000000
9223372036854775807
""",
    ),
    "iter_map": (
        """var s = ""
for ((k, v) in mapOf("a" to 1, "b" to 2)) {
 s += k + v
}
println(s.length())
""",
        """4
""",
    ),
    "step_down": (
        """var s = ""
for (i in 5 downTo 1 step 2) {
 s += i
}
println(s)
""",
        """531
""",
    ),
    "in_range": (
        """println(3 in 1..5)
println(6 !in 1..5)
println(5 in 1..<5)
""",
        """true
true
false
""",
    ),
    "templ": (
        """val a = 3
val s = "x"
println("${a + 1}-$s-${s.length()}")
println("${if (a > 2) "big" else "small"}")
""",
        """4-x-1
big
""",
    ),
    "raw": (
        """val s = \"\"\"a
b\"\"\"
println(s.length())
""",
        """3
""",
    ),
    "assoc": (
        """val m = ["a", "bb"].associateWith { |s| s.length() }
println(m["bb"])
println(m.keys().size())
println(m.values().sum())
""",
        """2
2
3
""",
    ),
    "zipw": (
        """val z = [1, 2].zip(["a", "b"])
println(z[1].first)
println(z[1].second)
""",
        """2
b
""",
    ),
    "distinct": (
        """println([1, 1, 2].distinct())
println([[1], [2, 3]].flatten())
println([1, 2].flatMap { |x| [x, x * 10] })
""",
        """[1, 2]
[1, 2, 3]
[1, 10, 2, 20]
""",
    ),
    "filt": (
        """println([1, null, 3].filterNotNull())
println([1, 2, 3].filter { |x| x != 2 })
println([1, 2, 3, 4].partition { |x| x > 2 }.first)
""",
        """[1, 3]
[1, 3]
[3, 4]
""",
    ),
    "fun_ref": (
        """fun dbl(x: Int): Int { return x * 2 }
println([1, 2].map(::dbl))
""",
        """[2, 4]
""",
    ),
    "mut_param": (
        """fun add(l: Array<Int>): Void { l.add(9) }
val l = [1]
add(l)
println(l.size())
""",
        """2
""",
    ),
    "cond_expr": (
        """val x = if (1 > 2) "a" else if (2 > 1) "b" else "c"
println(x)
val y = when { x == "b" -> 7
 else -> 0 }
println(y)
""",
        """b
7
""",
    ),
    "lazy_and": (
        """fun t(s: String): Bool {
 println(s)
 return true
}
println(false && t("no"))
println(true || t("no2"))
""",
        """false
true
""",
    ),
    "nested_fn_list": (
        """fun f(): Array<() -> Int> {
 val l = mutableListOf<() -> Int>()
 var t = 0
 l.add({ t += 1
 t })
 l.add({ t * 10 })
 return l
}
val l = f()
l[0]()
l[0]()
println(l[1]())
""",
        """20
""",
    ),
    "exc_from_clo": (
        """fun f(): Int {
 var a = 1
 val c = {
 a += 1
 throw Exception("z")
 0
 }
 try {
 c()
 } catch (e: Exception) {
 a += 10
 }
 return a
}
println(f())
""",
        """12
""",
    ),
    "set1": (
        """val s = setOf(1, 2, 2)
println(s.size())
println(s.contains(2))
println(3 in s)
""",
        """2
true
false
""",
    ),
    "set2": (
        """val s = mutableSetOf("a")
s.add("b")
s.add("a")
s.remove("a")
println(s.size())
println(s.contains("b"))
""",
        """1
true
""",
    ),
    "setops": (
        """val a = setOf(1, 2)
val b = setOf(2, 3)
println(a.union(b).size())
println(a.intersect(b).size())
println(a.subtract(b).size())
""",
        """3
1
1
""",
    ),
    "map1": (
        """val m = mutableMapOf("a" to 1)
m["b"] = 2
m["a"] = m["a"]! + 5
m.remove("b")
println(m["a"])
println(m["b"])
println(m.size())
""",
        """6
null
1
""",
    ),
    "map2": (
        """val m = mapOf("a" to 1)
println(m.getOrDefault("z", 9))
println(m.containsKey("a"))
println(m.containsValue(1))
println("a" in m)
""",
        """9
true
true
true
""",
    ),
    "map3": (
        """val m = mutableMapOf<String, Array<Int>>()
for (i in 0..<4) {
 val k = if (i % 2 == 0) "e" else "o"
 m.getOrPut(k) { mutableListOf<Int>() }.add(i)
}
println(m["e"])
println(m["o"])
""",
        """[0, 2]
[1, 3]
""",
    ),
    "mapnull": (
        """val m = mutableMapOf<String, Int?>()
m["a"] = null
println(m.containsKey("a"))
println(m["a"])
""",
        """true
null
""",
    ),
    "mapobj": (
        """class K(val n: Int) {}
val k = K(1)
val m = mutableMapOf<K, Int>()
m[k] = 5
println(m[k])
""",
        """5
""",
    ),
    "group": (
        """val g = ["a", "bb", "cc"].groupBy { |s| s.length() }
println(g[2])
println(g.size())
""",
        """[bb, cc]
2
""",
    ),
    "sortd": (
        """println([3, 1, 2].sortedDescending())
println(["bb", "a"].sortedBy { |s| s.length() })
println([1, 2, 3].sortedByDescending { |x| x % 3 })
""",
        """[3, 2, 1]
[a, bb]
[2, 1, 3]
""",
    ),
    "stable": (
        """val l = ["b1", "a1", "b2", "a2"].sortedBy { |s| s.substring(0, 1) }
println(l)
""",
        """[a1, a2, b1, b2]
""",
    ),
    "fold": (
        """println([1, 2, 3].fold("") { |a, x| a + x })
println([1, 2, 3].reduce { |a, x| a * x })
""",
        """123
6
""",
    ),
    "emptymax": (
        """val l = mutableListOf<Int>()
println(l.maxOrNull())
println(l.firstOrNull())
println(l.sum())
""",
        """null
null
0
""",
    ),
    "firstthrow": (
        """val l = mutableListOf<Int>()
try {
 println(l.first())
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "removethrow": (
        """val l = mutableListOf<Int>()
try {
 l.removeAt(3)
 println("none")
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "neg": (
        """val l = [1, 2]
try {
 println(l[-1])
} catch (e: Exception) {
 println("caught")
}
""",
        """caught
""",
    ),
    "join": (
        """println([1, 2].joinToString("-"))
println(["a"].joinToString())
""",
        """1-2
a
""",
    ),
    "joinf": (
        """println([1, 2].joinToString(", ") { |x| "<" + x + ">" })
""",
        """<1>, <2>
""",
    ),
    "sliceit": (
        """println([1, 2, 3, 4].subList(1, 3))
println([1, 2, 3].chunked(2))
println([1, 2, 3].windowed(2))
""",
        """[2, 3]
[[1, 2], [3]]
[[1, 2], [2, 3]]
""",
    ),
    "copyind": (
        """val a = mutableListOf(1)
val b = a.toMutableList()
b.add(2)
println(a.size())
println(b.size())
""",
        """1
2
""",
    ),
    "nestmap": (
        """val m = mapOf("a" to mapOf("b" to 3))
println(m["a"]?.get("b"))
println(m["z"]?.get("b"))
""",
        """3
null
""",
    ),
    "plus": (
        """println([1] + [2, 3])
println(([1, 2] + 3).size())
""",
        """[1, 2, 3]
3
""",
    ),
    "arrnull": (
        """val l: Array<String?> = ["a", null]
println(l[1])
println(l[0]?.length())
for (x in l) {
 if (x != null) { println(x.length()) }
}
""",
        """null
1
1
""",
    ),
    "foreachidx": (
        """["a", "b"].forEachIndexed { |i, s| println("${i}${s}") }
""",
        """0a
1b
""",
    ),
    "withidx": (
        """for ((i, s) in ["a", "b"].withIndex()) {
 println("${i}${s}")
}
""",
        """0a
1b
""",
    ),
    "iterconc": (
        """val l = mutableListOf(1, 2, 3)
try {
 for (x in l) {
 if (x == 1) { l.clear() }
 }
 println("end")
} catch (e: Exception) {
 println("caught")
}
""",
        """end
""",
    ),
    "mapmod": (
        """val l = mutableListOf(1, 2, 3)
try {
 println(l.map { |x| l.clear()
 x }.size() >= 0)
} catch (e: Exception) {
 println("true")
}
""",
        """true
""",
    ),
    "filtermod": (
        """val l = mutableListOf("a", "b", "c")
try {
 l.filter { |x| l.clear()
 true }
 println("end")
} catch (e: Exception) {
 println("end")
}
""",
        """end
""",
    ),
    "foreachmod": (
        """val l = mutableListOf("a", "b", "c")
try {
 l.forEach { |x| l.clear() }
 println("end")
} catch (e: Exception) {
 println("end")
}
""",
        """end
""",
    ),
    "mapeachmod": (
        """val m = mutableMapOf("a" to "x", "b" to "y")
try {
 m.forEach { |k, v| m.clear() }
 println("end")
} catch (e: Exception) {
 println("end")
}
""",
        """end
""",
    ),
    "foldmod": (
        """val l = mutableListOf("a", "b", "c")
try {
 l.fold("") { |a, x| l.clear()
 a + x }
 println("end")
} catch (e: Exception) {
 println("end")
}
""",
        """end
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_library_cases(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
