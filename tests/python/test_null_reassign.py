"""Biến đã được suy ra khác null rồi bị gán lại null, và toán tử '!' trên giá trị null.

Đường thẳng trong cùng khối thì báo lỗi khi biên dịch; đường vòng (vòng lặp, closure,
biến toàn cục, nhánh) thì ném lỗi bắt được lúc chạy. Không được đọc vào con trỏ null.
"""

import autolang
import pytest

PRELUDE = '''class A(var x: Int = 1, var n: A? = null) {
    fun show(): Int { return x }
}
class B<T>(var v: T) {}
fun take(a: A) { println(a.x) }
'''


def _new_compiler() -> autolang.ACompiler:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    c.setOnError(lambda msg: None)
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    return c


def _codes(code: str) -> list[str]:
    res = _new_compiler().checkScript(PRELUDE + code + "\n")
    return [] if res["ok"] else [d["code"] for d in res["diagnostics"]]


def _run(code: str) -> tuple[str, bool]:
    c = _new_compiler()
    c.compile("init_preload.al", "")
    c.clearOutput()
    c.compileAndRun(path="script.al", data=PRELUDE + code + "\n")
    assert not c.hasCompilerError(), code
    return (c.getOutput() or "").replace("\r\n", "\n"), bool(c.hasException())


def _fn(body: str, start: str = "A()") -> str:
    return f"fun f() {{\n var p: A? = {start}\n {body}\n}}\nf()"


REJECTED: dict[str, str] = {
    "if": _fn("if (p != null) { p = null\n println(p.x) }"),
    "guard": _fn("if (p == null) { return }\n p = null\n println(p.x)"),
    "while": _fn("while (p != null) { p = null\n println(p.x) }"),
    "when": _fn("when { p != null -> { p = null\n println(p.x) }\n else -> println(0) }"),
    "nullable_value": _fn("if (p != null) { p = p.n\n println(p.x) }"),
    "method": _fn("if (p != null) { p = null\n println(p.show()) }"),
    "argument": _fn("if (p != null) { p = null\n take(p) }"),
    "store_member": _fn("if (p != null) { p = null\n p.x = 2 }"),
    "global": "var p: A? = A()\nif (p != null) { p = null\n println(p.x) }",
    "generic": "fun <T> h(a: B<T>) {\n var p: B<T>? = a\n if (p != null) { p = null\n println(p.v) }\n}\nh<Int>(B<Int>(1))",
}


@pytest.mark.parametrize("name", REJECTED)
def test_straight_line_null_reassign_is_rejected(name: str) -> None:
    assert _codes(REJECTED[name]), REJECTED[name]


# Chạy được, in đúng và không ném lỗi
ACCEPTED: dict[str, tuple[str, str]] = {
    "reassign_value": (_fn("if (p != null) { p = A(7)\n println(p.x) }"), "7\n"),
    "null_then_value": (_fn("if (p != null) { p = null\n p = A(7)\n println(p.x) }"), "7\n"),
    "safe_after": (
        _fn("if (p != null) { p = null\n println(p?.x)\n println(p == null)\n println(p?.x ?: 5) }"),
        "null\ntrue\n5\n",
    ),
    "return_after_null": (
        _fn("if (p != null) { if (p.x == 9) { p = null\n return }\n println(p.x) }"),
        "1\n",
    ),
    "branch_not_taken": (
        _fn("if (p != null) { if (p.x == 9) { p = null }\n println(p.x) }"),
        "1\n",
    ),
    "linked": (
        _fn("while (p != null) { println(p.x)\n p = p.n }\n println(p == null)", "A(1, A(2, A(3)))"),
        "1\n2\n3\ntrue\n",
    ),
    "linked_and": (
        _fn("while (p != null && p.x < 5) { println(p.x)\n p = p.n }\n println(p == null)", "A(1, A(2))"),
        "1\n2\ntrue\n",
    ),
    "linked_method": (
        _fn("var s = 0\n while (p != null) { s = s + p.show() * p.x\n p = p.n }\n println(s)", "A(1, A(2, A(3)))"),
        "14\n",
    ),
    "compare_in_loop": (
        _fn("if (p != null) { for (i in 0..<2) { println(p != null)\n println(p == null)\n p = null } }"),
        "true\nfalse\nfalse\ntrue\n",
    ),
    "compare_global": (
        "var p: A? = A()\nfun clr() { p = null }\nif (p != null) { clr()\n println(p == null) }",
        "true\n",
    ),
    "best": (
        "fun f() {\n var b: A? = null\n for (a in [A(3), A(1), A(2)]) { if (b == null) { b = a } else { if (a.x < b.x) { b = a } } }\n"
        " if (b != null) { println(b.x) }\n}\nf()",
        "1\n",
    ),
    "force_value": (
        "fun g(p: A?): Int { p!.x = 4\n val q: A = p!\n return p!.x + q.x }\nprintln(g(A()))",
        "8\n",
    ),
    "force_chain": (
        "fun g(p: A): Int { p.n!.x = 7\n return p.n!.x + p.n!.show() }\nprintln(g(A(1, A())))",
        "14\n",
    ),
    "force_after_safe": (
        "fun g(p: A?): Int { val x: Int = p?.x!\n return x + (p?.n?.x)! + (p?.n?.x ?: 0) }\n"
        "println(g(A(1, A(5))))",
        "11\n",
    ),
    "force_paren": (
        "fun g(a: Int?, b: Int?): Int { return (a ?: b)! + (if (a == null) b else a)! }\nprintln(g(null, 3))",
        "6\n",
    ),
    "generic_nullable_argument": (
        "fun <T> isNull(v: T): Bool { return v == null }\n"
        "println(isNull<Int?>(null))\nprintln(isNull<Int?>(1))\nprintln(isNull<Int>(1))",
        "true\nfalse\nfalse\n",
    ),
    "captured_generic": (
        "fun <T> h(v: T): Int {\n var k = 0\n val g = { k = k + 1 }\n g()\n g()\n return k\n}\nprintln(h<Int>(1))",
        "2\n",
    ),
}


@pytest.mark.parametrize("name", ACCEPTED)
def test_accepted(name: str) -> None:
    code, want = ACCEPTED[name]
    assert _codes(code) == []
    assert _run(code) == (want, False)


# Trong hàm generic, T = X? khiến giá trị kiểu T có thể là null
@pytest.mark.parametrize(
    "code",
    [
        "fun <T> id(v: T): Int { return v }\nprintln(id<Int?>(null))",
        "fun <T> id(v: T): Int { return v.x }\nprintln(id<A?>(null))",
        "class C<T>(var v: T) { fun get(): Int { return v } }\nprintln(C<Int?>(null).get())",
    ],
)
def test_nullable_type_argument_is_checked(code: str) -> None:
    assert _codes(code) != []


# Biên dịch được; gặp null thì ném lỗi, phần đã in trước đó giữ nguyên
RUNTIME_ERROR: dict[str, tuple[str, str]] = {
    "closure": (_fn("val c = { p = null }\n if (p != null) { c()\n println(p.x) }"), ""),
    "read_in_closure": (
        _fn("if (p != null) { val c = { println(p.x) }\n c()\n p = null\n c() }"),
        "1\n",
    ),
    "next_iteration": (_fn("if (p != null) { for (i in 0..<3) { println(p.x)\n p = null } }"), "1\n"),
    "nested_cast": (_fn("if (p != null) { if (p != null) { p = null }\n println(p.x) }"), ""),
    "branch": (_fn("if (p != null) { if (p.x == 1) { p = null } else { p = A() }\n println(p.x) }"), ""),
    "method": (_fn("if (p != null) { if (p.x == 1) { p = null }\n println(p.show()) }"), ""),
    "argument": (_fn("if (p != null) { if (p.x == 1) { p = null }\n take(p) }"), ""),
    "assign": (_fn("if (p != null) { if (p.x == 1) { p = null }\n val q: A = p\n println(q.x) }"), ""),
    "store_member": (_fn("if (p != null) { if (p.x == 1) { p = null }\n p.x = 5 }"), ""),
    "global_function": (
        "var p: A? = A()\nfun clr() { p = null }\nif (p != null) { clr()\n println(p.x) }",
        "",
    ),
    "string": (
        'fun f() {\n var p: String? = "a"\n if (p != null) { if (p == "a") { p = null }\n println(p.size()) }\n}\nf()',
        "",
    ),
    "force_return": ("fun g(p: A?): A { return p! }\nprintln(g(null).x)", ""),
    "force_init": ("fun g(p: A?) { val q: A = p!\n println(q.x) }\ng(null)", ""),
    "force_assign": ("fun g(p: A?) { var q: A = A()\n q = p!\n println(q.x) }\ng(null)", ""),
    "force_member": ("fun g(p: A): A { return p.n! }\nprintln(g(A()).x)", ""),
    "force_caller": ("fun g(p: A?): Int { return p!.x }\nprintln(g(null))", ""),
    "force_store": ("fun g(p: A?) { p!.x = 1\n println(1) }\ng(null)", ""),
    "force_minus": ("fun g(p: Int?) { println(-p!) }\ng(null)", ""),
    "force_binary": ("fun g(p: Int?) { println(1 + p!) }\ng(null)", ""),
    "try": (_fn("if (p != null) { try { p = null } catch (e: Exception) { }\n println(p.x) }"), ""),
    "force_chain_member": ("fun g(p: A): Int { return p.n!.x }\nprintln(g(A()))", ""),
    "force_chain_call": ("fun g(p: A): Int { return p.n!.show() }\nprintln(g(A()))", ""),
    "force_chain_store": ("fun g(p: A) { p.n!.x = 4\n println(1) }\ng(A())", ""),
    "force_chain_twice": ("fun g(p: A): Int { return p.n!.n!.x }\nprintln(g(A(1, A())))", ""),
    "force_after_safe": ("fun g(p: A?): Int { return p?.x! }\nprintln(g(null))", ""),
    "force_after_safe_member": ("fun g(p: A?): A { val q: A = p?.n!\n return q }\nprintln(g(A()).x)", ""),
    "force_paren_safe": ("fun g(p: A?): Int { return (p?.x)! }\nprintln(g(null))", ""),
    "force_paren_elvis": ("fun g(a: Int?, b: Int?): Int { return (a ?: b)! }\nprintln(g(null, null))", ""),
    "force_paren_if": ("fun g(a: Int?): Int { return (if (a == 1) 5 else a)! }\nprintln(g(null))", ""),
    "force_argument": ("fun g(p: A?) { println(p?.x!) }\ng(null)", ""),
    "force_range": ("fun g(p: Int?) { for (i in 0..<p!) { println(i) } }\ng(null)", ""),
}


@pytest.mark.parametrize("name", RUNTIME_ERROR)
def test_null_raises_exception(name: str) -> None:
    code, want = RUNTIME_ERROR[name]
    assert _codes(code) == []
    output, exception = _run(code)
    printed, _, message = output.partition("Exception: ")
    assert (printed, exception) == (want, True)
    assert "null" in message


# "global_function" kết thúc bằng khối if ở cấp file nên không bọc lời gọi cuối được
@pytest.mark.parametrize("name", [n for n in RUNTIME_ERROR if n != "global_function"])
def test_null_exception_can_be_caught(name: str) -> None:
    code, want = RUNTIME_ERROR[name]
    head, last = code.rsplit("\n", 1)
    wrapped = f'{head}\ntry {{ {last} }} catch (e: Exception) {{ println("EX") }}'
    assert _run(wrapped) == (want + "EX\n", False)
