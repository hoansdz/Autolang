import pytest

import autolang


def run_code(code: str) -> tuple[bool, str]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip()
    return ok, out


# Reproduction cases from P16 regression: trailing lambda with 'it' without arguments
def test_repro_array_it():
    code = "val a = Array { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = Array { it } must fail to compile without crash"


def test_repro_listof_it():
    code = "val a = listOf { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = listOf { it } must fail to compile without crash"


# Similar cases that should retain their expected behavior
def test_similar_array3_it():
    code = "val a = Array(3) { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = Array(3) { it } should be invalid"


def test_similar_list_it():
    code = "val a = List { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = List { it } should be invalid"


def test_similar_mapof_it():
    code = "val a = mapOf { it }\n"
    ok, _ = run_code(code)
    assert not ok, "val a = mapOf { it } should be invalid"


def test_similar_println_array_it():
    code = "println(Array { it })\n"
    ok, _ = run_code(code)
    assert not ok, "println(Array { it }) should be invalid"


def test_similar_array_const():
    code = "val a = Array { 1 }\nprintln(a)\n"
    ok, out = run_code(code)
    assert ok, "val a = Array { 1 } should be valid"
    assert "[1]" in out or "Array" in out or len(out) > 0


def test_similar_array_empty():
    code = "val a = Array()\nprintln(a)\n"
    ok, out = run_code(code)
    assert ok, "val a = Array() should be valid"
