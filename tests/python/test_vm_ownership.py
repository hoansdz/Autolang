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


def test_bug1_map_entries_sorted_by() -> None:
    code = (
        "val m = mutableMapOf<Int, Int>()\n"
        "m[4] = 1\n"
        "m[2] = 0\n"
        "val o = m.entries.sortedBy { it.value }\n"
        "println(o[0].key)\n"
        "println(o[0].value)\n"
        "println(o[1].key)\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "2\n0\n4\n"


def test_bug1_map_entries_sorted_by_looped() -> None:
    code = (
        "for (k in 0..1) {\n"
        "    val m = mutableMapOf<Int, Int>()\n"
        "    m[4] = 1\n"
        "    m[2] = 0\n"
        "    val o = m.entries.sortedBy { it.value }\n"
        "    println(o[0].key)\n"
        "    println(o[0].value)\n"
        "    println(o[1].key)\n"
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "2\n0\n4\n2\n0\n4\n"


def test_bug1_map_string_int_sorted_by() -> None:
    code = (
        "val m = mutableMapOf<String, Int>()\n"
        'm["b"] = 2\n'
        'm["a"] = 1\n'
        'm["c"] = 0\n'
        "val o = m.entries.sortedBy { it.value }\n"
        'println("${o[0].key}:${o[0].value}")\n'
        'println("${o[1].key}:${o[1].value}")\n'
        'println("${o[2].key}:${o[2].value}")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "c:0\na:1\nb:2\n"


def test_bug2_grid_indices_clear_add_all_2iter() -> None:
    code = (
        'val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]\n'
        "for (s in 1..2) {\n"
        "    val nextGrid: Array<Array<String>> = []\n"
        "    for (r in grid.indices) {\n"
        "        val nextRow: Array<String> = []\n"
        "        for (c in 0..2) {\n"
        '            nextRow.add("q")\n'
        "        }\n"
        "        nextGrid.add(nextRow)\n"
        "    }\n"
        "    grid.clear()\n"
        "    grid.addAll(nextGrid)\n"
        '    println("grid ${grid.size()} ${grid[0].size()}")\n'
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "grid 2 3\ngrid 2 3\n"


def test_bug2_grid_indices_clear_add_all_3iter() -> None:
    code = (
        'val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]\n'
        "for (s in 1..3) {\n"
        "    val nextGrid: Array<Array<String>> = []\n"
        "    for (r in grid.indices) {\n"
        "        val nextRow: Array<String> = []\n"
        "        for (c in 0..2) {\n"
        '            nextRow.add("q${s}_${r}_${c}")\n'
        "        }\n"
        "        nextGrid.add(nextRow)\n"
        "    }\n"
        "    grid.clear()\n"
        "    grid.addAll(nextGrid)\n"
        '    println("grid ${grid.size()} ${grid[0].size()} ${grid[1].size()} ${grid[0][0]} ${grid[1][2]}")\n'
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == (
        "grid 2 3 3 q1_0_0 q1_1_2\n"
        "grid 2 3 3 q2_0_0 q2_1_2\n"
        "grid 2 3 3 q3_0_0 q3_1_2\n"
    )


def test_bug2_grid_indices_with_inner_func_call() -> None:
    code = (
        "fun nextState(cell: String, r: Int, c: Int, g: Array<Array<String>>): String {\n"
        "    var count = 0\n"
        "    for (dr in -1..1) {\n"
        "        for (dc in -1..1) {\n"
        "            if (dr == 0 && dc == 0) continue\n"
        "            val nr = r + dr\n"
        "            val nc = c + dc\n"
        "            if (nr >= 0 && nr < g.size() && nc >= 0 && nc < g[0].size()) {\n"
        '                if (g[nr][nc] == "#") {\n'
        "                    count++\n"
        "                }\n"
        "            }\n"
        "        }\n"
        "    }\n"
        '    if (cell == "#") {\n'
        '        if (count == 2 || count == 3) return "#"\n'
        '        return "."\n'
        "    }\n"
        '    if (count == 3) return "#"\n'
        '    return "."\n'
        "}\n"
        "\n"
        "val grid: Array<Array<String>> = [\n"
        '    [".", "#", "."],\n'
        '    [".", "#", "."],\n'
        '    [".", "#", "."]\n'
        "]\n"
        "for (s in 1..3) {\n"
        "    val nextGrid: Array<Array<String>> = []\n"
        "    for (r in grid.indices) {\n"
        "        val nextRow: Array<String> = []\n"
        "        for (c in grid[r].indices) {\n"
        "            nextRow.add(nextState(grid[r][c], r, c, grid))\n"
        "        }\n"
        "        nextGrid.add(nextRow)\n"
        "    }\n"
        "    grid.clear()\n"
        "    grid.addAll(nextGrid)\n"
        '    println("${grid.size()}x${grid[0].size()}:${grid[0].joinToString("")}|${grid[1].joinToString("")}|${grid[2].joinToString("")}")\n'
        "}\n"
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "3x3:...|###|...\n3x3:.#.|.#.|.#.\n3x3:...|###|...\n"


def test_array_ownership_other_methods_and_for_iterables() -> None:
    code = (
        "val m = mutableMapOf<String, Int>()\n"
        'm["x"] = 10\n'
        'm["y"] = 20\n'
        "val sd = m.entries.sortedByDescending { it.value }\n"
        'println("${sd[0].key}:${sd[0].value}|${sd[1].key}:${sd[1].value}")\n'
        "\n"
        "val sw = m.entries.sortedWith { a, b -> a.value - b.value }\n"
        'println("${sw[0].key}:${sw[1].key}")\n'
        "\n"
        'val pairs = [Pair("p", 1), Pair("q", 2)]\n'
        "val uz = pairs.unzip()\n"
        'println("${uz.first.joinToString(",")}|${uz.second.joinToString(",")}")\n'
        "\n"
        'val zt = ["a", "b"].zip([1, 2]) { a, b -> "$a$b" }\n'
        'val zwn = ["a", "b", "c"].zipWithNext { a, b -> "$a-$b" }\n'
        'val fmi = ["x", "y"].flatMapIndexed { idx, v -> ["$idx:$v"] }\n'
        'val bs = ["a", "b", "c", "d"].binarySearch("c")\n'
        'println("${zt.joinToString(",")}|${zwn.joinToString(",")}|${fmi.joinToString(",")}|$bs")\n'
        "\n"
        'val words = ["a", "b", "c", "d"]\n'
        'words.removeAll(["b", "d"])\n'
        'val keep = ["a", "c"]\n'
        'words.retainAll(["a"])\n'
        'println("${words.joinToString(",")}|${keep.containsAll(["a"])}")\n'
        "\n"
        'val st = setOf("s1", "s2")\n'
        "var acc = 0\n"
        "for (iter in 1..3) {\n"
        '    val g: Array<Array<String>> = [["u", "v"]]\n'
        "    for (idx in g.indices) { acc += idx + 1 }\n"
        "    for (k in m.keys) { acc += k.length }\n"
        "    for (v in m.values) { acc += v }\n"
        "    for (e in m.entries) { acc += e.value }\n"
        "    for (entry in m) { acc += entry.value }\n"
        '    for (f in words.filter { it == "a" }) { acc += f.length }\n'
        '    for (mp in words.map { it + "!" }) { acc += mp.length }\n'
        "    for (sl in st.toList()) { acc += sl.length }\n"
        "}\n"
        'println("acc=$acc")\n'
    )
    ok, out, errs = run_code_exact(code)
    assert ok, errs
    assert out == "y:20|x:10\nx:y\np,q|1,2\na1,b2|a-b,b-c|0:x,1:y|2\na|1\nacc=300\n"
