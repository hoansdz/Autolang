#include "test_support.hpp"

namespace AutolangTests {

void runVmTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		Autolang::ACompiler timeoutCompiler;
		timeoutCompiler.setExecutionTimeoutMs(50);
		timeoutCompiler.setLimitOpcodeCount(UINT32_MAX);
		{
			AutolangTests::ScopedCerrSilence silence;
			timeoutCompiler.runSource("while (true) {}");
		}
		if (timeoutCompiler.hasException() && timeoutCompiler.exceptionMessage &&
		    std::string(timeoutCompiler.exceptionMessage).find("Execution timed out") != std::string::npos) {
			passedCount++;
			std::cout << "Passed testExecutionTimeout\n";
		} else {
			std::cerr << "Failed testExecutionTimeout: Expected 'Execution timed out' exception.\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		struct AliasCase {
			const char *name;
			const char *code;
		};

		const AliasCase cases[] = {
			{
				"case1_object_field_plus_eq",
				R"###(
class C {
    var n = 0
    fun inc(): Int {
        n += 1
        return n
    }
}
val c = C()
val a1 = c.inc()
val a2 = c.inc()
assert(a1 == 1, "case1: a1 must stay 1")
assert(a2 == 2, "case1: a2 must be 2")
assert(c.n == 2, "case1: c.n must be 2")
)###"
			},
			{
				"case2_global_expr_body_plus_eq",
				R"###(
var g = 10
fun get(): Int = g
val a1 = get()
g += 1
assert(a1 == 10, "case2: a1 must stay 10")
assert(g == 11, "case2: g must be 11")
)###"
			},
			{
				"case3_static_var_in_function",
				R"###(
fun tick(): Int {
    static var count = 10
    count += 1
    return count
}
val a = tick()
val b = tick()
assert(a == 11, "case3: a must stay 11")
assert(b == 12, "case3: b must be 12")
)###"
			},
			{
				"case4_static_var_in_class",
				R"###(
class Counter {
    static var total = 10
    static fun next(): Int {
        total += 1
        return total
    }
}
val a = Counter.next()
val b = Counter.next()
assert(a == 11, "case4: a must stay 11")
assert(b == 12, "case4: b must be 12")
)###"
			},
			{
				"case5_global_block_return_minus_eq",
				R"###(
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g -= 3
assert(a1 == 10, "case5: a1 must stay 10")
assert(g == 7, "case5: g must be 7")
)###"
			},
			{
				"case6_float_global_plus_eq",
				R"###(
var f = 1.5
fun get(): Float {
    return f
}
val a1 = get()
f += 1.0
assert(a1 == 1.5, "case6: a1 must stay 1.5")
assert(f == 2.5, "case6: f must be 2.5")
)###"
			},
			{
				"preserved_local_var_return",
				R"###(
fun getLocal(): Int {
    var loc = 5
    return loc
}
val a1 = getLocal()
assert(a1 == 5, "local var return must stay 5")
)###"
			},
			{
				"preserved_global_assign_plus",
				R"###(
var g = 10
fun get(): Int {
    return g
}
val a1 = get()
g = g + 1
assert(a1 == 10, "g = g + 1: a1 must stay 10")
assert(g == 11, "g = g + 1: g must be 11")
)###"
			},
			{
				"preserved_string_plus_eq",
				R"###(
var s = "a"
fun get(): String {
    return s
}
val a1 = get()
s += "b"
assert(a1 == "a", "string +=: a1 must stay 'a'")
assert(s == "ab", "string +=: s must be 'ab'")
)###"
			},
			{
				"extra_compound_ops_mul_div_mod_inc_dec",
				R"###(
var x = 20
fun getX(): Int = x
val s1 = getX()
x *= 3
assert(s1 == 20 && x == 60, "*= must not alias")
val s2 = getX()
x /= 4
assert(s2 == 60 && x == 15, "/= must not alias")
val s3 = getX()
x %= 4
assert(s3 == 15 && x == 3, "%= must not alias")
fun two(): Int = 2
val s4 = getX()
x %= two()
assert(s4 == 3 && x == 1, "%= call RHS must work and not alias")
val s5 = getX()
x++
assert(s5 == 1 && x == 2, "x++ must not alias")
val s6 = ++x
val s6b = ++x
assert(s6 == 3 && s6b == 4 && x == 4, "++x result must not alias subsequent ++x")
val s7 = getX()
x--
assert(s7 == 4 && x == 3, "x-- must not alias")
)###"
			},
			{
				"extra_any_aliasing_and_nested_rhs",
				R"###(
var g = 10
val anyRef: Any = g
g += 5
assert(anyRef == 10 && g == 15, "Any alias must not mutate on +=")

var other = 1
var snap: Any = 0
fun bumpAndSnap(): Int {
    other += 10
    snap = g
    return 7
}
g += bumpAndSnap()
assert(other == 11, "nested += in RHS must update other")
assert(snap == 15, "snap taken during RHS must stay 15")
assert(g == 22, "outer += must add 7 to g")

class Box {
    var v = 42
}
val b = Box()
fun getBox(): Box = b
val bv = getBox().v
b.v += 8
assert(bv == 42 && b.v == 50, "chained property load must not alias")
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
				std::cerr << "NonLocalReturnAlias failed [" << tc.name << "]: " << errs << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testNonLocalReturnNoAliasing\n";
		} else {
			std::cerr << "Failed testNonLocalReturnNoAliasing\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		struct OwnershipCase {
			const char *name;
			const char *code;
			const char *expectedOut;
		};
		std::vector<OwnershipCase> cases = {
			{
				"bug1_map_entries_sorted_by",
				R"###(
val m = mutableMapOf<Int, Int>()
m[4] = 1
m[2] = 0
val o = m.entries.sortedBy { it.value }
println(o[0].key)
println(o[0].value)
println(o[1].key)
)###",
				"2\n0\n4\n"
			},
			{
				"bug1_map_entries_sorted_by_looped",
				R"###(
for (k in 0..1) {
    val m = mutableMapOf<Int, Int>()
    m[4] = 1
    m[2] = 0
    val o = m.entries.sortedBy { it.value }
    println(o[0].key)
    println(o[0].value)
    println(o[1].key)
}
)###",
				"2\n0\n4\n2\n0\n4\n"
			},
			{
				"bug1_map_string_int_sorted_by",
				R"###(
val m = mutableMapOf<String, Int>()
m["b"] = 2
m["a"] = 1
m["c"] = 0
val o = m.entries.sortedBy { it.value }
println("${o[0].key}:${o[0].value}")
println("${o[1].key}:${o[1].value}")
println("${o[2].key}:${o[2].value}")
)###",
				"c:0\na:1\nb:2\n"
			},
			{
				"bug2_grid_indices_clear_add_all_2iter",
				R"###(
val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]
for (s in 1..2) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in 0..2) {
            nextRow.add("q")
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("grid ${grid.size()} ${grid[0].size()}")
}
)###",
				"grid 2 3\ngrid 2 3\n"
			},
			{
				"bug2_grid_indices_clear_add_all_3iter",
				R"###(
val grid: Array<Array<String>> = [["a", "b", "c"], ["d", "e", "f"]]
for (s in 1..3) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in 0..2) {
            nextRow.add("q${s}_${r}_${c}")
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("grid ${grid.size()} ${grid[0].size()} ${grid[1].size()} ${grid[0][0]} ${grid[1][2]}")
}
)###",
				"grid 2 3 3 q1_0_0 q1_1_2\ngrid 2 3 3 q2_0_0 q2_1_2\ngrid 2 3 3 q3_0_0 q3_1_2\n"
			},
			{
				"bug2_grid_indices_with_inner_func_call",
				R"###(
fun nextState(cell: String, r: Int, c: Int, g: Array<Array<String>>): String {
    var count = 0
    for (dr in -1..1) {
        for (dc in -1..1) {
            if (dr == 0 && dc == 0) continue
            val nr = r + dr
            val nc = c + dc
            if (nr >= 0 && nr < g.size() && nc >= 0 && nc < g[0].size()) {
                if (g[nr][nc] == "#") {
                    count++
                }
            }
        }
    }
    if (cell == "#") {
        if (count == 2 || count == 3) return "#"
        return "."
    }
    if (count == 3) return "#"
    return "."
}

val grid: Array<Array<String>> = [
    [".", "#", "."],
    [".", "#", "."],
    [".", "#", "."]
]
for (s in 1..3) {
    val nextGrid: Array<Array<String>> = []
    for (r in grid.indices) {
        val nextRow: Array<String> = []
        for (c in grid[r].indices) {
            nextRow.add(nextState(grid[r][c], r, c, grid))
        }
        nextGrid.add(nextRow)
    }
    grid.clear()
    grid.addAll(nextGrid)
    println("${grid.size()}x${grid[0].size()}:${grid[0].joinToString("")}|${grid[1].joinToString("")}|${grid[2].joinToString("")}")
}
)###",
				"3x3:...|###|...\n3x3:.#.|.#.|.#.\n3x3:...|###|...\n"
			},
			{
				"array_ownership_other_methods_and_for_iterables",
				R"###(
val m = mutableMapOf<String, Int>()
m["x"] = 10
m["y"] = 20
val sd = m.entries.sortedByDescending { it.value }
println("${sd[0].key}:${sd[0].value}|${sd[1].key}:${sd[1].value}")

val sw = m.entries.sortedWith { a, b -> a.value - b.value }
println("${sw[0].key}:${sw[1].key}")

val pairs = [Pair("p", 1), Pair("q", 2)]
val uz = pairs.unzip()
println("${uz.first.joinToString(",")}|${uz.second.joinToString(",")}")

val zt = ["a", "b"].zip([1, 2]) { a, b -> "$a$b" }
val zwn = ["a", "b", "c"].zipWithNext { a, b -> "$a-$b" }
val fmi = ["x", "y"].flatMapIndexed { idx, v -> ["$idx:$v"] }
val bs = ["a", "b", "c", "d"].binarySearch("c")
println("${zt.joinToString(",")}|${zwn.joinToString(",")}|${fmi.joinToString(",")}|$bs")

val words = ["a", "b", "c", "d"]
words.removeAll(["b", "d"])
val keep = ["a", "c"]
words.retainAll(["a"])
println("${words.joinToString(",")}|${keep.containsAll(["a"])}")

val st = setOf("s1", "s2")
var acc = 0
for (iter in 1..3) {
    val g: Array<Array<String>> = [["u", "v"]]
    for (idx in g.indices) { acc += idx + 1 }
    for (k in m.keys) { acc += k.length }
    for (v in m.values) { acc += v }
    for (e in m.entries) { acc += e.value }
    for (entry in m) { acc += entry.value }
    for (f in words.filter { it == "a" }) { acc += f.length }
    for (mp in words.map { it + "!" }) { acc += mp.length }
    for (sl in st.toList()) { acc += sl.length }
}
println("acc=$acc")
)###",
				"y:20|x:10\nx:y\np,q|1,2\na1,b2|a-b,b-c|0:x,1:y|2\na|1\nacc=300\n"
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
			if (!ran || comp.hasError() || comp.hasException() || actualOut != tc.expectedOut) {
				ok = false;
				std::cerr << "VmOwnership failed [" << tc.name << "]:\n"
				          << "  errs: " << errs << "\n"
				          << "  expected: " << tc.expectedOut << "\n"
				          << "  actual:   " << actualOut << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testVmOwnershipBugs\n";
		} else {
			std::cerr << "Failed testVmOwnershipBugs\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		// 1. Default getEnableGC() == false and ACompilerConfig enableGC = true
		{
			Autolang::ACompiler defaultComp;
			if (defaultComp.getEnableGC() != false) {
				ok = false;
				std::cerr << "GC test 1: expected default getEnableGC() == false\n";
			}
			Autolang::ACompilerConfig gcCfg;
			gcCfg.enableGC = true;
			Autolang::ACompiler cfgComp(gcCfg);
			if (cfgComp.getEnableGC() != true) {
				ok = false;
				std::cerr << "GC test 1: expected config enableGC == true\n";
			}
		}

		auto runWithLimit = [](const char *src, size_t limitBytes, bool enableGC,
		                       std::string &outException) -> bool {
			Autolang::ACompiler comp;
			comp.setMaxManagedMemory(limitBytes);
			comp.setLimitOpcodeCount(5000000);
			comp.setEnableGC(enableGC);
			if (!comp.compileSource(src, "gc_test.al")) {
				outException = "COMPILE_ERROR: " + comp.getLastError();
				return false;
			}
			comp.run();
			if (comp.hasException()) {
				outException = comp.getException();
				return false;
			}
			return true;
		};

		// 2. Cyclic class objects with string payloads
		const char *classCycleSrc = R"###(
class Node {
	var next: Node? = null
	var payload: String = ""
	constructor(p: String) {
		this.payload = p
	}
}
val big = "x" * 256
var i = 0
while (i < 400) {
	val a = Node(big + i.toString())
	val b = Node(big + i.toString())
	a.next = b
	b.next = a
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(classCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 2 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(classCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 2 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 3. Cyclic closures capturing a mutable boxed variable
		const char *closureCycleSrc = R"###(
fun makeCycle(s: String) {
	var f: (() -> Unit)? = null
	val payload = s
	f = {
		val keep = payload
		if (false && f != null) {
			f()
		}
	}
}
val big = "c" * 256
var i = 0
while (i < 350) {
	makeCycle(big + i.toString())
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(closureCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 3 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(closureCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 3 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 4. Cyclic Array<Any>, Map<String, Any>, and Set<Any>
		const char *containerCycleSrc = R"###(
val big = "z" * 256
var i = 0
while (i < 250) {
	val arr: Array<Any> = []
	arr.add(big + i.toString())
	arr.add(arr)

	val m: Map<String, Any> = Map()
	m["data"] = big + i.toString()
	m["self"] = m

	val s: Set<Any> = Set()
	s.add(big + i.toString())
	s.add(s)

	i = i + 1
}
)###";
		{
			std::string exc;
			bool ranOff = runWithLimit(containerCycleSrc, 64 * 1024, false, exc);
			if (ranOff || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 4 (disabled): expected Memory limit exceeded, got ran="
				          << ranOff << " exc=" << exc << "\n";
			}
			exc.clear();
			bool ranOn = runWithLimit(containerCycleSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 4 (enabled): failed with exc=" << exc << "\n";
			}
		}

		// 5. Live cycles and shared live objects referenced by garbage cycles
		const char *liveSafetySrc = R"###(
class Box {
	var next: Box? = null
	var shared: Box? = null
	var tag: String = ""
	constructor(t: String) {
		this.tag = t
	}
}
val sharedLive = Box("shared_ok")
val liveA = Box("liveA")
val liveB = Box("liveB")
liveA.next = liveB
liveB.next = liveA
liveA.shared = sharedLive

val big = "s" * 256
var i = 0
while (i < 400) {
	val g1 = Box(big + i.toString())
	val g2 = Box(big + i.toString())
	g1.next = g2
	g2.next = g1
	g1.shared = sharedLive
	i = i + 1
}
assert(liveA.tag == "liveA")
assert(liveB.tag == "liveB")
assert(liveA.next!!.tag == "liveB")
assert(liveB.next!!.tag == "liveA")
assert(sharedLive.tag == "shared_ok")
assert(liveA.shared!!.tag == "shared_ok")
)###";
		{
			Autolang::ACompiler comp;
			comp.setMaxManagedMemory(64 * 1024);
			comp.setLimitOpcodeCount(5000000);
			comp.setEnableGC(true);
			if (!comp.compileSource(liveSafetySrc, "gc_live.al")) {
				ok = false;
				std::cerr << "GC test 5 compile failed: " << comp.getLastError() << "\n";
			} else {
				comp.run();
				if (comp.hasException()) {
					ok = false;
					std::cerr << "GC test 5 runtime failed: " << comp.getException() << "\n";
				}
				comp.vm.restart();
			}
		}

		// 6. GC triggered inside Array.map preserves unretained result array
		const char *mapCallbackSrc = R"###(
class Trash {
	var next: Trash? = null
	var p: String = ""
	constructor(s: String) {
		this.p = s
	}
}
val big = "m" * 256
val nums: Array<Int> = []
var k = 0
while (k < 200) {
	nums.add(k)
	k = k + 1
}
val mapped = nums.map { n: Int ->
	val t1 = Trash(big + n.toString())
	val t2 = Trash(big + n.toString())
	t1.next = t2
	t2.next = t1
	n * 2
}
assert(mapped.size() == 200)
assert(mapped[0] == 0)
assert(mapped[100] == 200)
assert(mapped[199] == 398)
)###";
		{
			std::string exc;
			bool ranOn = runWithLimit(mapCallbackSrc, 64 * 1024, true, exc);
			if (!ranOn) {
				ok = false;
				std::cerr << "GC test 6 (Array.map callback): failed with exc=" << exc << "\n";
			}
		}

		// 7a. Genuine OOM with live non-cyclic data
		const char *oomLiveSrc = R"###(
val keep: Array<String> = []
val chunk = "o" * 1024
var i = 0
while (i < 200) {
	keep.add(chunk + i.toString())
	i = i + 1
}
)###";
		{
			std::string exc;
			bool ran = runWithLimit(oomLiveSrc, 64 * 1024, true, exc);
			if (ran || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 7a (genuine OOM): expected Memory limit exceeded, got ran="
				          << ran << " exc=" << exc << "\n";
			}
		}

		// 7b. Near-ceiling thrashing guard (>95% live data + tiny cyclic garbage)
		const char *thrashSrc = R"###(
class Tiny {
	var next: Tiny? = null
}
val chunk = "t" * 1024
val live: Array<String> = []
var i = 0
while (i < 60) {
	live.add(chunk + i.toString())
	i = i + 1
}
var j = 0
while (j < 5000) {
	val a = Tiny()
	val b = Tiny()
	a.next = b
	b.next = a
	j = j + 1
}
)###";
		{
			std::string exc;
			bool ran = runWithLimit(thrashSrc, 64 * 1024, true, exc);
			if (ran || exc.find("Memory limit exceeded") == std::string::npos) {
				ok = false;
				std::cerr << "GC test 7b (thrashing guard): expected Memory limit exceeded, got ran="
				          << ran << " exc=" << exc << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testOnThresholdGC\n";
		} else {
			std::cerr << "Failed testOnThresholdGC\n";
		}
	}

}

} // namespace AutolangTests
