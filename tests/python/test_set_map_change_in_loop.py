"""A Set or a Map may be changed while it is being iterated.

The loop visits the elements that were there when it started: elements added
meanwhile are not visited, elements removed meanwhile are skipped, and the
value of a map entry is the one it has when the loop reaches it.
"""
import pytest

import autolang


def run(source: str, memory: int | None = None) -> str:
    compiler = autolang.ACompiler()
    if memory is not None:
        compiler.setMaxManagedMemory(memory)
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.setLimitOpcodeCount(20_000_000)
    compiler.compileAndRun(path="t.al", data=source)
    return compiler.getOutput()


# name -> (statements, printed lines)
SMALL = "val s = setOf(1)\n"
MAP = 'val m = mapOf("a" to 1)\n'
CASES: dict[str, tuple[str, str]] = {
    "set_clear": (SMALL + "for (x in s) {\n s.clear()\n println(x)\n}\nprintln(s.size())", "1\n0\n"),
    "set_remove_self": (
        "val s = setOf(1, 2, 3, 4)\nvar n = 0\nfor (x in s) {\n s.remove(x)\n n += x\n}\nprintln(n)\nprintln(s.size())",
        "10\n0\n"),
    "set_add_many": (
        SMALL + "var n = 0\nfor (x in s) {\n for (i in 2..200) {\n  s.add(i)\n }\n n += 1\n}\nprintln(n)\nprintln(s.size())",
        "1\n200\n"),
    "set_remove_then_add_again": (
        SMALL + "for (x in s) {\n s.remove(x)\n s.add(x)\n println(x)\n}\nprintln(s.size())", "1\n1\n"),
    "set_removed_is_skipped": (
        "val s = setOf(1, 2)\nvar n = 0\nfor (x in s) {\n s.remove(3 - x)\n n += 1\n}\nprintln(n)\nprintln(s.size())",
        "1\n1\n"),
    "set_strings_clear": (
        'val s = setOf("p" + 1)\nfor (x in s) {\n s.clear()\n println(x)\n}', "p1\n"),
    "set_objects_clear": (
        "val s = setOf(P(7))\nfor (x in s) {\n s.clear()\n println(x.n)\n}", "7\n"),
    "set_nested_same": (
        "val s = setOf(1, 2)\nvar n = 0\nfor (x in s) {\n for (y in s) {\n  n += 1\n  s.clear()\n }\n}\nprintln(n)", "1\n"),
    "map_key_clear": (MAP + "for (k in m) {\n m.clear()\n println(k)\n}\nprintln(m.size())", "a\n0\n"),
    "map_entry_clear": (
        MAP + "for (k, v in m) {\n m.clear()\n println(k)\n println(v)\n}", "a\n1\n"),
    "map_add_many": (
        "val m = mapOf(0 to 0)\nvar n = 0\nfor (k, v in m) {\n for (i in 1..200) {\n  m[i] = i\n }\n n += 1\n}\nprintln(n)\nprintln(m.size())",
        "1\n201\n"),
    "map_value_is_current": (
        "val m = mapOf(1 to 10, 2 to 10)\nvar n = 0\nfor (k, v in m) {\n n += v\n m[1] = 5\n m[2] = 5\n}\nprintln(n)", "15\n"),
    "map_object_keys": (
        "val m = mapOf(P(1) to P(2))\nfor (k, v in m) {\n m.clear()\n println(k.n + v.n)\n}", "3\n"),
    "break_and_continue": (
        "val s = setOf(1, 2, 3)\nvar n = 0\nfor (x in s) {\n if (x == 2) {\n  continue\n }\n s.remove(x)\n n += 1\n}\n"
        "for (x in s) {\n s.clear()\n break\n}\nprintln(n)\nprintln(s.size())", "2\n0\n"),
    "throw_out": (
        SMALL + 'try {\n for (x in s) {\n  s.clear()\n  throw Exception("e${x}")\n }\n} catch (e: Exception) {\n println(e.message)\n}\nprintln(s.size())',
        "e1\n0\n"),
    "variable_reassigned": (
        "var s = setOf(1, 2)\nvar n = 0\nfor (x in s) {\n s = setOf(9)\n n += x\n}\nprintln(n)\nprintln(s.size())", "3\n1\n"),
    "for_each_set": (SMALL + "s.forEach({ |x| s.clear() })\nprintln(s.size())", "0\n"),
    "for_each_map": (MAP + "m.forEach({ |k, v| m.clear() })\nprintln(m.size())", "0\n"),
    "filter_set": (
        SMALL + "val r = s.filter({ |x|\n s.clear()\n true\n})\nprintln(r.size())\nprintln(s.size())", "1\n0\n"),
    "filter_map": (
        MAP + "val r = m.filter({ |k, v|\n m.clear()\n true\n})\nprintln(r.size())\nprintln(m.size())", "1\n0\n"),
    "add_all_self": ("val s = setOf(1, 2)\ns.addAll(s)\nprintln(s.size())", "2\n"),
    "put_all_self": (MAP + "m.putAll(m)\nprintln(m.size())", "1\n"),
}
HEAD = "class P(val n: Int) {\n}\n"


@pytest.mark.parametrize("name", CASES)
@pytest.mark.parametrize("place", ["function", "file", "closure"])
def test_change_in_loop(name: str, place: str) -> None:
    body, expected = CASES[name]
    if place == "closure" and name in ("set_add_many", "set_nested_same", "map_add_many", "break_and_continue"):
        # two loops in one lambda are rejected; unrelated to changing the collection
        body = f"fun f() {{\n{body}\n}}\nval g = {{ f() }}\ng()"
    elif place == "closure":
        body = f"val g = {{\n{body}\n 0\n}}\ng()"
    elif place == "function":
        body = f"fun f() {{\n{body}\n}}\nf()"
    assert run(HEAD + body) == expected


# Every statement makes temporary objects; nothing may stay behind.
REPEATED: dict[str, str] = {
    "map_literal_object_value": 'val m = mapOf("k${i}" to P(i))',
    "map_literal_object_key": "val m = mapOf(P(i) to i)",
    "map_literal_int": "val m = mapOf(i to i)",
    "map_literal_same_key": 'val m = mapOf("k" to P(i), "k" to P(1))',
    "set_literal_object": "val m = setOf(P(i))",
    "set_literal_same_element": 'val m = setOf("k${i}", "k${i}")',
    "get_or_put_missing": 'val m = mapOf<String, P>()\n m.getOrPut("a${i}", { P(i) })',
    "get_or_else_missing": 'val m = mapOf<String, P>()\n m.getOrElse("a${i}", { P(i) })',
    "for_each_set_result": "val m = setOf(1, 2)\n m.forEach({ |x| P(x) })",
    "for_each_map_result": 'val m = mapOf("a" to P(1))\n m.forEach({ |k, v| P(i) })',
    "loop_set": "for (x in setOf(P(i))) {\n  x.n\n }",
    "loop_map": 'for (k, v in mapOf("k${i}" to P(i))) {\n  v.n\n }',
    "loop_clear": "val m = mapOf(P(i) to P(i))\n for (k, v in m) {\n  m.clear()\n }",
    "loop_break": "val m = setOf(P(i), P(1))\n for (x in m) {\n  break\n }",
    "loop_throw": 'val m = setOf(P(i))\n try {\n  for (x in m) {\n   throw Exception("e")\n  }\n } catch (e: Exception) {\n }',
    "filter_clear": "val m = setOf(P(i))\n m.filter({ |x|\n  m.clear()\n  true\n })",
}


@pytest.mark.parametrize("name", REPEATED)
def test_no_memory_left_behind(name: str) -> None:
    source = (HEAD + f"fun step(i: Int) {{\n {REPEATED[name]}\n}}\n"
              "fun work() {\n for (i in 1000..<41000) {\n  step(i)\n }\n println(\"end\")\n}\nwork()")
    assert run(source, 1 << 20) == "end\n"


@pytest.mark.parametrize("name,statements,expected", [
    ("put", 'val m = mapOf<String, P>()\n val a = m.getOrPut("a", { P(5) })\n val b = m.getOrPut("a", { P(6) })\n println(a.n + b.n)\n m.clear()\n println(a.n)', "10\n5\n"),
    ("else", 'val m = mapOf<String, P>()\n val a = m.getOrElse("a", { P(5) })\n println(a.n)\n println(m.size())', "5\n0\n"),
    ("literal", 'val p = P(3)\n val m = mapOf("a" to p, "b" to p)\n m.clear()\n println(p.n)\n val s = setOf(p)\n s.clear()\n println(p.n)', "3\n3\n"),
])
def test_values_stay_alive(name: str, statements: str, expected: str) -> None:
    assert run(HEAD + f"fun f() {{\n {statements}\n}}\nf()") == expected
