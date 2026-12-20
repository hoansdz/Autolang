import autolang


def test_when_subject_with_string_template_branch() -> None:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)

    code = (
        'val s = "ab"\n'
        'val q = "a"\n'
        'val r = when (s) {\n'
        '    "${q}b" -> 1\n'
        '    else -> 2\n'
        '}\n'
        'println(r)\n'
    )
    chk = c.checkScript(code)
    assert chk["ok"], chk["diagnostics"]
    assert chk["diagnostics"] == []

    c.refresh()
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    assert ran and not c.hasCompilerError() and not c.hasException(), errs
    out = (c.getOutput() or "").replace("\r\n", "\n")
    assert out == "1\n", repr(out)


def test_when_subject_with_string_template_and_binary_value_branches() -> None:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)

    code = (
        'val s = "xy"\n'
        'val q = "x"\n'
        'val r1 = when (s) {\n'
        '    "${q}z" -> 10\n'
        '    "${q}y" -> 20\n'
        '    else -> 30\n'
        '}\n'
        'val n = 5\n'
        'val r2 = when (n) {\n'
        '    2 + 3 -> 100\n'
        '    else -> 200\n'
        '}\n'
        'println("${r1} ${r2}")\n'
    )
    chk = c.checkScript(code)
    assert chk["ok"], chk["diagnostics"]

    c.refresh()
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    assert ran and not c.hasCompilerError() and not c.hasException(), errs
    out = (c.getOutput() or "").replace("\r\n", "\n")
    assert out == "20 100\n", repr(out)
