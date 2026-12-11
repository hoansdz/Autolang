import pytest

import autolang


def run_code(code: str) -> tuple[bool, str, list[str]]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip().replace("\r\n", "\n")
    return ok, out, errs


def test_p18_indices_case1_int_then_string_for_loop() -> None:
    code = (
        'val a = [1, 2]\n'
        'val d = ["R", "U"]\n'
        'for (k in a.indices()) {\n'
        '    println(k)\n'
        '}\n'
        'for (i in d.indices()) {\n'
        '    println(i)\n'
        '}\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "0\n1\n0\n1"


def test_p18_indices_case2_string_then_int_inference_and_typeof() -> None:
    code = (
        'val a = [1, 2]\n'
        'val d = ["R", "U"]\n'
        'val x = d.indices()\n'
        'val y = a.indices()\n'
        'println(x.size() + y.size())\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "4"

    # Kiểm tra typeOf của biến y tại dòng 4, cột 5 phải là Array<Int>
    c = autolang.ACompiler()
    chk = c.checkScript(code)
    assert chk["ok"] is True, chk["diagnostics"]
    t_y = c.typeOf(code, 4, 5)
    assert t_y is not None, "typeOf(y) must not be None"
    assert t_y["name"] == "Array", f"Expected Array, got {t_y}"
    assert t_y["nullable"] is False
    assert len(t_y["inputs"]) == 1
    assert t_y["inputs"][0]["name"] == "Int", f"Expected Array<Int>, got {t_y}"
    assert t_y["inputs"][0]["nullable"] is False

    t_x = c.typeOf(code, 3, 5)
    assert t_x is not None and t_x["name"] == "Array"
    assert len(t_x["inputs"]) == 1 and t_x["inputs"][0]["name"] == "Int"


def test_p18_indices_reverse_order_string_then_int_loop() -> None:
    code = (
        'val d = ["R", "U"]\n'
        'val a = [1, 2]\n'
        'for (i in d.indices()) {\n'
        '    println(i)\n'
        '}\n'
        'for (k in a.indices()) {\n'
        '    println(k)\n'
        '}\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "0\n1\n0\n1"


def test_p18_indices_nested_loops() -> None:
    code = (
        'val a = [1, 2]\n'
        'val d = ["R", "U"]\n'
        'for (k in a.indices()) {\n'
        '    for (i in d.indices()) {\n'
        '        println("$k:$i")\n'
        '    }\n'
        '}\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "0:0\n0:1\n1:0\n1:1"


def test_p18_indices_inside_function_param_array_int() -> None:
    code = (
        'fun sumIndices(arr: Array<Int>): Int {\n'
        '    var total = 0\n'
        '    for (k in arr.indices()) {\n'
        '        total += k\n'
        '    }\n'
        '    val idx = arr.indices()\n'
        '    return total + idx.size()\n'
        '}\n'
        'val a = [10, 20, 30]\n'
        'val d = ["R", "U"]\n'
        'val s1 = sumIndices(a)\n'
        'var s2 = 0\n'
        'for (i in d.indices()) {\n'
        '    s2 += i\n'
        '}\n'
        'val di = d.indices()\n'
        'println(s1 + s2 + di.size())\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "9"


def test_p18_indices_int_string_float_same_script() -> None:
    code = (
        'val a = [1, 2]\n'
        'val d = ["R", "U"]\n'
        'val f = [1.5, 2.5, 3.5]\n'
        'val ia = a.indices()\n'
        'val id = d.indices()\n'
        'val ifl = f.indices()\n'
        'var sum = 0\n'
        'for (i in a.indices()) { sum += i }\n'
        'for (i in d.indices()) { sum += i }\n'
        'for (i in f.indices()) { sum += i }\n'
        'println("${ia.size()} ${id.size()} ${ifl.size()} $sum")\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "2 2 3 5"


def test_p18_pair_and_triple_tolist_across_specializations() -> None:
    code = (
        'val p1 = Pair<Int, Int>(1, 2)\n'
        'val p2 = Pair<String, String>("a", "b")\n'
        'val pl1 = p1.toList()\n'
        'val pl2 = p2.toList()\n'
        'val t1 = Triple<Int, Int, Int>(1, 2, 3)\n'
        'val t2 = Triple<String, String, String>("a", "b", "c")\n'
        'val tl1 = t1.toList()\n'
        'val tl2 = t2.toList()\n'
        'println("${pl1.size()} ${pl2.size()} ${tl1.size()} ${tl2.size()}")\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "2 2 3 3"


def test_p18_user_generic_class_concrete_returns() -> None:
    code = (
        'class Box<T>(val v: T) {\n'
        '    fun nums(): Array<Int> = [1, 2]\n'
        '    fun emptyNums(): Array<Int> {\n'
        '        return []\n'
        '    }\n'
        '    fun info(): Map<String, Int> = mapOf("a" to 1)\n'
        '}\n'
        'val b1 = Box<Int>(1)\n'
        'val b2 = Box<String>("a")\n'
        'val bn1 = b1.nums()\n'
        'val bn2 = b2.nums()\n'
        'val be1 = b1.emptyNums()\n'
        'val be2 = b2.emptyNums()\n'
        'val bm1 = b1.info()\n'
        'val bm2 = b2.info()\n'
        'println("${bn1.size()} ${bn2.size()} ${be1.size()} ${be2.size()} ${bm1.size()} ${bm2.size()}")\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "2 2 0 0 1 1"

    c = autolang.ACompiler()
    t_bn2 = c.typeOf(code, 11, 7)
    assert t_bn2 is not None and t_bn2["name"] == "Array"
    assert len(t_bn2["inputs"]) == 1 and t_bn2["inputs"][0]["name"] == "Int"
    t_call = c.typeOf(code, 11, 19)
    assert t_call is not None and t_call["name"] == "Array"
    assert len(t_call["inputs"]) == 1 and t_call["inputs"][0]["name"] == "Int"


def test_p18_stdlib_array_map_set_generic_returns() -> None:
    code = (
        'val m1 = mapOf("a" to 1, "b" to 2)\n'
        'val m2 = mapOf(1 to "x", 2 to "y")\n'
        'val mk = m1.keys().size() + m2.keys().size()\n'
        'val mv = m1.values().size() + m2.values().size()\n'
        'val me = m1.entries().size() + m2.entries().size()\n'
        'val ml = m1.toList().size() + m2.toList().size()\n'
        'val s1 = setOf(3, 1, 2)\n'
        'val s2 = setOf("b", "a")\n'
        'val sa = s1.toArray().size() + s2.toArray().size()\n'
        'val sl = s1.toList().size() + s2.toList().size()\n'
        'val ss = s1.sorted().size() + s2.sorted().size()\n'
        'val arr1 = [10, 20, 30]\n'
        'val arr2 = ["x", "y", "z"]\n'
        'val aset = arr1.toSet().size() + arr2.toSet().size()\n'
        'val achk = arr1.chunked(2).size() + arr2.chunked(2).size()\n'
        'val awi = arr1.withIndex().size() + arr2.withIndex().size()\n'
        'val azwn = arr1.zipWithNext().size() + arr2.zipWithNext().size()\n'
        'val apart = arr1.partition { it > 15 }.first.size() + arr2.partition { it == "x" }.first.size()\n'
        'val aslc = arr1.slice(arr1.indices()).size() + arr2.slice(arr2.indices()).size()\n'
        'println("$mk $mv $me $ml $sa $sl $ss $aset $achk $awi $azwn $apart $aslc")\n'
    )
    ok, out, errs = run_code(code)
    assert ok, errs
    assert out == "4 4 4 4 5 5 5 6 4 6 4 3 6"


def test_p18_get_type_id_array_int_preserved() -> None:
    c = autolang.ACompiler()
    c.compileAndRun(path="script.al", data='val a = [1, 2]\nval x = a.indices()\n')
    tid = c.getTypeId("Array<Int>")
    assert tid != 0xFFFFFFFF
