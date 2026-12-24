"""Gọi hàm và closure từ Python sau khi chương trình đã chạy xong (keepAliveAfterRun)."""

from __future__ import annotations

import gc
import threading
from typing import Any

import autolang
import pytest

PROGRAM: str = """
var total = 0
var label = "start"
fun add(n: Int): Int {
    total += n
    return total
}
fun greet(name: String?): String {
    if (name == null) {
        return "nobody"
    }
    return "Hi " + name
}
fun fail(n: Int): Int {
    if (n > 1) {
        throw Exception("too big")
    }
    return n
}
fun show(text: String) { println(text) }
fun makeAdder(step: Int): (Int) -> Int {
    return { x: Int -> x + step }
}
fun rename(text: String): String {
    label = text
    return label
}
fun spin() {
    while (true) { total += 1 }
}
"""


def make_compiler(code: str | None = PROGRAM, keep: bool = True) -> Any:
    compiler: Any = autolang.ACompiler()
    compiler.setKeepAliveAfterRun(keep)
    if code is not None:
        assert compiler.compileAndRun("main.al", code), compiler.getOutput()
    return compiler


def test_off_by_default() -> None:
    compiler: Any = autolang.ACompiler()
    assert compiler.getKeepAliveAfterRun() is False
    assert compiler.compileAndRun("main.al", PROGRAM)
    assert compiler.isProgramAlive() is False
    with pytest.raises(autolang.CallError):
        compiler.callFunction("add", 1)


def test_globals_are_kept_between_calls() -> None:
    compiler: Any = make_compiler()
    assert compiler.isProgramAlive() is True
    assert compiler.callFunction("add", 5) == 5
    assert compiler.callFunction("add", 7) == 12
    assert compiler.callFunction("rename", "tiếng Việt") == "tiếng Việt"
    assert compiler.callFunction("greet", None) == "nobody"
    assert compiler.callFunction("greet", "Lan") == "Hi Lan"


def test_compile_then_run_keeps_the_program() -> None:
    compiler: Any = make_compiler(None)
    assert compiler.compile("main.al", PROGRAM)
    assert compiler.isProgramAlive() is False
    compiler.run()
    assert compiler.isProgramAlive() is True
    assert compiler.callFunction("add", 3) == 3


def test_output_of_a_call_is_captured() -> None:
    compiler: Any = make_compiler()
    compiler.clearOutput()
    assert compiler.callFunction("show", "from Python") is None
    assert "from Python" in compiler.getOutput()


@pytest.mark.parametrize(
    ("name", "args"),
    [("missing", ()), ("add", ()), ("add", (1, 2)), ("add", (None,))],
)
def test_calls_that_cannot_start(name: str, args: tuple[Any, ...]) -> None:
    compiler: Any = make_compiler()
    with pytest.raises(autolang.CallError):
        compiler.callFunction(name, *args)
    assert compiler.callFunction("add", 1) == 1


def test_wrong_argument_type_is_refused() -> None:
    compiler: Any = make_compiler()
    with pytest.raises((autolang.CallError, autolang.ProgramException)):
        compiler.callFunction("add", "text")
    assert compiler.callFunction("add", 1) == 1


def test_exception_has_its_line_and_keeps_the_program() -> None:
    compiler: Any = make_compiler()
    with pytest.raises(autolang.ProgramException) as caught:
        compiler.callFunction("fail", 5)
    assert "too big" in str(caught.value)
    assert caught.value.line == 16
    assert caught.value.file == "main.al"
    assert caught.value.stackTrace
    assert compiler.callFunction("fail", 1) == 1


def test_overloads_by_id() -> None:
    compiler: Any = make_compiler(
        'fun pick(n: Int): String { return "int" }\n'
        'fun pick(s: String): String { return "text" }\n'
    )
    results: set[str] = set()
    for function in compiler.getFunctions():
        if function["name"] == "pick":
            argument: Any = "x" if function["params"][0]["type"]["name"] == "String" else 1
            results.add(compiler.callFunctionById(function["id"], argument))
    assert results == {"int", "text"}


def test_closure_call_and_release() -> None:
    compiler: Any = make_compiler()
    add: Any = compiler.callFunction("makeAdder", 10)
    assert isinstance(add, autolang.Function)
    assert add.getParamCount() == 1
    assert add.isAlive() is True
    compiler.collectGarbage()
    assert add(5) == 15
    with pytest.raises(autolang.CallError):
        add()
    add.release()
    add.release()
    assert add.isAlive() is False
    with pytest.raises(autolang.CallError):
        add(1)


@pytest.mark.parametrize("end", ["refresh", "releaseProgram", "run", "compile", "checkScript"])
def test_closure_ends_with_its_program(end: str) -> None:
    compiler: Any = make_compiler()
    old: Any = compiler.callFunction("makeAdder", 1)
    if end == "compile":
        assert compiler.compile("main.al", PROGRAM)
    elif end == "checkScript":
        compiler.checkScript("val a = 1")
    else:
        getattr(compiler, end)()
    assert old.isAlive() is False
    with pytest.raises(autolang.CallError):
        old(1)
    old.release()


def test_closure_does_not_keep_the_compiler() -> None:
    """Closure giữ compiler sẽ tạo vòng tham chiếu không gỡ được khi hàm native lưu closure lại."""
    compiler: Any = make_compiler()
    add: Any = compiler.callFunction("makeAdder", 2)
    del compiler
    gc.collect()
    assert add.isAlive() is False
    with pytest.raises(autolang.CallError, match="released"):
        add(3)


def test_forgotten_closures_are_freed() -> None:
    compiler: Any = make_compiler()
    for step in range(50):
        compiler.callFunction("makeAdder", step)
    compiler.collectGarbage()
    before: int = compiler.getCurrentManagedMemory()
    for step in range(500):
        compiler.callFunction("makeAdder", step)
    compiler.collectGarbage()
    assert compiler.getCurrentManagedMemory() <= before + 256


def test_native_receives_a_closure_and_calls_it() -> None:
    compiler: Any = make_compiler(None)
    saved: list[Any] = []
    refused: list[BaseException] = []

    def on_click(action: Any) -> int:
        saved.append(action)
        return action(1)

    def meddle() -> None:
        for attempt in (compiler.refresh, compiler.releaseProgram, compiler.run):
            try:
                attempt()
            except autolang.CallError as error:
                refused.append(error)

    compiler.registerBuiltInLibrary(
        "ui",
        '@native("on_click")\nfun onClick(action: (Int) -> Int): Int\n'
        '@native("meddle")\nfun meddle()\n',
        True, False, False,
        {"on_click": on_click, "meddle": meddle},
    )
    assert compiler.compileAndRun(
        "main.al",
        "var clicks = 0\nval first = onClick({ n: Int -> clicks += n\n clicks })\n"
        'println("first " + first)\nmeddle()\nprintln("done")\n',
    ), compiler.getOutput()
    assert "first 1" in compiler.getOutput()
    assert "done" in compiler.getOutput()
    assert len(refused) == 3
    assert saved[0](4) == 5


def test_limit_ends_the_program() -> None:
    compiler: Any = make_compiler(None)
    compiler.setLimitOpcodeCount(20000)
    assert compiler.compileAndRun("main.al", PROGRAM)
    for _ in range(3000):
        compiler.callFunction("add", 1)
    assert compiler.callFunction("add", 0) == 3000
    with pytest.raises((autolang.CallError, autolang.ProgramException)):
        compiler.callFunction("spin")
    assert compiler.isProgramAlive() is False
    with pytest.raises(autolang.CallError):
        compiler.callFunction("add", 1)
    assert compiler.compileAndRun("main.al", PROGRAM)


def test_garbage_collection_keeps_what_is_reachable() -> None:
    compiler: Any = make_compiler(
        "class Node(var name: String) { var next: Node? = null }\n"
        'val kept = Node("kept")\n'
        "fun loop(n: Int) {\n"
        "    for (i in 1..n) {\n"
        '        val a = Node("a")\n        val b = Node("b")\n'
        "        a.next = b\n        b.next = a\n    }\n}\n"
        "fun name(): String { return kept.name }\n"
    )
    before: int = compiler.getCurrentManagedMemory()
    compiler.callFunction("loop", 200)
    assert compiler.getCurrentManagedMemory() > before
    compiler.collectGarbage()
    assert compiler.getCurrentManagedMemory() <= before + 256
    assert compiler.callFunction("name") == "kept"


def test_calls_from_several_threads() -> None:
    compiler: Any = make_compiler()
    errors: list[BaseException] = []

    def work() -> None:
        try:
            for _ in range(50):
                compiler.callFunction("add", 1)
        except BaseException as error:  # noqa: BLE001 - báo lại ở luồng chính
            errors.append(error)

    threads: list[threading.Thread] = [threading.Thread(target=work) for _ in range(6)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join(30)
    assert not any(thread.is_alive() for thread in threads)
    assert errors == []
    assert compiler.callFunction("add", 0) == 300


def test_throw_at_the_end_of_an_if_reports_its_own_line() -> None:
    compiler: Any = autolang.ACompiler()
    code: str = (
        "fun check(n: Int): Int {\n    if (n > 1) {\n"
        '        throw Exception("too big")\n    }\n    return n\n}\ncheck(5)\n'
    )
    compiler.compileAndRun("main.al", code)
    assert "At check (main.al:3)" in compiler.getOutput()
