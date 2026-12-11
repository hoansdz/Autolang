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
    out = (c.getOutput() or "").strip().replace("\r\n", "\n")
    return ok, out


def test_float_literal_member_calls() -> None:
    code = """
println(3.7.toInt())
println((3.7).toInt())
println(2.5.toString())
println((-1.5).toInt())
println(3.7.roundToInt())
println(1e2.toInt())
println(1.5e1.toInt())
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "3\n3\n2.500000\n-1\n4\n100\n15"


def test_integer_ranges_preserved() -> None:
    code = """
val r = 1..3
var s1 = 0
for (i in r) {
    s1 += i
}
var s2 = 0
for (i in 1..3) {
    s2 += i
}
var s3 = 0
for (i in 1..5) {
    s3 += i
}
var s4 = 0
for (i in 1..<4) {
    s4 += i
}
println("$s1 $s2 $s3 $s4")
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "6 6 15 6"


def test_invalid_double_decimal_still_errors() -> None:
    ok1, _ = run_code("val x = 3.7.2\nprintln(x)")
    ok2, _ = run_code("val y = 1e2.5\nprintln(y)")
    assert not ok1
    assert not ok2
