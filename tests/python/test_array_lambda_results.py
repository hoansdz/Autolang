"""What a lambda returns to an Array function is freed once, and only once."""
import pytest

import autolang

HEAD = "class P(val n: Int) {\n}\n"


def run(source: str, memory: int | None = None) -> str:
    compiler = autolang.ACompiler()
    if memory is not None:
        compiler.setMaxManagedMemory(memory)
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.setLimitOpcodeCount(20_000_000)
    compiler.compileAndRun(path="t.al", data=source)
    return compiler.getOutput()


# name -> (expression on `a`, printed line); `a` is ["bb", "a", "ccc"]
VALUES: dict[str, tuple[str, str]] = {
    "max_of_int": ("a.maxOf({ |x| x.length() })", "3"),
    "min_of_int": ("a.minOf({ |x| x.length() })", "1"),
    "max_of_string": ('a.maxOf({ |x| "k" + x })', "kccc"),
    "min_of_string": ('a.minOf({ |x| "k" + x })', "ka"),
    "max_of_bool": ("a.maxOf({ |x| x.length() > 2 })", "true"),
    "min_of_bool": ("a.minOf({ |x| x.length() > 2 })", "false"),
    "max_of_or_null_string": ('a.maxOfOrNull({ |x| "k" + x })', "kccc"),
    "min_of_or_null_string": ('a.minOfOrNull({ |x| "k" + x })', "ka"),
    "max_by": ('a.maxBy({ |x| "k" + x })', "ccc"),
    "min_by": ("a.minBy({ |x| x.length() })", "a"),
    "find": ('a.find({ |x| x == "a" })', "a"),
    "find_last": ("a.findLast({ |x| x.length() < 3 })", "a"),
    "first_or_null_missing": ('a.firstOrNull({ |x| x == "z" })', "null"),
    "sorted_by": ('a.sortedBy({ |x| "k" + x })', "[a, bb, ccc]"),
    "sorted_by_descending": ("a.sortedByDescending({ |x| x.length() })", "[ccc, bb, a]"),
    "get_or_else": ('a.getOrElse(9, { |i| "none${i}" })', "none9"),
    "filter": ("a.filter({ |x| x.length() > 1 })", "[bb, ccc]"),
    "if_empty": ('a.filter({ |x| false }).ifEmpty({ arrayOf("e") })', "[e]"),
}


@pytest.mark.parametrize("name", VALUES)
def test_value(name: str) -> None:
    expression, expected = VALUES[name]
    source = (f'fun f() {{\n val a = ["bb", "a", "ccc"]\n val r = {expression}\n'
              # allocations in between would overwrite a value freed too early
              ' val other = mapOf("t" to 30, "u" to 31)\n val s = "x" + 1\n'
              f" println(r)\n println(a)\n println(other[\"t\"])\n}}\nf()")
    assert run(source) == f"{expected}\n[bb, a, ccc]\n30\n"


REPEATED: dict[str, str] = {
    "for_each": "a.forEach({ |x| P(i) })",
    "for_each_indexed": "a.forEachIndexed({ |k, x| P(i) })",
    "on_each": "a.onEach({ |x| P(i) })",
    "on_each_indexed": "a.onEachIndexed({ |k, x| P(i) })",
    "max_of": 'a.maxOf({ |x| "k${i}" })',
    "min_of": 'a.minOf({ |x| "k${i}" })',
    "max_by": 'a.maxBy({ |x| "k${i}" })',
    "min_by": 'a.minBy({ |x| "k${i}" })',
    "sorted_by": 'a.sortedBy({ |x| "k${i}" })',
    "sorted_by_descending": "a.sortedByDescending({ |x| x.n + i })",
    "find": "arrayOf(P(i)).find({ |x| true })",
    "find_last": "arrayOf(P(i)).findLast({ |x| true })",
    "get_or_else": "a.getOrElse(9, { |k| P(i) })",
    "if_empty": "a.filter({ |x| false }).ifEmpty({ arrayOf(P(i)) })",
    "if_empty_not_used": "arrayOf(P(i)).ifEmpty({ arrayOf(P(i)) })",
    "first_not_null_of": "a.firstNotNullOf({ |x| P(i) })",
    "first_not_null_of_or_null": "a.firstNotNullOfOrNull({ |x| P(i) })",
}


@pytest.mark.parametrize("name", REPEATED)
def test_no_memory_left_behind(name: str) -> None:
    source = (HEAD + f"fun step(i: Int) {{\n val a = arrayOf(P(1), P(2))\n {REPEATED[name]}\n}}\n"
              "fun work() {\n for (i in 1000..<41000) {\n  step(i)\n }\n println(\"end\")\n}\nwork()")
    assert run(source, 1 << 20) == "end\n"


def test_filter_keeps_the_element_when_the_lambda_clears_the_array() -> None:
    source = (HEAD + "fun f() {\n val a = arrayOf(P(7))\n val b = a.filter({ |x|\n  a.clear()\n  true\n })\n"
              " val c = P(8)\n println(b[0].n)\n}\nf()")
    assert run(source) == "7\n"


def test_captured_val_assigned_later_is_not_freed_twice() -> None:
    source = """fun f() {
 for (step in 1..1) {
  val c: Int
  if (step == 0) {
   c = 5
  } else {
   c = step * 1
  }
  val g = { -> c }
 }
 val d = ["a", "b"]
 val m = mapOf("t" to 30, "r" to 3)
 val q = d[1]
 println(m["t"])
 println(m["r"])
}
f()"""
    assert run(source) == "30\n3\n"


def test_captured_val_assigned_later_keeps_each_value() -> None:
    source = """fun f() {
 val all = arrayOf({ -> 0 })
 for (i in 1..4) {
  val c: Int
  if (i % 2 == 0) {
   c = i * 100
  } else {
   c = i * 10
  }
  all.add({ -> c })
 }
 for (g in all) {
  println(g())
 }
}
f()"""
    assert run(source) == "0\n10\n200\n30\n400\n"
