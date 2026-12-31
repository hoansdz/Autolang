package autolang

import (
	"context"
	"strings"
	"testing"
	"time"
)

func TestCancellationRaceAndReuse(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	// 1. Pre-cancelled context must NOT return stale report from a prior run
	if !c.CompileAndRun("warm.atl", "val x = 10 + 20") {
		t.Fatalf("warmup failed")
	}
	warmRep, err := c.GetExecutionReport()
	if err != nil || !warmRep.Success || warmRep.ExecutedOpcodes == 0 {
		t.Fatalf("unexpected warm report: %+v err=%v", warmRep, err)
	}

	preCtx, preCancel := context.WithCancel(context.Background())
	preCancel()
	if c.CompileAndRunContext(preCtx, "pre.atl", "val y = 99") {
		t.Fatalf("expected pre-cancelled context to return false")
	}
	preRep, err := c.GetExecutionReport()
	if err != nil {
		t.Fatalf("GetExecutionReport failed: %v", err)
	}
	if preRep.Success || preRep.TerminationReason != "cancelled" ||
		preRep.ErrorCode == nil || *preRep.ErrorCode != "AL_CANCELLED" ||
		preRep.ExecutedOpcodes != 0 {
		t.Fatalf("stale or wrong report after pre-cancel: %+v", preRep)
	}

	// 2. Rapid cancel & immediate reuse stress test (no stale cancellation bleed)
	c.SetLimitOpcodeCount(0xFFFFFFFF)
	for i := 0; i < 12; i++ {
		c.SetExecutionTimeoutMs(2000)
		ctx, cancel := context.WithTimeout(context.Background(), 5*time.Millisecond)
		ok := c.CompileAndRunContext(ctx, "spin.atl", "var i = 0\nwhile (i < 100000000) { i = i + 1 }")
		cancel()
		if ok {
			t.Fatalf("iter %d: expected cancellation", i)
		}
		rep, err := c.GetExecutionReport()
		if err != nil || rep.TerminationReason != "cancelled" {
			t.Fatalf("iter %d: expected cancelled report, got %+v err=%v", i, rep, err)
		}
		// Immediately reuse compiler for normal execution
		c.SetExecutionTimeoutMs(0)
		if !c.CompileAndRun("reuse.atl", "val z = 6 * 7") {
			t.Fatalf("iter %d: reuse after cancel failed", i)
		}
		repOk, err := c.GetExecutionReport()
		if err != nil || !repOk.Success || repOk.TerminationReason != "completed" {
			t.Fatalf("iter %d: expected completed after reuse, got %+v err=%v", i, repOk, err)
		}
	}
}

func TestAIDeveloperExperienceWorkflow(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	getCalls := 0
	updateCalls := 0
	emailCalls := 0

	err = c.RegisterBuiltInLibrary("biz/order", `
class OrderInfo(
	val id: Int,
	val status: String
)
class Order {
	@native("order_get")
	static fun get(id: Int): OrderInfo
	@native("order_update")
	static fun updateStatus(id: Int, status: String): Bool
}
class Email {
	@native("email_send")
	static fun send(to: String, token: String): Bool
}
`, LibraryConfig{AutoImport: true}, map[string]any{
		"order_get": func(id int64) map[string]any {
			getCalls++
			return map[string]any{"id": id, "status": "pending"}
		},
		"order_update": func(id int64, status string) bool {
			updateCalls++
			return true
		},
		"email_send": func(to string, token string) bool {
			emailCalls++
			return true
		},
	})
	if err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	err = c.RegisterNativeMetadata(map[string]any{
		"Order.get":          map[string]any{"capabilities": []string{"order.read"}, "effects": []string{"read_data"}},
		"Order.updateStatus": map[string]any{"capabilities": []string{"order.write"}, "effects": []string{"write_data"}},
		"Email.send": map[string]any{
			"capabilities":  []string{"email.send"},
			"effects":       []string{"send_message", "external_call"},
			"sensitiveArgs": []int{1},
		},
	})
	if err != nil {
		t.Fatalf("RegisterNativeMetadata failed: %v", err)
	}

	workflow := `
val o = Order.get(123)
val ok = Order.updateStatus(o.id, "approved")
Email.send("ops@example.com", "TOP_SECRET_999")
`
	analysis, err := c.Analyze("wf.atl", workflow)
	if err != nil || analysis == nil || !analysis.OK || analysis.ID == 0 {
		t.Fatalf("Analyze failed: %+v err=%v", analysis, err)
	}

	deps, err := c.GetDependencies(analysis.ID)
	if err != nil || !deps.Complete {
		t.Fatalf("GetDependencies failed: %+v err=%v", deps, err)
	}
	caps, err := c.GetRequiredCapabilities(analysis.ID)
	if err != nil || !caps.Complete || len(caps.RequiredCapabilities) != 3 {
		t.Fatalf("GetRequiredCapabilities mismatch: %+v err=%v", caps, err)
	}
	effs, err := c.GetSideEffects(analysis.ID)
	if err != nil || !effs.ReadsData || !effs.WritesData || !effs.SendsMessage || !effs.Complete {
		t.Fatalf("GetSideEffects mismatch: %+v err=%v", effs, err)
	}

	// Strict Dry Run -> ZERO real external callbacks
	preview, err := c.DryRun("wf.atl", workflow, &DryRunOptions{
		Mocks: map[string]any{
			"Order.get":          map[string]any{"id": 123, "status": "pending"},
			"Order.updateStatus": true,
			"Email.send":         true,
		},
	})
	if err != nil || !preview.Success || !preview.Simulated || len(preview.Calls) != 3 {
		t.Fatalf("DryRun failed: %+v err=%v", preview, err)
	}
	if getCalls != 0 || updateCalls != 0 || emailCalls != 0 {
		t.Fatalf("DryRun invoked real callbacks: get=%d update=%d email=%d", getCalls, updateCalls, emailCalls)
	}

	// Real execution with trace + redaction
	_ = c.SetTraceConfig(TraceConfig{
		Enabled:             true,
		IncludeArguments:    true,
		IncludeReturnValues: true,
	})
	if !c.CompileAndRun("wf.atl", workflow) {
		t.Fatalf("real workflow run failed")
	}
	if getCalls != 1 || updateCalls != 1 || emailCalls != 1 {
		t.Fatalf("expected real calls (1,1,1), got (%d,%d,%d)", getCalls, updateCalls, emailCalls)
	}
	traceJSON := c.GetExecutionTraceJSON()
	if strings.Contains(traceJSON, "TOP_SECRET_999") {
		t.Fatalf("sensitive argument leaked into execution trace: %s", traceJSON)
	}
	if !strings.Contains(traceJSON, "<redacted>") {
		t.Fatalf("expected redacted marker in trace: %s", traceJSON)
	}
}
