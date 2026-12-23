"""Thư viện chỉ để kiểm (checkOnly) và kiểm tra song song từ nhiều luồng Python."""
import sys
import threading
from collections.abc import Callable, Iterator
from concurrent.futures import ThreadPoolExecutor
from typing import Any

import autolang
import pytest

SHOP: str = '@native("shop_price")\nfun shopPrice(id: Int): Int\n'

PROGRAMS: list[str] = [
    "class A(var n: Int) {\nfun f(): Int {\nreturn n\n}\n}\nval xs = [A(1), A(2)]\nxs[0].n += 2\nprintln(xs[1].f())\n",
    'val m = {"a": [1, 2]}\nval s = "x ${m["a"]}"\nprintln(s.missing)\n',
    "fun g(x: Int?): Int {\nif (x == null) {\nreturn 0\n}\nreturn x + 1\n}\nval b: String = g(1)\n",
    "val xs = [3, 1, 2]\nvar t = 0\nxs.forEach { t += it }\nif (xs.size() > 1) {\n",
    "val a = 1\nundefinedCall(a)\nshopPrice(\"x\")\n",
]


@pytest.fixture()
def frequent_switches() -> Iterator[None]:
    old = sys.getswitchinterval()
    sys.setswitchinterval(1e-5)
    yield
    sys.setswitchinterval(old)


def make_compiler() -> autolang.ACompiler:
    comp = autolang.ACompiler()
    comp.setOnError(lambda _msg: None)
    comp.registerBuiltInLibrary("shop", SHOP, {"autoImport": True, "checkOnly": True})
    return comp


def describe(comp: autolang.ACompiler, code: str) -> tuple[Any, Any]:
    return comp.checkScript(code), comp.checkPartialScript(code)


def run_threads(work: Callable[[int], None], count: int = 4) -> None:
    with ThreadPoolExecutor(count) as pool:
        for future in [pool.submit(work, i) for i in range(count)]:
            future.result()


def test_check_only_needs_no_native_functions() -> None:
    comp = make_compiler()
    assert comp.checkScript("val p: Int = shopPrice(1)\n")["ok"] is True
    wrong = comp.checkScript('val a = 1\nshopPrice("x")\n')
    assert wrong["ok"] is False
    assert wrong["diagnostics"][0]["line"] == 2


def test_check_only_call_throws() -> None:
    comp = make_compiler()
    comp.compileAndRun("main.al", "shopPrice(1)\n")
    assert comp.hasException()
    assert "checking only" in comp.getException()["message"]


def test_without_check_only_missing_native_is_reported() -> None:
    comp = autolang.ACompiler()
    comp.setOnError(lambda _msg: None)
    comp.registerBuiltInLibrary("shop", SHOP, {"autoImport": True})
    res = comp.checkScript("val a = 1\n")
    assert res["ok"] is False
    assert "shop_price" in res["diagnostics"][0]["message"]


def test_threads_with_own_compiler_match_serial(frequent_switches: None) -> None:
    expected = [describe(make_compiler(), code) for code in PROGRAMS]

    def work(index: int) -> None:
        comp = make_compiler()
        for turn in range(15):
            k = (index + turn) % len(PROGRAMS)
            assert describe(comp, PROGRAMS[k]) == expected[k]

    run_threads(work)


def test_threads_sharing_one_compiler_match_serial(frequent_switches: None) -> None:
    comp = make_compiler()
    expected = [describe(comp, code) for code in PROGRAMS]

    def work(index: int) -> None:
        for turn in range(10):
            k = (index + turn) % len(PROGRAMS)
            assert describe(comp, PROGRAMS[k]) == expected[k]
            assert comp.isAvailableFunction("shopPrice") is True

    run_threads(work)


def test_error_callback_runs_with_gil_held(frequent_switches: None) -> None:
    messages: list[str] = []
    stop = threading.Event()

    def spin() -> None:
        while not stop.is_set():
            [object() for _ in range(50)]

    spinner = threading.Thread(target=spin)
    spinner.start()
    try:
        comp = autolang.ACompiler()
        comp.setOnError(messages.append)
        for _ in range(20):
            comp.checkScript("undefinedCall(1)\n")
    finally:
        stop.set()
        spinner.join()
    assert len(messages) >= 20
    assert all("undefinedCall" in m for m in messages)
