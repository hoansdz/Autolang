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
