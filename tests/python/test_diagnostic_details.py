"""Gợi ý có cấu trúc trong chẩn đoán, getCompletions và getSignatureHelp."""
import autolang
import pytest

USER: str = 'class User(val name: String, val age: Int) {\n    fun greet(times: Int): String { return name }\n}\nval u = User("a", 1)\n'


@pytest.fixture()
def compiler() -> autolang.ACompiler:
    return autolang.ACompiler()


def _first_error(compiler: autolang.ACompiler, code: str) -> dict[str, object]:
    return next(d for d in compiler.checkScript(code)["diagnostics"] if d["severity"] == "error")


@pytest.mark.parametrize(
    ("code", "best"),
    [
        ("val total = 1\nprintln(totl)\n", "total"),
        ("val ten = \"Hoàn\"\nprintln(tenn)\n", "ten"),
        ("fun compute(a: Int): Int {\n    return a\n}\nval r = compte(1)\n", "compute"),
        (USER + "println(u.nme)\n", "name"),
        (USER + "println(u.gret(1))\n", "greet"),
        (USER + "val v: Usr? = null\n", "User"),
        ("val xs = [1, 2, 3]\nxs.forEac { println(it) }\n", "forEach"),
    ],
)
def test_suggestions(compiler: autolang.ACompiler, code: str, best: str) -> None:
    diag = _first_error(compiler, code)
    assert diag["suggestions"][0] == best
    assert (diag["expectedType"], diag["actualType"]) == ("", "")


@pytest.mark.parametrize(
    ("code", "expected", "actual"),
    [
        ('val a: Int = "x"\n', "Int", "String"),
        ('fun f(): Int {\n    return "x"\n}\n', "Int", "String"),
        ("val b: Bool = 1\n", "Bool", "Int"),
        ('val xs: Array<Int> = [1, "a"]\n', "Int", "String"),
    ],
)
def test_type_mismatch(compiler: autolang.ACompiler, code: str, expected: str, actual: str) -> None:
    diag = _first_error(compiler, code)
    assert (diag["expectedType"], diag["actualType"]) == (expected, actual)
    assert diag["suggestions"] == []


def test_partial_script_has_details(compiler: autolang.ACompiler) -> None:
    res = compiler.checkPartialScript(USER + "if (true) {\n    println(u.nme)\n")
    diag = next(d for d in res["diagnostics"] if not d["provisional"])
    assert diag["suggestions"][0] == "name"


@pytest.mark.parametrize("tail", ["", "nme"])
def test_member_completions(compiler: autolang.ACompiler, tail: str) -> None:
    code = USER + "println(u." + tail
    items = {i["label"]: i for i in compiler.getCompletions(code, 5, 11)}
    assert {"name", "age", "greet"} <= set(items)
    assert "User" not in items
    assert items["name"]["kind"] == "property"
    assert items["greet"]["kind"] == "method"
    assert set(items["name"]) == {"label", "kind", "detail", "documentation", "insertText", "isStatic", "isVal"}


def test_completion_keeps_later_checks_clean(compiler: autolang.ACompiler) -> None:
    compiler.getCompletions(USER + "println(u.", 5, 11)
    assert compiler.checkScript(USER)["ok"] is True
    assert compiler.checkScript("println(u)\n")["ok"] is False


def test_signature_help(compiler: autolang.ACompiler) -> None:
    res = compiler.getSignatureHelp(USER + "u.greet(", 5, 9)
    assert res["activeParameter"] == 0
    assert res["signatures"][0]["returnType"] == "String"
    assert res["signatures"][0]["parameters"] == [{"label": "times: Int", "type": "Int", "hasDefault": False}]


def test_signature_help_outside_call(compiler: autolang.ACompiler) -> None:
    assert compiler.getSignatureHelp("val a = 1\n", 1, 3)["signatures"] == []
