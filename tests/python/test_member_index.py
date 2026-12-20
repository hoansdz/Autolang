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


def test_map_entry_value_index() -> None:
    code = (
        "val m = mutableMapOf<Int, Array<String>>()\n"
        'm[1] = ["x", "y"]\n'
        "for (e in m.entries) {\n"
        "    val v = e.value\n"
        "    println(v[0])\n"
        "    println(e.value[1])\n"
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "x\ny\n"


def test_map_entry_key_array_index() -> None:
    code = (
        "val m = mutableMapOf<Array<Int>, String>()\n"
        'm[[10, 20]] = "ok"\n'
        "for (e in m.entries) {\n"
        "    println(e.key[0])\n"
        "    println(e.key[1])\n"
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "10\n20\n"


def test_pair_first_second_index() -> None:
    code = (
        "val p = Pair<Array<Int>, Array<Int>>([10, 20], [30, 40])\n"
        "println(p.first[0])\n"
        "println(p.second[1])\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "10\n40\n"


def test_generic_box_item_index() -> None:
    code = (
        "class Box<T>(val item: T) {}\n"
        'val b = Box<Array<String>>(["hello", "world"])\n'
        "println(b.item[0])\n"
        "println(b.item[1])\n"
        "val b2 = Box([100, 200])\n"
        "println(b2.item[1])\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "hello\nworld\n200\n"


def test_chained_member_index() -> None:
    code = (
        "class C(val c: Array<Int>) {}\n"
        "class B(val b: C) {}\n"
        "val a = B(C([7, 8, 9]))\n"
        "println(a.b.c[0])\n"
        "println(a.b.c[2])\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "7\n9\n"


def test_member_index_assignment() -> None:
    code = (
        "val m = mutableMapOf<Int, Array<String>>()\n"
        'm[1] = ["x", "y"]\n'
        "for (e in m.entries) {\n"
        '    e.value[1] = "z"\n'
        "    println(e.value[0])\n"
        "    println(e.value[1])\n"
        "}\n"
        "val arr = m[1]\n"
        "if (arr != null) {\n"
        "    println(arr[1])\n"
        "}\n"
        "class Box<T>(val item: T) {}\n"
        "val box = Box<Array<Int>>([10, 20])\n"
        "box.item[0] += 5\n"
        "println(box.item[0])\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "x\nz\nz\n15\n"


def test_member_index_method_call() -> None:
    code = (
        "val m = mutableMapOf<Int, Array<String>>()\n"
        'm[1] = ["hello", "world!"]\n'
        "for (e in m.entries) {\n"
        "    println(e.value[0].length())\n"
        "    println(e.value[1].length())\n"
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "5\n6\n"


def test_map_entries_chained_index() -> None:
    code = (
        "val m = mutableMapOf<Int, Array<String>>()\n"
        'm[1] = ["x", "y"]\n'
        "println(m.entries[0].value[1])\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "y\n"


def test_member_index_nested_and_this() -> None:
    code = (
        "class MatrixBox(val grid: Array<Array<Int>>, val arr: Array<String>) {\n"
        "    fun secondArr(): String {\n"
        "        return this.arr[1]\n"
        "    }\n"
        "}\n"
        'val b = MatrixBox([[1, 2], [3, 4]], ["p", "q"])\n'
        "println(b.grid[0][1])\n"
        "b.grid[0][1] = 99\n"
        "println(b.grid[0][1])\n"
        "println(b.secondArr())\n"
        "val m = mutableMapOf<Int, Array<String>>()\n"
        'm[1] = ["a", "b"]\n'
        "for (e in m.entries) {\n"
        '    println("${e.value[0]}:${e.value[1]}")\n'
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "2\n99\nq\na:b\n"


def test_nullable_member_index_rejected_without_null_check() -> None:
    code = (
        "class Holder(val arr: Array<String>?) {}\n"
        'val h = Holder(["a", "b"])\n'
        "println(h.arr[0])\n"
    )
    ok, _out, errs = run_code_exact(code)
    assert not ok
    assert any("nullable" in e.lower() for e in errs), errs
