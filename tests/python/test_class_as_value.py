import autolang


def _new_compiler() -> tuple[autolang.ACompiler, list[str]]:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.clearOutput()
    return c, errs


def test_user_class_as_value_repro() -> None:
    src = 'class Patron(val id: String)\nval p = Patron\nprintln("after")'
    c, errs = _new_compiler()

    chk = c.checkScript(src)
    assert chk["ok"] is False, chk
    assert len(chk["diagnostics"]) == 1, chk["diagnostics"]
    diag = chk["diagnostics"][0]
    assert diag["line"] == 2, diag
    assert diag["col"] == 9, diag
    assert diag["endCol"] == 15, diag
    assert "Patron" in diag["message"] and "cannot be used as a value" in diag["message"], diag

    c.refresh()
    c.clearOutput()
    errs.clear()
    ran = c.compileAndRun("script.al", src)
    assert ran is False
    assert c.hasCompilerError() is True
    assert c.hasException() is False
    assert c.getException() is None
    assert c.getOutput() == ""
    assert any("Patron" in e and "cannot be used as a value" in e for e in errs), errs


def test_builtin_math_as_value_repro() -> None:
    src = 'val m = Math\nprintln("after")'
    c, errs = _new_compiler()

    chk = c.checkScript(src)
    assert chk["ok"] is False, chk
    assert len(chk["diagnostics"]) == 1, chk["diagnostics"]
    diag = chk["diagnostics"][0]
    assert diag["line"] == 1, diag
    assert diag["col"] == 9, diag
    assert diag["endCol"] == 13, diag
    assert "Math" in diag["message"] and "cannot be used as a value" in diag["message"], diag

    c.refresh()
    c.clearOutput()
    errs.clear()
    ran = c.compileAndRun("script.al", src)
    assert ran is False
    assert c.hasCompilerError() is True
    assert c.hasException() is False
    assert c.getException() is None
    assert c.getOutput() == ""
    assert any("Math" in e and "cannot be used as a value" in e for e in errs), errs


def test_other_class_as_value_contexts() -> None:
    cases = [
        ("utf8_col", "Patron", 'class Patron(val id: String)\nval s = "á"; val p = Patron', 2, 22, "Patron"),
        ("generic_bare", "Box", "class Box<T>(val x: T)\nval b = Box", 2, 9, "Box"),
        ("generic_inst", "Box<Int>", "class Box<T>(val x: T)\nval b = Box<Int>", 2, 9, "Box<Int>"),
        ("array_elem", "Patron", "class Patron(val id: String)\nval a = [Patron]", 2, 10, "Patron"),
        ("return_val", "Patron", "class Patron(val id: String)\nfun f(): Any { return Patron }", 2, 23, "Patron"),
        ("lambda_val", "Patron", "class Patron(val id: String)\nval f = { Patron }", 2, 11, "Patron"),
        ("call_arg", "Patron", "class Patron(val id: String)\nprintln(Patron)", 2, 9, "Patron"),
        ("elvis_rhs_nonnull", "Patron", "class Patron(val id: String)\nval x = 1 ?: Patron", 2, 14, "Patron"),
        ("scope_let", "Patron", "class Patron(val id: String)\nPatron.let { 1 }", 2, 1, "Patron"),
    ]
    for label, _, src, exp_line, exp_col, exp_cls in cases:
        c, errs = _new_compiler()
        chk = c.checkScript(src)
        assert chk["ok"] is False, f"{label}: {chk}"
        assert len(chk["diagnostics"]) == 1, f"{label}: {chk['diagnostics']}"
        diag = chk["diagnostics"][0]
        assert diag["line"] == exp_line and diag["col"] == exp_col, f"{label}: {diag}"
        assert exp_cls in diag["message"] and "cannot be used as a value" in diag["message"], f"{label}: {diag}"

        c.refresh()
        errs.clear()
        ran = c.compileAndRun("script.al", src)
        assert ran is False, f"{label}: expected False"
        assert c.getException() is None, f"{label}: unexpected runtime exception {c.getException()}"
        assert any("cannot be used as a value" in e for e in errs), f"{label}: {errs}"


def test_auto_imported_library_class_as_value() -> None:
    c, errs = _new_compiler()
    c.registerBuiltInLibrary("models.al", "data class Patron(val id: String)\n", True, False, False)

    bad_src = "val patron = Patron\n"
    chk = c.checkScript(bad_src)
    assert chk["ok"] is False, chk
    assert len(chk["diagnostics"]) == 1, chk["diagnostics"]
    assert chk["diagnostics"][0]["line"] == 1
    assert chk["diagnostics"][0]["col"] == 14
    assert "Patron" in chk["diagnostics"][0]["message"]

    c.refresh()
    errs.clear()
    assert c.compileAndRun("script.al", bad_src) is False
    assert c.getException() is None

    good_src = 'val patron = Patron("p1")\nprintln(patron.id)\n'
    c.refresh()
    c.clearOutput()
    errs.clear()
    chk_ok = c.checkScript(good_src)
    assert chk_ok["ok"] is True, chk_ok
    c.refresh()
    c.clearOutput()
    assert c.compileAndRun("script.al", good_src) is True, errs
    assert (c.getOutput() or "").replace("\r\n", "\n") == "p1\n"


def test_valid_class_usages_still_work() -> None:
    src = (
        "class Patron(val id: String)\n"
        "class C {\n"
        "    static fun f(): Int = 42\n"
        "}\n"
        "val floored = Math.floor(1.5)\n"
        "val staticRes = C.f()\n"
        'val p = Patron("a")\n'
        "val x: Any = p\n"
        "val checkIs = x is Patron\n"
        "val checkAs = x as Patron\n"
        "val a: Array<Patron> = []\n"
        "a.push(p)\n"
        'println("${floored}|${staticRes}|${p.id}|${checkIs}|${checkAs.id}|${a.size()}")\n'
    )
    c, errs = _new_compiler()

    chk = c.checkScript(src)
    assert chk["ok"] is True, chk["diagnostics"]
    assert chk["diagnostics"] == []

    c.refresh()
    c.clearOutput()
    errs.clear()
    ran = c.compileAndRun("script.al", src)
    assert ran is True, errs
    assert c.hasCompilerError() is False
    assert c.hasException() is False
    out = (c.getOutput() or "").replace("\r\n", "\n")
    assert out == "1.000000|42|a|1|a|1\n", repr(out)


def test_unit_accepted_in_void_and_statement_positions() -> None:
    cases = [
        (
            "when_else_unit_1",
            'val ch = 1\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln("ok")\n',
            "1\nok\n",
        ),
        (
            "when_else_unit_taken",
            'val ch = 3\nwhen (ch) {\n    1, 2 -> println(1)\n    else -> Unit\n}\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "when_branch_1_unit",
            'val ch = 1\nwhen (ch) {\n    1 -> Unit\n    else -> println(2)\n}\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "when_last_in_fn",
            'fun f(x: Int) {\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "when_last_in_block",
            'if (true) {\n    val ch = 2\n    when (ch) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "when_last_in_lambda",
            'val f: (Int) -> Unit = { x ->\n    when (x) {\n        1 -> println(1)\n        else -> Unit\n    }\n}\nf(2)\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "if_else_stmt_unit",
            'val c = true\nif (c) Unit else println(1)\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "if_block_stmt_unit",
            'val c = true\nif (c) { Unit }\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "return_unit_implicit",
            'fun f() {\n    return Unit\n}\nf()\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "return_unit_declared_unit",
            'fun f(): Unit {\n    return Unit\n}\nf()\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "return_unit_declared_void",
            'fun f(): Void {\n    return Unit\n}\nf()\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "lambda_unit_typed",
            'val g: () -> Unit = { Unit }\ng()\nprintln("ok")\n',
            "ok\n",
        ),
        (
            "lambda_unit_inferred",
            'val g = { Unit }\ng()\nprintln("ok")\n',
            "ok\n",
        ),
    ]
    for label, src, expected_out in cases:
        c, errs = _new_compiler()
        chk = c.checkScript(src)
        assert chk["ok"] is True, f"{label}: {chk}"
        assert chk["diagnostics"] == [], f"{label}: {chk['diagnostics']}"

        c.refresh()
        c.clearOutput()
        errs.clear()
        ran = c.compileAndRun("script.al", src)
        assert ran is True, f"{label}: errs={errs}"
        assert c.hasCompilerError() is False, f"{label}"
        assert c.hasException() is False, f"{label}: exc={c.getException()}"
        out = (c.getOutput() or "").replace("\r\n", "\n")
        assert out == expected_out, f"{label}: got {out!r}, expected {expected_out!r}"


def test_unit_rejected_in_value_positions_without_runtime_crash() -> None:
    cases = [
        ("val_unit", "val u = Unit\nprintln(u)\n", "Void"),
        ("any_unit", "val x: Any = Unit\n", "Void"),
        ("println_unit", "println(Unit)\n", "Void"),
        ("array_unit", "val a = [Unit]\n", "Void"),
        ("ret_unit_any", "fun f(): Any {\n    return Unit\n}\nprintln(f())\n", "Void"),
        ("ret_q_any", "fun q() {}\nfun p(): Any {\n    return q()\n}\nprintln(p())\n", "Cannot cast Void to Any"),
        ("ret_unit_int", "fun f(): Int {\n    return Unit\n}\n", "Void"),
        ("unit_let", "Unit.let { 1 }\n", "Void"),
        ("void_class_val", "val v = Void\n", "Void"),
        ("call_q_any", "fun q() {}\nfun f(x: Any) { println(x) }\nf(q())\n", "Void"),
        ("pair_q", "fun q() {}\nval p = 1 to q()\n", "Void"),
        ("array_q", "fun q() {}\nval a = [q()]\n", "Void"),
        ("set_q", "fun q() {}\nval s = setOf(q())\n", "Void"),
        ("map_q", "fun q() {}\nval m = mapOf(1 to q())\n", "Void"),
        ("closure_q_any", "fun q() {}\nval g: () -> Any = { return q() }\n", "Void"),
        ("throw_int_expr_body", 'fun h(): Int = throw Exception("a")\n', "Cannot cast Void to Int"),
    ]
    for label, src, expected_substr in cases:
        c, errs = _new_compiler()
        chk = c.checkScript(src)
        assert chk["ok"] is False, f"{label}: {chk}"
        assert len(chk["diagnostics"]) == 1, f"{label}: {chk['diagnostics']}"
        assert expected_substr in chk["diagnostics"][0]["message"], f"{label}: {chk['diagnostics']}"

        c.refresh()
        errs.clear()
        ran = c.compileAndRun("script.al", src)
        assert ran is False, f"{label}: expected compile failure"
        assert c.hasCompilerError() is True, f"{label}"
        assert c.hasException() is False, f"{label}: unexpected runtime exception {c.getException()}"
        assert len(errs) == 1, f"{label}: expected 1 error, got {errs}"


def test_throw_expression_accepted_in_value_positions() -> None:
    cases = [
        (
            "throw_any_expr_body",
            'fun h(): Any = throw Exception("a")\ntry {\n    h()\n} catch (e: Exception) {\n    println("caught")\n}\nprintln("ok")\n',
            "caught\nok\n",
        ),
        (
            "throw_any_return",
            'fun h(): Any {\n    return throw Exception("a")\n}\ntry {\n    h()\n} catch (e: Exception) {\n    println("caught")\n}\nprintln("ok")\n',
            "caught\nok\n",
        ),
        (
            "throw_try_any_expr_body",
            'fun h(): Any = try { throw Exception("a") } catch (e: Exception) { throw Exception("b") }\ntry {\n    h()\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_elvis",
            'val s: String? = null\ntry {\n    val t = s ?: throw Exception("x")\n    println(t)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_elvis_if",
            'val x: Int? = null\ntry {\n    val t: Int = x ?: if (true) throw Exception("x") else throw Exception("y")\n    println(t)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_call_arg_any",
            'fun f(x: Any) { println(x) }\ntry {\n    f(throw Exception("a"))\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_closure_return_any",
            'val f: () -> Any = { return throw Exception("a") }\ntry {\n    f()\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_closure_return_int",
            'val f: () -> Int = { return throw Exception("a") }\ntry {\n    println(f())\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_pair",
            'try {\n    val p = 1 to throw Exception("a")\n    println(p)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_array",
            'try {\n    val a = [throw Exception("a")]\n    println(a)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_array_typed_any",
            'try {\n    val a: Array<Any> = [throw Exception("a")]\n    println(a)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_set",
            'try {\n    val s: Set<Any> = setOf(throw Exception("a"))\n    println(s)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_map",
            'try {\n    val m: Map<Any, Any> = mapOf(1 to throw Exception("a"))\n    println(m)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_implicit_conv",
            'class Box {\n    val v: Any = 0\n    @implicit constructor(v: Any) { this.v = v }\n}\nfun g(b: Box) { println(b.v) }\ntry {\n    g(throw Exception("a"))\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
        (
            "throw_implicit_conv_return",
            'class Box {\n    val v: Any = 0\n    @implicit constructor(v: Any) { this.v = v }\n}\nfun g(): Box = throw Exception("a")\ntry {\n    println(g().v)\n} catch (e: Exception) {\n    println("caught")\n}\n',
            "caught\n",
        ),
    ]
    for label, src, expected_out in cases:
        c, errs = _new_compiler()
        chk = c.checkScript(src)
        assert chk["ok"] is True, f"{label}: {chk}"
        assert chk["diagnostics"] == [], f"{label}: {chk['diagnostics']}"

        c.refresh()
        c.clearOutput()
        errs.clear()
        ran = c.compileAndRun("script.al", src)
        assert ran is True, f"{label}: errs={errs}"
        assert c.hasCompilerError() is False, f"{label}"
        assert c.hasException() is False, f"{label}: exc={c.getException()}"
        out = (c.getOutput() or "").replace("\r\n", "\n")
        assert out == expected_out, f"{label}: got {out!r}, expected {expected_out!r}"
