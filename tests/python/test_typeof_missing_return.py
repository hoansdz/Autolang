import autolang


def test_typeof_missing_return_local_and_elvis() -> None:
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    code = (
        "data class It(val pid: String)\n"
        "class Bag(val items: Array<It>)\n"
        "fun test(bag: Bag?): Int {\n"
        "\n"
        "val _adaai_p13_v = bag?.items ?: []\n"
        "\n"
        "}\n"
    )

    t_var = c.typeOf(code, 5, 17)
    assert t_var is not None, "typeOf(5, 17) must not return None when only return is missing"
    assert t_var["name"] == "Array", t_var
    assert t_var["nullable"] is False, t_var
    assert len(t_var["inputs"]) == 1, t_var
    assert t_var["inputs"][0]["name"] == "It", t_var
    assert t_var["inputs"][0]["nullable"] is False, t_var

    t_elvis = c.typeOf(code, 5, 37)
    assert t_elvis is not None, t_elvis
    assert t_elvis["name"] == "Array", t_elvis
    assert t_elvis["inputs"][0]["name"] == "It", t_elvis

    scope = c.scopeAt(code, 6, 1)
    by_name = {v["name"]: v for v in scope}
    assert "bag" in by_name and by_name["bag"]["type"]["name"] == "Bag" and by_name["bag"]["type"]["nullable"] is True
    assert "_adaai_p13_v" in by_name and by_name["_adaai_p13_v"]["type"]["name"] == "Array"

    syms = c.getScriptSymbols(code)
    assert syms is not None
    assert any(cls["name"] == "It" for cls in syms["classes"])
    assert any(cls["name"] == "Bag" for cls in syms["classes"])
    assert any(fn["name"] == "test" for fn in syms["functions"])

    chk = c.checkScript(code)
    assert not chk["ok"]
    assert len(chk["diagnostics"]) == 1, chk["diagnostics"]
    d = chk["diagnostics"][0]
    assert d["line"] == 3, d
    assert d["col"] == 1, d
    assert d["code"] == "SYNTAX", d
    assert d["message"] == "Function test is missing a return statement", d


def test_typeof_missing_return_loop_and_smart_cast() -> None:
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    loop_code = (
        "data class It(val pid: String)\n"
        "fun test(its: Array<It>): Int {\n"
        "    for (item in its) {\n"
        "        val e = item\n"
        "    }\n"
        "}\n"
    )
    t_decl = c.typeOf(loop_code, 3, 14)
    t_use = c.typeOf(loop_code, 4, 21)
    assert t_decl is not None and t_decl["name"] == "It" and t_decl["nullable"] is False, t_decl
    assert t_use is not None and t_use["name"] == "It" and t_use["nullable"] is False, t_use

    smart_code = (
        "data class It(val pid: String)\n"
        "class Bag(val items: Array<It>)\n"
        "fun test(bag: Bag?): Int {\n"
        "    if (bag != null) {\n"
        "        val items = bag.items\n"
        "    }\n"
        "}\n"
    )
    t_items = c.typeOf(smart_code, 5, 18)
    t_bag = c.typeOf(smart_code, 5, 24)
    assert t_items is not None and t_items["name"] == "Array" and t_items["inputs"][0]["name"] == "It", t_items
    assert t_bag is not None and t_bag["name"] == "Bag" and t_bag["nullable"] is False, t_bag


def test_checkscript_reports_missing_return_and_body_errors() -> None:
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)

    elvis_missing = (
        "data class It(val pid: String)\n"
        "class Bag(val items: Array<It>)\n"
        "fun get(bag: Bag?): Array<It> {\n"
        "    val x: Array<It> = bag?.items ?: 5\n"
        "}\n"
    )
    elvis_unit = (
        "data class It(val pid: String)\n"
        "class Bag(val items: Array<It>)\n"
        "fun get(bag: Bag?) {\n"
        "    val x: Array<It> = bag?.items ?: 5\n"
        "}\n"
    )
    res_m = c.checkScript(elvis_missing)
    res_u = c.checkScript(elvis_unit)
    assert not res_m["ok"] and not res_u["ok"]
    assert len(res_u["diagnostics"]) == 1, res_u["diagnostics"]
    assert len(res_m["diagnostics"]) == 2, res_m["diagnostics"]
    assert res_m["diagnostics"][0]["line"] == 3
    assert res_m["diagnostics"][0]["code"] == "SYNTAX"
    assert res_m["diagnostics"][0]["message"] == "Function get is missing a return statement"
    assert res_m["diagnostics"][1] == res_u["diagnostics"][0]

    assign_missing = (
        "fun get(): Int {\n"
        "    val y: Int = \"a\"\n"
        "}\n"
    )
    assign_unit = (
        "fun get() {\n"
        "    val y: Int = \"a\"\n"
        "}\n"
    )
    res_am = c.checkScript(assign_missing)
    res_au = c.checkScript(assign_unit)
    assert not res_am["ok"] and not res_au["ok"]
    assert len(res_au["diagnostics"]) == 1, res_au["diagnostics"]
    assert len(res_am["diagnostics"]) == 2, res_am["diagnostics"]
    assert res_am["diagnostics"][0]["line"] == 1
    assert res_am["diagnostics"][0]["code"] == "SYNTAX"
    assert res_am["diagnostics"][0]["message"] == "Function get is missing a return statement"
    assert res_am["diagnostics"][1] == res_au["diagnostics"][0]
    assert c.getScriptSymbols(assign_missing) is None
