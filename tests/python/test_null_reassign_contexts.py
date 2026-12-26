"""Biến 'T?' đã được ép thành 'T' rồi có thể bị gán null, đọc ở mọi ngữ cảnh.

Nơi nhận được null phải thấy null; nơi cần giá trị phải báo lỗi, không được dùng null như
giá trị thật và không được sập. Trong mỗi ca, "; " là xuống dòng.
"""

import pytest

import autolang

PRELUDE = r"""
class N {
 var n: Int
 var q: N?
 constructor(n: Int, q: N?) {
  this.n = n
  this.q = q
 }
 fun h(): Int { return n }
 fun toString(): String { return "N" + n }
}
class P {
 var a: Int?
 constructor(a: Int?) { this.a = a }
}
class PN {
 var a: N?
 constructor(a: N?) { this.a = a }
}
fun back(x: Int?): Int? { return x }
fun s(x: Int?): String {
 if (x == null) { return "null" }
 return "v"
}
fun sn(x: N?): String {
 if (x == null) { return "null" }
 return "v"
}
fun nn(x: Int): Int { return x + 1 }
fun fl(x: Float?): String { return "f" }
fun rn(x: Int): Int { return x }
fun ob(x: N): Int { return x.n }
fun gi(k: Int): Int? {
 if (k > 0) { return null }
 return 4
}
fun gn(k: Int): N? {
 if (k > 0) { return null }
 return N(4, null)
}
"""
# %T kiểu, %g hàm trả null khi k > 0, %i giá trị khác null, %C câu lệnh đang thử
FLOWS: dict[str, str] = {
    'guard': 'fun t(x: %T?, k: Int) {\n var v: %T? = x\n if (v == null) { return }\n if (k > 0) { v = %g(k) }\n %C\n}\n t(%i, 1)',
    'cast': 'fun t(x: %T?, k: Int) {\n var v: %T? = x\n if (v != null) {\n if (k > 0) { v = %g(k) }\n %C\n }\n}\n t(%i, 1)',
    'try': 'fun t(x: %T?, k: Int) {\n var v: %T? = x\n if (v == null) { return }\n try { v = %g(k) } catch (e: Exception) { }\n %C\n}\n t(%i, 1)',
    'loop': 'fun t(x: %T?, k: Int) {\n var v: %T? = x\n if (v == null) { return }\n for (i in 0..<2) {\n if (i == 1) {\n%C\n} \n v = %g(k)\n }\n}\n t(%i, 1)',
    'assignval': 'fun t(x: %T?, k: Int) {\n var v: %T? = null\n v = %i\n for (i in 0..<2) {\n if (i == 1) {\n%C\n} \n v = null\n }\n}\n t(%i, 1)',
    'closure': 'fun t(x: %T?, k: Int) {\n var v: %T? = x\n val fz = { v = %g(k) }\n if (v == null) { return }\n fz()\n %C\n}\n t(%i, 1)',
    'plain': 'fun t(v: %T?, k: Int) {\n %C\n}\n t(null, 1)',
}
# Ngữ cảnh nhận null: câu lệnh, đầu ra mong đợi
INT_ACCEPTS: dict[str, tuple[str, str]] = {
    'interp': ('println("${v}")', 'null'),
    'concat': ('println("a" + v)', 'anull'),
    'concat2': ('println(v + "a")', 'nulla'),
    'arg': ('println(s(v))', 'null'),
    'print': ('println(v)', 'null'),
    'ctor': ('println(s(P(v).a))', 'null'),
    'assign': ('var w: Int? = 1; w = v; println(s(w))', 'null'),
    'init': ('var w: Int? = v; println(s(w))', 'null'),
    'initval': ('val w: Int? = v; println(s(w))', 'null'),
    'init2': ('val w: Int? = v; if (w == null) { println("null") } else { println(w + 1) }', 'null'),
    'init3': ('var w: Int? = v; println(w ?: 7)', '7'),
    'init4': ('var w: Int? = 1; w = v; println(w ?: 7)', '7'),
    'field': ('val p = P(1); p.a = v; println(s(p.a))', 'null'),
    'eqnull': ('println(if (v == null) "y" else "n")', 'y'),
    'ifnull': ('if (v == null) { println("y") } else { println("n") }', 'y'),
    'elvis': ('println(v ?: 7)', '7'),
    'elvisr': ('val z: Int? = null; println(s(z ?: v))', 'null'),
    'arr': ('val a: Array<Int?> = [v, 1]; println(s(a[0]))', 'null'),
    'add': ('val a: Array<Int?> = [1]; a.add(v); println(s(a[1]))', 'null'),
    'setidx': ('val a: Array<Int?> = [1]; a[0] = v; println(s(a[0]))', 'null'),
    'map': ('val m: Map<String, Int?> = mapOf("a" to v); println(s(m["a"]))', 'null'),
    'ifval': ('val w: Int? = if (v == 3) 1 else v; println(s(w))', 'null'),
    'ifarg': ('println(s(if (1 > 2) 1 else v))', 'null'),
    'when': ('when (v) { null -> println("y") else -> println("n") }', 'y'),
    'eq5': ('println(if (v == 5) "y" else "n")', 'n'),
    'eqv': ('val o: Int? = null; println(if (v == o) "y" else "n")', 'y'),
    'lam': ('val f: (Int?) -> String = { |y| s(y) }; println(f(v))', 'null'),
    'strplus': ('var t = "a"; t += v; println(t)', 'anull'),
    'ret': ('val r = back(v); println(s(r))', 'null'),
    'elvisr2': ('val z: Int? = null; println(z ?: v ?: 9)', '9'),
    'tryval': ('val w: Int? = try { v } catch (e: Exception) { 1 }; println(s(w))', 'null'),
    'fieldinit': ('val p = P(1); p.a = v; if (p.a == null) { println("y") }', 'y'),
    'neq': ('println(if (v != 5) "y" else "n")', 'y'),
    'eqlit2': ('println(if (5 == v) "y" else "n")', 'n'),
    'isn': ('println(if (v is Int) "y" else "n")', 'n'),
    'float': ('val f: Float? = v; println(f)', 'null'),
    'floatset': ('var f: Float? = 1.5; f = v; println(f)', 'null'),
    'floatarr': ('val a: Array<Float?> = [v, 1.5]; println(a[0])', 'null'),
    'floatif': ('val f: Float? = if (k > 0) v else 1.5; println(f)', 'null'),
    'floatelvis': ('println(v ?: 1.5)', '1.500000'),
    'arrnn2': ('val a = [v ?: 4, 5]; println(a[0] + 1)', '5'),
    'elvif': ('println((if (k > 0) v else 1) ?: 9)', '9'),
    'elvtry': ('println((try { v } catch (e: Exception) { 1 }) ?: 9)', '9'),
}
OBJECT_ACCEPTS: dict[str, tuple[str, str]] = {
    'interp': ('println("${v}")', 'null'),
    'concat': ('println("a" + v)', 'anull'),
    'arg': ('println(sn(v))', 'null'),
    'print': ('println(sn(PN(v).a))', 'null'),
    'assign': ('var w: N? = N(1, null); w = v; println(sn(w))', 'null'),
    'init': ('var w: N? = v; println(sn(w))', 'null'),
    'init3': ('var w: N? = v; println(w?.n ?: 7)', '7'),
    'initval3': ('val w: N? = v; println(w?.n ?: 7)', '7'),
    'initval4': ('val w: N? = v; println(s(w?.n))', 'null'),
    'field': ('val p = PN(null); p.a = v; println(sn(p.a))', 'null'),
    'safe': ('println(s(v?.n))', 'null'),
    'safeprint': ('println(v?.n)', 'null'),
    'safenull': ('println(if (v?.n == null) "y" else "n")', 'y'),
    'safeelvis': ('println(v?.n ?: 7)', '7'),
    'safecall': ('println(s(v?.h()))', 'null'),
    'safecallelvis': ('println(v?.h() ?: 7)', '7'),
    'safechain': ('println(sn(v?.q?.q))', 'null'),
    'safechain2': ('println(v?.q?.n ?: 7)', '7'),
    'safeinterp': ('println("${v?.n}")', 'null'),
    'safevar': ('val k: Int? = v?.n; println(s(k))', 'null'),
    'safeif': ('if (v?.n == null) { println("y") } else { println("n") }', 'y'),
    'safestmt': ('v?.h(); println("ok")', 'ok'),
    'safeeq': ('println(if (v?.n == 5) "y" else "n")', 'n'),
    'safelet': ('v?.let { |it| println(it.n) }; println("ok")', 'ok'),
    'arr': ('val a: Array<N?> = [v]; println(sn(a[0]))', 'null'),
    'add': ('val a: Array<N?> = [v]; a.add(v); println(sn(a[1]))', 'null'),
    'elvis': ('println((v ?: N(7, null)).n)', '7'),
    'guardret': ('if (v == null) {; println("y"); return; }; println(v.n)', 'y'),
}
# Kiểu phần tử suy ra từ biến: Int khi biến đang được ép, Int? khi không
INFERRED: dict[str, tuple[str, str]] = {
    'seteach': ('val a = setOf(v, 1); println(a.size())', '2'),
    'arrinf': ('val a = [1, v]; println(a[1])', 'null'),
    'mapinf': ('val a = mapOf("a" to 1, "b" to v); println(a["b"])', 'null'),
}
# Ngữ cảnh cần giá trị khác null
INT_REQUIRES: dict[str, str] = {
    'add': 'println(v + 1)',
    'less': 'if (v < 5) { println("y") }',
    'argnn': 'println(nn(v))',
    'init': 'val w: Int = v; println(w)',
    'copy': 'val w: Int? = v; if (w != null) { println(w + 1) } else { println("unwrap") }',
    'arrnn': 'val a: Array<Int> = [v]; println(a[0] + 1)',
    'method': 'println(v.toString())',
    'idx': 'val a = [1, 2]; println(a[v])',
    'mul': 'println(2 * v)',
    'interpadd': 'println("${v + 1}")',
    'neg': 'println(-v)',
    'retnn': 'println(rn(v))',
    'lamcap': 'val w: Int? = v; val f = { if (w != null) { println(w + 1) } else { println("unwrap") } }; f()',
    'arrlast': 'val a: Array<Int> = [1, v]; println(a[1] + 1)',
    'mapnn': 'val a: Map<String, Int> = mapOf("a" to v); println(a["a"])',
    'floatnn': 'val f: Float = v; println(f)',
    'arrforce': 'val a = [v!, 1]; println(a[0] + 1)',
}
OBJECT_REQUIRES: dict[str, str] = {
    'field': 'println(v.n)',
    'call': 'println(v.h())',
    'argnn': 'println(ob(v))',
    'init': 'val w: N = v; println(w.n)',
    'store': 'v.n = 5; println("ok")',
    'chain': 'println(v.q?.n ?: 7)',
    'arr': 'val a: Array<N> = [v]; println(a[0].n)',
    'interp': 'println("${v.n}")',
}


def run(flow: str, statement: str, is_object: bool) -> tuple[str, bool, str]:
    """Trả về (đầu ra, có lỗi, thông báo lỗi)."""
    names = ("N", "gn", "N(3, null)") if is_object else ("Int", "gi", "3")
    code = FLOWS[flow].replace("%C", statement.replace("; ", "\n"))
    for mark, name in zip(("%T", "%g", "%i"), names):
        code = code.replace(mark, name)
    messages: list[str] = []
    compiler = autolang.ACompiler()
    compiler.setOnError(messages.append)
    compiler.setShowWarnings(False)
    compiler.compile("i.al", "")
    compiler.clearOutput()
    compiler.compileAndRun(path="s.al", data=PRELUDE + code + "\n")
    failed = compiler.hasCompilerError() or compiler.hasException()
    output = (compiler.getOutput() or "").replace("\r\n", "\n")
    return output, failed, output + "\n".join(messages)


@pytest.mark.parametrize("flow", FLOWS)
@pytest.mark.parametrize("case", INT_ACCEPTS)
def test_int_context_accepts_null(case: str, flow: str) -> None:
    statement, expected = INT_ACCEPTS[case]
    assert run(flow, statement, False)[:2] == (expected + "\n", False)


@pytest.mark.parametrize("flow", FLOWS)
@pytest.mark.parametrize("case", OBJECT_ACCEPTS)
def test_object_context_accepts_null(case: str, flow: str) -> None:
    statement, expected = OBJECT_ACCEPTS[case]
    assert run(flow, statement, True)[:2] == (expected + "\n", False)


@pytest.mark.parametrize("flow", FLOWS)
@pytest.mark.parametrize("case", INFERRED)
def test_inferred_element(case: str, flow: str) -> None:
    statement, expected = INFERRED[case]
    output, failed, _ = run(flow, statement, False)
    if flow in ("plain", "assignval"):
        assert (output, failed) == (expected + "\n", False)
    else:
        assert failed


@pytest.mark.parametrize("flow", [name for name in FLOWS if name != "plain"])
@pytest.mark.parametrize("case", INT_REQUIRES)
def test_int_context_requires_value(case: str, flow: str) -> None:
    _, failed, text = run(flow, INT_REQUIRES[case], False)
    assert failed or "unwrap" in text


@pytest.mark.parametrize("flow", [name for name in FLOWS if name != "plain"])
@pytest.mark.parametrize("case", OBJECT_REQUIRES)
def test_object_context_requires_value(case: str, flow: str) -> None:
    _, failed, text = run(flow, OBJECT_REQUIRES[case], True)
    assert failed or "unwrap" in text


COLLECTIONS_OK: list[tuple[str, str]] = [
    ("val v = g(0)\nval a = [v!, 5]\nprintln(a[0] + 1)", "5\n"),
    ("val v = g(1)\nval a = [v, 1.5]\nprintln(a[0])", "null\n"),
    ("val v = g(1)\nval a = setOf(v, 1)\nprintln(a.size())", "2\n"),
    ("val v = g(1)\nval a: Array<Float?> = [v]\nprintln(a[0])", "null\n"),
    ("val v = g(1)\nval f: Float? = v\nprintln(f)", "null\n"),
    ("val v = g(0)\nval f: Float? = v\nprintln(f)", "4.000000\n"),
    ("fun r(): Float? { return g(1) }\nprintln(r())", "null\n"),
    ("val v = g(1)\nprintln(v ?: 1.5)", "1.500000\n"),
]
COLLECTIONS_REJECTED: list[str] = [
    "val v = g(1)\nval a: Array<Int> = [v]",
    "val v = g(1)\nval a: Array<Int> = [1, v]",
    "val v = g(1)\nval a = [1, v]\nval b: Int = a[1]",
    "val v = g(1)\nval a = [v, 1]\nprintln(a[0] + 1)",
    'val v = g(1)\nval a: Map<String, Int> = mapOf("a" to v)',
    "val v = g(1)\nval a: Array<Int> = []\na.add(v)",
    # Lỗi trong closure của hàm generic từng làm các câu lệnh sau dùng nhầm closure rồi sập
    "fun <T> f(p: Bool): Int {\n val a = [g(1), 5]\n val h = { x: Int -> if (x < a[x]) { println(x) }\n x }\n"
    " for (i in 0..<2) {\n if (p) { return i }\n }\n return 1\n}\nprintln(f<Int>(true))",
]
MAYBE = "fun g(k: Int): Int? {\n if (k > 0) { return null }\n return 4\n}\n"


@pytest.mark.parametrize(("code", "expected"), COLLECTIONS_OK)
def test_collection_and_float_accept(code: str, expected: str) -> None:
    compiler = autolang.ACompiler()
    compiler.compileAndRun(path="s.al", data=MAYBE + code)
    assert not compiler.hasCompilerError() and not compiler.hasException()
    assert (compiler.getOutput() or "").replace("\r\n", "\n") == expected


@pytest.mark.parametrize("code", COLLECTIONS_REJECTED)
def test_collection_rejects_null(code: str) -> None:
    compiler = autolang.ACompiler()
    compiler.setOnError(lambda message: None)
    compiler.compileAndRun(path="s.al", data=MAYBE + code)
    assert compiler.hasCompilerError()
