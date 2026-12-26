"""Closure trong hàm và lớp generic, và phương thức trùng tên hàm phạm vi (run, also, apply, takeIf).

Mỗi bản sao của hàm generic phải có biến riêng: closure và thân hàm dùng chung một biến,
hai kiểu khác nhau không dùng chung biến của nhau.
"""

import autolang
import pytest


def _run(code: str) -> str:
    c = autolang.ACompiler(
        '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
    )
    errors: list[str] = []
    c.setOnError(lambda msg: errors.append(msg))
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(200000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    c.compileAndRun(path="script.al", data=code)
    assert not c.hasCompilerError(), errors
    output = (c.getOutput() or "").replace("\r\n", "\n")
    assert not c.hasException(), output
    return output


GENERIC: dict[str, tuple[str, str]] = {
    "explicit_type_argument": (
        """fun <T> size(xs: Array<T>): Int { return xs.size() }
fun <T> one(v: T): Int { return size<Int>([1, 2, 3]) + size<Array<Int>>([[1], [2]]) }
println(one<String>("a"))
println(one<Int>(4))
""",
        "5\n5\n",
    ),
    "explicit_recursion": (
        """fun <T> f(n: Int, v: T): Int {
 if (n == 0) { return 0 }
 return 1 + f<Int>(n - 1, n)
}
println(f<String>(3, "a"))
println(f<Int>(2, 1))
""",
        "3\n2\n",
    ),
    "capture_inferred_var": (
        """fun <T> h(v: T): Int {
 var k = 0
 val g = { k = k + 1 }
 g()
 g()
 return k
}
println(h<Int>(1))
println(h<String>("a"))
""",
        "2\n2\n",
    ),
    "closure_locals": (
        """fun <T> f(xs: Array<T>, base: Int): Int {
 var total = 0
 xs.forEach { |x|
  val a = base * 2
  val b = a + 1
  total = total + b
 }
 return total
}
println(f<Int>([1,2,3], 1))
println(f<String>(["a","b"], 2))
println(f<Bool>([true], 3))
""",
        "9\n10\n7\n",
    ),
    "returned_closure": (
        """fun <T> keep(v: T): () => T {
 val copy = v
 return { copy }
}
println(keep<Int>(5)())
println(keep<String>("s")())
""",
        "5\ns\n",
    ),
    "generic_closure_parameter": (
        """fun <T> cnt(xs: Array<T>, p: (T) => Bool): Int {
 var n = 0
 val step = { |x: T|
  val y = x
  if (p(y)) { n = n + 1 }
 }
 for (x in xs) { step(x) }
 return n
}
println(cnt<Int>([1,2,3,4], { |x| x > 1 }))
println(cnt<String>(["a","bb"], { |s| s == "bb" }))
""",
        "3\n1\n",
    ),
    "generic_class": (
        """class Box<T>(val v: T) {
 fun spin(times: Int): Int {
  var c = 0
  val inc = {
   val d = 2
   c = c + d
  }
  for (i in 0..<times) { inc() }
  return c
 }
 fun get(): T {
  val z = v
  val f = { z }
  return f()
 }
}
println(Box<Int>(1).spin(3))
println(Box<String>("q").spin(4))
println(Box<Int>(1).get())
println(Box<String>("q").get())
""",
        "6\n8\n1\nq\n",
    ),
    "nested_closures": (
        """fun <T> nest(v: T, w: Int): Int {
 var a = 1
 val o = {
  var b = 10
  val i = {
   val t = w + 1
   b = b + t
   a = a + b
  }
  i()
  i()
  a = a + b
 }
 o()
 return a
}
println(nest<Int>(1, 2))
println(nest<String>("", 3))
""",
        "46\n51\n",
    ),
    "higher_order_stdlib": (
        """fun <T, R> conv(xs: Array<T>, f: (T) => R): Array<R> {
 val out = <R>[]
 var i = 0
 xs.forEach { |x|
  val y = f(x)
  out.add(y)
  i = i + 1
 }
 println(i)
 return out
}
fun <T> firstOr(xs: Array<T>, p: (T) => Bool, d: T): T {
 var found = d
 var hit = false
 xs.forEach { |x| if (!hit && p(x)) {
   found = x
   hit = true
  }
 }
 return found
}
println(conv<Int, String>([1,2], { |n| "n${n}" }))
println(conv<String, Int>(["a","bcd"], { |s| s.length() }))
println(firstOr<Int>([3,8,9], { |n| n > 5 }, 0))
println(firstOr<String>(["x"], { |s| s == "q" }, "none"))
println(firstOr<Int?>([null, 4], { |n| n != null }, null))
""",
        "2\n[n1, n2]\n2\n[1, 3]\n8\nnone\n4\n",
    ),
    "nullable_type_argument": (
        """fun <T> id(v: T): T { return v }
fun <T> viaVal(v: T): T {
 val a = v
 return a
}
fun <T> first(xs: Array<T>): T { return xs[0] }
fun <T> last(xs: Array<T>): T {
 var r = xs[0]
 for (x in xs) { r = x }
 return r
}
fun <T> viaFn(v: T): T {
 val f = { v }
 return f()
}
class W {
 fun <T> me(v: T): T { return v }
}
println(id<Int?>(null))
println(id<Int?>(3))
println(id<Int>(3) + 1)
println(viaVal<Int?>(null))
println(first<Int?>([null]))
println(last<Int?>([1, null]))
println(viaFn<Int?>(null))
println(W().me<String?>(null))
println(W().me<String>("a").length())
val z: Int = id<Int?>(null) ?: 5
println(z)
println(id(7) + 1)
""",
        "null\n3\n4\nnull\nnull\nnull\nnull\nnull\n1\n5\n8\n",
    ),
}

MEMBERS: dict[str, tuple[str, str]] = {
    "member_run": (
        """class R { fun run(n: Int): Int { return n + 1 } }
println(R().run(3))
""",
        "4\n",
    ),
    "inherited_members": (
        """class A {
 constructor() {}
 fun run(n: Int): Int { return n + 1 }
 fun also(n: Int): Int { return n + 2 }
 fun apply(f: (Int) => Int): Int { return f(5) }
}
class B extends A {
 constructor() {
  super()
 }
 fun takeIf(a: Int, b: Int): Int { return a + b }
}
val b = B()
println(b.run(1))
println(b.also(1))
println(b.apply { |x| x * 2 })
println(b.takeIf(1, 2))
println(b.run { 9 })
println(b.also { |it| println("in") }.run(3))
val m: B? = b
println(m?.run(6))
""",
        "2\n3\n10\n3\n9\nin\n4\n7\n",
    ),
}


@pytest.mark.parametrize("name", list(GENERIC))
def test_closure_in_generic(name: str) -> None:
    code, want = GENERIC[name]
    assert _run(code) == want


@pytest.mark.parametrize("name", list(MEMBERS))
def test_member_hides_scope_function(name: str) -> None:
    code, want = MEMBERS[name]
    assert _run(code) == want


@pytest.mark.parametrize(
    "use",
    [
        "println(id<Int?>(null) + 1)",
        "val n: Int = id<Int?>(null)",
        "val n: Int = W().me<Int?>(null)",
    ],
)
def test_nullable_generic_result_is_checked(use: str) -> None:
    code = "fun <T> id(v: T): T { return v }\nclass W {\n fun <T> me(v: T): T { return v }\n}\n"
    c = autolang.ACompiler()
    c.setOnError(lambda msg: None)
    assert not c.checkScript(code + use + "\n")["ok"]
