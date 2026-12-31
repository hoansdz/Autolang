package autolang

import (
	"context"
	"testing"
)

func TestFastAndBatchExecution(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	prog, err := c.CompileProgram(`
		fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }
		fun div(a: Int, b: Int): Int { return a / b }
		fun retNull(): Int? { return null }
	`)
	if err != nil {
		t.Fatalf("CompileProgram failed: %v", err)
	}
	defer prog.Close()

	fnCalc, err := prog.GetFunction("calculate")
	if err != nil {
		t.Fatalf("GetFunction failed: %v", err)
	}
	defer fnCalc.Close()

	// Value-only calls
	v, err := fnCalc.CallValue([]any{150.0, 3})
	if err != nil || v.(float64) != 450.0 {
		t.Fatalf("CallValue mismatch: val=%v err=%v", v, err)
	}
	vf, err := fnCalc.CallFloat64(150.0, 3.0, true)
	if err != nil || vf != 450.0 {
		t.Fatalf("CallFloat64 mismatch: val=%v err=%v", vf, err)
	}

	// Valid null vs error distinction
	fnNull, err := prog.GetFunction("retNull")
	if err != nil {
		t.Fatalf("GetFunction retNull failed: %v", err)
	}
	defer fnNull.Close()
	nv, err := fnNull.CallValue(nil)
	if err != nil || nv != nil {
		t.Fatalf("expected (nil, nil), got (%v, %v)", nv, err)
	}

	fnDiv, err := prog.GetFunction("div")
	if err != nil {
		t.Fatalf("GetFunction div failed: %v", err)
	}
	defer fnDiv.Close()
	if _, err := fnDiv.CallValue([]any{10, 0}); err == nil {
		t.Fatal("expected error for division by zero")
	}

	// Batch call
	bRes, err := fnCalc.CallBatch([][]any{{100.0, 2}, {200.0, 3}, {300.0, 4}})
	if err != nil {
		t.Fatalf("CallBatch failed: %v", err)
	}
	if !bRes.Summary.Success || bRes.Summary.SuccessCount != 3 {
		t.Fatalf("unexpected batch summary: %+v", bRes.Summary)
	}
	if bRes.Results[0].Value.(float64) != 200.0 || bRes.Results[2].Value.(float64) != 1200.0 {
		t.Fatalf("unexpected batch values: %+v", bRes.Results)
	}

	// Continue on error
	dRes, err := fnDiv.CallBatch([][]any{{10, 2}, {10, 0}, {20, 4}}, BatchExecutionOptions{ContinueOnError: true})
	if err != nil {
		t.Fatalf("CallBatch continueOnError failed: %v", err)
	}
	if dRes.Summary.Success || dRes.Summary.SuccessCount != 2 || dRes.Summary.FailedCount != 1 {
		t.Fatalf("unexpected continueOnError summary: %+v", dRes.Summary)
	}

	// Cancelled context
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	cRes, err := fnCalc.CallBatchContext(ctx, [][]any{{1.0, 2}, {3.0, 4}})
	if err != nil {
		t.Fatalf("CallBatchContext failed: %v", err)
	}
	if cRes.Summary.Success || !cRes.Summary.Cancelled || cRes.Summary.CancelledCount != 2 {
		t.Fatalf("expected cancelled batch summary, got %+v", cRes.Summary)
	}

	// Numeric batch float64
	outVals, statuses, err := fnCalc.CallBatchFloat64([]float64{10, 20, 30}, []float64{2, 3, 4}, true)
	if err != nil {
		t.Fatalf("CallBatchFloat64 failed: %v", err)
	}
	if outVals[0] != 20 || outVals[1] != 60 || outVals[2] != 120 || statuses[0] != 0 {
		t.Fatalf("unexpected numeric batch output: %v statuses=%v", outVals, statuses)
	}
}

func BenchmarkFunctionHandleCallFloat64(b *testing.B) {
	c, err := NewCompiler()
	if err != nil {
		b.Fatal(err)
	}
	defer c.Close()
	prog, err := c.CompileProgram(`fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }`)
	if err != nil {
		b.Fatal(err)
	}
	defer prog.Close()
	fn, err := prog.GetFunction("calculate")
	if err != nil {
		b.Fatal(err)
	}
	defer fn.Close()
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		v, err := fn.CallFloat64(150.0, 3.0, true)
		if err != nil || v != 450.0 {
			b.Fatal(err)
		}
	}
}

func BenchmarkFunctionCallBatchFloat64_1000(b *testing.B) {
	c, err := NewCompiler()
	if err != nil {
		b.Fatal(err)
	}
	defer c.Close()
	prog, err := c.CompileProgram(`fun calculate(price: Float, quantity: Int): Float { return price * quantity.toFloat() }`)
	if err != nil {
		b.Fatal(err)
	}
	defer prog.Close()
	fn, err := prog.GetFunction("calculate")
	if err != nil {
		b.Fatal(err)
	}
	defer fn.Close()
	col0 := make([]float64, 1000)
	col1 := make([]float64, 1000)
	for i := range col0 {
		col0[i] = float64(i+1) * 1.5
		col1[i] = float64((i % 10) + 1)
	}
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		_, _, err := fn.CallBatchFloat64(col0, col1, true)
		if err != nil {
			b.Fatal(err)
		}
	}
}
