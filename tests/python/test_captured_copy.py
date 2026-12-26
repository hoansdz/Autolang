"""Copies of a 'var' that a closure captures.

Assigning such a variable to another one used to copy its box instead of the
value it holds, and reading the copy crashed the VM.
"""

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
    "int_alias": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	var b = a
	b += 1
	println(b)
	return c()
}
println(f())
""",
        "2\n1\n",
    ),
    "int_alias2": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	var b = a
	b++
	println(b)
	return c()
}
println(f())
""",
        "2\n1\n",
    ),
    "clo_result": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	var x = c()
	x += 5
	return c()
}
println(f())
""",
        "1\n",
    ),
    "assign_from_clo": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	var b = 0
	b = a
	b += 5
	a += 1
	return c() * 100 + b
}
println(f())
""",
        "206\n",
    ),
    "field_from_boxed": (
        """class P(var n: Int) {}
fun f(): Int {
	var a = 1
	val c = { a }
	val p = P(a)
	p.n += 5
	p.n = a
	p.n += 7
	return c() * 100 + p.n
}
println(f())
""",
        "108\n",
    ),
    "arr_store": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	val l = [a, a]
	l[0] += 5
	l[1] = a
	l[1] += 3
	return c() * 100 + l[0] * 10 + l[1]
}
println(f())
""",
        "164\n",
    ),
    "incr": (
        """fun f(): Int {
	var a = 1
	val c = { a }
	a++
	++a
	println(a++)
	println(++a)
	a--
	return c()
}
println(f())
""",
        "3\n5\n4\n",
    ),
    "str_plus": (
        """fun f(): String {
	var s = "a"
	val c = { s }
	val t = s
	s += "b"
	println(t)
	return c()
}
println(f())
""",
        "a\nab\n",
    ),
    "arr_plus": (
        """fun f(): Int {
	var l = [1]
	val c = { l.size() }
	l.add(2)
	return c()
}
println(f())
""",
        "2\n",
    ),
    "param": (
        """fun f(a: Int): Int {
	var x = a
	val g = { x += 1 }
	g()
	g()
	return x * 10 + a
}
println(f(3))
""",
        "53\n",
    ),
    "two": (
        """fun f(): Int {
	var a = 1
	var b = 2
	val c = { a * 10 + b }
	a = b
	b = 7
	return c()
}
println(f())
""",
        "27\n",
    ),
    "swap": (
        """fun f(): Int {
	var a = 1
	var b = 2
	val c = { a * 10 + b }
	val t = a
	a = b
	b = t
	return c()
}
println(f())
""",
        "21\n",
    ),
    "in_clo_alias": (
        """fun f(): Int {
	var a = 1
	val c = {
		var b = a
		b += 9
		b
	}
	return c() * 10 + a
}
println(f())
""",
        "101\n",
    ),
    "obj_alias": (
        """class P(var n: Int) {}
fun f(): Int {
	var a = P(3)
	var b: P? = a
	var d = P(1)
	d = a
	val c = { a.n }
	a = P(9)
	return b!.n * 100 + d.n * 10 + c()
}
println(f())
""",
        "339\n",
    ),
    "nullable_box": (
        """class P(var n: Int) {}
fun f(): Int {
	var a: P? = null
	val c = { a?.n ?: 0 }
	val b = a
	a = P(4)
	return c() * 10 + (b?.n ?: 1)
}
println(f())
""",
        "41\n",
    ),
    "float": (
        """fun f(): Float {
	var a = 1.5
	val c = { a }
	var b = a
	b += 1.0
	return c()
}
println(f())
""",
        "1.500000\n",
    ),
    "int_to_float": (
        """fun f(): Float {
	var a = 2
	val c = { a }
	var b: Float = 0.0
	b = a.toFloat()
	b += 0.5
	a += c()
	return b + a
}
println(f())
""",
        "6.500000\n",
    ),
    "compound_all": (
        """fun f(): Int {
	var a = 17
	val c = { a }
	a -= 2
	a *= 4
	a /= 3
	a %= 7
	return c()
}
println(f())
""",
        "6\n",
    ),
    "loop_box": (
        """fun f(): Int {
	var s = 0
	for (i in 0..<4) {
		var k = i
		val c = { k * 2 }
		k += 1
		s += c()
	}
	return s
}
println(f())
""",
        "20\n",
    ),
    "loop_list": (
        """fun f(): Int {
	val l = mutableListOf<() -> Int>()
	for (i in 0..<3) {
		var k = i
		l.add({ k })
		k += 10
	}
	return l[0]() * 10000 + l[1]() * 100 + l[2]()
}
println(f())
""",
        "101112\n",
    ),
    "while_box": (
        """fun f(): Int {
	var i = 0
	val c = { i }
	while (i < 5) {
		i++
	}
	return c()
}
println(f())
""",
        "5\n",
    ),
    "ret_mut": (
        """fun g(): Int {
	var a = 1
	val c = { a }
	return a
}
fun f(): Int {
	var x = g()
	x += 1
	return x
}
println(f())
""",
        "2\n",
    ),
    "arg_mut": (
        """fun g(x: Int): Int {
	var y = x
	y += 1
	return y
}
fun f(): Int {
	var a = 1
	val c = { a }
	println(g(a))
	return c()
}
println(f())
""",
        "2\n1\n",
    ),
    "global_from_box": (
        """var gg = 0
fun f(): Int {
	var a = 1
	val c = { a }
	gg = a
	gg += 5
	return c()
}
println(f())
println(gg)
""",
        "1\n6\n",
    ),
    "global_obj": (
        """class P(var n: Int) {}
var gg = P(0)
fun f(): Int {
	var a = P(1)
	val c = { a.n }
	gg = a
	return c()
}
println(f())
println(gg.n)
""",
        "1\n1\n",
    ),
    "when_box": (
        """fun f(): Int {
	var a = 2
	val c = { a }
	val b = when (a) {
		1 -> 5
		2 -> 6
		else -> 7
	}
	return b + c()
}
println(f())
""",
        "8\n",
    ),
    "for_over_box": (
        """fun f(): Int {
	var l = [1, 2, 3]
	val c = { l.size() }
	var s = 0
	for (x in l) {
		s += x
	}
	return s * 10 + c()
}
println(f())
""",
        "63\n",
    ),
    "idx_box": (
        """fun f(): Int {
	var l = [1, 2, 3]
	var i = 1
	val c = { l[i] }
	l[i] = 9
	l[i] += 1
	i = 2
	return c() * 100 + l[1]
}
println(f())
""",
        "310\n",
    ),
    "bool_box": (
        """fun f(): Int {
	var b = true
	val c = { b }
	if (!b) {
		return 1
	}
	b = !b
	if (c() || b) {
		return 2
	}
	return 3
}
println(f())
""",
        "3\n",
    ),
    "map_box": (
        """fun f(): Int {
	var m = mapOf("a" to 1)
	val c = { m["a"] ?: 0 }
	m["a"] = 5
	return c()
}
println(f())
""",
        "5\n",
    ),
    "nested_mut": (
        """fun f(): Int {
	var a = 0
	val c = {
		val d = { a += 1 }
		d()
		d()
		a
	}
	c()
	return a
}
println(f())
""",
        "2\n",
    ),
    "in_ctor": (
        """class P(var n: Int) {}
class Q(var p: P) {}
fun f(): Int {
	var a = P(3)
	val q = Q(a)
	val c = { a.n }
	q.p = a
	return q.p.n * 10 + c()
}
println(f())
""",
        "33\n",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_captured_copy(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
