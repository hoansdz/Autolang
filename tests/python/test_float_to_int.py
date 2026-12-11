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


def test_five_repro_cases() -> None:
    code = """
val f = 3.7
println(f.toInt())
val g = -3.7
println(g.toInt())
val h = 2.5
println(h.toInt())
println(f.toLong())
println((7.0 / 2.0).toInt())
"""
    ok, out = run_code(code)
    assert ok
    assert out == "3\n-3\n2\n3\n3"


def test_truncation_edge_cases() -> None:
    code = """
val p = 0.99
val n = -0.99
val ch = 65.9
val f = 3.7
val nanVal = (-1.0).sqrt()
println(p.toInt())
println(n.toInt())
println((-2.5).toInt())
println((-7.0 / 2.0).toInt())
println(ch.toChar())
println(f.toByte())
println(f.toShort())
println(nanVal.toInt())
println(nanVal.toLong())
"""
    ok, out = run_code(code)
    assert ok
    assert out == "0\n0\n-2\n-3\n65\n3\n3\n0\n0"


def test_rounding_and_other_conversions_preserved() -> None:
    code = """
val f = 3.7
val g = -3.7
println(f.roundToInt())
println(f.roundToLong())
println(g.roundToInt())
println(f.round())
println(f.truncate())
println(f.floor())
println(f.ceil())
println(42.toInt())
println("42".toInt())
println('A'.toInt())
"""
    ok, out = run_code(code)
    assert ok
    assert out == "4\n4\n-4\n4.000000\n3.000000\n3.000000\n4.000000\n42\n42\n65"
