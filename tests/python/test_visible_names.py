"""getCompletions liệt kê đủ tên dùng được; lỗi sai tên hàm thành viên trỏ vào đúng tên sai."""
import autolang
import pytest


@pytest.fixture()
def compiler() -> autolang.ACompiler:
    return autolang.ACompiler()


def _labels(compiler: autolang.ACompiler, marked: str) -> list[str]:
    """Danh sách tên tại vị trí dấu `|` trong mã."""
    before, after = marked.split("|")
    line = before.count("\n") + 1
    col = len(before) - (before.rfind("\n") + 1) + 1
    return [i["label"] for i in compiler.getCompletions(before + after, line, col)]


@pytest.mark.parametrize(
    "marked",
    [
        "for (kk in 1..3) {\n    println(|kk)\n}\n",
        "for (kk in 1..3) {\n    println(|kkz)\n",
        "for (i in 1..3) {\n    val kk = i\n    println(|kkz)\n}\n",
        "var i = 0\nwhile (i < 3) {\n    val kk = i\n    println(|kkz)\n",
        "if (true) {\n    val kk = 1\n    println(|kkz)\n}\n",
        "fun f(kk: Int): Int = |kk\n",
        "fun f(kk: Int): Int = 1 + |kkz\n",
        "class A {\n    fun f(kk: Int): Int = |kkz\n}\n",
    ],
)
def test_local_names_are_listed(compiler: autolang.ACompiler, marked: str) -> None:
    assert _labels(compiler, marked).count("kk") == 1


@pytest.mark.parametrize(
    "marked",
    [
        "for (kk in 1..3) {\n    println(kk)\n}\nprintln(|1)\n",
        "fun f(kk: Int): Int = kk\nprintln(|1)\n",
        "if (true) {\n    println(|1)\n    val kk = 1\n}\n",
    ],
)
def test_names_out_of_scope_are_not_listed(compiler: autolang.ACompiler, marked: str) -> None:
    assert "kk" not in _labels(compiler, marked)


@pytest.mark.parametrize("name", ["mapOf", "arrayListOf", "setOf", "println", "Num"])
def test_global_names_are_listed_once(compiler: autolang.ACompiler, name: str) -> None:
    assert _labels(compiler, "typealias Num = Int\nprintln(|1)\n").count(name) == 1


@pytest.mark.parametrize(
    ("code", "wrong"),
    [
        ('val s = "a"\nprintln(s.lengthzq())\n', "lengthzq"),
        ("println(1)\nprintln(Math.maxzq(1, 2))\n", "maxzq"),
        ("val xs = [1, 2]\nprintln(xs.map { it + 1 }.joinzq())\n", "joinzq"),
        ("println(1)\nprintln(computezq(1))\n", "computezq"),
    ],
)
def test_unknown_function_points_at_name(compiler: autolang.ACompiler, code: str, wrong: str) -> None:
    diag = compiler.checkScript(code)["diagnostics"][0]
    assert diag["line"] == 2
    assert diag["col"] == code.split("\n")[1].index(wrong) + 1


@pytest.mark.parametrize(
    "marked",
    [
        "val xs = [1, 2]\nval s = xs.filter { it > 1 }.|sumzq()\n",
        "val xs = [1, 2]\nval s = xs.filter { it > 1 }.|\n",
        "val xs = [1, 2]\nprintln(xs.filter { it > 1 }.map { it + 1 }.|sumzq())\n",
        "val xs = [1, 2]\nval s = xs.filter {\n    it > 1\n}.|sumzq()\n",
    ],
)
def test_members_after_trailing_lambda(compiler: autolang.ACompiler, marked: str) -> None:
    assert {"sum", "map", "size"} <= set(_labels(compiler, marked))
