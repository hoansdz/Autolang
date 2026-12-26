"""Ca theo tính năng: chuỗi, số, mảng, map, set, closure, lớp, generic, ngoại lệ, when.

Chạy ở tiến trình con vì lỗi của trình biên dịch có thể làm sập cả tiến trình.
KNOWN_BUGS là lỗi đã xác nhận nhưng chưa sửa; sửa xong thì ca tự báo đỏ để gỡ khỏi danh sách.
"""

import json
import subprocess
import sys
from pathlib import Path

import pytest

# Đầu ra mong đợi. REJECTED = không biên dịch được; RAISES = biên dịch được, ném lỗi lúc chạy
REJECTED = "<rejected>"
RAISES = "<raises>"

CASES: list[tuple[str, str, tuple[str, ...]]] = [
    (
        's_bool_interp',
        'val b = true\n'
        'println("${b} ${1 < 2}")',
        ('true true',),
    ),
    (
        's_bool_plus',
        'println("x" + true)',
        ('xtrue',),
    ),
    (
        's_plus_bool',
        'val b = false\n'
        'println("a" + b + "z")',
        ('afalsez',),
    ),
    (
        's_uni_len',
        'println("đường".length())',
        ('5',),
    ),
    (
        's_uni_idx',
        'println("đường"[1])',
        ('ư',),
    ),
    (
        's_uni_rev',
        'println("đê".reversed())',
        ('êđ',),
    ),
    (
        's_substr',
        'println("abcdef".substring(1, 4))',
        ('bcd',),
    ),
    (
        's_split',
        'println("a,b,,c".split(","))',
        ('[a, b, , c]',),
    ),
    (
        's_replace',
        'println("aaa".replace("a", "bb"))',
        ('bbbbbb',),
    ),
    (
        's_replace_empty',
        'println("abc".replace("", "-").length() >= 3)',
        ('true',),
    ),
    (
        's_trim',
        'println("[" + "  a b ".trim() + "]")',
        ('[a b]',),
    ),
    (
        's_toint',
        'println("42".toInt() + 1)\n'
        'println("x".toIntOrNull())',
        ('43\nnull',),
    ),
    (
        's_toint_bad',
        'println("x1".toInt())',
        (RAISES,),
    ),
    (
        's_toint_big',
        'println("9223372036854775807".toInt())',
        ('9223372036854775807',),
    ),
    (
        's_toint_over',
        'println("99999999999999999999".toIntOrNull())',
        ('null',),
    ),
    (
        's_oob',
        'println("abc"[5])',
        (RAISES,),
    ),
    (
        's_for',
        'var r = ""\n'
        'for (ch in "abc") { r = "${ch}" + r }\n'
        'println(r)',
        ('cba',),
    ),
    (
        's_eq',
        'val a = "x"\n'
        'val b = "x"\n'
        'println(a == b)\n'
        'println(a != "y")',
        ('true\ntrue',),
    ),
    (
        's_raw',
        'val d = "h"\n'
        'println("""C:\\$d\\n""")',
        ('C:\\h\\n',),
    ),
    (
        's_nested',
        'val a = [1, 2]\n'
        'println("${a.map { |x| "<${x}>" }.joinToString("|")}")',
        ('<1>|<2>',),
    ),
    (
        's_repeat',
        'println("ab".repeat(3))',
        ('ababab',),
    ),
    (
        's_cmp_reject',
        'println("a" < "b")',
        (REJECTED,),
    ),
    (
        's_pad',
        'println("7".padStart(3, "0"))',
        ('007',),
    ),
    (
        's_idx',
        'println("hello".indexOf("l"))\n'
        'println("hello".indexOf("z"))',
        ('2\n-1',),
    ),
    (
        'n_div0',
        'val z = 0\n'
        'println(1 / z)',
        (RAISES,),
    ),
    (
        'n_mod0',
        'val z = 0\n'
        'println(1 % z)',
        (RAISES,),
    ),
    (
        'n_neg',
        'println(-7 / 2)\n'
        'println(-7 % 3)',
        ('-3\n-1',),
    ),
    (
        'n_prec',
        'println(2 + 3 * 4 - 6 / 2)\n'
        'println((2 + 3) * 4)\n'
        'println(-2 * -3)\n'
        'println(10 - 3 - 2)',
        ('11\n20\n6\n5',),
    ),
    (
        'n_minint',
        'val a = -9223372036854775807 - 1\n'
        'val b = -1\n'
        'println(a / b != 5)',
        ('true',),
    ),
    (
        'n_minint_mod',
        'val a = -9223372036854775807 - 1\n'
        'val b = -1\n'
        'println(a % b)',
        ('0',),
    ),
    (
        'n_incdec',
        'var a = 5\n'
        'val b = a++\n'
        'val d = ++a\n'
        'println("${a} ${b} ${d}")',
        ('7 5 7',),
    ),
    (
        'n_float_int',
        'val x: Float = 3\n'
        'println(x + 1 == 4.0)',
        ('true',),
    ),
    (
        'n_toint',
        'println((-2.7).toInt())',
        ('-2',),
    ),
    (
        'n_bool_logic',
        'fun t(s: String): Bool { println(s)\n'
        ' return true }\n'
        'println(false && t("no"))\n'
        'println(true || t("no"))\n'
        'println(true && t("yes"))',
        ('false\ntrue\nyes\ntrue',),
    ),
    (
        'n_not_prec',
        'val a = false\n'
        'println(!a && !a)\n'
        'println(!(a || !a))',
        ('true\nfalse',),
    ),
    (
        'n_cmp_chain',
        'val a = 5\n'
        'println(a > 1 && a < 10 || a == 0)',
        ('true',),
    ),
    (
        'n_pm',
        'var a = 10\n'
        'a -= 3\n'
        'a *= 4\n'
        'a /= 5\n'
        'a %= 3\n'
        'println(a)',
        ('2',),
    ),
    (
        'a_oob',
        'val a = [1]\n'
        'println(a[3])',
        (RAISES,),
    ),
    (
        'a_set',
        'val a = [1, 2]\n'
        'a[1] = 9\n'
        'a.add(3)\n'
        'println(a)\n'
        'println(a.size())',
        ('[1, 9, 3]\n3',),
    ),
    (
        'a_set_oob',
        'val a = [1]\n'
        'a[2] = 3\n'
        'println(a)',
        (RAISES,),
    ),
    (
        'a_opassign',
        'val a = [1, 2]\n'
        'a[0] += 5\n'
        'a[1]++\n'
        'println(a)',
        ('[6, 3]',),
    ),
    (
        'a_nested',
        'val a = [[1, 2], [3]]\n'
        'a[1].add(4)\n'
        'println(a[1][1] + a[0].size())',
        ('6',),
    ),
    (
        'a_alias',
        'val a = [1]\n'
        'val b = a\n'
        'b.add(2)\n'
        'println(a)',
        ('[1, 2]',),
    ),
    (
        'a_empty_type',
        'val a: Array<String> = []\n'
        'a.add("x")\n'
        'println(a)',
        ('[x]',),
    ),
    (
        'a_wrong_type',
        'val a = [1, 2]\n'
        'a.add("x")',
        (REJECTED,),
    ),
    (
        'a_hof',
        'val a = [5, 3, 8]\n'
        'println(a.filter { |x| x > 3 }.map { |x| x * 2 }.sum())\n'
        'println(a.sorted())\n'
        'println(a)',
        ('26\n[3, 5, 8]\n[5, 3, 8]',),
    ),
    (
        'a_reduce_empty',
        'val a: Array<Int> = []\n'
        'println(a.reduce { |x, y| x + y })',
        (RAISES,),
    ),
    (
        'a_first_empty',
        'val a: Array<Int> = []\n'
        'println(a.firstOrNull())\n'
        'println(a.first())',
        (RAISES,),
    ),
    (
        'a_fold',
        'println([1, 2, 3].fold(10) { |s, x| s + x })',
        ('16',),
    ),
    (
        'a_mod_in_for',
        'val a = [1, 2, 3]\n'
        'var n = 0\n'
        'for (x in a) { n += x\n'
        ' if (x == 1) { a.add(4) } }\n'
        'println(n > 5)',
        ('true',),
    ),
    (
        'a_rm_in_for',
        'val a = [1, 2, 3, 4]\n'
        'var n = 0\n'
        'for (x in a) { n += 1\n'
        ' a.removeAt(0) }\n'
        'println(n > 0)',
        ('true',),
    ),
    (
        'a_obj_drop',
        'class P(val n: Int)\n'
        'val a = [P(1), P(2)]\n'
        'for (x in a) { a.clear()\n'
        ' println(x.n)\n'
        ' break }',
        ('1',),
    ),
    (
        'a_self_ref',
        'class N(var c: Array<N>)\n'
        'val a = N([])\n'
        'a.c.add(a)\n'
        'println(a.c[0].c.size())',
        ('1',),
    ),
    (
        'a_in',
        'println(2 in [1, 2])\n'
        'println(5 !in [1, 2])',
        ('true\ntrue',),
    ),
    (
        'a_distinct',
        'println([1, 2, 1, 3].distinct())\n'
        'println([1, 2, 3].take(2))\n'
        'println([1, 2, 3].drop(5))',
        ('[1, 2, 3]\n[1, 2]\n[]',),
    ),
    (
        'a_groupby',
        'val g = [1, 2, 3].groupBy { |x| x % 2 }\n'
        'println(g[1])',
        ('[1, 3]',),
    ),
    (
        'a_slice',
        'println([1, 2, 3, 4].slice(1, 3))',
        ('[2, 3]',),
    ),
    (
        'a_removeat_oob',
        'val a = [1]\n'
        'a.removeAt(5)\n'
        'println(a)',
        (RAISES,),
    ),
    (
        'a_map_types',
        'val a: Array<Any> = [1, "x", true, null ?: 2.5]\n'
        'println(a[1])',
        ('x',),
    ),
    (
        'm_basic',
        'val m = Map<String, Int>()\n'
        'm["a"] = 1\n'
        'm["b"] = 2\n'
        'm["a"] = 5\n'
        'println(m["a"])\n'
        'println(m.size())\n'
        'println(m["zz"])',
        ('5\n2\nnull',),
    ),
    (
        'm_null_arith',
        'val m = Map<String, Int>()\n'
        'println(m["a"] + 1)',
        (REJECTED,),
    ),
    (
        'm_elvis',
        'val m = Map<String, Int>()\n'
        'm["a"] = (m["a"] ?: 0) + 1\n'
        'm["a"] = (m["a"] ?: 0) + 1\n'
        'println(m["a"])',
        ('2',),
    ),
    (
        'm_for',
        'val m = mapOf("a" to 1, "b" to 2)\n'
        'var s = 0\n'
        'for ((k, v) in m) { s += v }\n'
        'println(s)',
        ('3',),
    ),
    (
        'm_clear_in_for',
        'val m = mapOf(1 to "a", 2 to "b", 3 to "c")\n'
        'var n = 0\n'
        'for ((k, v) in m) { m.clear()\n'
        ' println(v)\n'
        ' break }',
        ('a',),
    ),
    (
        'm_key_obj',
        'class K(val n: Int)\n'
        'val m = Map<K, Int>()\n'
        'val k = K(1)\n'
        'm[k] = 5\n'
        'println(m[k])',
        ('5',),
    ),
    (
        'm_assert',
        'val m = mapOf("a" to 1)\n'
        'println(m["b"]! + 1)',
        (RAISES,),
    ),
    (
        'm_assert_var',
        'val m = mapOf("a" to 1)\n'
        'val x: Int = m["b"]!\n'
        'println(x)',
        (RAISES,),
    ),
    (
        'st_basic',
        'val s = Set<Int>()\n'
        's.add(1)\n'
        's.add(1)\n'
        'println(s.size())\n'
        'println(s.contains(1))',
        ('1\ntrue',),
    ),
    (
        'st_clear_in_for',
        'val s = Set<String>()\n'
        's.add("q")\n'
        's.add("w")\n'
        'for (x in s) { s.clear()\n'
        ' println(x.length())\n'
        ' break }',
        ('1',),
    ),
    (
        'k_super',
        'class A() { fun s(): String = "A" }\n'
        'class B extends A { constructor() { super() }\n'
        ' @override\n'
        ' fun s(): String = "B" + super.s() }\n'
        'val a: A = B()\n'
        'println(a.s())',
        ('BA',),
    ),
    (
        'k_super3',
        'class A() { fun s(): String = "A" }\n'
        'class B extends A { constructor() { super() }\n'
        ' @override\n'
        ' fun s(): String = "B" + super.s() }\n'
        'class D extends B { constructor() { super() }\n'
        ' @override\n'
        ' fun s(): String = "D" + super.s() }\n'
        'val a: A = D()\n'
        'println(a.s())',
        ('DBA',),
    ),
    (
        'k_static',
        'class A { static val N = 3\n'
        ' static fun f(): Int = N * 2 }\n'
        'println(A.f() + A.N)',
        ('9',),
    ),
    (
        'k_static_var',
        'class A { static var n = 0\n'
        ' fun inc() { A.n += 1 } }\n'
        'val a = A()\n'
        'a.inc()\n'
        'A().inc()\n'
        'println(A.n)',
        ('2',),
    ),
    (
        'k_private',
        'class A { private val x = 1 }\n'
        'println(A().x)',
        (REJECTED,),
    ),
    (
        'k_private_fun',
        'class A { private fun f(): Int = 1 }\n'
        'println(A().f())',
        (REJECTED,),
    ),
    (
        'k_protected',
        'class A { protected val x = 1 }\n'
        'println(A().x)',
        (REJECTED,),
    ),
    (
        'k_default',
        'class P(val n: String, val a: Int = 18)\n'
        'println(P("x").a)\n'
        'println(P(a = 3, n = "y").n)',
        ('18\ny',),
    ),
    (
        'k_default_ref',
        'fun f(a: Int, b: Int = a + 1): Int = a * b\n'
        'println(f(3))',
        ('12',),
    ),
    (
        'k_init_order',
        'class A(val x: Int) { val y = x * 2\n'
        ' val z = y + 1 }\n'
        'println(A(3).z)',
        ('7',),
    ),
    (
        'k_use_before',
        'class A { val z = y + 1\n'
        ' val y = 2 }\n'
        'println(A().z)',
        (REJECTED,),
    ),
    (
        'k_val_field',
        'class A(val x: Int)\n'
        'val a = A(1)\n'
        'a.x = 5',
        (REJECTED,),
    ),
    (
        'k_op',
        'class V(val x: Int) { @operator\n'
        ' fun plus(o: V): V = V(x + o.x) }\n'
        'println((V(1) + V(2)).x)',
        ('3',),
    ),
    (
        'k_ext',
        'fun Int.dbl(): Int = this * 2\n'
        'println(4.dbl())\n'
        'val s: String? = null\n'
        'println(s.isNullOrEmpty())',
        ('8\ntrue',),
    ),
    (
        'k_ext_null',
        'fun String?.orX(): String = this ?: "X"\n'
        'val s: String? = null\n'
        'println(s.orX())',
        ('X',),
    ),
    (
        'k_overload',
        'fun f(a: Int): String = "i"\n'
        'fun f(a: String): String = "s"\n'
        'fun f(a: Float): String = "f"\n'
        'println(f(1) + f("") + f(1.5))',
        ('isf',),
    ),
    (
        'k_this_ret',
        'class B { var n = 0\n'
        ' fun a(): B { n += 1\n'
        ' return this } }\n'
        'println(B().a().a().a().n)',
        ('3',),
    ),
    (
        'k_recursion',
        'fun fib(n: Int): Int = if (n < 2) n else fib(n - 1) + fib(n - 2)\n'
        'println(fib(15))',
        ('610',),
    ),
    (
        'k_mutual',
        'fun e(n: Int): Bool = if (n == 0) true else o(n - 1)\n'
        'fun o(n: Int): Bool = if (n == 0) false else e(n - 1)\n'
        'println(e(10))',
        ('true',),
    ),
    (
        'k_deep',
        'fun d(n: Int): Int { return d(n + 1) }\n'
        'println(d(0))',
        (RAISES,),
    ),
    (
        'k_is',
        'class A()\n'
        'class B extends A { constructor() { super() }\n'
        ' val q = 4 }\n'
        'val a: A = B()\n'
        'if (a is B) { println(a.q) }\n'
        'println(a !is B)',
        ('4\nfalse',),
    ),
    (
        'k_as_bad',
        'class A()\n'
        'class B extends A { constructor() { super() }\n'
        ' val q = 4 }\n'
        'val a: A = A()\n'
        'val b = a as B\n'
        'println(b.q)',
        (RAISES,),
    ),
    (
        'k_as_safe',
        'val a: Any = "s"\n'
        'val b = a as? Int\n'
        'println(b)',
        ('null',),
    ),
    (
        'k_dup_field',
        'class A { val x = 1\n'
        ' val x = 2 }',
        (REJECTED,),
    ),
    (
        'k_dup_fun',
        'fun f(): Int = 1\n'
        'fun f(): Int = 2\n'
        'println(f())',
        (REJECTED,),
    ),
    (
        'k_cycle',
        'class A extends B { constructor() { super() } }\n'
        'class B extends A { constructor() { super() } }\n'
        'println(1)',
        (REJECTED,),
    ),
    (
        'k_self',
        'class A extends A { constructor() { super() } }\n'
        'println(1)',
        (REJECTED,),
    ),
    (
        'k_missing_ret',
        'fun f(a: Int): Int { if (a > 0) { return 1 } }\n'
        'println(f(0))',
        (REJECTED,),
    ),
    (
        'k_noinit',
        'class A { val x: Int }\n'
        'println(A().x)',
        (REJECTED,),
    ),
    (
        'k_lateinit',
        'class A { lateinit var s: String }\n'
        'println(A().s)',
        (RAISES,),
    ),
    (
        'k_ctor_noassign',
        'class A { val x: Int\n'
        ' constructor(b: Bool) { if (b) { this.x = 1 } } }\n'
        'println(A(false).x)',
        (REJECTED,),
    ),
    (
        'k_throw_ctor',
        'class A { var n = 0\n'
        ' constructor(b: Bool) { if (b) { throw Exception("c") }\n'
        ' this.n = 4 } }\n'
        'try { A(true) } catch (e: Exception) { println(e.message) }\n'
        'println(A(false).n)',
        ('c\n4',),
    ),
    (
        'e_when',
        'enum S { A, B }\n'
        'fun f(s: S): Int = when (s) { S.A -> 1\n'
        ' S.B -> 2\n'
        ' else -> 3 }\n'
        'println(f(S.B))',
        ('2',),
    ),
    (
        'e_eq',
        'enum S { A, B }\n'
        'val x = S.A\n'
        'println(x == S.A)\n'
        'println(x == S.B)\n'
        'println(x != S.B)',
        ('true\nfalse\ntrue',),
    ),
    (
        'e_null',
        'enum S { A, B }\n'
        'val x: S? = null\n'
        'println(x == S.A)',
        ('false',),
    ),
    (
        'e_diff',
        'enum S { A }\n'
        'enum T { A }\n'
        'println(S.A == T.A)',
        (REJECTED,),
    ),
    (
        'e_print',
        'enum S { A, B }\n'
        'println("${S.B}" == S.B.toString())',
        ('true',),
    ),
    (
        'g_id',
        'fun <T> id(x: T): T = x\n'
        'println(id(3) + 1)\n'
        'println(id("a").length())',
        ('4\n1',),
    ),
    (
        'g_pair',
        'fun <A, B> mk(a: A, b: B): Pair<A, B> = Pair(a, b)\n'
        'val p = mk(1, "z")\n'
        'println("${p.first}${p.second}")',
        ('1z',),
    ),
    (
        'g_bad',
        'class Box<T>(val v: T)\n'
        'val b: Box<Int> = Box<String>("a")',
        (REJECTED,),
    ),
    (
        'g_nullable',
        'class Box<T>(val v: T)\n'
        'val b = Box<Int?>(null)\n'
        'println(b.v)',
        ('null',),
    ),
    (
        'g_nullable_use',
        'class Box<T>(val v: T)\n'
        'val b = Box<Int?>(null)\n'
        'println(b.v + 1)',
        (REJECTED,),
    ),
    (
        'g_nullable_len',
        'class Box<T>(val v: T)\n'
        'val b = Box<String?>(null)\n'
        'println(b.v.length())',
        (REJECTED,),
    ),
    (
        'g_arr_null',
        'val a: Array<String?> = ["a", null]\n'
        'println(a[1].length())',
        (REJECTED,),
    ),
    (
        'g_for_null',
        'val a: Array<String?> = [null]\n'
        'for (x in a) { println(x.length()) }',
        (REJECTED,),
    ),
    (
        'g_lambda_null',
        'val a: Array<String?> = [null]\n'
        'println(a.map { |x| x.length() })',
        (REJECTED,),
    ),
    (
        'g_constraint',
        'class A()\n'
        'class C<T: A>(val v: T)\n'
        'val c = C<Int>(1)',
        (REJECTED,),
    ),
    (
        'g_arr_cov',
        'class A()\n'
        'class B extends A { constructor() { super() } }\n'
        'val b: Array<B> = [B()]\n'
        'val a: Array<A> = b\n'
        'a.add(A())',
        (REJECTED,),
    ),
    (
        'z_elvis_chain',
        'val a: Int? = null\n'
        'val b: Int? = null\n'
        'println(a ?: b ?: 7)',
        ('7',),
    ),
    (
        'z_elvis_ret',
        'fun f(a: Int?): Int { val x = a ?: return -1\n'
        ' return x + 1 }\n'
        'println(f(null))\n'
        'println(f(4))',
        ('-1\n5',),
    ),
    (
        'z_elvis_throw',
        'fun f(a: Int?): Int { val x = a ?: throw Exception("n")\n'
        ' return x }\n'
        'try { f(null) } catch (e: Exception) { println(e.message) }',
        ('n',),
    ),
    (
        'z_let',
        'val a: String? = "q"\n'
        'a?.let { |x| println(x.length()) }',
        ('1',),
    ),
    (
        'z_chain',
        'class P(var q: P?, val n: Int)\n'
        'val p: P? = P(null, 3)\n'
        'println(p?.q?.n)\n'
        'println(p?.n)',
        ('null\n3',),
    ),
    (
        'z_safe_set',
        'class P(var n: Int)\n'
        'val p: P? = null\n'
        'p?.n = 5\n'
        'println(p)',
        ('null',),
    ),
    (
        'z_safe_noeval',
        'class P(var n: Int) { fun f(a: Int): Int = a }\n'
        'fun g(): Int { println("g")\n'
        ' return 1 }\n'
        'val p: P? = null\n'
        'println(p?.f(g()))',
        ('null',),
    ),
    (
        'z_force_chain',
        'class P(var q: P?, val n: Int)\n'
        'val p = P(null, 3)\n'
        'val x: Int = p.q?.n!\n'
        'println(x)',
        (RAISES,),
    ),
    (
        'z_force_paren',
        'class P(var q: P?, val n: Int)\n'
        'val p = P(null, 3)\n'
        'val x: Int = (p.q?.n)!\n'
        'println(x)',
        (RAISES,),
    ),
    (
        'z_force_if',
        'fun f(a: Int?): Int = (if (a == 3) a else null)!\n'
        'println(f(3))\n'
        'println(f(4))',
        (RAISES,),
    ),
    (
        'z_force_field',
        'class P(var q: P?, val n: Int)\n'
        'val p = P(null, 3)\n'
        'println(p.q!.n)',
        (RAISES,),
    ),
    (
        'z_arg',
        'fun f(a: Int): Int = a\n'
        'val x: Int? = 3\n'
        'println(f(x))',
        (REJECTED,),
    ),
    (
        'z_ret',
        'fun f(a: Int?): Int { return a }\n'
        'println(f(3))',
        (REJECTED,),
    ),
    (
        'z_lambda_arg',
        'val f = { x: Int -> x + 1 }\n'
        'val n: Int? = null\n'
        'println(f(n))',
        (REJECTED,),
    ),
    (
        'z_field_cast',
        'class P(var q: P?, val n: Int)\n'
        'val p = P(P(null, 1), 3)\n'
        'if (p.q != null) { p.q = null\n'
        ' println(p.q.n) }',
        (REJECTED,),
    ),
    (
        'z_field_cast_fn',
        'class P(var q: P?, val n: Int) { fun z() { q = null } }\n'
        'val p = P(P(null, 1), 3)\n'
        'if (p.q != null) { p.z()\n'
        ' println(p.q.n) }',
        (REJECTED, RAISES),
    ),
    (
        'z_capture_cast',
        'var a: String? = "x"\n'
        'val f = { a = null }\n'
        'if (a != null) { f()\n'
        ' println(a.length()) }',
        (REJECTED, RAISES),
    ),
    (
        'z_while_cast',
        'class N(val v: Int, var nx: N?)\n'
        'var c: N? = N(1, N(2, null))\n'
        'var s = 0\n'
        'while (c != null) { s += c.v\n'
        ' c = c.nx }\n'
        'println(s)',
        ('3',),
    ),
    (
        'z_or_cast',
        'val a: String? = null\n'
        'if (a == null || a.length() == 0) { println("e") }',
        ('e',),
    ),
    (
        'z_or_bad',
        'val a: String? = null\n'
        'if (a != null || a.length() == 0) { println("e") }',
        (REJECTED,),
    ),
    (
        'z_and_not',
        'val a: String? = "x"\n'
        'if (!(a == null)) { println(a.length()) }',
        ('1',),
    ),
    (
        'x_order',
        'fun f(): Int { try { println("t")\n'
        ' return 1 } finally { println("f") } }\n'
        'println(f())',
        ('t\nf\n1',),
    ),
    (
        'x_fin_over',
        'fun f(): Int { try { return 1 } finally { return 2 } }\n'
        'println(f())',
        ('2',),
    ),
    (
        'x_fin_mut',
        'fun f(): Int { var a = 1\n'
        ' try { return a } finally { a = 9 } }\n'
        'println(f())',
        ('1',),
    ),
    (
        'x_nested',
        'try { try { throw Exception("a") } finally { println("f") } } catch (e: Exception) { println(e.message) }',
        ('f\na',),
    ),
    (
        'x_rethrow',
        'try { try { throw Exception("a") } catch (e: Exception) { throw Exception(e.message + "b") } } catch (e: Exception) { println(e.message) }',
        ('ab',),
    ),
    (
        'x_types',
        'class E1 extends Exception { constructor(m: String) { super(m) } }\n'
        'class E2 extends Exception { constructor(m: String) { super(m) } }\n'
        'try { throw E2("q") } catch (e: E1) { println("1") } catch (e: E2) { println("2") }',
        ('2',),
    ),
    (
        'x_uncaught_type',
        'class E1 extends Exception { constructor(m: String) { super(m) } }\n'
        'try { try { throw Exception("q") } catch (e: E1) { println("1") } } catch (e: Exception) { println("o") }',
        ('o',),
    ),
    (
        'x_expr',
        'val a = try { "x".toInt() } catch (e: Exception) { -1 }\n'
        'println(a)',
        ('-1',),
    ),
    (
        'x_in_loop',
        'var n = 0\n'
        'for (i in 0..<5) { try { if (i % 2 == 0) { throw Exception("") }\n'
        ' n += i } catch (e: Exception) { n += 10 } }\n'
        'println(n)',
        ('34',),
    ),
    (
        'x_cont_loop',
        'var n = 0\n'
        'for (i in 0..<5) { try { if (i == 2) { continue }\n'
        ' n += i } catch (e: Exception) { n += 10 } }\n'
        'println(n)',
        ('8',),
    ),
    (
        'x_break_catch',
        'for (i in 0..<5) { try { throw Exception("") } catch (e: Exception) { if (i == 2) { break }\n'
        ' println(i) } }\n'
        'println("z")',
        ('0\n1\nz',),
    ),
    (
        'x_lambda',
        'try { [1, 2].forEach { |x| if (x == 2) { throw Exception("l${x}") }\n'
        ' println(x) } } catch (e: Exception) { println(e.message) }',
        ('1\nl2',),
    ),
    (
        'x_in_map',
        'val r = try { [1, 2].map { |x| if (x == 2) { throw Exception("m") }\n'
        ' x } } catch (e: Exception) { [0] }\n'
        'println(r)',
        ('[0]',),
    ),
    (
        'x_in_sort',
        'try { ["b", "a"].sortedBy { |x| throw Exception("s")\n'
        ' 1 } } catch (e: Exception) { println(e.message) }',
        ('s',),
    ),
    (
        'x_fin_clo_ret',
        'fun f(p: Int): Int { try { return p } finally { val g = { x: Int -> p + x }\n'
        ' println(g(1)) } }\n'
        'println(f(1))',
        ('2\n1',),
    ),
    (
        'x_fin_clo_ret_loop',
        'fun f(p: Int): Int { for (i in 0..<3) { try { if (i == 1) { return p } } finally { val g = { x: Int -> p + i }\n'
        ' println(g(1)) } }\n'
        ' return 0 }\n'
        'println(f(5))',
        ('5\n6\n5',),
    ),
    (
        'l_counter',
        'fun mk(): () -> Int { var n = 0\n'
        ' return { n += 1\n'
        ' n } }\n'
        'val a = mk()\n'
        'val b = mk()\n'
        'a()\n'
        'a()\n'
        'println("${a()} ${b()}")',
        ('3 1',),
    ),
    (
        'l_shared',
        'fun f(): Int { var n = 0\n'
        ' val i = { n += 1 }\n'
        ' i()\n'
        ' i()\n'
        ' n += 10\n'
        ' return n }\n'
        'println(f())',
        ('12',),
    ),
    (
        'l_nested3',
        'fun f(): Int { var n = 1\n'
        ' val a = { val b = { val c = { n *= 2 }\n'
        ' c()\n'
        ' c() }\n'
        ' b() }\n'
        ' a()\n'
        ' return n }\n'
        'println(f())',
        ('4',),
    ),
    (
        'l_param',
        'fun ap(f: (Int) -> Int, x: Int): Int = f(f(x))\n'
        'println(ap({ x: Int -> x * 3 }, 2))',
        ('18',),
    ),
    (
        'l_arr',
        'fun f() { val fs: Array<() -> Int> = []\n'
        ' for (i in 0..<3) { fs.add({ i * 10 }) }\n'
        ' for (g in fs) { println(g()) } }\n'
        'f()',
        ('0\n10\n20',),
    ),
    (
        'l_arity',
        'val f = { x: Int -> x }\n'
        'println(f(1, 2))',
        (REJECTED,),
    ),
    (
        'l_argtype',
        'val f = { x: Int -> x }\n'
        'println(f("a"))',
        (REJECTED,),
    ),
    (
        'l_this',
        'class A(val n: Int) { fun g(): () -> Int = { n + 1 } }\n'
        'println(A(4).g()())',
        ('5',),
    ),
    (
        'l_rec',
        'class R { var f: ((Int) -> Int)? = null }\n'
        'val r = R()\n'
        'r.f = { x: Int -> if (x == 0) 0 else x + r.f!(x - 1) }\n'
        'println(r.f!(3))',
        ('6',),
    ),
    (
        'l_trailing',
        'fun rep(n: Int, f: (Int) -> Void) { for (i in 0..<n) { f(i) } }\n'
        'rep(2) { |i| println(i) }',
        ('0\n1',),
    ),
    (
        'f_step',
        'var r = ""\n'
        'for (i in 0..10 step 4) { r += "${i} " }\n'
        'println(r.trim())',
        ('0 4 8',),
    ),
    (
        'f_until',
        'var n = 0\n'
        'for (i in 0 until 5) { n += i }\n'
        'println(n)',
        ('10',),
    ),
    (
        'f_empty',
        'for (i in 5..<2) { println(i) }\n'
        'println("e")',
        ('e',),
    ),
    (
        'f_loopvar',
        'for (i in 0..<3) { var j = i\n'
        ' j += 5\n'
        ' if (i == 2) { println(j) } }',
        ('7',),
    ),
    (
        'f_cfor',
        'var n = 0\n'
        'for (var i = 0; i < 5; i++) { if (i == 3) { continue }\n'
        ' n += i }\n'
        'println(n)',
        ('7',),
    ),
    (
        'f_nested_brk',
        'var n = 0\n'
        'for (i in 0..<3) { for (j in 0..<3) { if (j == 1) { break }\n'
        ' n += 1 } }\n'
        'println(n)',
        ('3',),
    ),
    (
        'f_when_range',
        'fun g(x: Int): String = when (x) { in 0..5 -> "a"\n'
        ' in 6..9 -> "b"\n'
        ' else -> "c" }\n'
        'println(g(5) + g(6) + g(10))',
        ('abc',),
    ),
    (
        'f_when_none',
        'val x = 5\n'
        'when { x > 9 -> println("a")\n'
        ' x > 3 -> println("b")\n'
        ' else -> println("c") }',
        ('b',),
    ),
    (
        'f_when_is',
        'fun g(x: Any): String = when (x) { is Int -> "i"\n'
        ' is String -> "s"\n'
        ' else -> "?" }\n'
        'println(g(1) + g("") + g(true))',
        ('is?',),
    ),
    (
        'f_when_str',
        'val s = "b"\n'
        'println(when (s) { "a" -> 1\n'
        ' "b" -> 2\n'
        ' else -> 3 })',
        ('2',),
    ),
    (
        'f_when_multi',
        'val s = 4\n'
        'println(when (s) { 1, 2 -> "x"\n'
        ' 3, 4 -> "y"\n'
        ' else -> "z" })',
        ('y',),
    ),
    (
        'f_if_expr',
        'val a = 3\n'
        'val b = if (a > 2) "x" else "y"\n'
        'println(b)',
        ('x',),
    ),
    (
        'f_shadow',
        'val a = 1\n'
        'if (true) { val a = 2\n'
        ' println(a) }\n'
        'println(a)',
        ('2\n1',),
    ),
    (
        'f_scope',
        'if (true) { val z = 2 }\n'
        'println(z)',
        (REJECTED,),
    ),
    (
        'f_break_out',
        'break',
        (REJECTED,),
    ),
    (
        'd_pair',
        'val (a, b) = Pair(1, "x")\n'
        'println("${a}${b}")',
        ('1x',),
    ),
    (
        'd_swap',
        'var a = 1\n'
        'var b = 2\n'
        'val t = a\n'
        'a = b\n'
        'b = t\n'
        'println("${a} ${b}")',
        ('2 1',),
    ),
]

KNOWN_BUGS: dict[str, str] = {
    's_bool_interp': "Bool trong chuỗi nội suy in ra 1/0 thay vì true/false",
    's_bool_plus': "Bool cộng vào chuỗi in ra 1/0 thay vì true/false",
    's_plus_bool': "Bool cộng vào chuỗi in ra 1/0 thay vì true/false",
    's_toint_over': "toIntOrNull trả số lớn nhất khi tràn thay vì null",
    'n_minint': "số Int nhỏ nhất chia cho -1 làm sập tiến trình",
    'n_minint_mod': "số Int nhỏ nhất chia dư cho -1 làm sập tiến trình",
    'k_super': "gọi super.f() bên trong chính hàm ghi đè f bị từ chối",
    'k_super3': "gọi super.f() bên trong chính hàm ghi đè f bị từ chối",
    'k_default_ref': "giá trị mặc định không dùng được tham số đứng trước",
    'k_val_field': "gán được trường 'val' từ bên ngoài lớp",
    'k_ext_null': "'this ?: x' trong hàm mở rộng của kiểu nullable trả null",
    'k_noinit': "trường không có giá trị ban đầu chỉ báo lỗi lúc chạy",
    'k_ctor_noassign': "trường không được gán trong hàm tạo chỉ báo lỗi lúc chạy",
    'e_print': "nội suy giá trị enum vào chuỗi bị từ chối",
    'g_lambda_null': "lambda nhận phần tử null của Array<T?> như giá trị khác null rồi sập máy ảo",
    'z_safe_set': "gán qua '?.' bị từ chối",
    'l_rec': "không gọi được trường hàm nullable bằng 'r.f!(x)'",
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
    got = REJECTED if compile_error else RAISES if exception else output.rstrip("\n")
    assert accepted != compile_error, code
    assert got in want, code


if __name__ == "__main__":
    _worker(int(sys.argv[1]))
