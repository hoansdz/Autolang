import autolang


def _new_compiler() -> tuple[autolang.ACompiler, list[str]]:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    return c, errs


def _run_code(code: str) -> tuple[bool, str, list[str]]:
    c, errs = _new_compiler()
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and ran and not c.hasException()
    out = (c.getOutput() or "").replace("\r\n", "\n")
    return ok, out, errs


def test_elvis_empty_inferred_and_annotated_valid() -> None:
    code_inferred = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(id: String): Bag? = Bag([It("a", "x")])\n'
        'val bag = getBag("b")\n'
        'val its = bag?.items ?: []\n'
        'for (item in its) {\n'
        '    println(item.pid)\n'
        '}\n'
    )
    c, _ = _new_compiler()
    res = c.checkScript(code_inferred)
    assert res["ok"], res["diagnostics"]
    ok, out, errs = _run_code(code_inferred)
    assert ok, errs
    assert out == "a\n"

    code_annotated = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(id: String): Bag? = Bag([It("a", "x")])\n'
        'val bag = getBag("b")\n'
        'val its: Array<It> = bag?.items ?: []\n'
        'for (item in its) {\n'
        '    println(item.pid)\n'
        '}\n'
    )
    res2 = c.checkScript(code_annotated)
    assert res2["ok"], res2["diagnostics"]
    ok2, out2, errs2 = _run_code(code_annotated)
    assert ok2, errs2
    assert out2 == "a\n"


def test_elvis_empty_forms_and_intrinsics() -> None:
    code = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(ok: Bool): Bag? = if (ok) Bag([It("a", "x")]) else null\n'
        'val bag = getBag(true)\n'
        'val a = bag?.items ?: []\n'
        'a.forEach { println(it.pid) }\n'
        'println(a[0].pid)\n'
        'for (item in getBag(true)?.items ?: []) {\n'
        '    println(item.pid)\n'
        '}\n'
        'val b = bag?.items ?: listOf()\n'
        'val c = bag?.items ?: mutableListOf()\n'
        'val d = bag?.items ?? []\n'
        'val e = getBag(false)?.items ?: listOf()\n'
        'fun countIts(xs: Array<It>): Int = xs.size\n'
        'println("${b[0].pid} ${c[0].pid} ${d[0].pid} ${e.size} ${countIts(bag?.items ?: [])}")\n'
    )
    comp, _ = _new_compiler()
    res = comp.checkScript(code)
    assert res["ok"], res["diagnostics"]
    ok, out, errs = _run_code(code)
    assert ok, errs
    assert out == "a\na\na\na a a 0 1\n"


def test_elvis_empty_typeof() -> None:
    code = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(id: String): Bag? = Bag([It("a", "x")])\n'
        'val bag = getBag("b")\n'
        'val its = bag?.items ?: []\n'
        'its\n'
    )
    c, _ = _new_compiler()
    t_var = c.typeOf(code, 6, 4)
    assert t_var is not None
    assert t_var["name"] == "Array", t_var
    assert t_var["nullable"] is False, t_var
    assert len(t_var["inputs"]) == 1, t_var
    assert t_var["inputs"][0]["name"] == "It", t_var
    assert t_var["inputs"][0]["nullable"] is False, t_var

    t_expr = c.typeOf(code, 5, 26)
    assert t_expr is not None
    assert t_expr["name"] == "Array", t_expr
    assert t_expr["nullable"] is False, t_expr
    assert len(t_expr["inputs"]) == 1, t_expr
    assert t_expr["inputs"][0]["name"] == "It", t_expr
    assert t_expr["inputs"][0]["nullable"] is False, t_expr


def test_elvis_empty_negative_cases() -> None:
    c, _ = _new_compiler()

    bad_elem = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(id: String): Bag? = Bag([It("a", "x")])\n'
        'val bag = getBag("b")\n'
        'val its: Array<It> = bag?.items ?: [1]\n'
    )
    res_elem = c.checkScript(bad_elem)
    assert not res_elem["ok"]
    assert len(res_elem["diagnostics"]) >= 1

    bad_member = (
        'data class It(val pid: String, val name: String)\n'
        'class Bag(val items: Array<It>)\n'
        'fun getBag(id: String): Bag? = Bag([It("a", "x")])\n'
        'val bag = getBag("b")\n'
        'val its = bag?.items ?: []\n'
        'for (item in its) {\n'
        '    println(item.nope)\n'
        '}\n'
    )
    res_member = c.checkScript(bad_member)
    assert not res_member["ok"]
    assert len(res_member["diagnostics"]) >= 1
    d = res_member["diagnostics"][0]
    assert d["line"] == 7, d
    assert d["col"] == 18, d
    assert "'nope'" in d["message"], d
    assert "'It'" in d["message"], d
    assert "'Any'" not in d["message"], d
