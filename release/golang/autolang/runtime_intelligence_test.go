package autolang

import (
	"context"
	"encoding/json"
	"strings"
	"testing"
	"time"
)

func TestRuntimeIntelligenceEndToEnd(t *testing.T) {
	c, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	// 1. Execution report
	c.SetCollectDetailedMetrics(true)
	if !c.CompileAndRun("ri.atl", "var s = 0\nvar i = 0\nwhile (i < 50) { s = s + i\ni = i + 1 }") {
		t.Fatalf("expected compile and run success")
	}
	rep, err := c.GetExecutionReport()
	if err != nil {
		t.Fatalf("GetExecutionReport failed: %v", err)
	}
	if !rep.Success || rep.TerminationReason != "completed" || rep.ExecutedOpcodes == 0 {
		t.Fatalf("unexpected report: %+v", rep)
	}
	if rep.CompilationTimeMs == nil || rep.GCTimeMs == nil || rep.NativeExecutionTimeMs == nil {
		t.Fatalf("expected detailed metrics populated: %+v", rep)
	}

	// 2. Structured diagnostics
	if c.CompileAndRun("tm.atl", `val a: Int = "oops"`) {
		t.Fatalf("expected compile error")
	}
	diags, err := c.GetStructuredDiagnostics()
	if err != nil {
		t.Fatalf("GetStructuredDiagnostics failed: %v", err)
	}
	if len(diags) == 0 || diags[0].Code != "AL_TYPE_MISMATCH" || diags[0].Phase != "compile" {
		t.Fatalf("unexpected diagnostics: %+v", diags)
	}

	// 3. API Schema Export
	incFalse := false
	incTrue := true
	schemaJSON, err := c.ExportApiSchema(&ApiSchemaOptions{
		IncludeBuiltins:        &incFalse,
		IncludeStandardLibrary: &incTrue,
		IncludeNativeLibraries: &incFalse,
		IncludeDocumentation:   &incTrue,
	})
	if err != nil {
		t.Fatalf("ExportApiSchema failed: %v", err)
	}
	var parsed map[string]any
	if err := json.Unmarshal([]byte(schemaJSON), &parsed); err != nil {
		t.Fatalf("schema is not valid JSON: %v", err)
	}
	if v, ok := parsed["schemaVersion"].(float64); !ok || v != 1 {
		t.Fatalf("expected schemaVersion=1, got %v", parsed["schemaVersion"])
	}
	md, err := c.ExportApiMarkdown(&ApiSchemaOptions{IncludeBuiltins: &incFalse, IncludeStandardLibrary: &incTrue})
	if err != nil || !strings.Contains(md, "# ") {
		t.Fatalf("unexpected markdown export: %v %q", err, md)
	}
	compact, err := c.ExportCompactSchema(&ApiSchemaOptions{IncludeBuiltins: &incFalse, IncludeStandardLibrary: &incTrue})
	if err != nil || len(compact) == 0 {
		t.Fatalf("unexpected compact export: %v", err)
	}

	// 4. Native Call Limits (limit = 0)
	c2, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler c2 failed: %v", err)
	}
	defer c2.Close()
	called := 0
	if err := c2.RegisterBuiltInLibrary("biz/op", "@native(\"ping\")\nfun ping(): Int", LibraryConfig{AutoImport: true}, map[string]any{
		"ping": func() int64 {
			called++
			return int64(called)
		},
	}); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}
	c2.SetMaxNativeCalls(2)
	if c2.CompileAndRun("lim.atl", "ping()\nping()\nping()") {
		t.Fatalf("expected native call limit violation")
	}
	repLim, err := c2.GetExecutionReport()
	if err != nil {
		t.Fatalf("GetExecutionReport failed: %v", err)
	}
	if called != 2 || repLim.TerminationReason != "native_call_limit_exceeded" || repLim.RejectedNativeCallCount != 1 {
		t.Fatalf("unexpected native limit report: called=%d rep=%+v", called, repLim)
	}

	// 5. Cancellation via Context from another goroutine
	c3, err := NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler c3 failed: %v", err)
	}
	defer c3.Close()
	c3.SetLimitOpcodeCount(0xFFFFFFFF)
	c3.SetExecutionTimeoutMs(5000)
	ctx, cancel := context.WithTimeout(context.Background(), 20*time.Millisecond)
	defer cancel()
	if c3.CompileAndRunContext(ctx, "loop.atl", "var i = 0\nwhile (i < 1000000000) { i = i + 1 }") {
		t.Fatalf("expected cancellation")
	}
	repCancel, err := c3.GetExecutionReport()
	if err != nil {
		t.Fatalf("GetExecutionReport failed: %v", err)
	}
	if repCancel.TerminationReason != "cancelled" || repCancel.ErrorCode == nil || *repCancel.ErrorCode != "AL_CANCELLED" {
		t.Fatalf("unexpected cancel report: %+v", repCancel)
	}
	// Reuse after cancel
	c3.SetExecutionTimeoutMs(0)
	if !c3.CompileAndRun("ok.atl", "val z = 21 * 2") {
		t.Fatalf("expected reuse after cancel to succeed")
	}
}
