import os
import sys
import pytest

if os.path.exists(r"D:\mingw64\bin"):
    try:
        os.add_dll_directory(r"D:\mingw64\bin")
    except Exception:
        pass

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "../.."))
PYD_P17_DIR = os.environ.get("AUTOLANG_PYD_DIR") or os.path.abspath(os.path.join(PROJECT_ROOT, "build_p17"))

sys.path.insert(0, PYD_P17_DIR)

import autolang

print(f"Loaded autolang from: {autolang.__file__}")


def run_code(code: str) -> tuple[bool, str]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip()
    return ok, out


# Reproduction cases for P17: built-in generic functions called with explicit type argument T

def test_p17_mutablelist_in_generic_class():
    code = """
class S<T> {
    val items = mutableListOf<T>()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert ok, "S<T> with mutableListOf<T>() and S<Int>() must be valid"


def test_p17_listof_in_generic_class():
    code = """
class S<T> {
    val items = listOf<T>()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert ok, "S<T> with listOf<T>() and S<Int>() must be valid"


def test_p17_arraylist_in_generic_class():
    code = """
class S<T> {
    val items = ArrayList<T>()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert ok, "S<T> with ArrayList<T>() and S<Int>() must be valid"


def test_p17_mutablemap_in_generic_class():
    code = """
class S<K, V> {
    val m = mutableMapOf<K, V>()
}
val s = S<String, Int>()
"""
    ok, _ = run_code(code)
    assert ok, "S<K, V> with mutableMapOf<K, V>() and S<String, Int>() must be valid"


def test_p17_function_body_in_generic_class():
    code = """
class S<T> {
    fun f() {
        val xs = mutableListOf<T>()
        println(xs.size)
    }
}
S<Int>().f()
"""
    ok, out = run_code(code)
    assert ok, "S<T> method calling mutableListOf<T>() must be valid"
    assert out == "0"


def test_p17_generic_function():
    code = """
fun <T> mk(): MutableList<T> = mutableListOf<T>()
val a = mk<Int>()
println(a)
"""
    ok, out = run_code(code)
    assert ok, "Generic function calling mutableListOf<T>() must be valid"
    assert out == "[]"


def test_p17_stack_example():
    code = """
class Stack<T> {
    private val items = mutableListOf<T>()
    fun push(x: T) {
        items.add(x)
    }
    fun pop(): T? = if (items.isEmpty()) null else items.removeAt(items.size - 1)
}
val s = Stack<Int>()
s.push(1)
println(s.pop())
"""
    ok, out = run_code(code)
    assert ok, "Stack<T> using mutableListOf<T>() must be valid"
    assert out == "1"


def test_p17_multi_instantiation():
    code = """
class S<T> {
    val items = mutableListOf<T>()
}
val s1 = S<Int>()
val s2 = S<String>()
"""
    ok, _ = run_code(code)
    assert ok, "Multi-instantiation S<Int>() and S<String>() must be valid"


# Cases that were already valid and must remain valid
def test_p17_unused_generic_class():
    code = "class S<T> { val items = mutableListOf<T>() }\n"
    ok, _ = run_code(code)
    assert ok, "Unused class S<T> must remain valid"


def test_p17_inferred_generic_call():
    code = """
class S<T> {
    val items: MutableList<T> = mutableListOf()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert ok, "Inferred generic call must remain valid"


def test_p17_user_generic_class_call():
    code = """
class Box<T>
class S<T> {
    val b = Box<T>()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert ok, "User generic class Box<T>() in S<T>() must remain valid"


# Cases that must remain invalid
def test_p17_nonexistent_type():
    code = "val a = mutableListOf<Q>()\n"
    ok, _ = run_code(code)
    assert not ok, "mutableListOf<Q>() with nonexistent Q must be invalid"


def test_p17_type_mismatch():
    code = """
class S<T> {
    val x: Int = mutableListOf<T>()
}
val s = S<Int>()
"""
    ok, _ = run_code(code)
    assert not ok, "val x: Int = mutableListOf<T>() must be invalid (type mismatch)"
