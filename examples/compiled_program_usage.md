# Practical Examples — Compiled Program Reuse

All examples below use the implemented APIs in this repository.

## C++
See [compiled_program_examples.cpp](file:///D:/code/AutoLangC/examples/compiled_program_examples.cpp) for Formula Engine, Business Rule Engine, Data Transformation, and multiple coexisting programs.

## TypeScript (`autolang-compiler`)

```ts
import { ACompiler } from "autolang-compiler";

const compiler = await ACompiler.create();
const program = compiler.compileProgram(`
    fun calculate(price: Float, quantity: Int): Float {
        return price * quantity.toFloat()
    }
    fun approve(amount: Float, level: Int): Bool {
        return amount < 10000.0 || level >= 5
    }
`);

const calculate = program.getFunction<number>("calculate", 2)!;
const totals = [
    { price: 150.0, quantity: 3 },
    { price: 99.5, quantity: 2 },
].map((o) => calculate.call(o.price, o.quantity).value);

const approved = program.call<boolean>("approve", 15000.0, 6).value;
calculate.dispose();
program.dispose();
compiler.dispose();
```

## Python (`autolang`)

```python
import autolang

compiler = autolang.ACompiler()
with compiler.compile_program(
    "val total = price * quantity.toFloat()\nprintln(total)",
    inputs={"price": "Float", "quantity": "Int"},
) as program:
    res = program.run({"price": 150.0, "quantity": 3})
    print(res["output"].strip())
```

## Go (`autolang`)

```go
compiler, _ := autolang.NewCompiler()
defer compiler.Close()

program, _ := compiler.CompileProgram(`
    fun approve(amount: Float, level: Int): Bool {
        return amount < 10000.0 || level >= 5
    }
`)
defer program.Close()

res, _ := program.Call("approve", []any{15000.0, int64(6)})
fmt.Println(res.Value) // true
```
