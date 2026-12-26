"""Đọc, ghi trường của object nằm trong biến mà closure đang giữ.

Biến `var` bị closure giữ thì nằm trong một hộp. Trước đây các lệnh đọc trường tại chỗ
đọc nhầm vào chính cái hộp: máy ảo sập hoặc cho giá trị sai. `val` phải cho cùng kết quả.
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


CLASS = """class P(var n: Int, var b: Bool) {
 var m: Int = 4
 var q: P? = null
 fun g(): Int { return n }
}
"""

CASES: dict[str, tuple[str, str]] = {
    "return_member": (
        """fun f(p: P): Int {
 KW v = P(1, true)
 val c = { v.n }
 val r = c()
 return p.n + r
}
println(f(P(7, true)))
""",
        "8\n",
    ),
    "return_member_outside": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = { v.m }
 println(c())
 return v.n
}
println(f())
""",
        "4\n3\n",
    ),
    "negate": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = {
  val z = -v.n
  z
 }
 println(c())
 val y = -v.m
 return y
}
println(f())
""",
        "-3\n-4\n",
    ),
    "not": (
        """fun f(): Bool {
 KW v = P(3, true)
 val c = {
  val z = !v.b
  z
 }
 println(c())
 return !v.b
}
println(f())
""",
        "false\nfalse\n",
    ),
    "operators": (
        """fun f(): Int {
 KW v = P(3, true)
 KW k = 5
 val c1 = { v.n + 1 }
 val c2 = { v.n + v.m }
 val c3 = { k + v.n }
 val c4 = { 2 * v.n }
 val c5 = { v.n - k }
 println(c1())
 println(c2())
 println(c3())
 println(c4())
 println(c5())
 return v.n * v.m + k
}
println(f())
""",
        "4\n7\n8\n6\n-2\n17\n",
    ),
    "compare": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = { v.n < v.m }
 if (c() && v.n < v.m && v.b) { return 1 }
 return 0
}
println(f())
""",
        "1\n",
    ),
    "member_write": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = {
  v.n = v.n + 1
  v.n += 2
  v.n++
  v.n
 }
 println(c())
 v.n -= 1
 v.m = v.n
 return v.m * 10 + v.n
}
println(f())
""",
        "7\n66\n",
    ),
    "nested_member": (
        """fun f(): Int {
 KW v = P(3, true)
 v.q = P(8, false)
 val c = { v.q!.n + (v.q?.m ?: 0) }
 return c() + v.q!.n
}
println(f())
""",
        "20\n",
    ),
    "nested_closure": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = {
  val d = { v.n + v.m }
  d() + v.n
 }
 return c()
}
println(f())
""",
        "10\n",
    ),
    "method": (
        """fun f(): Int {
 KW v = P(3, true)
 val c = { v.g() }
 return c() + v.g()
}
println(f())
""",
        "6\n",
    ),
    "range_end": (
        """fun f(): Int {
 KW v = P(3, true)
 KW n = 3
 val c = { v.n + n }
 var s = 0
 for (i in 0..<n) { s += 1 }
 for (i in 0..v.n) { s += 10 }
 for (i in 0..<v.n) { s += 100 }
 return s + c() * 1000
}
println(f())
""",
        "6343\n",
    ),
    "parameter_guard": (
        """fun f(p: P?): Int {
 KW v = P(1, true)
 if (p == null) { return 10 }
 val c = { x: Int -> x + v.n }
 val r = c(3)
 return p.n + r
}
println(f(P(7, true)))
println(f(null))
""",
        "11\n10\n",
    ),
    "in_method": (
        """class K {
 fun f(p: P): Int {
  KW v = p
  val c = { v.n }
  return c() + v.n + p.n
 }
}
println(K().f(P(7, true)))
""",
        "21\n",
    ),
    "in_generic": (
        """fun <T> f(t: T, p: P): Int {
 KW v = p
 val c = { v.n }
 return c() + v.n
}
println(f<Int>(1, P(7, true)))
println(f<String>("a", P(2, true)))
""",
        "14\n4\n",
    ),
}


@pytest.mark.parametrize("keyword", ["val", "var"])
@pytest.mark.parametrize("name", list(CASES))
def test_captured_object(name: str, keyword: str) -> None:
    code, want = CASES[name]
    assert _run(CLASS + code.replace("KW", keyword)) == want


def test_captured_variable_reassigned() -> None:
    code = """fun f(): Int {
 var v = P(3, true)
 val c = { v.n }
 println(c())
 v = P(10, false)
 println(c())
 val d = {
  v = P(20, true)
  v.n
 }
 println(d())
 return v.n
}
println(f())
"""
    assert _run(CLASS + code) == "3\n10\n20\n20\n"
