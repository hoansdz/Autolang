"""A script may name its own class like a member or variable of the standard library"""

import autolang
import pytest

STDLIB_CLASH: str = "the standard library fails to compile when a script class has this name"


def _run(code: str) -> str:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errors: list[str] = []
    c.setOnError(lambda msg: errors.append(msg))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    c.compileAndRun(path="script.al", data=code)
    assert not c.hasCompilerError(), errors
    assert not c.hasException()
    return (c.getOutput() or "").replace("\r\n", "\n")


@pytest.mark.parametrize(
    "name",
    ["A", "D", "F", "K", "R", "T", "U", "V", "Node", "Item", "list", "item", "acc"]
    + [
        pytest.param(name, marks=pytest.mark.xfail(strict=True, reason=STDLIB_CLASH))
        for name in ("E", "key", "value")
    ],
)
def test_class_name(name: str) -> None:
    code = f"""class {name}(val q: Int) {{}}
val sizes = [3, 1].map {{ |y| y + 1 }}.filter {{ |y| y > 0 }}
val table = mapOf("a" to 1)
println({name}(sizes.size() + table.size()).q)
"""
    assert _run(code) == "3\n"
