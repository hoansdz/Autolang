"""Trạng thái của trình biên dịch sau khi kiểm, hỏi kiểu và làm mới nhiều lần."""
import autolang
import pytest

GOOD: str = 'class Cart(val name: String)\nval cart = Cart("a")\nval total: Int = 3\nprintln("${cart.name} $total")\n'


@pytest.fixture()
def compiler() -> autolang.ACompiler:
    return autolang.ACompiler()


def test_new_names_each_round_do_not_leak_between_scripts(compiler: autolang.ACompiler) -> None:
    for i in range(40):
        name = f"value_{i}_" + "x" * (i * 60)
        assert compiler.checkScript(f'val {name} = "{name}"\nprintln({name})\n')["ok"] is True
        old = compiler.checkScript(f"println({name})\n")
        assert old["ok"] is False
        assert name in old["diagnostics"][0]["message"]
    assert compiler.checkScript(GOOD)["ok"] is True


def test_long_strings_survive_until_run(compiler: autolang.ACompiler) -> None:
    for size in (10, 8190, 8192, 20000):
        compiler.checkScript(f'val other = "{"b" * size}"\n')
        compiler.refresh()
        compiler.clearOutput()
        assert compiler.compileAndRun("a.al", f'val s = "{"a" * size}"\nprintln(s)\n')
        assert compiler.getOutput().strip() == "a" * size


def test_partial_check_keeps_later_results(compiler: autolang.ACompiler) -> None:
    before = compiler.checkScript(GOOD + "missingName\n")
    for i in range(30):
        compiler.checkPartialScript(f'val part_{i} = "text {i}\n')
        compiler.checkPartialScript(f"fun part_{i}(): Int {{\n")
    assert compiler.checkScript(GOOD + "missingName\n") == before


@pytest.mark.parametrize("ask", ["checkScript", "typeOf", "scopeAt", "getScriptSymbols"])
def test_error_output_is_restored(compiler: autolang.ACompiler, ask: str) -> None:
    compiler.compile("a.al", "missingName\n")
    assert "missingName" in compiler.getOutput()

    if ask == "typeOf":
        compiler.typeOf("val a = 1\n", 1, 5)
    elif ask == "scopeAt":
        compiler.scopeAt("val a = 1\n", 1, 10)
    else:
        getattr(compiler, ask)("val a = 1\n")
    compiler.refresh()
    compiler.compile("a.al", "missingName\n")
    assert "missingName" in compiler.getOutput()


def test_unclosed_paren_after_line_comment(compiler: autolang.ACompiler) -> None:
    code = "val abc = 5\nprintln(abc // ghi chú"
    names = {str(item.get("name")) for item in compiler.scopeAt(code, 2, 9)}
    assert "abc" in names
