"""Vế trái của `?:` là if/when/try: có thể null hay không chỉ biết sau khi tính các nhánh."""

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
    "if_null": ("fun f(b: Bool): Int { return (if (b) { 3 } else { null }) ?: 5 }\n", "3\n5\n"),
    "if_both": (
        "fun f(b: Bool): Int {\n val n: Int? = null\n return (if (b) { 3 } else { n }) ?: 5\n}\n",
        "3\n5\n",
    ),
    "if_nested": (
        "fun f(b: Bool): Int { return (if (b) { null } else { 4 }) ?: (if (b) { 1 } else { 2 }) }\n",
        "1\n4\n",
    ),
    "when_null": (
        "fun f(b: Bool): Int {\n return (when (b) {\n  true -> 3\n  else -> null\n }) ?: 5\n}\n",
        "3\n5\n",
    ),
    "in_operator": ("fun f(b: Bool): Int { return ((if (b) { 3 } else { null }) ?: 5) % 4 }\n", "3\n1\n"),
}


@pytest.mark.parametrize("name", list(CASES))
def test_elvis_after_block(name: str) -> None:
    code, want = CASES[name]
    assert _run(code + "println(f(true))\nprintln(f(false))\n") == want
