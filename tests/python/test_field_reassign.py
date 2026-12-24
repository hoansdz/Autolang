"""Gán lại trường của đối tượng phải giải phóng giá trị cũ, và chỉ giải phóng đúng một lần."""

from __future__ import annotations

from typing import Any

import autolang
import pytest

PROGRAM: str = """
class In(var v: Int) {}
class Node(var v: Int) {
    var next: Node? = null
}
class H {
    var text: String = ""
    var o: In = In(0)
    var n: In? = null
    var arr: Array<Int> = [0]
    fun put(v: String) { this.text = v }
}
val hh = H()
var k = 0
fun setText() { hh.text = "abc" + k.toString() }
fun setByMethod() { hh.put("abc" + k.toString()) }
fun setObject() { hh.o = In(k) }
fun setNullable() {
    hh.n = In(k)
    hh.n = null
    hh.n = In(k)
}
fun setArray() { hh.arr = [k, k] }
fun setLocal() {
    val z = H()
    z.text = "a" + k.toString()
    z.text = "b" + k.toString()
    z.o = In(k)
}
fun setSelf() {
    hh.o = hh.o
    hh.text = hh.text
    hh.arr = hh.arr
}
fun setFromOld() { hh.text = hh.text.substring(0, 1) + k.toString() }
fun many(which: Int, times: Int) {
    for (i in 0..<times) {
        k += 1
        when (which) {
            0 -> setText()
            1 -> setByMethod()
            2 -> setObject()
            3 -> setNullable()
            4 -> setArray()
            5 -> setLocal()
            6 -> setSelf()
            else -> setFromOld()
        }
    }
}
fun state(): String {
    val n = hh.n
    var last = "null"
    if (n != null) { last = n.v.toString() }
    return hh.text + "|" + hh.o.v.toString() + "|" + last + "|" + hh.arr[0].toString()
}
fun oldValueSurvives(): String {
    hh.o = In(7)
    hh.text = "old" + k.toString()
    val o = hh.o
    val text = hh.text
    hh.o = In(8)
    hh.text = "new"
    for (i in 0..<50) { val junk = In(i) }
    return o.v.toString() + (text == "old" + k.toString()).toString() + hh.o.v.toString() + hh.text
}
fun unlink(): Int {
    val head = Node(1)
    head.next = Node(2)
    val second = head.next
    if (second != null) {
        second.next = Node(3)
        head.next = second.next
    }
    for (i in 0..<50) { val junk = Node(i) }
    val now = head.next
    if (now == null) { return -1 }
    return now.v
}
"""

WAYS: list[str] = [
    "setText", "setByMethod", "setObject", "setNullable",
    "setArray", "setLocal", "setSelf", "setFromOld",
]


def make_compiler() -> Any:
    compiler: Any = autolang.ACompiler()
    compiler.setKeepAliveAfterRun(True)
    assert compiler.compileAndRun("main.al", PROGRAM), compiler.getOutput()
    return compiler


@pytest.mark.parametrize("way", range(len(WAYS)), ids=WAYS)
def test_reassigning_a_field_does_not_grow_memory(way: int) -> None:
    compiler: Any = make_compiler()
    compiler.callFunction("many", way, 10)
    compiler.collectGarbage()
    before: int = compiler.getCurrentManagedMemory()
    compiler.callFunction("many", way, 10000)
    compiler.collectGarbage()
    assert compiler.getCurrentManagedMemory() <= before + 256


def test_the_last_value_is_kept() -> None:
    compiler: Any = make_compiler()
    for way in (0, 2, 3, 4, 6):
        compiler.callFunction("many", way, 100)
    assert compiler.callFunction("state") == "abc100|200|300|400"


def test_a_value_held_elsewhere_survives() -> None:
    compiler: Any = make_compiler()
    for _ in range(100):
        assert compiler.callFunction("oldValueSurvives") == "7true8new"
        assert compiler.callFunction("unlink") == 3
