import autolang


def run_code(code: str) -> tuple[bool, str]:
    c = autolang.ACompiler('{"libraries": {"http": {"enabled": true}, "file": {"enabled": false}}}')
    c.setShowWarnings(False)
    c.setLimitOpcodeCount(100000)
    c.setExecutionTimeoutMs(3000)
    c.compile("init_preload.al", "")
    c.clearOutput()
    ran = bool(c.compileAndRun(path="script.al", data=code))
    ok = not c.hasCompilerError() and (ran or not c.hasException())
    out = (c.getOutput() or "").strip().replace("\r\n", "\n")
    return ok, out


def test_basic_before_pro_repro() -> None:
    code = """
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
println(BasicPlan().limit())
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "100"


def test_basic_and_pro_both_calls() -> None:
    code = """
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
println(BasicPlan().limit())
println(ProPlan().limit())
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "100\n500"


def test_pro_then_basic_variables() -> None:
    code = """
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val a = ProPlan()
val b = BasicPlan()
println(a.limit())
println(b.limit())
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "500\n100"


def test_array_of_base_plan() -> None:
    code = """
class Plan {
    fun limit(): Int = 100
}
class BasicPlan extends Plan {
    constructor() {
        super()
    }
}
class ProPlan extends Plan {
    constructor() {
        super()
    }
    override fun limit(): Int = 500
}
val plans: Array<Plan> = [BasicPlan(), ProPlan(), Plan()]
for (p in plans) {
    println(p.limit())
}
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "100\n500\n100"


def test_three_subclasses_multiple_orders() -> None:
    code = """
class Base1 {
    fun v(): Int = 10
}
class Plain1A extends Base1 {
    constructor() { super() }
}
class Over1 extends Base1 {
    constructor() { super() }
    override fun v(): Int = 99
}
class Plain1B extends Base1 {
    constructor() { super() }
}

class Base2 {
    fun v(): Int = 20
}
class Plain2A extends Base2 {
    constructor() { super() }
}
class Plain2B extends Base2 {
    constructor() { super() }
}
class Over2 extends Base2 {
    constructor() { super() }
    override fun v(): Int = 88
}

class Base3 {
    fun v(): Int = 30
}
class Over3 extends Base3 {
    constructor() { super() }
    override fun v(): Int = 77
}
class Plain3A extends Base3 {
    constructor() { super() }
}
class Plain3B extends Base3 {
    constructor() { super() }
}

println("${Plain1A().v()} ${Over1().v()} ${Plain1B().v()}")
println("${Plain2A().v()} ${Plain2B().v()} ${Over2().v()}")
println("${Over3().v()} ${Plain3A().v()} ${Plain3B().v()}")
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "10 99 10\n20 20 88\n77 30 30"


def test_multilevel_vtable_no_slot_collision() -> None:
    code = """
class A {
    fun f(): Int = 1
    fun g(): Int = 10
}
class B extends A {
    constructor() { super() }
    override fun f(): Int = 2
    fun bOnly(): Int = 20
}
class B1 extends B {
    constructor() { super() }
    override fun bOnly(): Int = 21
}
class B2 extends B {
    constructor() { super() }
}
class C extends A {
    constructor() { super() }
    override fun g(): Int = 30
}
val xs: Array<A> = [A(), B(), B1(), B2(), C()]
for (x in xs) {
    println("${x.f()},${x.g()}")
}
val bs: Array<B> = [B(), B1(), B2()]
for (b in bs) {
    println(b.bOnly())
}
"""
    ok, out = run_code(code)
    assert ok, out
    assert out == "1,10\n2,10\n2,10\n2,10\n1,30\n20\n21\n20"
