import unittest
import autolang


class TestCompiledProgram(unittest.TestCase):
    def test_compile_once_run_many_isolated(self):
        compiler = autolang.ACompiler()
        with compiler.compile_program(
            """
            var counter = 0
            counter = counter + 1
            println(counter)
            """
        ) as prog:
            for _ in range(5):
                res = prog.run()
                self.assertTrue(res["success"])
                self.assertEqual(res["output"].strip(), "1")
            c = prog.get_counters()
            self.assertEqual(c["lexCount"], 1)
            self.assertEqual(c["parseCount"], 1)
            self.assertEqual(c["codegenCount"], 1)
            self.assertEqual(c["runCount"], 5)

    def test_typed_inputs_and_outputs(self):
        compiler = autolang.ACompiler()
        with compiler.compile_program(
            """
            val total = price * quantity.toFloat()
            println(total)
            """,
            inputs={"price": "Float", "quantity": "Int"},
        ) as prog:
            r1 = prog.run({"price": 100.5, "quantity": 3})
            self.assertTrue(r1["success"])
            self.assertIn("301.5", r1["output"])

            r_bad = prog.run({"price": 10.0, "quantity": "not-an-int"})
            self.assertFalse(r_bad["success"])
            self.assertEqual(r_bad["error_code"], "AL_INPUT_TYPE_MISMATCH")

    def test_formula_and_function_handle(self):
        compiler = autolang.ACompiler()
        with compiler.compile_program(
            """
            fun calculate(price: Float, quantity: Int): Float {
                return price * quantity.toFloat()
            }
            fun approve(amount: Float, level: Int): Bool {
                return amount < 10000.0 || level >= 5
            }
            """
        ) as prog:
            res = prog.call("calculate", 150.0, 3)
            self.assertTrue(res["success"])
            self.assertAlmostEqual(res["value"], 450.0)

            calc = prog.get_function("calculate", 2)
            self.assertIsNotNone(calc)
            self.assertTrue(calc.is_valid())
            for q in range(1, 20):
                r = calc.call(10.0, q)
                self.assertTrue(r["success"])
                self.assertAlmostEqual(r["value"], 10.0 * q)

            b = prog.call("approve", 15000.0, 6)
            self.assertTrue(b["success"])
            self.assertTrue(b["value"])

    def test_multiple_programs_interleaved(self):
        compiler = autolang.ACompiler()
        p_a = compiler.compile_program("fun f(x: Int): Int { return x + 2 }")
        p_b = compiler.compile_program("fun f(x: Int): Int { return x * 5 }")
        self.assertEqual(p_a.call("f", 3)["value"], 5)
        self.assertEqual(p_b.call("f", 3)["value"], 15)
        self.assertEqual(p_a.call("f", 4)["value"], 6)
        p_a.dispose()
        p_b.dispose()

    def test_int64_overflow_rejected(self):
        compiler = autolang.ACompiler()
        with compiler.compile_program("fun id(x: Int): Int { return x }") as prog:
            with self.assertRaises(ValueError):
                prog.call("id", 1 << 80)


if __name__ == "__main__":
    unittest.main()
