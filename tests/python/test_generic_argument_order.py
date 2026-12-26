"""Generic arguments that are themselves type parameters of the template being instantiated"""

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
    "cls_only": (
        """class P<K, V>(val k: K, val v: V) {}
val a = P<Int, String>(1, "a")
val b = P<String, Int>("a", 1)
println("${a.k}${b.k}")
""",
        """1a
""",
    ),
    "fn_swap": (
        """class P<K, V>(val k: K, val v: V) {}
fun <A, B> sw(p: P<A, B>): P<B, A> { return P<B, A>(p.v, p.k) }
println(sw<Int, String>(P<Int, String>(1, "a")).k)
""",
        """a
""",
    ),
    "m_swap": (
        """class P<K, V>(val k: K, val v: V) {
 fun swap(): P<V, K> { return P<V, K>(v, k) }
}
println(P<Int, String>(1, "a").swap().k)
""",
        """a
""",
    ),
    "m_swap_same": (
        """class P<K, V>(val k: K, val v: V) {
 fun swap(): P<V, K> { return P<V, K>(v, k) }
}
println(P<Int, Int>(1, 2).swap().k)
""",
        """2
""",
    ),
    "m_ret_only": (
        """class P<K, V>(val k: K, val v: V) {
 fun me(o: P<V, K>): K { return o.v }
}
println("ok")
println(P<Int, String>(1, "a").me(P<String, Int>("q", 7)))
""",
        """ok
7
""",
    ),
    "m_fst": (
        """class P<K, V>(val k: K, val v: V) {
 fun a(): P<K, K> { return P<K, K>(k, k) }
}
println(P<Int, String>(1, "a").a().v)
""",
        """1
""",
    ),
    "m_fixed": (
        """class P<K, V>(val k: K, val v: V) {
 fun a(): P<V, Int> { return P<V, Int>(v, 3) }
}
println(P<Int, String>(1, "a").a().k)
""",
        """a
""",
    ),
    "m_wrap": (
        """class B<T>(val v: T) {
 fun s(): B<String> { return B<String>("s") }
}
println(B<Int>(1).s().v)
""",
        """s
""",
    ),
    "m_other": (
        """class Q<A, B>(val a: A, val b: B) {}
class P<K, V>(val k: K, val v: V) {
 fun s(): Q<V, K> { return Q<V, K>(v, k) }
}
println(P<Int, String>(1, "a").s().a)
""",
        """a
""",
    ),
    "m_other_names": (
        """class Q<V, K>(val a: V, val b: K) {}
class P<K, V>(val k: K, val v: V) {
 fun s(): Q<V, K> { return Q<V, K>(v, k) }
}
println(P<Int, String>(1, "a").s().a)
""",
        """a
""",
    ),
    "m_map": (
        """class P<K, V>(val m: Map<K, V>) {
 fun f(): Map<V, K> {
 val r = mutableMapOf<V, K>()
 for ((k, v) in m) { r[v] = k }
 return r
 }
}
println(P<Int, String>(mapOf(1 to "a")).f()["a"] ?: 0)
""",
        """1
""",
    ),
    "fn_rec_swap": (
        """fun <A, B> f(a: A, b: B, n: Int): String { if (n == 0) { return "${a}/${b}" }
 return f<B, A>(b, a, n - 1) }
println(f<Int, String>(1, "x", 3))
println(f<Int, String>(1, "x", 2))
""",
        """x/1
1/x
""",
    ),
    "m_three": (
        """class T3<A, B, C>(val a: A, val b: B, val c: C) {
 fun rot(): T3<B, C, A> { return T3<B, C, A>(b, c, a) }
}
val t = T3<Int, String, Bool>(1, "a", true)
val u = t.rot()
println(u.a)
println(u.b)
println(u.c)
println(u.rot().rot().a + 1)
""",
        """a
true
1
2
""",
    ),
    "m_nullable": (
        """class P<K, V>(val k: K, val v: V) {
 fun s(): P<V, K> { return P<V, K>(v, k) }
}
val p = P<Int?, String>(null, "a").s()
println(p.v ?: 7)
println(p.k.length())
""",
        """7
1
""",
    ),
    "m_back": (
        """class P<K, V>(val k: K, val v: V) {
 fun s(): P<V, K> { return P<V, K>(v, k) }
}
val p = P<Int, String>(1, "a")
println(p.s().s().k + 1)
""",
        """2
""",
    ),
    "m_super": (
        """class A<X, Y>(val x: X, val y: Y) {}
class B<X, Y> extends A<Y, X> { constructor(a: X, b: Y) { super(b, a) } }
val b = B<Int, String>(1, "a")
println(b.x)
println(b.y + 1)
""",
        """a
2
""",
    ),
    "this": (
        """class U {
 constructor() {}
 fun <T> f(a: T): T { return a }
 fun g(): Int { return this.f<Int>(3) }
}
println(U().g())
""",
        """3
""",
    ),
    "infer": (
        """class U {
 constructor() {}
 fun <T> f(a: T): T { return a }
 fun g(): Int { return f(3) }
}
println(U().g())
""",
        """3
""",
    ),
    "recinfer": (
        """class U {
 constructor() {}
 fun <A> f(a: A, n: Int): String { if (n == 0) { return "${a}" }
 return f(a, n - 1) }
}
println(U().f<Int>(1, 3))
""",
        """1
""",
    ),
    "nested": (
        """class Q<A, B>(val a: A, val b: B) {}
class P<K, V>(val k: K, val v: V) {
 fun s(): Q<V, Array<K>> { return Q<V, Array<K>>(v, [k]) }
}
println(P<Int, String>(1, "a").s().b)
""",
        """[1]
""",
    ),
    "static": (
        """class U {
 constructor() {}
 static fun <T> f(a: T): T { return a }
 static fun g(): Int { return U.f<Int>(3) }
}
println(U.g())
""",
        """3
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_generic_argument_order(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
