"""Collections changed while a loop is reading them."""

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
    "clr_int": (
        """val l = mutableListOf(1, 2, 3)
for (x in l) {
 l.clear()
}
println("end")
""",
        """end
""",
    ),
    "clr_str": (
        """val l = mutableListOf("a", "b", "c")
for (x in l) {
 l.clear()
}
println("end")
""",
        """end
""",
    ),
    "rm_last": (
        """val l = mutableListOf(1, 2, 3)
for (x in l) {
 if (x == 2) { l.removeAt(2) }
}
println("end")
""",
        """end
""",
    ),
    "rm_first": (
        """val l = mutableListOf("a", "b", "c")
for (x in l) {
 if (x == "a") { l.removeAt(0) }
}
println(l.size())
""",
        """2
""",
    ),
    "clr_fn": (
        """fun f(): String {
 val l = mutableListOf("a", "b")
 for (x in l) { l.clear() }
 return "end"
}
println(f())
""",
        """end
""",
    ),
    "add_stop": (
        """val l = mutableListOf(1)
for (x in l) {
 if (l.size() < 5) { l.add(x) }
}
println(l.size() >= 2)
""",
        """true
""",
    ),
    "withidx": (
        """val l = mutableListOf("a", "b", "c")
for ((i, x) in l.withIndex()) {
 l.clear()
}
println("end")
""",
        """end
""",
    ),
    "mv2": (
        """println(mapOf(1 to "a").mapValues { |e| e.value + "!" }[1])
""",
        """a!
""",
    ),
}


@pytest.mark.parametrize("name", list(CASES))
def test_collection_change(name: str) -> None:
    code, expected = CASES[name]
    assert _run(code) == expected
