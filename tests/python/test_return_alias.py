import pytest

import autolang


def run_code(code: str) -> tuple[bool, str]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip().replace("\r\n", "\n")
    return ok, out


def test_case1_object_field_plus_eq():
    code = """
class C {
    var n = 0
    fun inc(): Int {
        n += 1
        return n
    }
}
val c = C()
val a1 = c.inc()
val a2 = c.inc()
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "1"


def test_case2_global_expr_body_plus_eq():
    code = """
var g = 10
fun get(): Int = g
val a1 = get()
g += 1
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "10"


def test_case3_static_var_in_function():
    code = """
fun tick(): Int {
    static var count = 10
    count += 1
    return count
}
val a = tick()
val b = tick()
println(a)
println(b)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "11\n12"


def test_case4_static_var_in_class():
    code = """
class Counter {
    static var total = 10
    static fun next(): Int {
        total += 1
        return total
    }
}
val a = Counter.next()
val b = Counter.next()
println(a)
println(b)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "11\n12"


def test_case5_global_block_return_minus_eq():
    code = """
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g -= 3
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "10"


def test_case6_float_global_plus_eq():
    code = """
var f = 1.5
fun get(): Float {
    return f
}
val a1 = get()
f += 1.0
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "1.500000"


def test_preserved_local_var_return():
    code = """
fun get(): Int {
    var loc = 5
    return loc
}
val a1 = get()
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "5"


def test_preserved_global_assign_plus():
    code = """
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g = g + 1
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "10"


def test_preserved_string_plus_eq():
    code = """
var s = "a"
fun get(): String {
    return s
}
val a1 = get()
s += "b"
println(a1)
"""
    ok, out = run_code(code)
    assert ok
    assert out == "a"


def test_extra_compound_ops_and_inc_dec():
    code = """
var x = 20
fun getX(): Int = x
val s1 = getX()
x *= 3
val s2 = getX()
x /= 4
val s3 = getX()
x %= 4
fun two(): Int = 2
val s4 = getX()
x %= two()
val s5 = getX()
x++
val s6 = ++x
val s6b = ++x
println("$s1 $s2 $s3 $s4 $s5 $s6 $s6b $x")
"""
    ok, out = run_code(code)
    assert ok
    assert out == "20 60 15 3 1 3 4 4"


def test_extra_any_aliasing_and_nested_rhs():
    code = """
var g = 10
val anyRef: Any = g
g += 5
var other = 1
var snap: Any = 0
fun bumpAndSnap(): Int {
    other += 10
    snap = g
    return 7
}
g += bumpAndSnap()
println("$anyRef $other $snap $g")
"""
    ok, out = run_code(code)
    assert ok
    assert out == "10 11 15 22"
