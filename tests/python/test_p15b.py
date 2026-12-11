import pytest

import autolang


def test_regression_return_listof_void_implicit():
    code = "fun f() {\n    return listOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_return_listof_unit():
    code = "fun f(): Unit {\n    return listOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_return_setof_void_implicit():
    code = "fun f() {\n    return setOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_return_arrayof_void_implicit():
    code = "fun f() {\n    return arrayOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_return_listof_int():
    code = "fun f(): Int {\n    return listOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_expression_body_listof_string():
    code = "fun f(): String = listOf(1)\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_regression_if_target_int():
    code = "fun main() {\n    val x: Int = if (true) listOf(1) else 1\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_when_target_int():
    code = "fun main() {\n    val x: Int = when (1) {\n        1 -> listOf(1)\n        else -> 2\n    }\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_lambda_return_int():
    code = "fun main() {\n    val f: () -> Int = { listOf(1) }\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_expression_if_return_int():
    code = "fun f(): Int = if (true) listOf(1) else 2\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_return_mapof_int():
    code = "fun f(): Int {\n    return mapOf(1 to 2)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_return_mutablelistof_int():
    code = "fun f(): Int {\n    return mutableListOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_return_mutablesetof_int():
    code = "fun f(): Int {\n    return mutableSetOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_return_mutablemapof_int():
    code = "fun f(): Int {\n    return mutableMapOf(1 to 2)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_return_script_func_unit():
    code = "fun g(x: Int): Int = x\nfun f() {\n    return listOf(g(1))\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_reassign_var_int():
    code = "fun main() {\n    var x = 1\n    x = listOf(1)\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_call_parameter_int():
    code = "fun k(x: Int) {}\nfun main() {\n    k(listOf(1))\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_variant_nested_list_string_mismatch():
    code = "fun main() {\n    val xs: List<String> = listOf(listOf(1))\n}\n"
    res = autolang.checkScript(code)
    assert not res["ok"], f"Expected compile error but passed: {res}"


def test_preserved_val_any_listof():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = listOf(g(1))\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_println_listof():
    code = "fun g(x: Int): Int = x\nfun main() {\n    println(listOf(g(1)))\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_pair_listof():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val p = Pair(listOf(g(1)), 2)\n    println(p.first)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_val_any_if_branch():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = if (true) listOf(g(1)) else 1\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_val_any_when_branch():
    code = "fun g(x: Int): Int = x\nfun main() {\n    val a: Any = when (g(1)) {\n        1 -> listOf(g(1))\n        else -> 2\n    }\n    println(a)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_val_list_int_if_branch():
    code = "fun main() {\n    val a: List<Int> = if (true) listOf(1) else listOf(2)\n    println(a.size)\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"


def test_preserved_val_lambda_any():
    code = "fun main() {\n    val f: () -> Any = { listOf(1) }\n    println(f())\n}\n"
    res = autolang.checkScript(code)
    assert res["ok"], f"Expected compile success: {res['diagnostics']}"
