import autolang


def test_fast_value_and_batch():
    c = autolang.ACompiler()
    prog = c.compile_program(
        """
        fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }
        fun div(a: Int, b: Int): Int { return a / b }
        fun ret_null(): Int? { return null }
        """
    )
    fn_calc = prog.get_function("calculate")
    fn_div = prog.get_function("div")
    fn_null = prog.get_function("ret_null")

    assert prog.call_value("calculate", 150.0, 3) == 450.0
    assert fn_calc.call_value(150.0, 3) == 450.0
    assert fn_null.call_value() is None

    try:
        fn_div.call_value(10, 0)
        assert False, "expected RuntimeError on div0"
    except RuntimeError as e:
        assert "AL_RUNTIME_DIVISION_BY_ZERO" in str(e)

    b = fn_calc.call_batch([(100.0, 2), (200.0, 3), (300.0, 4)])
    assert b["summary"]["success"] is True
    assert [r["value"] for r in b["results"]] == [200.0, 600.0, 1200.0]

    b_err = fn_div.call_batch([(10, 2), (10, 0), (20, 4)], options={"continueOnError": True})
    assert b_err["summary"]["success"] is False
    assert b_err["summary"]["success_count"] == 2
    assert b_err["summary"]["failed_count"] == 1
    assert b_err["results"][0]["value"] == 5
    assert b_err["results"][2]["value"] == 5

    # Cancellation token
    tok = autolang.CancellationToken.create()
    tok.cancel()
    b_cancel = fn_calc.call_batch([(1.0, 2), (3.0, 4)], cancel_token=tok)
    assert b_cancel["summary"]["cancelled"] is True
    assert b_cancel["summary"]["cancelled_count"] == 2

    prog.dispose()
    print("PYTHON_FAST_AND_BATCH_PASSED")


if __name__ == "__main__":
    test_fast_value_and_batch()
