import autolang


def _run(src: str) -> str:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.clearOutput()
    ok = c.compileAndRun("unicode_case.al", src)
    assert ok is True, f"compileAndRun failed: errs={errs}, exc={c.getException()}"
    assert c.hasCompilerError() is False
    assert c.hasException() is False
    return (c.getOutput() or "").replace("\r\n", "\n")


def test_vietnamese_repro() -> None:
    out = _run('println("LẨU Áo ĐƯỜNG".toLowerCase())\nprintln("lẩu áo".toUpperCase())')
    assert out == "lẩu áo đường\nLẨU ÁO\n", repr(out)


def test_vietnamese_d_stroke_and_aliases() -> None:
    out = _run(
        'println("ĐĂNG KÝ".toLowerCase() == "đăng ký")\n'
        'println("đăng ký".toUpperCase() == "ĐĂNG KÝ")\n'
        'println("ĐĂNG KÝ".lowercase() == "đăng ký")\n'
        'println("đăng ký".uppercase() == "ĐĂNG KÝ")\n'
        'println("đăng ký".capitalize() == "Đăng ký")\n'
        'println("Đăng ký".decapitalize() == "đăng ký")\n'
    )
    assert out == "true\ntrue\ntrue\ntrue\ntrue\ntrue\n", repr(out)


def test_greek_and_cyrillic_simple_mapping() -> None:
    out = _run(
        'println("ΣΟΦΙΑ".toLowerCase())\n'
        'println("σοφία".toUpperCase())\n'
        'println("Привет".toUpperCase() == "ПРИВЕТ")\n'
        'println("ПРИВЕТ".toLowerCase() == "привет")\n'
    )
    assert out == "σοφια\nΣΟΦΊΑ\ntrue\ntrue\n", repr(out)


def test_ascii_and_mixed_emoji_digits_untouched() -> None:
    out = _run(
        'println("Hello, World! 123_@#".toLowerCase())\n'
        'println("Hello, World! 123_@#".toUpperCase())\n'
        'println("🔥 LẨU 99 ❤️".toLowerCase())\n'
        'println("🔥 lẩu 99 ❤️".toUpperCase())\n'
    )
    assert out == (
        "hello, world! 123_@#\n"
        "HELLO, WORLD! 123_@#\n"
        "🔥 lẩu 99 ❤️\n"
        "🔥 LẨU 99 ❤️\n"
    ), repr(out)


def test_unicode_contains_and_ignore_case() -> None:
    out = _run(
        'val a = "LẨU Áo ĐƯỜNG"\n'
        'val b = "Đường"\n'
        'println(a.toLowerCase().contains(b.toLowerCase()))\n'
        'println(a.contains(b, true))\n'
        'println(a.startsWith("lẩu", 0, true))\n'
        'println(a.endsWith("đường", true))\n'
    )
    assert out == "true\ntrue\ntrue\ntrue\n", repr(out)
