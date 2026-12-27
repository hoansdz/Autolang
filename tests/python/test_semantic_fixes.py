import pytest
import autolang


def assert_rejected(source):
    compiler = autolang.ACompiler()
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.compile("negative.al", source)
    assert compiler.hasCompilerError(), compiler.getOutput()


@pytest.mark.parametrize("source", [
    'class P(var name: String?) {}\nval p = P("a")\nif (p.name != null) { println(p.name.length()) }',
    'class P(val name: String?) {}\nvar p = P("a")\nif (p.name != null) { p = P(null)\nprintln(p.name.length()) }',
    'class P(val name: String?) {}\nfun fresh() = P("a")\nif (fresh().name != null) { println(fresh().name.length()) }',
    'class P(val name: String?) {}\nval a = P("a")\nval b = P(null)\nif (a.name != null) { println(b.name.length()) }',
])
def test_unstable_field(source):
    assert_rejected(source)

def test_local_receiver_reassigned():
    assert_rejected('class P(val name: String?) {}\nfun bad() { var p = P("x")\nif (p.name != null) { p = P(null)\nprintln(p.name.length()) } }\nbad()')


def test_loop_can_exit():
    assert_rejected('fun bad(x: Int): Int { while (true) { if (x > 0) { break }\nreturn 1 } }')
    assert_rejected('fun bad(x: Bool): Int { while (x) { return 1 } }')


def test_inferred_nullable_element():
    assert_rejected('val a: Array<String?> = ["a", null]\nprintln(a.map { |x| x.length() })')
    assert_rejected('val a: Array<String?> = ["a", null]\nprintln(a.map { it.length() })')


@pytest.mark.parametrize("source", [
    # Any `break` of the loop counts, reachable or not
    'fun f(x: Int): Int { while (true) { if (false) { break }\nif (x > 0) { return x } } }',
    # `break` inside a value also leaves the loop
    'fun f(x: Int): Int { while (true) {\nval y = if (x > 0) { break } else { 1 }\nprintln(y) } }',
    'fun f(x: Int?): String { while (true) {\nprintln(x ?: break) } }',
    'fun f(x: Int): Int { while (true) {\nval y = when (x) { 1 -> 2\nelse -> { break } }\nprintln(y) } }',
    'val g = { x: Int ->\nwhile (true) { if (x > 0) { return x }\nbreak } }',
    'val g = { x: Int ->\nfor (var i = 0; true; i += 1) { if (i > x) { return x }\nif (i > 3) { break } } }',
])
def test_break_anywhere_in_the_loop(source):
    assert_rejected(source)


def test_endless_loop_ends_functions_and_closures():
    compiler = autolang.ACompiler()
    compiler.compile("init.al", "")
    compiler.clearOutput()
    compiler.compileAndRun("endless.al", '''fun f(x: Int): Int {
  var i = 0
  while (true) {
    for (k in 0..<9) { if (k == 2) { break } }
    i += 1
    if (i > x) { return i }
  }
}
class Box<T>(val v: T) {
  fun get(n: Int): T {
    var i = 0
    while (true) {
      i += 1
      if (i > n) { return v }
    }
  }
}
val g = { x: Int ->
  var i = 0
  while (true) {
    i += 2
    if (i > x) { return i }
  }
}
println(f(4))
println(g(3))
println(Box<String>("b").get(2))
''')
    assert not compiler.hasCompilerError(), compiler.getOutput()
    assert compiler.getOutput().split() == ["5", "4", "b"]


def run_script(source):
    compiler = autolang.ACompiler()
    compiler.compileAndRun("main.al", source)
    assert not compiler.hasCompilerError(), compiler.getOutput()
    return compiler.getOutput().splitlines()


# The lambda of a scope function uses a variable from outside
SCOPE_BODY = '''
val k = 10
val p: P? = P(1, "f")
println(p?.let { q -> q.n + k })
println(P(2, null).let { it.n + k })
println(P(3, null).also { q -> println(k) }.n)
val box = P(4, null)
box.apply { q -> println(k) }
println(5.takeIf { v -> v < k })
println(50.takeIf { v -> v < k })
println(50.takeUnless { v -> v < k })
println(run { k + 1 })
p?.let { q -> q.s?.let { t -> println("${k}${t}${q.n}") } }
'''
SCOPE_OUTPUT = ["11", "12", "10", "3", "10", "5", "null", "50", "11", "10f1"]


@pytest.mark.parametrize("before,after", [
    ("", ""),
    ("fun f() {", "}\nf()"),
    ("for (i in 0..<1) {", "}"),
    ("fun f() {\nfor (i in 0..<1) {", "}\n}\nf()"),
    ("class C() {\nfun m() {", "}\n}\nC().m()"),
])
def test_scope_function_captures(before, after):
    source = "class P(val n: Int, val s: String?) {}\n" + before + SCOPE_BODY + after
    assert run_script(source) == SCOPE_OUTPUT


def test_scope_function_captures_loop_and_this():
    assert run_script('''
class C(val base: Int) {
  fun all(xs: Array<Int>): Array<Int> {
    val out: Array<Int> = []
    for (x in xs) { x.let { v -> out.add(v + x + this.base) } }
    return out
  }
}
println(C(100).all([1, 2]))
for (i in 1..2) { i.let { v -> println(v * 10 + i) } }
''') == ["[102, 104]", "11", "22"]


def test_scope_function_capture_keeps_null_check():
    assert_rejected('fun f(s: String?) {\nval k = 1\ns.let { v -> println(v.length() + k) }\n}\nf("a")')


def test_lambda_ends_with_safe_call_of_void_function():
    assert run_script('''
class W(var c: Int) {
  fun hit() { this.c = this.c + 1 }
}
fun go(w: W?, k: Int): Int {
  val f = { x: Int -> w?.hit() }
  var i = 0
  while (i < 20000) {
    f(i)
    i = i + 1
  }
  return k + 1
}
val w = W(0)
println(go(w, 1))
println(w.c)
println(go(null, 5))
''') == ["2", "20000", "6"]


def test_lambda_with_only_null_is_still_rejected():
    assert_rejected("val g = { x: Int -> null }")


def test_declared_function_hides_builtin_run_and_with():
    assert run_script('''
fun run(f: () -> Int): Int { return f() + 100 }
fun with(a: Int, b: Int, c: Int): Int { return a * b + c }
println(run({ -> 5 }))
println(run { 6 })
println(later(1))
fun later(x: Int): Int { return run { x } + with(1, 2, 3) }
''') == ["105", "106", "106"]


def test_declared_method_hides_builtin_run_and_with():
    assert run_script('''
class P {
  constructor() {}
  fun run(a: Int): Int { return a * 2 }
  fun with(s: String): String { return s + "!" }
}
class Q extends P {
  constructor() { super() }
  fun z(): Int { return run(5) }
  fun s(): String { return with("k") }
  fun y(): Array<Int> { return [1, 2].map { q -> run(q) } }
}
class G<T>(val v: T) {
  fun run(): T { return v }
  fun z(): T { return run() }
}
println(Q().z())
println(Q().s())
println(Q().y())
println(G<Int>(4).z())
println(run { 6 })
println(with("abc") { it.length() })
''') == ["10", "k!", "[2, 4]", "4", "6", "3"]


def test_local_function_value_named_run_or_with():
    assert run_script('''
fun h() {
  val run = { a: Int -> a + 1 }
  println(run(1))
  val with = { a: Int -> a + 5 }
  println(with(1))
}
h()
''') == ["2", "6"]


@pytest.mark.parametrize("body", [
    "if (x > 0) { return 1 }",
    "if (x > 0) { return 1 } else { println(x) }",
    "if (x > 0) { return 1 } else if (x < 0) { return 2 }",
    "when (x) {\n1 -> return 1\n2 -> return 2\n}",
    "when (x) {\n1 -> return 1\nelse -> println(x)\n}",
])
def test_some_path_without_return(body: str) -> None:
    assert_rejected("fun bad(x: Int): Int {\n" + body + "\n}")


@pytest.mark.parametrize("source", ["println(,)", "fun f(,) {}", "fun f(a: Int,,) {}", "println(1,,)"])
def test_misplaced_comma(source: str) -> None:
    assert_rejected(source)


@pytest.mark.parametrize("body", [
    # A `break` can leave the loop while x is still null
    "var x: Int? = v\nwhile (x == null) {\nif (v == null) { break }\nx = 1\n}\nreturn x + 1",
    # The null branch falls through
    "val x: Int? = v\nwhen (x) {\nnull -> println(1)\nelse -> println(2)\n}\nreturn x + 1",
    # Only one inner branch leaves
    "val x: Int? = v\nif (x == null) {\nif (1 > 2) { return 1 } else { println(2) }\n}\nreturn x + 1",
    # No branch handles null
    "val x: Int? = v\nwhen (x) {\n2 -> return 1\nelse -> println(2)\n}\nreturn x + 1",
    # Assigned again after the loop
    "var x: Int? = v\nwhile (x == null) { x = 1 }\nx = v\nreturn x + 1",
])
def test_null_check_that_can_fall_through(body: str) -> None:
    assert_rejected("fun f(v: Int?): Int {\n" + body + "\n}")
