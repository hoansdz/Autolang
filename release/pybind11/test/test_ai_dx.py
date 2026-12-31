import os
import threading
import time

if os.name == "nt":
    extra_dll_dir = os.environ.get("AUTOLANG_EXTRA_DLL_DIR")
    if extra_dll_dir and os.path.isdir(extra_dll_dir):
        os.add_dll_directory(extra_dll_dir)

import autolang


def test_python_runtime_intelligence_and_ai_dx():
    c = autolang.ACompiler("{}")
    calls = {"get": 0, "update": 0}

    def order_get(order_id):
        calls["get"] += 1
        return {"id": order_id, "status": "pending"}

    def order_update(order_id, status):
        calls["update"] += 1
        return True

    c.registerBuiltInLibrary(
        "biz/order",
        """
class OrderInfo(val id: Int, val status: String)
class Order {
    @native("order_get")
    static fun get(id: Int): OrderInfo
    @native("order_update")
    static fun updateStatus(id: Int, status: String): Bool
}
""",
        True,
        True,
        True,
        {"order_get": order_get, "order_update": order_update},
    )

    c.register_native_metadata({
        "Order.get": {"capabilities": ["order.read"], "effects": ["read_data"]},
        "Order.updateStatus": {"capabilities": ["order.write"], "effects": ["write_data"]},
    })

    script = """
val o = Order.get(42)
val ok = Order.updateStatus(o.id, "done")
"""
    # 1. Analyze & inspect dependencies/capabilities/effects
    analysis = c.analyze("wf.atl", script)
    assert analysis["ok"] and analysis["id"] > 0
    deps = c.get_dependencies(analysis["id"])
    assert deps["complete"] is True
    caps = c.get_required_capabilities(analysis["id"])
    assert set(caps["requiredCapabilities"]) == {"order.read", "order.write"}
    effs = c.get_side_effects(analysis["id"])
    assert effs["readsData"] is True and effs["writesData"] is True

    # 2. Strict dry run -> ZERO real Python callbacks!
    preview = c.dry_run(
        "wf.atl",
        script,
        {"mocks": {"Order.get": {"id": 42, "status": "pending"}, "Order.updateStatus": True}},
    )
    assert preview["success"] is True and preview["simulated"] is True
    assert calls["get"] == 0 and calls["update"] == 0

    # 3. Real run with trace
    c.set_trace_config({"enabled": True, "includeArguments": True, "includeReturnValues": True})
    assert c.compileAndRun("wf.atl", script) is True
    assert calls["get"] == 1 and calls["update"] == 1
    tr = c.get_execution_trace()
    assert len(tr["events"]) > 0
    rep = c.get_execution_report()
    assert rep["success"] is True and rep["terminationReason"] == "completed"

    # 4. Cross-thread cancellation verifying GIL release during run()
    c2 = autolang.ACompiler("{}")
    c2.setLimitOpcodeCount(0xFFFFFFFF)
    c2.setExecutionTimeoutMs(5000)
    tok = c2.create_cancellation_token()

    def canceller():
        time.sleep(0.02)
        tok.cancel()

    t = threading.Thread(target=canceller)
    t.start()
    ok = c2.compile_and_run_with_token("spin.atl", "var i = 0\nwhile (i < 100000000) { i = i + 1 }", tok)
    t.join()
    assert ok is False
    rep2 = c2.get_execution_report()
    assert rep2["terminationReason"] == "cancelled" and rep2["errorCode"] == "AL_CANCELLED"

    # 5. Reuse after cancel
    c2.setExecutionTimeoutMs(0)
    assert c2.compileAndRun("after.atl", "val z = 2 + 2") is True

    # 6. Named arguments on native instance method (verifies Python `self` binding after reordering)
    c3 = autolang.ACompiler("{}")
    class BoxHost:
        def __init__(self):
            self.total = 10
        def add(self, delta, scale=1):
            self.total += delta * scale
            return self.total

    def box_new():
        return BoxHost()

    def box_add(self, delta, scale):
        return self.add(delta, scale)

    c3.registerBuiltInLibrary(
        "biz/py_named",
        """
@py_object
class PyBox {
    @native("box_new")
    static fun create(): PyBox
    @native("box_add")
    fun add(delta: Int, scale: Int = 1): Int
}
""",
        True,
        True,
        True,
        {"box_new": box_new, "box_add": box_add},
    )
    assert c3.compileAndRun("py_named.atl", "val b = PyBox.create()\nassert(b.add(scale = 3, delta = 2) == 16)\nassert(b.add(4) == 20)") is True

    # 7. Tooling APIs: format, format_range, lint, get_code_actions
    messy = "fun   f(x:Int):Int{\nreturn x+1\n}\n"
    fmt1 = c3.format(messy)
    assert fmt1 == c3.format(fmt1)
    assert "return x + 1" in fmt1
    lints = c3.lint("l.atl", "fun g(unused: Int): Int {\n    val dead = 1\n    if (true) {\n        return 2\n    }\n    return 0\n}\n")
    codes = {d["code"] for d in lints}
    assert "AL_LINT_UNUSED_VARIABLE" in codes
    assert "AL_LINT_CONSTANT_CONDITION" in codes

    print("ALL PYTHON AI DX, NAMED ARGS, TOOLING & GIL CANCELLATION TESTS PASSED")


if __name__ == "__main__":
    test_python_runtime_intelligence_and_ai_dx()
