"""Locals declared by catch, destructuring and for inside a closure of a generic function."""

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
    "catch1": (
        """fun g(k: Int): Int {
 if (k > 0) { throw Exception("z") }
 return k
}
fun <T> f(p: Int): Int {
 val w = 1
 val c = { x: Int ->
 val v = (try { g(1) } catch (e: Exception) { 4 })
 p + w
 }
 return c(1)
}
println(f<Int>(3))
""",
        """4
""",
    ),
    "catch_use": (
        """fun g(k: Int): Int {
 if (k > 0) { throw Exception("z") }
 return k
}
fun <T> f(p: String): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 try { g(1) } catch (e: Exception) { s = e.message + p + w }
 s
 }
 return c(1)
}
println(f<Int>("p"))
""",
        """zpw
""",
    ),
    "catch2": (
        """class E1 extends Exception {
 constructor(m: String) { super(m) }
}
fun g(k: Int): Int {
 if (k > 1) { throw E1("e1") }
 if (k > 0) { throw Exception("z") }
 return k
}
fun <T> f(p: String, k: Int): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 try { g(k) } catch (e: E1) { s = "1" + e.message + p + w } catch (e: Exception) { s = "2" + e.message + p + w }
 s + p + w
 }
 return c(1)
}
println(f<Int>("p", 2))
println(f<Int>("q", 1))
println(f<Int>("r", 0))
""",
        """1e1pwpw
2zqwqw
rw
""",
    ),
    "catch_genfn": (
        """fun g(k: Int): Int {
 if (k > 0) { throw Exception("z") }
 return k
}
fun <T> f(p: T): T {
 val c = { x: Int ->
 val v = (try { g(1) } catch (e: Exception) { 4 })
 val q = [p, p]
 q[1]
 }
 return c(1)
}
println(f<Int>(3))
println(f<String>("s"))
""",
        """3
s
""",
    ),
    "ford_fn": (
        """fun <T> f(m: Map<String, T>): String {
 var s = ""
 for ((k, v) in m) { s += "${k}${v}" }
 return s
}
println(f<Int>(mapOf("a" to 1, "b" to 2)))
println(f<String>(mapOf("a" to "x")))
""",
        """a1b2
ax
""",
    ),
    "ford_clo": (
        """fun <T> f(m: Map<String, T>, z: String): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 for ((k, v) in m) { s += "${k}${v}" }
 s + z + w
 }
 return c(1)
}
println(f<Int>(mapOf("a" to 1, "b" to 2), "z"))
println(f<String>(mapOf("a" to "x"), "y"))
""",
        """a1b2zw
axyw
""",
    ),
    "forpair_fn": (
        """fun <T> f(l: Array<Pair<String, T>>): String {
 var s = ""
 for ((k, v) in l) { s += "${k}${v}" }
 return s
}
println(f<Int>(["a" to 1, "b" to 2]))
println(f<String>(["a" to "x"]))
""",
        """a1b2
ax
""",
    ),
    "forpair_clo": (
        """fun <T> f(l: Array<Pair<String, T>>, z: String): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 for ((k, v) in l) { s += "${k}${v}" }
 s + z + w
 }
 return c(1)
}
println(f<Int>(["a" to 1, "b" to 2], "z"))
println(f<String>(["a" to "x"], "y"))
""",
        """a1b2zw
axyw
""",
    ),
    "foridx_clo": (
        """fun <T> f(l: Array<T>, z: String): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 for ((i, v) in l.withIndex()) { s += "${i}${v}" }
 s + z + w
 }
 return c(1)
}
println(f<Int>([7, 8], "z"))
println(f<String>(["x"], "y"))
""",
        """0718zw
0xyw
""",
    ),
    "des_fn": (
        """fun <T> f(p: Pair<String, T>): String {
 val (a, b) = p
 return "${a}${b}"
}
println(f<Int>("a" to 1))
println(f<String>("a" to "x"))
""",
        """a1
ax
""",
    ),
    "des_clo": (
        """fun <T> f(p: Pair<String, T>, z: String): String {
 val w = "w"
 val c = { x: Int ->
 val (a, b) = p
 "${a}${b}" + z + w
 }
 return c(1)
}
println(f<Int>("a" to 1, "z"))
println(f<String>("a" to "x", "y"))
""",
        """a1zw
axyw
""",
    ),
    "des_cls": (
        """class C<T>(val p: Pair<String, T>) {
 fun f(z: String): String {
 val w = "w"
 val c = { x: Int ->
 val (a, b) = p
 "${a}${b}" + z + w
 }
 return c(1)
 }
 fun h(): String {
 var s = ""
 for ((k, v) in [p, p]) { s += "${k}${v}" }
 return s
 }
}
println(C<Int>("a" to 1).f("z"))
println(C<String>("a" to "x").h())
""",
        """a1zw
axax
""",
    ),
    "for_clo": (
        """fun <T> f(l: Array<T>, z: String): String {
 val w = "w"
 val c = { x: Int ->
 var s = ""
 for (v in l) { for (i in 0..1) { s += "${v}${i}" } }
 s + z + w
 }
 return c(1)
}
println(f<Int>([7], "z"))
println(f<String>(["x"], "y"))
""",
        """7071zw
x0x1yw
""",
    ),
    "when_clo": (
        """fun <T> f(p: Int, z: Int): Int {
 val w = 1
 val c = { x: Int ->
 val v = when (x + p) {
 4 -> 10
 in 5..9 -> 20
 else -> 30
 }
 v + z + w
 }
 return c(1)
}
println(f<Int>(3, 5))
println(f<Int>(4, 5))
""",
        """16
26
""",
    ),
    "clo_in_clo": (
        """fun <T> f(p: T, z: String): String {
 val w = "w"
 val c = { x: Int ->
 val d = { y: Int ->
 val u = (try { throw Exception("q") } catch (e: Exception) { e.message })
 "${p}" + u + z + w + "${x}${y}"
 }
 d(2) + z
 }
 return c(1)
}
println(f<Int>(3, "z"))
""",
        """3qzw12z
""",
    ),
    "catch_plain": (
        """fun g(k: Int): Int {
 if (k > 0) { throw Exception("z") }
 return k
}
fun f(p: Int): Int {
 val w = 1
 val c = { x: Int ->
 val v = (try { g(1) } catch (e: Exception) { 4 })
 p + w + v
 }
 return c(1)
}
println(f(3))
""",
        """8
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_generic_closure_locals(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
