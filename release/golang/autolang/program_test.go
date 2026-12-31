package autolang

import (
	"context"
	"testing"
)

func TestCompiledProgramReuseAndIsolation(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	prog, err := c.CompileProgram(`
		var counter = 0
		counter = counter + 1
		println(counter)
	`)
	if err != nil {
		t.Fatalf("CompileProgram failed: %v", err)
	}
	defer prog.Close()

	for i := 0; i < 5; i++ {
		res, err := prog.Run(nil)
		if err != nil {
			t.Fatalf("Run #%d error: %v", i, err)
		}
		if !res.Success {
			t.Fatalf("Run #%d failed: %s %s", i, res.ErrorCode, res.ErrorMessage)
		}
		if res.Output != "1\n" {
			t.Fatalf("Expected isolated output '1\\n', got %q", res.Output)
		}
	}

	counters, err := prog.GetCounters()
	if err != nil {
		t.Fatalf("GetCounters failed: %v", err)
	}
	if counters.LexCount != 1 || counters.ParseCount != 1 || counters.CodegenCount != 1 || counters.RunCount != 5 {
		t.Fatalf("Unexpected reuse counters: %+v", counters)
	}
}

func TestCompiledProgramTypedInputsAndFunctions(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	prog, err := c.CompileProgram(`
		fun calculate(price: Float, quantity: Int): Float {
			return price * quantity.toFloat()
		}
		fun approve(amount: Float, level: Int): Bool {
			return amount < 10000.0 || level >= 5
		}
	`)
	if err != nil {
		t.Fatalf("CompileProgram failed: %v", err)
	}
	defer prog.Close()

	calcRes, err := prog.Call("calculate", []any{150.0, int64(3)})
	if err != nil || !calcRes.Success {
		t.Fatalf("Call calculate failed: err=%v res=%+v", err, calcRes)
	}
	if val, ok := calcRes.Value.(float64); !ok || val != 450.0 {
		t.Fatalf("Expected 450.0, got %#v", calcRes.Value)
	}

	fn, err := prog.GetFunction("approve", 2)
	if err != nil {
		t.Fatalf("GetFunction failed: %v", err)
	}
	defer fn.Close()

	appRes, err := fn.CallContext(context.Background(), []any{15000.0, int64(6)})
	if err != nil || !appRes.Success {
		t.Fatalf("Function.Call failed: err=%v res=%+v", err, appRes)
	}
	if val, ok := appRes.Value.(bool); !ok || !val {
		t.Fatalf("Expected true, got %#v", appRes.Value)
	}

	progA, err := c.CompileProgram(`fun calc(x: Int): Int { return x + 1 }`)
	if err != nil {
		t.Fatalf("CompileProgram A failed: %v", err)
	}
	defer progA.Close()
	progB, err := c.CompileProgram(`fun calc(x: Int): Int { return x * 10 }`)
	if err != nil {
		t.Fatalf("CompileProgram B failed: %v", err)
	}
	defer progB.Close()

	rA, _ := progA.Call("calc", []any{int64(4)})
	rB, _ := progB.Call("calc", []any{int64(4)})
	rA2, _ := progA.Call("calc", []any{int64(5)})
	if rA.Value != float64(5) || rB.Value != float64(40) || rA2.Value != float64(6) {
		t.Fatalf("Interleaved A/B/A mismatch: A=%#v B=%#v A2=%#v", rA.Value, rB.Value, rA2.Value)
	}
}
