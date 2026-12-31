#include "test_support.hpp"

namespace AutolangTests {

void runLibraryTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([&](std::string_view msg) {
			ok = false;
			std::cerr << "UnicodeCase error: " << msg << "\n";
		});

		std::string script =
		    u8"val s1 = \"L\u1EA8U \u00C1o \u0110\u01AF\u1EDCNG\"\n"
		    u8"val s2 = \"l\u1EA9u \u00E1o\"\n"
		    u8"assert(s1.toLowerCase() == \"l\u1EA9u \u00E1o \u0111\u01B0\u1EDDng\", \"Vietnamese toLowerCase\")\n"
		    u8"assert(s2.toUpperCase() == \"L\u1EA8U \u00C1O\", \"Vietnamese toUpperCase\")\n"
		    u8"assert(\"\u0110\u0102NG K\u00DD\".toLowerCase() == \"\u0111\u0103ng k\u00FD\", \"D-stroke toLowerCase\")\n"
		    u8"assert(\"\u0111\u0103ng k\u00FD\".toUpperCase() == \"\u0110\u0102NG K\u00DD\", \"d-stroke toUpperCase\")\n"
		    u8"assert(\"\u03A3\u039F\u03A6\u0399\u0391\".toLowerCase() == \"\u03C3\u03BF\u03C6\u03B9\u03B1\", \"Greek simple toLowerCase\")\n"
		    u8"assert(\"\u03C3\u03BF\u03C6\u03AF\u03B1\".toUpperCase() == \"\u03A3\u039F\u03A6\u038A\u0391\", \"Greek toUpperCase\")\n"
		    u8"assert(\"\u041F\u0440\u0438\u0432\u0435\u0442\".toUpperCase() == \"\u041F\u0420\u0418\u0412\u0415\u0422\", \"Cyrillic toUpperCase\")\n"
		    u8"assert(\"\u041F\u0420\u0418\u0412\u0415\u0422\".toLowerCase() == \"\u043F\u0440\u0438\u0432\u0435\u0442\", \"Cyrillic toLowerCase\")\n"
		    u8"assert(\"Hello, World! 123\".toLowerCase() == \"hello, world! 123\", \"ASCII lower\")\n"
		    u8"assert(\"Hello, World! 123\".toUpperCase() == \"HELLO, WORLD! 123\", \"ASCII upper\")\n"
		    u8"assert(\"\U0001F525 L\u1EA8U 99 \u2764\uFE0F\".toLowerCase() == \"\U0001F525 l\u1EA9u 99 \u2764\uFE0F\", \"Emoji and digits untouched lower\")\n"
		    u8"assert(\"\U0001F525 l\u1EA9u 99 \u2764\uFE0F\".toUpperCase() == \"\U0001F525 L\u1EA8U 99 \u2764\uFE0F\", \"Emoji and digits untouched upper\")\n"
		    u8"assert(s1.toLowerCase().contains(\"\u0111\u01B0\u1EDDng\".toLowerCase()), \"contains after toLowerCase\")\n"
		    u8"assert(s1.contains(\"\u0111\u01B0\u1EDDng\", true), \"contains ignoreCase\")\n"
		    u8"assert(s1.startsWith(\"l\u1EA9u\", 0, true), \"startsWith ignoreCase\")\n"
		    u8"assert(s1.endsWith(\"\u0111\u01B0\u1EDDng\", true), \"endsWith ignoreCase\")\n"
		    u8"assert(\"\u0111\u0103ng k\u00FD\".capitalize() == \"\u0110\u0103ng k\u00FD\", \"capitalize Vietnamese\")\n"
		    u8"assert(\"\u0110\u0103ng k\u00FD\".decapitalize() == \"\u0111\u0103ng k\u00FD\", \"decapitalize Vietnamese\")\n";

		bool ran = comp.compileAndRun("unicode_case.al", script.c_str());
		if (!ran || comp.hasError() || comp.hasException()) {
			ok = false;
			std::cerr << "UnicodeCase failed: ran=" << ran
			          << " hasError=" << comp.hasError()
			          << " exc=" << comp.getException() << "\n";
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testUnicodeCase\n";
		} else {
			std::cerr << "Failed testUnicodeCase\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		struct ElvisCase {
			const char *name;
			const char *code;
			const char *expectedOut;
			bool expectCompileError;
			const char *expectedErrSubstr;
		};

		std::vector<ElvisCase> cases = {
			{
				"elvis_inferred_for_nonnull",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
)###",
				"a\n",
				false,
				nullptr
			},
			{
				"elvis_inferred_for_null",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = null
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
println(its.size)
)###",
				"0\n",
				false,
				nullptr
			},
			{
				"elvis_annotated_array",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
fun getNullBag(): Bag? = null
val bag = getBag("b")
val its: Array<It> = bag?.items ?: []
for (item in its) {
    println(item.pid)
}
val emptyIts: Array<It> = getNullBag()?.items ?: []
println(emptyIts.size)
)###",
				"a\n0\n",
				false,
				nullptr
			},
			{
				"elvis_direct_for_loop",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(ok: Bool): Bag? = if (ok) Bag([It("a", "x")]) else null
for (item in getBag(true)?.items ?: []) {
    println(item.pid)
}
var count = 0
for (item in getBag(false)?.items ?: []) {
    count++
}
println(count)
)###",
				"a\n0\n",
				false,
				nullptr
			},
			{
				"elvis_foreach_and_index",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
its.forEach { println(it.pid) }
println(its[0].pid)
fun takeIts(arr: Array<It>): Int = arr.size
println(takeIts(bag?.items ?: []))
)###",
				"a\na\n1\n",
				false,
				nullptr
			},
			{
				"elvis_zero_arg_intrinsics",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>, val tags: Set<It>, val byId: Map<String, It>)
fun getBag(ok: Bool): Bag? = if (ok) Bag([It("a", "x")], setOf(It("s", "y")), mapOf("k" to It("m", "z"))) else null
val l1 = getBag(true)?.items ?: listOf()
val l2 = getBag(true)?.items ?: mutableListOf()
val l3 = getBag(true)?.items ?: emptyList()
val l4 = getBag(true)?.items ?: listOfNotNull()
val s1 = getBag(true)?.tags ?: setOf()
val m1 = getBag(true)?.byId ?: mapOf()
val lEmpty = getBag(false)?.items ?: listOf()
val sEmpty = getBag(false)?.tags ?: setOf()
val mEmpty = getBag(false)?.byId ?: mapOf()
println("${l1[0].pid} ${l2[0].pid} ${l3[0].pid} ${l4[0].pid}")
for (it in s1) { println(it.pid) }
println("${m1["k"]!.pid} ${lEmpty.size} ${sEmpty.size} ${mEmpty.size}")
)###",
				"a a a a\ns\nm 0 0 0\n",
				false,
				nullptr
			},
			{
				"elvis_double_qmark_alias",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?? []
for (item in its) {
    println(item.pid)
}
)###",
				"a\n",
				false,
				nullptr
			},
			{
				"elvis_target_precedence_return_and_chained",
				R"###(
class Base(val pid: String)
class Sub extends Base {
    constructor(pid: String) {
        super(pid)
    }
}
fun getSubs(ok: Bool): Array<Sub>? = if (ok) [Sub("sub1")] else null
val xs: Array<Base> = getSubs(true) ?: []
val xsEmpty: Array<Base> = getSubs(false) ?: []
xsEmpty.add(Base("b"))
fun getItems(ok: Bool): Array<Base> = getSubs(ok) ?: []
fun countBases(arr: Array<Base>): Int = arr.size
val chained = getSubs(false) ?: getSubs(true) ?: []
println("${xs[0].pid} ${xsEmpty[0].pid} ${getItems(true)[0].pid} ${getItems(false).size} ${countBases(getItems(false))} ${chained[0].pid}")
)###",
				"sub1 b sub1 0 0 sub1\n",
				false,
				nullptr
			},
			{
				"elvis_non_empty_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its: Array<It> = bag?.items ?: [1]
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_non_empty_inferred_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: [1]
for (item in its) {
    println(item.pid)
}
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_missing_member_nope_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its = bag?.items ?: []
for (item in its) {
    println(item.nope)
}
)###",
				"",
				true,
				"cannot find member name 'nope' in class 'it'"
			},
			{
				"elvis_non_collection_left_no_target_error",
				R"###(
val x: Int? = null
val y = x ?: []
)###",
				"",
				true,
				"must be of compatible types"
			},
			{
				"elvis_typed_empty_intrinsic_mismatch_error",
				R"###(
data class It(val pid: String, val name: String)
class Bag(val items: Array<It>)
fun getBag(id: String): Bag? = Bag([It("a", "x")])
val bag = getBag("b")
val its: Array<It> = bag?.items ?: listOf<String>()
)###",
				"",
				true,
				"must be of compatible types"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			std::ostringstream captured;
			std::streambuf *oldCerr = std::cerr.rdbuf(captured.rdbuf());
			bool ran = false;
			try {
				ran = comp.compileAndRun(tc.name, tc.code);
			} catch (...) {
				std::cerr.rdbuf(oldCerr);
				throw;
			}
			std::cerr.rdbuf(oldCerr);

			std::string actualOut = captured.str();
			actualOut.erase(std::remove(actualOut.begin(), actualOut.end(), '\r'), actualOut.end());
			if (tc.expectCompileError) {
				std::string lowErrs = errs;
				std::transform(lowErrs.begin(), lowErrs.end(), lowErrs.begin(), ::tolower);
				bool hasSub = !tc.expectedErrSubstr || (lowErrs.find(tc.expectedErrSubstr) != std::string::npos);
				if (ran || !comp.hasError() || !hasSub) {
					ok = false;
					std::cerr << "ElvisEmpty expected compile error failed [" << tc.name << "]:\n"
					          << "  ran: " << ran << ", hasError: " << comp.hasError() << "\n"
					          << "  errs: " << errs << "\n";
				}
			} else {
				if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
					ok = false;
					std::cerr << "ElvisEmpty failed [" << tc.name << "]:\n"
					          << "  errs: " << errs << "\n"
					          << "  expected: " << tc.expectedOut << "\n"
					          << "  actual:   " << actualOut << "\n";
				}
			}
		}

		// P13 checkScript & typeOf checks for Elvis empty collection
		{
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});

			const std::string validCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its = bag?.items ?: []\n"
			    "its\n";
			auto chkOk = comp.checkScript(validCode);
			if (!chkOk.ok || !chkOk.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript valid failed\n";
			}

			// typeOf on `its` at line 6: `its` ends at col 3 (query col 4)
			auto tVar = comp.typeOf(validCode, 6, 4);
			if (!tVar.has_value() || tVar->name != "Array" || tVar->nullable ||
			    tVar->inputs.size() != 1 || tVar->inputs[0].name != "It" || tVar->inputs[0].nullable) {
				ok = false;
				std::cerr << "ElvisEmpty P13 typeOf(its) expected Array<It>, got "
				          << (tVar.has_value() ? tVar->name : "<null>") << "\n";
			}

			// typeOf on `bag?.items ?: []` at line 5: `val its = bag?.items ?: []` ends at col 25 (query col 26)
			auto tExpr = comp.typeOf(validCode, 5, 26);
			if (!tExpr.has_value() || tExpr->name != "Array" || tExpr->nullable ||
			    tExpr->inputs.size() != 1 || tExpr->inputs[0].name != "It" || tExpr->inputs[0].nullable) {
				ok = false;
				std::cerr << "ElvisEmpty P13 typeOf(elvis expr) expected Array<It>, got "
				          << (tExpr.has_value() ? tExpr->name : "<null>") << "\n";
			}

			// Negative checkScript: `item.nope` -> col points at `nope` and message mentions 'It', not 'Any'
			const std::string badMemberCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its = bag?.items ?: []\n"
			    "for (item in its) {\n"
			    "    println(item.nope)\n"
			    "}\n";
			auto chkBad = comp.checkScript(badMemberCode);
			if (chkBad.ok || chkBad.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript item.nope expected failure\n";
			} else {
				const auto &d = chkBad.diagnostics[0];
				if (d.line != 7 || d.col != 18 || d.endCol != 22 ||
				    d.message.find("'nope'") == std::string::npos ||
				    d.message.find("'It'") == std::string::npos ||
				    d.message.find("'Any'") != std::string::npos) {
					ok = false;
					std::cerr << "ElvisEmpty P13 checkScript item.nope diagnostic mismatch: line="
					          << d.line << " col=" << d.col << " msg=" << d.message << "\n";
				}
			}

			// Negative checkScript: `val its: Array<It> = bag?.items ?: [1]`
			const std::string badElemCode =
			    "data class It(val pid: String, val name: String)\n"
			    "class Bag(val items: Array<It>)\n"
			    "fun getBag(id: String): Bag? = Bag([It(\"a\", \"x\")])\n"
			    "val bag = getBag(\"b\")\n"
			    "val its: Array<It> = bag?.items ?: [1]\n";
			auto chkMismatch = comp.checkScript(badElemCode);
			if (chkMismatch.ok || chkMismatch.diagnostics.empty()) {
				ok = false;
				std::cerr << "ElvisEmpty P13 checkScript ?: [1] expected failure\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testElvisEmptyCollection\n";
		} else {
			std::cerr << "Failed testElvisEmptyCollection\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct FloatTruncCase {
			const char *name;
			const char *code;
		};
		const std::vector<FloatTruncCase> cases = {
			{
				"float_to_int_truncation_cases",
				R"###(
val f = 3.7
assert(f.toInt() == 3, "3.7.toInt() must truncate to 3")
assert(f.toLong() == 3, "3.7.toLong() must truncate to 3")
assert(f.toByte() == 3, "3.7.toByte() must truncate to 3")
assert(f.toShort() == 3, "3.7.toShort() must truncate to 3")
val ch = 65.9
assert(ch.toChar() == 65, "65.9.toChar() must truncate to 65")

val g = -3.7
assert(g.toInt() == -3, "-3.7.toInt() must truncate toward zero to -3")
assert(g.toLong() == -3, "-3.7.toLong() must truncate toward zero to -3")

val h = 2.5
assert(h.toInt() == 2, "2.5.toInt() must truncate to 2")
val nh = -2.5
assert(nh.toInt() == -2, "-2.5.toInt() must truncate toward zero to -2")

val smallPos = 0.99
assert(smallPos.toInt() == 0, "0.99.toInt() must truncate to 0")
val smallNeg = -0.99
assert(smallNeg.toInt() == 0, "-0.99.toInt() must truncate to 0")

assert((7.0 / 2.0).toInt() == 3, "(7.0 / 2.0).toInt() must be 3")
assert((-7.0 / 2.0).toInt() == -3, "(-7.0 / 2.0).toInt() must be -3")

val nanVal = (-1.0).sqrt()
assert(nanVal.isNaN(), "(-1.0).sqrt() must be NaN")
assert(nanVal.toInt() == 0, "NaN.toInt() must be 0")
assert(nanVal.toLong() == 0, "NaN.toLong() must be 0")

val implicitPos: Int = 3.7
assert(implicitPos == f.toInt(), "implicit Int assignment must match Float.toInt()")
)###"
			},
			{
				"float_rounding_and_other_to_int_preserved",
				R"###(
val f = 3.7
val g = -3.7
val h = 2.5
assert(f.roundToInt() == 4, "3.7.roundToInt() must stay 4")
assert(f.roundToLong() == 4, "3.7.roundToLong() must stay 4")
assert(g.roundToInt() == -4, "-3.7.roundToInt() must stay -4")
assert(h.roundToInt() == 3, "2.5.roundToInt() must stay 3")

assert(f.round() == 4.0, "3.7.round() must stay 4.0")
assert(f.truncate() == 3.0, "3.7.truncate() must stay 3.0")
assert(g.truncate() == -3.0, "-3.7.truncate() must stay -3.0")
assert(f.floor() == 3.0, "3.7.floor() must stay 3.0")
assert(g.floor() == -4.0, "-3.7.floor() must stay -4.0")
assert(f.ceil() == 4.0, "3.7.ceil() must stay 4.0")
assert(g.ceil() == -3.0, "-3.7.ceil() must stay -3.0")

val iv: Int = 42
assert(iv.toInt() == 42, "Int.toInt() must stay 42")
val sv: String = "42"
assert(sv.toInt() == 42, "String.toInt() must stay 42")
val cv: Char = 'A'
assert(cv.toInt() == 65, "Char.toInt() must stay 65")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "FloatToIntTruncate failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testFloatToIntTruncate\n";
		} else {
			std::cerr << "Failed testFloatToIntTruncate\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct FloatLiteralMemberCase {
			const char *name;
			const char *code;
		};
		const std::vector<FloatLiteralMemberCase> cases = {
			{
				"float_literal_member_calls",
				R"###(
assert(3.7.toInt() == 3, "3.7.toInt() must be 3")
assert((3.7).toInt() == 3, "(3.7).toInt() must be 3")
assert(2.5.toString() == "2.500000", "2.5.toString() must work")
assert((-1.5).toInt() == -1, "(-1.5).toInt() must be -1")
assert(3.7.roundToInt() == 4, "3.7.roundToInt() must be 4")
assert(1e2.toInt() == 100, "1e2.toInt() must be 100")
assert(1.5e1.toInt() == 15, "1.5e1.toInt() must be 15")
)###"
			},
			{
				"range_syntax_preserved",
				R"###(
val r = 1..3
var sum1 = 0
for (i in r) {
    sum1 += i
}
assert(sum1 == 6, "val r = 1..3 sum must be 6")

var sum2 = 0
for (i in 1..3) {
    sum2 += i
}
assert(sum2 == 6, "for (i in 1..3) sum must be 6")

var sum3 = 0
for (i in 1..5) {
    sum3 += i
}
assert(sum3 == 15, "1..5 sum must be 15")

var sum4 = 0
for (i in 1..<4) {
    sum4 += i
}
assert(sum4 == 6, "1..<4 sum must be 6")
)###"
			}
		};

		for (const auto &tc : cases) {
			Autolang::ACompiler comp;
			std::string errs;
			comp.setOnError([&errs](std::string_view msg) {
				errs += std::string(msg) + "\n";
			});
			bool ran = comp.compileAndRun(tc.name, tc.code);
			if (!ran || comp.hasError() || comp.hasException()) {
				ok = false;
				std::cerr << "FloatLiteralMember failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		// Invalid double-dot decimal literals must still be rejected by lexer
		const char *invalidCases[] = {
			"val x = 3.7.2",
			"val y = 1e2.5"
		};
		for (const char *badCode : invalidCases) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			bool compiled = comp.compile("invalid_float_literal.atl", badCode);
			if (compiled && !comp.hasError()) {
				ok = false;
				std::cerr << "FloatLiteralMember expected compile error for: " << badCode << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testFloatLiteralMember\n";
		} else {
			std::cerr << "Failed testFloatLiteralMember\n";
		}
	}

#ifndef NO_INCLUDE_LIBS_HTTP
	// Regression test: Http.getAll preserves input ordering even when URLs are blocked
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setAllowedDomainsRules({
		    Autolang::AllowRule(Autolang::AllowRuleType::PLAIN_PREFIX, "allowed-"),
		});
		std::string code =
		    "@import(\"std/http\")\n"
		    "val urls = <String>[\n"
		    "    \"http://allowed-a.invalid/1\",\n"
		    "    \"http://blocked-b.invalid/2\",\n"
		    "    \"http://allowed-c.invalid/3\"\n"
		    "]\n"
		    "val res = Http.getAll(urls, 500)\n"
		    "assert(res.size() == 3)\n"
		    "assert(res[0].url.contains(\"allowed-a.invalid\"))\n"
		    "assert(res[0].status != 403)\n"
		    "assert(res[1].url.contains(\"blocked-b.invalid\"))\n"
		    "assert(res[1].status == 403)\n"
		    "assert(res[1].ok == false)\n"
		    "assert(res[1].body.contains(\"SecurityError\"))\n"
		    "assert(res[2].url.contains(\"allowed-c.invalid\"))\n"
		    "assert(res[2].status != 403)\n"
		    "val urls2 = <String>[\n"
		    "    \"http://blocked-1.invalid/a\",\n"
		    "    \"http://allowed-2.invalid/b\",\n"
		    "    \"http://blocked-3.invalid/c\",\n"
		    "    \"http://allowed-4.invalid/d\"\n"
		    "]\n"
		    "val res2 = Http.getAll(urls2, 500)\n"
		    "assert(res2.size() == 4)\n"
		    "assert(res2[0].status == 403 && res2[0].url.contains(\"blocked-1.invalid\"))\n"
		    "assert(res2[1].status != 403 && res2[1].url.contains(\"allowed-2.invalid\"))\n"
		    "assert(res2[2].status == 403 && res2[2].url.contains(\"blocked-3.invalid\"))\n"
		    "assert(res2[3].status != 403 && res2[3].url.contains(\"allowed-4.invalid\"))\n"
		    "val emptyRes = Http.getAll(<String>[], 500)\n"
		    "assert(emptyRes.size() == 0)\n";
		if (!comp.runSource(code, "http_get_all_order.atl",
		                    Autolang::LibraryConfig(false, true, true))) {
			ok = false;
			std::cerr << "HttpGetAllOrdering failed: " << comp.getLastError()
			          << " exc=" << comp.getException() << "\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testHttpGetAllOrdering\n";
		} else {
			std::cerr << "Failed testHttpGetAllOrdering\n";
		}
	}
#endif

	// Regression test: Set<Float> and Set<Object> union/intersect/difference
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::string code =
		    "class Item(val id: Int)\n"
		    "val f1: Set<Float> = setOf(1.5, 2.5, 3.5)\n"
		    "val f2: Set<Float> = setOf(2.5, 4.5)\n"
		    "val fu = f1.union(f2)\n"
		    "val fi = f1.intersect(f2)\n"
		    "val fd = f1.difference(f2)\n"
		    "assert(fu.size() == 4)\n"
		    "assert(fi.size() == 1 && fi.contains(2.5))\n"
		    "assert(fd.size() == 2 && fd.contains(1.5) && fd.contains(3.5))\n"
		    "val a = Item(1)\n"
		    "val b = Item(2)\n"
		    "val c = Item(3)\n"
		    "val o1: Set<Item> = setOf(a, b)\n"
		    "val o2: Set<Item> = setOf(b, c)\n"
		    "val ou = o1.union(o2)\n"
		    "val oi = o1.intersect(o2)\n"
		    "val od = o1.difference(o2)\n"
		    "assert(ou.size() == 3)\n"
		    "assert(oi.size() == 1 && oi.contains(b))\n"
		    "assert(od.size() == 1 && od.contains(a))\n";
		if (!comp.runSource(code, "set_float_object_ops.atl",
		                    Autolang::LibraryConfig(false, true, true))) {
			ok = false;
			std::cerr << "SetFloatAndObjectOps failed: " << comp.getLastError()
			          << " exc=" << comp.getException() << "\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testSetFloatAndObjectOps\n";
		} else {
			std::cerr << "Failed testSetFloatAndObjectOps\n";
		}
	}

	// Regression test: Collection type inference matrix (Array/Set/Map/nested/empty/generic/nullable/mixed/args/return)
	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		std::string code =
		    "fun sumInts(xs: Array<Int>): Int {\n"
		    "    var total = 0\n"
		    "    for (x in xs) { total += x }\n"
		    "    return total\n"
		    "}\n"
		    "fun makeNullableInts(): Array<Int?> {\n"
		    "    return [1, null, 3]\n"
		    "}\n"
		    "fun makeNested(): Array<Array<Int>> {\n"
		    "    return [[], [1, 2], [3]]\n"
		    "}\n"
		    "fun mapLookup(m: Map<String, Int?>, k: String): Int? {\n"
		    "    return m[k]\n"
		    "}\n"
		    "val a1: Array<Int> = [1, 2, 3]\n"
		    "val a2: Array<Int?> = [1, null, 3]\n"
		    "val aMixed = [1, 2.5, true]\n"
		    "val aEmpty = []\n"
		    "val aTypedEmpty: Array<String> = []\n"
		    "val aNested = [[1, 2], []]\n"
		    "val aNested2 = [[], [1.5, 2.5]]\n"
		    "val s1: Set<Int> = setOf(1, 2, 3)\n"
		    "val s2: Set<String?> = setOf(\"a\", null)\n"
		    "val sMixed = setOf(1, 2.5)\n"
		    "val sEmpty = Set<Int>()\n"
		    "val m1: Map<String, Int> = mapOf(\"a\" to 1, \"b\" to 2)\n"
		    "val m2: Map<String, Int?> = mapOf(\"a\" to 1, \"b\" to null)\n"
		    "val m3: Map<String?, Int> = mapOf(\"a\" to 1, null to 2)\n"
		    "val mNested: Array<Map<String, Int>> = [mapOf(\"x\" to 1), Map<String, Int>()]\n"
		    "val mMixedVal = mapOf(\"a\" to 1, \"b\" to 2.5)\n"
		    "val mEmpty = Map<String, Int>()\n"
		    "assert(sumInts(a1) == 6)\n"
		    "assert(sumInts([10, 20]) == 30)\n"
		    "assert(makeNullableInts().size() == 3)\n"
		    "assert(makeNested().size() == 3 && makeNested()[0].size() == 0 && makeNested()[1][1] == 2)\n"
		    "assert(a2[1] == null && a2.size() == 3)\n"
		    "assert(aMixed.size() == 3 && aEmpty.size() == 0 && aTypedEmpty.size() == 0)\n"
		    "assert(aNested.size() == 2 && aNested[1].size() == 0)\n"
		    "assert(aNested2.size() == 2 && aNested2[0].size() == 0)\n"
		    "assert(s1.size() == 3 && s2.size() == 2 && sMixed.size() == 2 && sEmpty.size() == 0)\n"
		    "assert(m1.size() == 2 && m2[\"b\"] == null && m3[null] == 2)\n"
		    "assert(mNested.size() == 2 && mNested[1].size() == 0)\n"
		    "assert(mMixedVal.size() == 2 && mEmpty.size() == 0)\n"
		    "assert(mapLookup(m2, \"a\") == 1 && mapLookup(m2, \"b\") == null)\n"
		    "class Box<T>(val value: T)\n"
		    "val boxedArr: Array<Box<Int>> = [Box<Int>(7), Box<Int>(8)]\n"
		    "assert(boxedArr.size() == 2 && boxedArr[1].value == 8)\n";
		if (!comp.runSource(code, "collection_inference_matrix.atl",
		                    Autolang::LibraryConfig(false, true, true))) {
			ok = false;
			std::cerr << "CollectionTypeInferenceMatrix failed: "
			          << comp.getLastError() << " exc=" << comp.getException()
			          << "\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testCollectionTypeInferenceMatrix\n";
		} else {
			std::cerr << "Failed testCollectionTypeInferenceMatrix\n";
		}
	}

}

} // namespace AutolangTests
