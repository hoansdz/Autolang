import autolang


def run_code_exact(code: str) -> tuple[bool, str, list[str]]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}')
    errs: list[str] = []
    c.setOnError(lambda msg: errs.append(str(msg)))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and ran and not c.hasException()
    out = (c.getOutput() or "").replace("\r\n", "\n")
    return ok, out, errs


def test_repro_cells_inc_dec() -> None:
    code = (
        "var cells: Array<Int> = [1, 2, 3]\n"
        "cells[1]++\n"
        "println(cells)\n"
        "cells[1] += 1\n"
        "println(cells)\n"
        "var i = 0\n"
        "cells[i]--\n"
        "println(cells)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "[1, 3, 3]\n[1, 4, 3]\n[0, 4, 3]\n"


def test_statement_prefix_and_postfix_consecutive_lines() -> None:
    code = (
        "var a: Array<Int> = [10, 20, 30]\n"
        "var i = 1\n"
        "a[i]++\n"
        "println(a)\n"
        "a[i]--\n"
        "println(a)\n"
        "++a[i]\n"
        "println(a)\n"
        "--a[i]\n"
        "println(a)\n"
        "++a[0]\n"
        "--a[2]\n"
        "println(a)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "[10, 21, 30]\n[10, 20, 30]\n[10, 21, 30]\n[10, 20, 30]\n[11, 20, 29]\n"


def test_expression_values_old_and_new() -> None:
    code = (
        "var a: Array<Int> = [10, 20, 30]\n"
        "val x = a[0]++\n"
        "val y = ++a[0]\n"
        "val u = a[1]--\n"
        "val v = --a[1]\n"
        'println("$x $y $u $v")\n'
        "println(a)\n"
        "val z = a[0]++ + ++a[0]\n"
        "println(z)\n"
        "println(a[0]++)\n"
        "println(++a[0])\n"
        "println(a)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "10 12 20 18\n[12, 18, 30]\n26\n14\n16\n[16, 18, 30]\n"


def test_member_and_class_method_index_incdec() -> None:
    code = (
        "class Box(var arr: Array<Int>, var cells: Array<Int>) {\n"
        "    fun step(): Unit {\n"
        "        cells[1]++\n"
        "        this.arr[1]++\n"
        "        ++cells[0]\n"
        "        --this.arr[2]\n"
        '        println("${cells[0]} ${cells[1]} ${this.arr[1]} ${this.arr[2]}")\n'
        "    }\n"
        "}\n"
        "val obj = Box([5, 10, 15], [1, 2, 3])\n"
        "obj.arr[1]++\n"
        "++obj.arr[1]\n"
        "println(obj.arr)\n"
        "obj.step()\n"
        "println(obj.arr)\n"
        "println(obj.cells)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "[5, 12, 15]\n2 3 13 14\n[5, 13, 14]\n[2, 3, 3]\n"


def test_nested_2d_grid_incdec() -> None:
    code = (
        "var grid: Array<Array<Int>> = [[1, 2], [3, 4]]\n"
        "grid[0][1]++\n"
        "println(grid[0][1])\n"
        "val prev = grid[0][1]++\n"
        "val next = ++grid[0][1]\n"
        "grid[1][0]--\n"
        "--grid[1][0]\n"
        'println("$prev $next ${grid[0]} ${grid[1]}")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "3\n3 5 [1, 5] [1, 4]\n"


def test_side_effect_single_evaluation() -> None:
    code = (
        "var arrHits = 0\n"
        "var idxHits = 0\n"
        "val data: Array<Int> = [100, 200, 300]\n"
        "fun getArr(): Array<Int> {\n"
        "    arrHits++\n"
        "    return data\n"
        "}\n"
        "fun getIdx(): Int {\n"
        "    idxHits++\n"
        "    return 1\n"
        "}\n"
        "getArr()[getIdx()]++\n"
        "val oldV = getArr()[getIdx()]++\n"
        "val newV = ++getArr()[getIdx()]\n"
        "var k = 0\n"
        "data[k++]++\n"
        'println("$arrHits $idxHits $oldV $newV $k $data")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "3 3 201 203 1 [101, 203, 300]\n"


def test_loop_1000_rounds_sum() -> None:
    code = (
        "var a: Array<Int> = [0, 0, 0, 0]\n"
        "for (r in 0..<1000) {\n"
        "    a[r % 4]++\n"
        "}\n"
        "var sum = 0\n"
        "for (v in a) {\n"
        "    sum += v\n"
        "}\n"
        'println("$sum $a")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "1000 [250, 250, 250, 250]\n"


def test_float_array_incdec() -> None:
    code = (
        "var f: Array<Float> = [1.5, 2.5]\n"
        "f[0]++\n"
        "++f[0]\n"
        "f[1]--\n"
        "--f[1]\n"
        "println(f)\n"
        "val oldF = f[0]++\n"
        "val newF = ++f[0]\n"
        "println(oldF)\n"
        "println(newF)\n"
        "println(f)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "[3.5, 0.5]\n3.500000\n5.500000\n[5.5, 0.5]\n"


def test_mutable_map_nullable_rejected_and_non_null_works() -> None:
    rejected = (
        'val m = mutableMapOf<String, Int>()\n'
        'm["k"] = 10\n'
        'm["k"]++\n'
    )
    ok_rej, _out_rej, errs_rej = run_code_exact(rejected)
    assert not ok_rej
    assert any("nullable" in e.lower() for e in errs_rej), errs_rej

    valid = (
        'val m = mutableMapOf<String, Int>()\n'
        'm["k"] = 10\n'
        'val snap = m["k"]!\n'
        'm["k"]!++\n'
        'println("${snap} ${m["k"]!}")\n'
        'val oldV = m["k"]!++\n'
        'val newV = ++m["k"]!\n'
        'm["k"]!--\n'
        '--m["k"]!\n'
        'println("$oldV $newV ${m["k"]!}")\n'
    )
    ok, out, errs = run_code_exact(valid)
    assert ok, errs
    assert out == "10 11\n11 13 11\n"


def test_plain_vars_and_fields_still_work() -> None:
    code = (
        "var g = 5\n"
        "class Counter(var count: Int) {\n"
        "    fun bump(): Unit {\n"
        "        this.count++\n"
        "        ++this.count\n"
        "        println(this.count)\n"
        "    }\n"
        "}\n"
        "var x = 1\n"
        "x++\n"
        "++x\n"
        "x--\n"
        'println("$g $x")\n'
        "g++\n"
        "--g\n"
        "val c = Counter(10)\n"
        "c.count++\n"
        "c.bump()\n"
        "val oldC = c.count--\n"
        "val newC = --c.count\n"
        'println("$g $oldC $newC ${c.count}")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "5 2\n13\n5 13 11 11\n"


def test_closure_capture_indexed_incdec() -> None:
    code = (
        "var a: Array<Int> = [1, 2, 3]\n"
        "val fn = {\n"
        "    a[0]++\n"
        "    ++a[1]\n"
        "    a[2]--\n"
        "}\n"
        "fn()\n"
        "fn()\n"
        "println(a)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "[3, 4, 1]\n"


def test_non_writable_index_rejected() -> None:
    code = (
        'val s = "abc"\n'
        "s[0]++\n"
    )
    ok, _out, errs = run_code_exact(code)
    assert not ok
    assert len(errs) > 0
