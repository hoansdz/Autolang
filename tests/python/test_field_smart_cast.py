"""Kiểm tra null trên một trường chỉ có hiệu lực cho đúng đường truy cập đã kiểm.

Khai báo trường dùng chung cho mọi đối tượng của lớp, nên `a.q != null` không được
làm cho `b.q` thành khác null.
"""

import autolang
import pytest

PRELUDE = """class P(var n: Int, var q: P?) {
    fun twice(): Int = n * 2
    fun clear(): Bool {
        q = null
        return true
    }
    fun both(o: P): Bool = q != null && q.n == 2 && o.n > 0
}
fun take(p: P?): String {
    if (p == null) { return "null" }
    return "co"
}
val a = P(1, P(2, null))
val b = P(3, null)
val xs = [a, b]
"""


def _run(source: str) -> tuple[list[str], str, str]:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init.al", "")
    c.clearOutput()
    c.compileAndRun(path="t.al", data=PRELUDE + source)
    if c.hasCompilerError():
        return errs, "", "compile"
    return errs, (c.getOutput() or "").replace("\r\n", "\n"), "run"


REJECTED = [
    "println(a.q != null && b.q.n == 1)",
    "println(a.q == null || b.q.n == 1)",
    "println(a.q != null && b.q.twice() == 1)",
    "println(a.q != null && a.q.q.n == 1)",
    "println(xs[0].q != null && xs[1].q.n == 1)",
    "fun f(o: P): Bool = o.q != null && a.q.n == 1\nprintln(f(b))",
    "if (a.n == 1) {\n    a.q = P(5, null)\n} else {\n    a.q = P(6, null)\n}\nprintln(b.q.n)",
    "class M(var q: P?) {\n    fun f(o: M): Bool = q != null && o.q.n == 1\n}\nprintln(M(P(1, null)).f(M(null)))",
    "class M(var q: P?) {\n    fun f(o: M): Int {\n        if (q?.n == 2) { return o.q.n }\n        return 0\n    }\n}\nprintln(M(P(2, null)).f(M(null)))",
]


@pytest.mark.parametrize("body", REJECTED)
def test_other_path_is_not_narrowed(body: str) -> None:
    errs, _, stage = _run(body + "\n")
    assert stage == "compile", body
    assert any("null" in e.lower() for e in errs), errs


ACCEPTED = [
    ("println(a.q != null && a.q.n == 2)", "true"),
    ("println(a.q == null || a.q.n == 2)", "true"),
    ("println(b.q != null && b.q.n == 2)", "false"),
    ("println(b.q == null || b.q.n == 2)", "true"),
    ("println(xs[0].q != null && xs[0].q.n == 2)", "true"),
    ("println(a.q != null && a.q.q == null)", "true"),
    ("println(a.q != null && a.q.twice() == 4)", "true"),
    ("println(a.both(b))", "true"),
    ("println(a.q == null || P(4, null).n == 4)", "true"),
    ("println(a.q != null && P(4, a.q).n == 4)", "true"),
    ("println(a.q != null && b.q != null && a.q.n == b.q.n)", "false"),
    ("println(a.q != null && b.q == null && a.q.n == 2)", "true"),
    ("println(a.q != null && (b.q == null || b.q.n == 9) && a.q.n == 2)", "true"),
    ("println(a.q != null && a.clear() && take(a.q) == \"null\")", "true"),
    (
        "class M(var q: P?) {\n    fun f(o: M): Int {\n        if (q?.n == 2) { return q.n }\n"
        "        return 0\n    }\n}\nprintln(M(P(2, null)).f(M(null)))",
        "2",
    ),
    (
        "class M<T>(var q: T?) {\n    fun f(v: T): Bool = q != null && q == v\n}\n"
        "println(M<Int>(4).f(4))\nprintln(M<Int>(null).f(4))",
        "true\nfalse",
    ),
    (
        "fun <T> f(p: P?, v: T): Int {\n    var x = p\n    var s = 0\n"
        "    while (x != null) {\n        s = s + x.n\n        x = x.q\n    }\n    return s\n}\n"
        "println(f<Int>(a, 1))\nprintln(f<String>(null, \"z\"))",
        "3\n0",
    ),
    (
        "class M<T>(var q: P?, val v: T) {\n    fun f(): Int {\n"
        "        if (q?.n == 2) { return q.n }\n        return 0\n    }\n}\n"
        "println(M<Int>(P(2, null), 1).f())\nprintln(M<String>(null, \"z\").f())",
        "2\n0",
    ),
]


@pytest.mark.parametrize("body,expected", ACCEPTED)
def test_same_path_is_narrowed(body: str, expected: str) -> None:
    errs, out, stage = _run(body + "\n")
    assert stage == "run", errs
    assert not errs, errs
    assert out.strip() == expected


def test_member_cleared_after_the_check_throws() -> None:
    source = (
        "try {\n    println(a.q != null && a.clear() && a.q.n == 2)\n"
        '} catch (e: Exception) {\n    println("loi")\n}\nprintln("sau")\n'
    )
    errs, out, stage = _run(source)
    assert stage == "run", errs
    assert out == "loi\nsau\n"
