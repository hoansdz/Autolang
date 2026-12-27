"""checkPartialScript: kiểm tra mã đang viết dở."""
import autolang
import pytest

BLOCK_KEYS: set[str] = {"line", "col"}


@pytest.fixture()
def compiler() -> autolang.ACompiler:
    return autolang.ACompiler()


@pytest.mark.parametrize(
    ("code", "reason"),
    [
        ("println(1", "paren"),
        ("val a = [1,\n", "bracket"),
        ('val s = "ab', "string"),
        ('val s = """ab\n{ (\n', "string"),
        ('val s = "a ${1 + ', "template"),
        ("val a = 1 /* x {\n", "comment"),
    ],
)
def test_incomplete_reasons(compiler: autolang.ACompiler, code: str, reason: str) -> None:
    res = compiler.checkPartialScript(code)
    assert (res["state"], res["reason"]) == ("incomplete", reason)
    assert res["ok"] is True
    assert res["diagnostics"] == []


def test_shape_and_blocks(compiler: autolang.ACompiler) -> None:
    res = compiler.checkPartialScript("class A {\nfun f(): Int {\nif (true) {\n}\n")
    assert set(res) == {"state", "reason", "ok", "diagnostics", "openBlocks", "closedBlocks"}
    assert res["state"] == "checked"
    assert res["openBlocks"] == [{"line": 1, "col": 9}, {"line": 2, "col": 14}]
    assert res["closedBlocks"] == [{"line": 3, "endLine": 4}]
    assert res["ok"] is True


def test_missing_return_is_provisional(compiler: autolang.ACompiler) -> None:
    res = compiler.checkPartialScript("fun f(): Int {\n")
    assert res["ok"] is True
    assert res["diagnostics"]
    assert all(d["provisional"] for d in res["diagnostics"] if d["severity"] == "error")


def test_real_error_inside_open_block(compiler: autolang.ACompiler) -> None:
    res = compiler.checkPartialScript('fun f() {\nval tên = "😀đầy"; val a: Int = "x"\n')
    assert res["ok"] is False
    errors = [d for d in res["diagnostics"] if d["severity"] == "error" and not d["provisional"]]
    assert errors[0]["line"] == 2
    assert errors[0]["file"] == ""


def test_same_diagnostics_as_check_script(compiler: autolang.ACompiler) -> None:
    code = 'val xs = [1, 2]\nxs.forEach {\nif (it > 1) {\nprintn("{ ${it}")\n'
    res = compiler.checkPartialScript(code)
    expected = autolang.ACompiler().checkScript(code + "}\n}\n")
    got = [{k: v for k, v in d.items() if k != "provisional"} for d in res["diagnostics"]]
    assert got == expected["diagnostics"]
    assert res["ok"] is False


def test_repeated_calls_do_not_leak_state(compiler: autolang.ACompiler) -> None:
    for _ in range(50):
        assert compiler.checkPartialScript('val a: Int = "x"\n')["ok"] is False
        assert compiler.checkPartialScript("fun f(): Int {\n")["ok"] is True
        assert compiler.checkPartialScript('println("a ${')["state"] == "incomplete"
    assert compiler.checkScript("val a = 1\nprintln(a)\n")["ok"] is True


def test_registered_library(compiler: autolang.ACompiler) -> None:
    compiler.registerBuiltInLibrary(
        "shop_partial",
        "class Shop {\nstatic fun price(id: Int): Int {\nreturn id * 2\n}\n}\n",
        {"autoImport": True},
    )
    assert compiler.checkPartialScript("if (Shop.price(1) == 2) {\n")["ok"] is True
    assert compiler.checkPartialScript('if (true) {\nShop.price("x")\n')["ok"] is False


@pytest.mark.parametrize(
    "code",
    [
        "val xs = [1, 2]\nxs.forEach { when (it) {\n} }\n",
        "val xs = [1, 2]\nxs.forEach { when {\n} }\n",
        "val f = { x: Int -> when (x) {\n} }\nf(1)\n",
        "val xs = [1, 2]\nxs.forEach {\nwhen (it) {\n",
    ],
)
def test_empty_when_in_lambda(compiler: autolang.ACompiler, code: str) -> None:
    assert compiler.checkPartialScript(code)["ok"] is True


def test_module_function() -> None:
    assert autolang.checkPartialScript("foo(")["reason"] == "paren"


# Mã đúng: cắt sau bất kỳ dòng nào cũng không được báo lỗi thật
MULTI_LINE_STATEMENTS: list[str] = [
    "val x =\n    5\nprintln(x)\n",
    "var x = 0\nx =\n    3\nprintln(x)\n",
    "fun f(a: Int): Int =\n    a + 1\nprintln(f(1))\n",
    "class A {\n    fun f(a: Int): Int =\n        a + 1\n}\nprintln(A().f(1))\n",
    "val x = 1 +\n    5\nprintln(x)\n",
    "val b = true &&\n    false\nprintln(b)\n",
    "val a: Int? = null\nval b = a ?:\n    3\nprintln(b)\n",
    "val a = 3\nval s = if (a > 5) {\n    1\n}\nelse {\n    2\n}\nprintln(s)\n",
    "val a = 3\nval s = if (a > 5) {\n    1\n} else if (a > 1) {\n    3\n}\nelse {\n    2\n}\nprintln(s)\n",
    "val a = 3\nval s = if (a > 1) 1\nelse 2\nprintln(s)\n",
    "try {\n    println(1)\n}\ncatch (e) {\n    println(2)\n}\n",
    "fun f() {\n    try {\n        println(1)\n    }\n    catch (e) {\n        println(2)\n    }\n}\nf()\n",
    "val a = 3\nif (a > 1)\n{\n    println(a)\n}\n",
    "val a = 3\nif (a > 1)\n    println(a)\n",
    "fun f(): Int\n{\n    return 1\n}\nprintln(f())\n",
    "val x = 8.let { it ->\n    it + 4\n}.let { it ->\n    it * 5\n}.let { it ->\n    it - 1\n}\nprintln(x)\n",
    "val l: Array<Int> = []\nval n = l.apply { it ->\n    it.add(3)\n}.run { it ->\n    it[0]\n}\nprintln(n)\n",
]


@pytest.mark.parametrize("code", MULTI_LINE_STATEMENTS)
def test_statement_over_several_lines(compiler: autolang.ACompiler, code: str) -> None:
    assert compiler.checkScript(code)["ok"] is True
    lines: list[str] = code.split("\n")
    for n in range(1, len(lines)):
        res = compiler.checkPartialScript("\n".join(lines[:n]) + "\n")
        assert res["ok"] is True, (n, res["diagnostics"])


@pytest.mark.parametrize(
    ("code", "line"),
    [
        # Câu sau đã bắt đầu nên câu trước không còn viết tiếp được
        ("val a = 3\nval s = if (a > 5) {\n    1\n}\nprintln(s)\n", 2),
        ("val x = noSuchFunction()\n", 1),
        ("val x: Int = \"a\"\n", 1),
        ("val x = = 3\n", 1),
        ("fun g(a: Int): Int = a\ng(\"x\")\n", 2),
        ("fun g(a: Int): Int = a\nif (true) {\n    g(\"x\")\n", 3),
        ("val x = 8.let { it ->\n    noSuchName + 4\n}.let { it ->\n", 2),
        ("val x = noSuchName.let { it ->\n    4\n}.let { it ->\n", 1),
    ],
)
def test_real_error_near_unfinished_statement(compiler: autolang.ACompiler, code: str, line: int) -> None:
    res = compiler.checkPartialScript(code)
    assert (res["state"], res["ok"]) == ("checked", False)
    assert [d["line"] for d in res["diagnostics"] if not d["provisional"]][0] == line


def test_unfinished_statement_reason(compiler: autolang.ACompiler) -> None:
    res = compiler.checkPartialScript("val x =\n")
    assert (res["state"], res["reason"], res["diagnostics"]) == ("incomplete", "statement", [])


@pytest.mark.parametrize("code", [
    "fun f(): Int\n{\n",
    "fun f(\n    a: Int\n): Int {\n",
    "class A() {\n    fun f(): Int\n    {\n",
    "fun f(n: String): String =\n",
    "class P() {}\nfun f(): P =\n",
    "val x = 3\nval s = when (x)\n",
    "val s = when\n",
    "val s = try\n",
    "val a = [1]\nval b = a.filter\n",
])
def test_statement_continues_on_next_line(compiler: autolang.ACompiler, code: str) -> None:
    res = compiler.checkPartialScript(code)
    assert res["ok"] is True, res["diagnostics"]


HEADER = "fun power(\n    base: Int,\n    exp: Int = 2\n): Int {\n"


@pytest.mark.parametrize("code", [
    HEADER + "    for (i in 1..exp) {\n",
    HEADER + "    var acc = 1\n    for (i in 1..exp) {\n        acc = acc * base\n",
    HEADER + "    var acc = 1\n    for (i in 1..exp) {\n        acc = acc * base\n    }\n",
    "class A {\n" + HEADER + "    while (exp > 3) {\n",
])
def test_header_over_several_lines(compiler: autolang.ACompiler, code: str) -> None:
    res = compiler.checkPartialScript(code)
    assert res["ok"] is True, res["diagnostics"]


@pytest.mark.parametrize("code, line", [
    (HEADER + "    for (i in 1..exp) {\n        val z = noSuch\n", 6),
    ("fun f(\n    a: NoSuch\n): Int {\n    for (i in 1..3) {\n", 2),
    (HEADER + "    val a = 1\n}\nfor (i in 1..3) {\n", 1),
])
def test_real_error_with_header_over_several_lines(compiler: autolang.ACompiler, code: str, line: int) -> None:
    res = compiler.checkPartialScript(code)
    assert res["ok"] is False
    assert line in [d["line"] for d in res["diagnostics"] if not d["provisional"]]


MAYBE_NULL = (
    "fun find(id: String): String? {\n    return id\n}\nfun send(a: String, b: String) {\n    println(a + b)\n}\n"
    "class A() {\n    static fun go(a: String) {\n        println(a)\n    }\n}\nval name = find(\"a\")\n"
)


@pytest.mark.parametrize("code", [
    'send(name, "x")\n',
    "A.go(name)\n",
    'fun f() {\n    send(name, "x")\n',
    'if (true) {\n    A.go(name)\n',
])
def test_block_after_call_does_not_hide_null_argument(compiler: autolang.ACompiler, code: str) -> None:
    """Viết thêm khối lambda sau lời gọi chỉ đổi lỗi null thành lỗi chọn hàm, không phải hết lỗi."""
    res = compiler.checkPartialScript(MAYBE_NULL + code)
    assert res["ok"] is False
    assert "NULLABLE_NOT_CHECKED" in [d["code"] for d in res["diagnostics"] if not d["provisional"]]


@pytest.mark.parametrize("broken", [
    "val f = when else { 1 }\n",
    "if noSuch( { println(1) }\n",
    "while ) { println(1) }\n",
    "for i in ) { println(1) }\n",
    "val f = when\n",
])
@pytest.mark.parametrize("method", ["checkScript", "checkPartialScript"])
def test_broken_condition_does_not_affect_next_check(method: str, broken: str) -> None:
    """Điều kiện không ngoặc bị lỗi từng làm lần kiểm sau không nhận lambda viết sau lời gọi."""
    compiler = autolang.ACompiler()
    getattr(compiler, method)(broken)
    res = compiler.checkScript("val nums = [1]\nval e = nums.filter { true }\nprintln(e.size())\n")
    assert res["ok"] is True, res["diagnostics"]
