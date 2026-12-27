"""Ca quét rộng ngữ nghĩa ngôn ngữ: null, closure, finally, số, when, generic, kế thừa.

Các ca chạy ở tiến trình con vì lỗi của trình biên dịch có thể làm sập cả tiến trình.
KNOWN_BUGS là lỗi đã xác nhận nhưng chưa sửa; sửa xong thì ca tự báo đỏ để gỡ khỏi danh sách.
"""

import json
import subprocess
import sys
from pathlib import Path

import pytest

# (tên, mã, đầu ra mong đợi). None = phải bị từ chối khi biên dịch
CASES: list[tuple[str, str, str | None]] = [
    (
        'null_direct',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val p = mk(true)\n'
        'println(p.n)\n',
        None,
    ),
    (
        'null_or',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val p = mk(true)\n'
        'if (p != null || true) { println(p.n) }\n',
        None,
    ),
    (
        'null_reassign_in_if',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f() { var p = mk(true)\n'
        ' if (p != null) { p = mk(false)\n'
        ' println(p.n) } }\n'
        'f()\n',
        None,
    ),
    (
        'null_while_after',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f() { var p = mk(true)\n'
        ' while (p != null) { p = mk(false) }\n'
        ' println(p.n) }\n'
        'f()\n',
        None,
    ),
    (
        'null_member_other_inst',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val a = Q(mk(true))\n'
        'val b = Q(null)\n'
        'if (a.p != null) { println(b.p.n) }\n',
        None,
    ),
    (
        'null_member_other_inst_guard',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(a: Q, b: Q): Int { if (a.p == null) { return 0 }\n'
        ' return b.p.n }\n'
        'println(f(Q(mk(true)), Q(null)))\n',
        None,
    ),
    (
        'null_member_reassign',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val a = Q(mk(true))\n'
        'if (a.p != null) { a.p = null\n'
        ' println(a.p.n) }\n',
        None,
    ),
    (
        'null_arg',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(p: P): Int = p.n\n'
        'println(f(mk(true)))\n',
        None,
    ),
    (
        'null_ret',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(): P = mk(false)\n'
        'println(f().n)\n',
        None,
    ),
    (
        'null_arr_elem',
        'val a: Array<Int?> = [1, null]\n'
        'val x: Int = a[1]\n'
        'println(x)\n',
        None,
    ),
    (
        'null_plus',
        'fun f(): Int? = null\n'
        'println(f() + 1)\n',
        None,
    ),
    (
        'null_when_else',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val p = mk(true)\n'
        'when { p == null -> println("x")\n'
        ' else -> println("y") }\n'
        'println(p.n)\n',
        None,
    ),
    (
        'null_guard',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(p: P?): Int { if (p == null) { return -1 }\n'
        ' return p.n }\n'
        'println(f(mk(true)))\n'
        'println(f(null))\n',
        '1\n-1\n',
    ),
    (
        'null_guard_continue',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val a = [mk(true), mk(false), mk(true)]\n'
        'var t = 0\n'
        'for (p in a) { if (p == null) { continue }\n'
        ' t = t + p.n }\n'
        'println(t)\n',
        '2\n',
    ),
    (
        'null_and',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val p = mk(true)\n'
        'if (p != null && p.n == 1) { println(p.n) }\n',
        '1\n',
    ),
    (
        'null_or_guard',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val p = mk(false)\n'
        'if (p == null || p.n == 5) { println("ok") }\n',
        'ok\n',
    ),
    (
        'null_elvis',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'println(mk(false)?.n ?: 9)\n'
        'println(mk(true)?.n ?: 9)\n',
        '9\n1\n',
    ),
    (
        'null_elvis_chain',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'println(mk(false)?.s ?: mk(true)?.s ?: "z")\n',
        'a\n',
    ),
    (
        'null_elvis_side',
        'var c = 0\n'
        'fun g(): Int { c = c + 1\n'
        ' return 5 }\n'
        'val x: Int? = 3\n'
        'println(x ?: g())\n'
        'println(c)\n',
        '3\n0\n',
    ),
    (
        'null_elvis_return',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(p: P?): Int { val q = p ?: return 7\n'
        ' return q.n }\n'
        'println(f(null))\n'
        'println(f(P(4, null)))\n',
        '7\n4\n',
    ),
    (
        'null_assign_nonnull',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'fun f(): Int { var p = mk(false)\n'
        ' if (p == null) { p = P(8, null) }\n'
        ' return p.n }\n'
        'println(f())\n',
        '8\n',
    ),
    (
        'clo_loop_capture',
        'val fs: Array<() -> Int> = []\n'
        'for (i in 0..<3) { val k = i * 10\n'
        ' fs.add({ k }) }\n'
        'for (f in fs) { println(f()) }\n',
        '0\n10\n20\n',
    ),
    (
        'clo_loop_var',
        'val fs: Array<() -> Int> = []\n'
        'for (i in 0..<3) { fs.add({ i }) }\n'
        'for (f in fs) { println(f()) }\n',
        '0\n1\n2\n',
    ),
    (
        'clo_loop_mut',
        'val fs: Array<() -> Int> = []\n'
        'for (i in 0..<3) { var k = i\n'
        ' fs.add({ k = k + 1\n'
        ' k }) }\n'
        'println(fs[0]())\n'
        'println(fs[0]())\n'
        'println(fs[2]())\n',
        '1\n2\n3\n',
    ),
    (
        'clo_counter',
        'fun mk(): () -> Int { var c = 0\n'
        ' return { c = c + 1\n'
        ' c } }\n'
        'val a = mk()\n'
        'val b = mk()\n'
        'a()\n'
        'a()\n'
        'println(a())\n'
        'println(b())\n',
        '3\n1\n',
    ),
    (
        'clo_recursive_fn',
        'fun ap(n: Int, f: (Int) -> Int): Int { if (n == 0) { return 0 }\n'
        ' return f(n) + ap(n - 1, f) }\n'
        'println(ap(4, { x -> x * x }))\n',
        '30\n',
    ),
    (
        'clo_param_mut_outer',
        'fun f(): Int { var t = 0\n'
        ' [1, 2, 3].forEach { x -> t = t + x }\n'
        ' return t }\n'
        'println(f())\n',
        '6\n',
    ),
    (
        'clo_this',
        'class A(var v: Int) { fun g(): () -> Int = { v = v + 1\n'
        ' v } }\n'
        'val a = A(5)\n'
        'val h = a.g()\n'
        'h()\n'
        'println(h())\n'
        'println(a.v)\n',
        '7\n7\n',
    ),
    (
        'clo_nested_capture',
        'fun f(a: Int): (Int) -> ((Int) -> Int) = { b: Int -> { c: Int -> a * 100 + b * 10 + c } }\n'
        'println(f(1)(2)(3))\n',
        '123\n',
    ),
    (
        'fin_order',
        'fun f(): Int { try { println("t")\n'
        ' return 1 } finally { println("f") } }\n'
        'println(f())\n',
        't\nf\n1\n',
    ),
    (
        'fin_loop_break',
        'for (i in 0..<3) { try { if (i == 1) { break }\n'
        ' println(i) } finally { println("f") } }\n'
        'println("e")\n',
        '0\nf\nf\ne\n',
    ),
    (
        'fin_loop_continue',
        'for (i in 0..<3) { try { if (i == 1) { continue }\n'
        ' println(i) } finally { println("f") } }\n',
        '0\nf\nf\n2\nf\n',
    ),
    (
        'fin_throw',
        'fun f() { try { throw Exception("a") } finally { println("f") } }\n'
        'try { f() } catch (e: Exception) { println(e.message) }\n',
        'f\na\n',
    ),
    (
        'fin_nested',
        'fun f(): Int { try { try { return 1 } finally { println("a") } } finally { println("b") } }\n'
        'println(f())\n',
        'a\nb\n1\n',
    ),
    (
        'fin_ret_value_kept',
        'fun f(): Int { var x = 1\n'
        ' try { return x } finally { x = 9 } }\n'
        'println(f())\n',
        '1\n',
    ),
    (
        'catch_rethrow',
        'fun f() { try { throw Exception("a") } catch (e: Exception) { throw Exception("b") } finally { println("f") } }\n'
        'try { f() } catch (e: Exception) { println(e.message) }\n',
        'f\nb\n',
    ),
    (
        'catch_in_loop',
        'var n = 0\n'
        'for (i in 0..<200) { try { throw Exception("x") } catch (e: Exception) { n = n + 1 } }\n'
        'println(n)\n',
        '200\n',
    ),
    (
        'catch_expr',
        'val x = try { [1][5] } catch (e: Exception) { -1 }\n'
        'println(x)\n',
        '-1\n',
    ),
    (
        'catch_deep_stack',
        'fun d(n: Int): Int { if (n == 0) { throw Exception("deep") }\n'
        ' return d(n - 1) + 1 }\n'
        'for (i in 0..<5) { try { d(50) } catch (e: Exception) { println(e.message) } }\n',
        'deep\ndeep\ndeep\ndeep\ndeep\n',
    ),
    (
        'catch_mid_expr',
        'fun b(): Int { throw Exception("x") }\n'
        'fun f(): Int { try { return 1 + 2 * b() } catch (e: Exception) { return 5 } }\n'
        'println(10 + f() * 2)\n',
        '20\n',
    ),
    (
        'num_prec',
        'println(2 + 3 * 4 - 6 / 2)\n'
        'println(-2 * -3)\n'
        'println(7 % 3)\n'
        'println(-7 / 2)\n'
        'println(-7 % 3)\n',
        '11\n6\n1\n-3\n-1\n',
    ),
    (
        'num_cmp_mix',
        'println(1 == 1.0)\n'
        'println(2 > 1.5)\n'
        'println(1.0 <= 1)\n',
        'true\ntrue\ntrue\n',
    ),
    (
        'num_compound',
        'var x = 10\n'
        'x += 5\n'
        'x -= 3\n'
        'x *= 2\n'
        'x /= 5\n'
        'x %= 3\n'
        'println(x)\n',
        '1\n',
    ),
    (
        'num_incdec',
        'var i = 5\n'
        'println(i++)\n'
        'println(i)\n'
        'println(++i)\n'
        'println(i--)\n'
        'println(--i)\n',
        '5\n6\n7\n7\n5\n',
    ),
    (
        'num_arr_compound',
        'val a = [1, 2, 3]\n'
        'var k = 0\n'
        'fun ix(): Int { k = k + 1\n'
        ' return 1 }\n'
        'a[ix()] += 10\n'
        'println(a[1])\n'
        'println(k)\n',
        '12\n1\n',
    ),
    (
        'num_field_compound',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val q = Q(P(1, null))\n'
        'q.p?.inc()\n'
        'val p = q.p\n'
        'if (p != null) { p.n += 5\n'
        ' println(p.n) }\n',
        '7\n',
    ),
    (
        'num_big',
        'println(9007199254740993)\n'
        'println(9223372036854775807)\n',
        '9007199254740993\n9223372036854775807\n',
    ),
    (
        'num_bool_short',
        'fun t(s: String, b: Bool): Bool { println(s)\n'
        ' return b }\n'
        'println(t("a", false) && t("b", true))\n'
        'println(t("c", true) || t("d", true))\n',
        'a\nfalse\nc\ntrue\n',
    ),
    (
        'num_not_prec',
        'val a = false\n'
        'val b = true\n'
        'println(!a && b)\n'
        'println(!(a && b))\n'
        'println(a || b && a)\n',
        'true\ntrue\nfalse\n',
    ),
    (
        'num_const_fold',
        'val x = 7\n'
        'println(x * 2 + 1 == 3 * 5)\n'
        'println(1 + 2 * 3 == 7 && 10 / 3 == 3)\n',
        'true\ntrue\n',
    ),
    (
        'num_bool_plus_str_to_int',
        'val x: Int = "a" + 1\n'
        'println(x)\n',
        None,
    ),
    (
        'num_float_to_int_arg',
        'fun f(x: Int): Int = x\n'
        'println(f("1"))\n',
        None,
    ),
    (
        'when_subject',
        'fun f(x: Int): String = when (x) { 1, 2 -> "a"\n'
        ' in 3..5 -> "b"\n'
        ' else -> "c" }\n'
        'println(f(2) + f(5) + f(6))\n',
        'abc\n',
    ),
    (
        'when_once',
        'var c = 0\n'
        'fun g(): Int { c = c + 1\n'
        ' return 3 }\n'
        'val r = when (g()) { 1 -> "a"\n'
        ' 2 -> "b"\n'
        ' 3 -> "c"\n'
        ' else -> "d" }\n'
        'println(r)\n'
        'println(c)\n',
        'c\n1\n',
    ),
    (
        'when_is',
        'fun f(x: Any): String = when (x) { is Int -> "i"\n'
        ' is String -> "s"\n'
        ' else -> "o" }\n'
        'println(f(1) + f("a") + f(true))\n',
        'iso\n',
    ),
    (
        'when_is_cast',
        'fun f(x: Any): Int { when (x) { is String -> { return x.length() }\n'
        ' is Int -> { return x + 1 }\n'
        ' else -> { return 0 } } }\n'
        'println(f("abc"))\n'
        'println(f(4))\n',
        '3\n5\n',
    ),
    (
        'if_is_cast',
        'fun f(x: Any): Int { if (x is Int && x > 3) { return x * 2 }\n'
        ' return 0 }\n'
        'println(f(5))\n'
        'println(f("a"))\n',
        '10\n0\n',
    ),
    (
        'is_or_cast',
        'fun f(x: Any): Int { if (x is Int || true) { return x + 1 }\n'
        ' return 0 }\n'
        'println(f("a"))\n',
        None,
    ),
    (
        'if_expr_nested',
        'val x = 5\n'
        'val r = if (x > 3) { if (x > 4) { "a" } else { "b" } } else { "c" }\n'
        'println(r)\n',
        'a\n',
    ),
    (
        'for_empty',
        'for (i in 5..<5) { println(i) }\n'
        'for (i in 5..3) { println(i) }\n'
        'for (x in [1].filter { it > 4 }) { println(x) }\n'
        'println("e")\n',
        'e\n',
    ),
    (
        'for_nested_break',
        'for (i in 0..<3) { for (j in 0..<3) { if (j == 1) { break }\n'
        ' println(i * 10 + j) } }\n',
        '0\n10\n20\n',
    ),
    (
        'for_range_eval_once',
        'var c = 0\n'
        'fun n(): Int { c = c + 1\n'
        ' return 3 }\n'
        'for (i in 0..<n()) { }\n'
        'println(c)\n',
        '1\n',
    ),
    (
        'while_continue',
        'var i = 0\n'
        'var t = 0\n'
        'while (i < 5) { i++\n'
        ' if (i % 2 == 0) { continue }\n'
        ' t += i }\n'
        'println(t)\n',
        '9\n',
    ),
    (
        'for_shadow',
        'val i = 99\n'
        'for (i in 0..<2) { println(i) }\n'
        'println(i)\n',
        '0\n1\n99\n',
    ),
    (
        'for_scope_leak',
        'for (k in 0..<2) { }\n'
        'println(k)\n',
        None,
    ),
    (
        'missing_ret_when',
        'fun f(x: Int): Int { when (x) { 1 -> { return 1 } } }\n'
        'println(f(2))\n',
        None,
    ),
    (
        'missing_ret_while',
        'fun f(): Int { while (false) { return 1 } }\n'
        'println(f())\n',
        None,
    ),
    (
        'if_expr_type',
        'val x: Int = if (true) { 1 } else { "a" }\n'
        'println(x)\n',
        None,
    ),
    (
        'inh_virtual',
        'class A(val v: Int) { fun f(): String = "A"\n'
        ' fun g(): String = f() + v.toString() }\n'
        'class B extends A { constructor(v: Int) { super(v) }\n'
        ' override fun f(): String = "B" }\n'
        'val a: A = B(3)\n'
        'println(a.g())\n'
        'println(A(1).g())\n',
        'B3\nA1\n',
    ),
    (
        'inh_is',
        'class A(val v: Int) { fun f(): String = "A"\n'
        ' fun g(): String = f() + v.toString() }\n'
        'class B extends A { constructor(v: Int) { super(v) }\n'
        ' override fun f(): String = "B" }\n'
        'val a: A = B(3)\n'
        'println(a is B)\n'
        'println(A(1) is B)\n',
        'true\nfalse\n',
    ),
    (
        'inh_array',
        'class A(val v: Int) { fun f(): String = "A"\n'
        ' fun g(): String = f() + v.toString() }\n'
        'class B extends A { constructor(v: Int) { super(v) }\n'
        ' override fun f(): String = "B" }\n'
        'val xs: Array<A> = [A(1), B(2)]\n'
        'for (x in xs) { println(x.g()) }\n',
        'A1\nB2\n',
    ),
    (
        'inh_down',
        'class A(val v: Int) { fun f(): String = "A"\n'
        ' fun g(): String = f() + v.toString() }\n'
        'class B extends A { constructor(v: Int) { super(v) }\n'
        ' override fun f(): String = "B" }\n'
        'val b: B = A(1)\n'
        'println(b.f())\n',
        None,
    ),
    (
        'inh_arr_covariant',
        'class A(val v: Int) { fun f(): String = "A"\n'
        ' fun g(): String = f() + v.toString() }\n'
        'class B extends A { constructor(v: Int) { super(v) }\n'
        ' override fun f(): String = "B" }\n'
        'val bs: Array<B> = [B(1)]\n'
        'val xs: Array<A> = bs\n'
        'xs.add(A(2))\n'
        'println(bs[1].f())\n',
        None,
    ),
    (
        'override_bad_ret',
        'class A() { fun f(): Int = 1 }\n'
        'class B extends A { constructor() { super() }\n'
        ' override fun f(): String = "x" }\n'
        'val a: A = B()\n'
        'println(a.f() + 1)\n',
        None,
    ),
    (
        'gen_two_inst',
        'class X<T>(var v: T) { fun s(n: T) { v = n } }\n'
        'val a = X<Int>(1)\n'
        'val b = X<String>("q")\n'
        'a.s(5)\n'
        'b.s("w")\n'
        'println(a.v + 1)\n'
        'println(b.v)\n',
        '6\nw\n',
    ),
    (
        'gen_wrong_arg',
        'class X<T>(var v: T) { fun s(n: T) { v = n } }\n'
        'val a = X<Int>(1)\n'
        'a.s("w")\n',
        None,
    ),
    (
        'gen_null_arg',
        'class X<T>(var v: T) { fun s(n: T) { v = n } }\n'
        'val a = X<Int>(1)\n'
        'a.s(null)\n',
        None,
    ),
    (
        'gen_nullable',
        'class X<T>(var v: T)\n'
        'val a = X<Int?>(null)\n'
        'println(a.v == null)\n',
        'true\n',
    ),
    (
        'gen_nullable_use',
        'class X<T>(var v: T)\n'
        'val a = X<Int?>(null)\n'
        'println(a.v + 1)\n',
        None,
    ),
    (
        'gen_nested',
        'class X<T>(val v: T)\n'
        'val a = X<X<Array<Int>>>(X<Array<Int>>([4, 5]))\n'
        'println(a.v.v[1])\n',
        '5\n',
    ),
    (
        'default_args',
        'fun f(a: Int, b: Int = 2, c: String = "z"): String = a.toString() + b.toString() + c\n'
        'println(f(1))\n'
        'println(f(1, c = "k"))\n'
        'println(f(1, 5))\n',
        '12z\n12k\n15z\n',
    ),
    (
        'static_field',
        'class S() { static var c = 0\n'
        ' fun h() { S.c = S.c + 1 } }\n'
        'S().h()\n'
        'S().h()\n'
        'println(S.c)\n',
        '2\n',
    ),
    (
        'ref_alias',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'val a = P(1, null)\n'
        'val b = a\n'
        'b.n = 7\n'
        'println(a.n)\n',
        '7\n',
    ),
    (
        'cyclic',
        'class N(var v: Int) { var next: N? = null }\n'
        'val a = N(1)\n'
        'val b = N(2)\n'
        'a.next = b\n'
        'b.next = a\n'
        'println(a.next?.next?.v)\n',
        '1\n',
    ),
    (
        'enum_when',
        'enum C { R, G }\n'
        'fun f(c: C): String = when (c) { C.R -> "r"\n'
        ' C.G -> "g"\n'
        ' else -> "x" }\n'
        'println(f(C.G))\n',
        'g\n',
    ),
    (
        'str_interp',
        'val a = 3\n'
        'val s = "x"\n'
        'println("$a-${a + 1}-$s-${s + "y"}")\n',
        '3-4-x-xy\n',
    ),
    (
        'str_unicode',
        'val s = "Đường"\n'
        'println(s.length())\n'
        'println(s.toUpperCase())\n'
        'println(s[0])\n',
        '5\nĐƯỜNG\nĐ\n',
    ),
    (
        'str_split_join',
        'println("a,b,,c".split(",").size)\n'
        'println(["a", "b"].joinToString("-"))\n',
        '4\na-b\n',
    ),
    (
        'arr_chain',
        'println([5, 3, 8, 1].filter { it > 2 }.map { it * 2 }.sum())\n',
        '32\n',
    ),
    (
        'arr_sorted_copy',
        'val a = [3, 1, 2]\n'
        'val b = a.sorted()\n'
        'println(a[0])\n'
        'println(b[0])\n',
        '3\n1\n',
    ),
    (
        'arr_sortby_stable',
        'val a = ["bb", "a", "cc", "d"]\n'
        'println(a.sortedBy { it.length() }.joinToString(","))\n',
        'a,d,bb,cc\n',
    ),
    (
        'arr_minmax_empty',
        'val a: Array<Int> = []\n'
        'println(a.maxOrNull() == null)\n',
        'true\n',
    ),
    (
        'map_group',
        'val g = [1, 2, 3, 4].groupBy { it % 2 }\n'
        'println(g[0]?.size)\n'
        'println(g[7] == null)\n',
        '2\ntrue\n',
    ),
    (
        'arr_nested_write',
        'val g = [[1, 2], [3, 4]]\n'
        'g[1][0] = 9\n'
        'println(g[1][0] + g[0][1])\n',
        '11\n',
    ),
    (
        'set_dedupe',
        'println([1, 1, 2].toSet().size)\n',
        '2\n',
    ),
    (
        'arr_wrong_add',
        'val a = [1, 2]\n'
        'a.add("x")\n',
        None,
    ),
    (
        'unknown_member',
        'class P(var n: Int, var s: String?) {\n'
        '    fun inc(): Int { n = n + 1\n'
        '        return n }\n'
        '}\n'
        'class Q(var p: P?)\n'
        'fun mk(b: Bool): P? { if (b) { return P(1, "a") }\n'
        '    return null }\n'
        'println(P(1, null).zz)\n',
        None,
    ),
    (
        'lambda_ret_type',
        'fun f(g: (Int) -> Int): Int = g(1)\n'
        'println(f({ x -> "a" }))\n',
        None,
    ),
    (
        'lambda_arity',
        'fun f(g: (Int) -> Int): Int = g(1)\n'
        'println(f({ x: Int, y: Int -> x }))\n',
        None,
    ),
    (
        'call_arity',
        'fun f(a: Int): Int = a\n'
        'println(f(1, 2))\n',
        None,
    ),
    (
        'named_unknown',
        'fun f(a: Int): Int = a\n'
        'println(f(b = 1))\n',
        None,
    ),
    (
        'uninit_val_branch',
        'fun f(b: Bool): Int { val x: Int\n'
        ' if (b) { x = 1 }\n'
        ' return x }\n'
        'println(f(false))\n',
        None,
    ),
    (
        'map_null_key_first',
        'val m = mapOf(null to 1, "a" to 2)\n'
        'println(m.size())\n'
        'println(m["a"])\n',
        '2\n2\n',
    ),
    (
        'map_null_value_first',
        'val m = mapOf(1 to null, 2 to "a")\n'
        'println(m[1] == null)\n'
        'println(m[2])\n',
        'true\na\n',
    ),
    (
        'map_literal_null_int_key',
        'val m = [null to 1, 5 to 2]\n'
        'println(m.size())\n',
        '2\n',
    ),
    (
        'super_argument_own_field',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(this.k)\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        '7\n',
    ),
    (
        'super_argument_static',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(g())\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        '9\n',
    ),
    (
        'super_argument_closure_own_field',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(h({ x -> x + k + nn }))\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        '12\n',
    ),
    (
        'super_argument_parent_field',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(n)\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        None,
    ),
    (
        'super_argument_parent_this_field',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(this.n)\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        None,
    ),
    (
        'super_argument_parent_method',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(this.up())\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        None,
    ),
    (
        'super_argument_this_passed',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(of(this))\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        None,
    ),
    (
        'super_argument_closure_parent_field',
        'class P(val n: Int) {\n'
        '  fun up(): Int { return n }\n'
        '}\n'
        'fun h(f: (Int) -> Int): Int { return f(1) }\n'
        'fun of(p: P): Int { return p.n }\n'
        'class R extends P {\n'
        '  val k = 7\n'
        '  static fun g(): Int { return 9 }\n'
        '  constructor(nn: Int) {\n'
        '    super(h({ x -> x + n }))\n'
        '  }\n'
        '}\n'
        'println(R(4).n)\n',
        None,
    ),
]

# Tên ca -> lỗi đã xác nhận của trình biên dịch hoặc máy ảo
KNOWN_BUGS: dict[str, str] = {
    'uninit_val_branch': "đọc 'val' chưa gán ở một nhánh làm sập máy ảo thay vì bị từ chối",
    'override_bad_ret': 'chấp nhận hàm ghi đè có kiểu trả về không tương thích',
    'lambda_ret_type': 'chấp nhận lambda trả về sai kiểu',
    'clo_loop_capture': 'closure tạo trong vòng lặp ở cấp file bắt sai biến của vòng (trong hàm thì đúng)',
    'clo_loop_mut': 'closure tạo trong vòng lặp ở cấp file bắt sai biến của vòng (trong hàm thì đúng)',
}


def _worker(start: int) -> None:
    import conftest  # noqa: F401  (đặt đường dẫn tới bản .pyd)
    import autolang

    for index in range(start, len(CASES)):
        code = CASES[index][1]
        c = autolang.ACompiler(
            '{"libraries": {"http": {"enabled": false}, "file": {"enabled": false}}}'
        )
        c.setOnError(lambda msg: None)
        c.setShowWarnings(False)
        c.setLimitOpcodeCount(300000)
        c.setExecutionTimeoutMs(3000)
        c.compile("init_preload.al", "")
        c.clearOutput()
        accepted = bool(c.checkScript(code)["ok"])
        c.compileAndRun(path="script.al", data=code)
        output = (c.getOutput() or "").replace("\r\n", "\n")
        print(json.dumps([accepted, bool(c.hasCompilerError()), bool(c.hasException()), output]), flush=True)


Result = tuple[bool, bool, bool, str] | None


@pytest.fixture(scope="module")
def results() -> list[Result]:
    """Kết quả từng ca; None là ca làm sập tiến trình."""
    done: list[Result] = []
    while len(done) < len(CASES):
        proc = subprocess.run(
            [sys.executable, str(Path(__file__).resolve()), str(len(done))],
            capture_output=True,
            text=True,
            encoding="utf-8",
            timeout=300,
        )
        lines = [line for line in proc.stdout.splitlines() if line.startswith("[")]
        done += [tuple(json.loads(line)) for line in lines]
        if len(done) < len(CASES):
            assert lines or proc.returncode not in (1, 2), proc.stderr[-2000:]
            done.append(None)
    return done


def _params() -> list[object]:
    return [
        pytest.param(
            index,
            id=case[0],
            marks=[pytest.mark.xfail(strict=True, reason=KNOWN_BUGS[case[0]])] if case[0] in KNOWN_BUGS else [],
        )
        for index, case in enumerate(CASES)
    ]


@pytest.mark.parametrize("index", _params())
def test_language_case(index: int, results: list[Result]) -> None:
    _, code, want = CASES[index]
    result = results[index]
    assert result is not None, "crash:\n" + code
    accepted, compile_error, exception, output = result
    if want is None:
        assert (accepted, compile_error) == (False, True), code
    else:
        assert (accepted, compile_error, exception, output) == (True, False, False, want), code


if __name__ == "__main__":
    _worker(int(sys.argv[1]))
