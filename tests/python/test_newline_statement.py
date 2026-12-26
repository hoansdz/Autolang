"""A line that starts with an interpolated string or '(' is a new statement."""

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
    "nl_str": (
        """fun f(p: Int): String {
 val c = { x: Int ->
 val q = p
 "${q}!"
 }
 return c(1)
}
println(f(1))
""",
        """1!
""",
    ),
    "nl_dollar": (
        """fun f(p: Int): String {
 val c = { x: Int ->
 val q = p
 "$q!"
 }
 return c(1)
}
println(f(1))
""",
        """1!
""",
    ),
    "nl_if": (
        """val a = 1
val b = 2
val s = if (a > 0) {
 val t = b
 "${t}-${a}"
} else { "x" }
println(s)
""",
        """2-1
""",
    ),
    "nl_member": (
        """class C(val n: Int) {}
val c = C(5)
val f = { k: Int ->
 val t = c.n
 "${t}/${k}"
}
println(f(2))
""",
        """5/2
""",
    ),
    "nl_paren": (
        """val f = { a: Int ->
 val b = a
 (b + 1) * 2
}
println(f(3))
""",
        """8
""",
    ),
    "nl_assign": (
        """var z = 0
val f = { a: Int ->
 z = a
 "${z}"
}
println(f(3))
""",
        """3
""",
    ),
    "nl_generic": (
        """fun <T> f(p: T): String {
 val c = { x: Int ->
 val q = p
 "${q}!"
 }
 return c(1)
}
println(f<Int>(1))
""",
        """1!
""",
    ),
    "nl_call": (
        """fun g(a: Int): Int { return a + 1 }
val f = { a: Int ->
 val b = g(a)
 "${b}"
}
println(f(3))
""",
        """4
""",
    ),
    "nl_index": (
        """val l = [4, 5]
val f = { a: Int ->
 val b = l[a]
 "${b}"
}
println(f(1))
""",
        """5
""",
    ),
    "nl_args": (
        """fun g(a: Int, b: Int): Int { return a + b }
println(g(
 1,
 2
))
""",
        """3
""",
    ),
    "nl_fn": (
        """fun g(): Int { return 7 }
val h = g
println(h())
""",
        """7
""",
    ),
    "nl_when": (
        """val a = 2
val s = when (a) {
 2 -> {
 val t = a
 "${t}!"
 }
 else -> "x"
}
println(s)
""",
        """2!
""",
    ),
    "nl_map": (
        """println([1, 2].map { |x|
 val y = x
 "<${y}>"
}.joinToString(","))
""",
        """<1>,<2>
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_newline_statement(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
