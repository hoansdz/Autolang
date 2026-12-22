package autolang_test

import (
	"bytes"
	"errors"
	"fmt"
	"math"
	"strings"
	"sync"
	"testing"

	autolang "github.com/hoansdz/autolang-compiler"
)

type goCounter struct {
	Value int64
}

func (c *goCounter) Inc() int64 {
	c.Value++
	return c.Value
}

func (c *goCounter) Add(delta int64) int64 {
	c.Value += delta
	return c.Value
}

func (c *goCounter) Get() int64 {
	return c.Value
}

func (c *goCounter) Merge(other *goCounter) *goCounter {
	c.Value += other.Value
	return c
}

func (c *goCounter) Fail(msg string) error {
	return errors.New(msg)
}

type goPerson struct {
	Name  string  `autolang:"name"`
	Age   int64   `autolang:"age"`
	Score float64 `autolang:"score"`
	Note  *string `autolang:"note"`
}

func TestBasicCompileRunAndOutput(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	if ok := c.CompileAndRun("main.al", `println("Hello Go!")`); !ok {
		t.Fatalf("CompileAndRun failed: err=%v exc=%v out=%q", c.HasError(), c.HasException(), c.GetOutput())
	}
	if !strings.Contains(c.GetOutput(), "Hello Go!") {
		t.Fatalf("unexpected output: %q", c.GetOutput())
	}

	c.SetOutput("manual\n")
	if got := c.GetOutput(); got != "manual\n" {
		t.Fatalf("SetOutput/GetOutput mismatch: %q", got)
	}
	c.ClearOutput()
	if got := c.GetOutput(); got != "" {
		t.Fatalf("ClearOutput expected empty, got %q", got)
	}

	c.Refresh()
	if ok := c.Compile("sep.al", `val a = 15; val b = 25; println("Sum: " + (a + b))`); !ok {
		t.Fatalf("Compile failed")
	}
	if ok := c.Run(); !ok {
		t.Fatalf("Run failed")
	}
	if !strings.Contains(c.GetOutput(), "Sum: 40") {
		t.Fatalf("unexpected separate compile/run output: %q", c.GetOutput())
	}
}

func TestConfigAndGettersSetters(t *testing.T) {
	cfg := map[string]any{
		"showWarnings": true,
		"limits": map[string]any{
			"maxOpcodeCount":     50000,
			"executionTimeoutMs": 2500,
			"maxMemoryBytes":     10485760,
			"enableGC":           true,
		},
		"compatibility": map[string]any{
			"strictMode":                  false,
			"enableKotlinCompat":          true,
			"autoCloseBracketsOnEof":      false,
			"allowImplicitVarDeclaration": true,
		},
		"libraries": map[string]any{
			"http": map[string]any{"enabled": true},
			"file": map[string]any{"enabled": false},
		},
	}

	c, err := autolang.NewCompilerWithConfig(cfg)
	if err != nil {
		t.Fatalf("NewCompilerWithConfig failed: %v", err)
	}
	defer c.Close()

	if c.GetLimitOpcodeCount() != 50000 {
		t.Fatalf("limit opcode mismatch: %d", c.GetLimitOpcodeCount())
	}
	if c.GetExecutionTimeoutMs() != 2500 {
		t.Fatalf("timeout mismatch: %d", c.GetExecutionTimeoutMs())
	}
	if c.GetMaxManagedMemory() != 10485760 {
		t.Fatalf("max memory mismatch: %d", c.GetMaxManagedMemory())
	}
	if !c.GetEnableGC() {
		t.Fatalf("expected GC enabled")
	}
	if c.GetStrictMode() {
		t.Fatalf("expected strictMode false")
	}
	if !c.GetShowWarnings() {
		t.Fatalf("expected showWarnings true")
	}
	if c.GetAutoCloseBracketsOnEof() {
		t.Fatalf("expected autoCloseBracketsOnEof false")
	}
	if !c.GetAllowImplicitVarDeclaration() {
		t.Fatalf("expected allowImplicitVarDeclaration true")
	}

	c.SetStrictMode(true)
	if !c.GetStrictMode() {
		t.Fatalf("expected strictMode true after setter")
	}
	c.SetLimitOpcodeCount(12345)
	if c.GetLimitOpcodeCount() != 12345 {
		t.Fatalf("limit opcode setter mismatch")
	}
	c.SetExecutionTimeoutMs(999)
	if c.GetExecutionTimeoutMs() != 999 {
		t.Fatalf("timeout setter mismatch")
	}

	if _, err := autolang.NewCompiler("{invalid json"); err == nil {
		t.Fatalf("expected error for invalid JSON config")
	}
}

func TestErrorsWarningsGoErrorsAndPanics(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	var errLogs []string
	var warnLogs []string
	c.SetOnError(func(msg string) { errLogs = append(errLogs, msg) })
	c.SetOnWarning(func(msg string) { warnLogs = append(warnLogs, msg) })
	c.SetShowWarnings(true)

	header := `
@native("go_fail")
fun goFail(msg: String): Int

@native("go_panic")
fun goPanic(): Int
`
	funcs := map[string]any{
		"go_fail": func(msg string) (int64, error) {
			return 0, errors.New("err:" + msg)
		},
		"go_panic": func() int64 {
			panic("boom from go")
		},
	}
	if err := c.RegisterBuiltInLibrary("err_lib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
var caught1 = ""
try {
    goFail("bad")
} catch (e: Exception) {
    caught1 = e.message
}
println("C1:" + caught1)

var caught2 = ""
try {
    goPanic()
} catch (e: Exception) {
    caught2 = e.message
}
println("C2:" + caught2)
`
	if ok := c.CompileAndRun("try_go.al", script); !ok {
		t.Fatalf("script failed: err=%v exc=%v out=%q", c.HasError(), c.HasException(), c.GetOutput())
	}
	out := c.GetOutput()
	if !strings.Contains(out, "C1:err:bad") {
		t.Fatalf("expected Go error caught in AutoLang, got %q", out)
	}
	if !strings.Contains(out, "C2:Go panic: boom from go") {
		t.Fatalf("expected Go panic caught in AutoLang, got %q", out)
	}

	// Uncaught compile error callback
	c.Refresh()
	if ok := c.CompileAndRun("bad.al", "var x = noSuchFunc()"); ok {
		t.Fatalf("expected compile error")
	}
	if !c.HasCompilerError() || len(errLogs) == 0 {
		t.Fatalf("expected compiler error and onError callback, got hasErr=%v logs=%v", c.HasCompilerError(), errLogs)
	}

	// Uncaught runtime exception
	c.Refresh()
	if ok := c.CompileAndRun("rt_err.al", "val a = [1, 2]; val b = a[10]"); ok {
		t.Fatalf("expected runtime exception")
	}
	msg, hasExc := c.GetException()
	if !hasExc || msg == "" {
		t.Fatalf("expected runtime exception message, got has=%v msg=%q", hasExc, msg)
	}
}

func TestStaticFunctionsAndRawFunc(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	header := `
@no_constructor
class CustomMath {
    @native("add_int")
    static fun add(a: Int, b: Int): Int

    @native("sum_raw")
    static fun sumRaw(a: Int, b: Int, c: Int): Int
}
`
	funcs := map[string]any{
		"add_int": func(a, b int64) int64 { return a + b },
		"sum_raw": autolang.RawFunc(func(ctx *autolang.CallContext) (any, error) {
			if !ctx.IsStatic {
				return nil, errors.New("expected static call")
			}
			var sum int64
			for _, a := range ctx.Args {
				sum += a.(int64)
			}
			return sum, nil
		}),
	}
	if err := c.RegisterBuiltInLibrary("cmath", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
println("ADD:" + CustomMath.add(10, 20))
println("RAW:" + CustomMath.sumRaw(1, 2, 3))
`
	if !c.CompileAndRun("math.al", script) {
		t.Fatalf("failed: %q", c.GetOutput())
	}
	out := c.GetOutput()
	if !strings.Contains(out, "ADD:30") || !strings.Contains(out, "RAW:6") {
		t.Fatalf("unexpected output: %q", out)
	}
}

func TestGoObjectAndMethodExpressionThis(t *testing.T) {
	before := autolang.ActiveHostHandleCount()
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}

	header := `
@go_object
class Counter {
    @native("counter_new")
    static fun create(init: Int): Counter

    @native("counter_inc")
    fun inc(): Int

    @native("counter_add")
    fun add(delta: Int): Int

    @native("counter_get")
    fun get(): Int

    @native("counter_merge")
    fun merge(other: Counter): Counter

    @native("counter_fail")
    fun fail(msg: String): Void
}

@native("wrap_any")
fun wrapAny(label: String): GoObject

@native("unwrap_any")
fun unwrapAny(obj: GoObject): String
`
	funcs := map[string]any{
		"counter_new":   func(init int64) *goCounter { return &goCounter{Value: init} },
		"counter_inc":   (*goCounter).Inc,
		"counter_add":   (*goCounter).Add,
		"counter_get":   (*goCounter).Get,
		"counter_merge": (*goCounter).Merge,
		"counter_fail":  (*goCounter).Fail,
		"wrap_any":      func(label string) any { return &strings.Builder{} },
		"unwrap_any": func(obj any) string {
			if _, ok := obj.(*strings.Builder); ok {
				return "builder"
			}
			return "unknown"
		},
	}
	if err := c.RegisterBuiltInLibrary("counter_lib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
val a = Counter.create(10)
val b = Counter.create(5)
println("INC:" + a.inc())
println("ADD:" + a.add(4))
val m = a.merge(b)
println("MERGED:" + m.get())

val arr: Array<Counter> = [a, b]
println("ARR0:" + arr[0].get())

val mp: Map<String, Counter> = mapOf("first" to a, "second" to b)
println("MAP:" + mp["second"]!.get())

var errMsg = ""
try {
    a.fail("nope")
} catch (e: Exception) {
    errMsg = e.message
}
println("ERR:" + errMsg)

val g = wrapAny("hi")
println("GENERIC:" + unwrapAny(g))
`
	if !c.CompileAndRun("counter.al", script) {
		exc, _ := c.GetException()
		t.Fatalf("failed: err=%v exc=%q out=%q", c.HasError(), exc, c.GetOutput())
	}
	out := c.GetOutput()
	for _, want := range []string{"INC:11", "ADD:15", "MERGED:20", "ARR0:20", "MAP:5", "ERR:nope", "GENERIC:builder"} {
		if !strings.Contains(out, want) {
			t.Fatalf("missing %q in output:\n%s", want, out)
		}
	}

	c.Refresh()
	c.Close()
	after := autolang.ActiveHostHandleCount()
	if after != before {
		t.Fatalf("handle leak detected: before=%d after=%d", before, after)
	}
}

func TestBindMethodsReflectionHelper(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	header := `
@go_object
class AutoCounter {
    @native("ac_new")
    static fun create(init: Int): AutoCounter

    @native("ac_inc")
    fun inc(): Int

    @native("ac_add")
    fun add(delta: Int): Int

    @native("ac_Get")
    fun get(): Int
}
`
	funcs := autolang.BindMethods("ac_", (*goCounter)(nil))
	funcs["ac_new"] = func(init int64) *goCounter { return &goCounter{Value: init} }

	if err := c.RegisterBuiltInLibrary("ac_lib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
val ac = AutoCounter.create(100)
ac.inc()
ac.add(23)
println("VAL:" + ac.get())
`
	if !c.CompileAndRun("ac.al", script) {
		exc, _ := c.GetException()
		t.Fatalf("failed: exc=%q out=%q", exc, c.GetOutput())
	}
	if !strings.Contains(c.GetOutput(), "VAL:124") {
		t.Fatalf("unexpected output: %q", c.GetOutput())
	}
}

func TestGoObjectLifecycleNoLeak(t *testing.T) {
	before := autolang.ActiveHostHandleCount()
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	c.SetEnableGC(true)

	header := `
@go_object
class Token {
    @native("tok_new")
    static fun make(id: Int): Token

    @native("tok_id")
    fun id(): Int
}
`
	funcs := map[string]any{
		"tok_new": func(id int64) *goCounter { return &goCounter{Value: id} },
		"tok_id":  (*goCounter).Get,
	}
	if err := c.RegisterBuiltInLibrary("tok_lib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
var total = 0
for (i in 0..200) {
    val t = Token.make(i)
    total = total + t.id()
}
println("TOTAL:" + total)
`
	if !c.CompileAndRun("leak.al", script) {
		exc, _ := c.GetException()
		t.Fatalf("failed: exc=%q out=%q", exc, c.GetOutput())
	}
	if !strings.Contains(c.GetOutput(), "TOTAL:20100") {
		t.Fatalf("unexpected output: %q", c.GetOutput())
	}

	c.CollectGarbage()
	c.Refresh()
	c.Close()

	after := autolang.ActiveHostHandleCount()
	if after != before {
		t.Fatalf("host handle leak: before=%d after=%d", before, after)
	}
}

func TestGoObjectRejectMembersAndContextualKeyword(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	if !c.CompileAndRun("kw.al", "val go_object = 7\nval host_object = 8\nprintln(go_object + host_object)") {
		t.Fatalf("contextual keyword failed: %q", c.GetOutput())
	}
	if !strings.Contains(c.GetOutput(), "15") {
		t.Fatalf("unexpected output: %q", c.GetOutput())
	}

	c.Refresh()
	if c.Compile("bad.al", "@go_object\nclass Bad { var x: Int = 1 }") {
		t.Fatalf("expected compile error for member inside @go_object class")
	}
	if !c.HasCompilerError() {
		t.Fatalf("expected HasCompilerError() == true")
	}
}

func TestComplexTypeRoundTrip(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	header := `
class Person(val name: String, val age: Int, val score: Float, val note: String?)

@native("echo_ints")
fun echoInts(arr: Array<Int>): Array<Int>

@native("echo_floats")
fun echoFloats(arr: Array<Float>): Array<Float>

@native("echo_set")
fun echoSet(s: Set<String>): Set<String>

@native("echo_map")
fun echoMap(m: Map<String, Int>): Map<String, Int>

@native("echo_bytes")
fun echoBytes(b: Bytes): Bytes

@native("echo_person")
fun echoPerson(p: Person): Person

@native("make_json")
fun makeJson(): Json

@native("read_json")
fun readJson(j: Json): String
`
	funcs := map[string]any{
		"echo_ints": func(arr []int64) []int64 {
			out := make([]int64, len(arr))
			for i, v := range arr {
				out[i] = v * 2
			}
			return out
		},
		"echo_floats": func(arr []float64) []float64 { return arr },
		"echo_set": func(items []string) []string {
			return append(items, "go")
		},
		"echo_map": func(m map[string]int64) map[string]int64 {
			m["added"] = 99
			return m
		},
		"echo_bytes": func(b []byte) []byte {
			return bytes.ToUpper(b)
		},
		"echo_person": func(p goPerson) goPerson {
			p.Age++
			n := "updated"
			p.Note = &n
			return p
		},
		"make_json": func() map[string]any {
			return map[string]any{"lang": "go", "ok": true}
		},
		"read_json": func(j map[string]any) string {
			return fmt.Sprintf("%v:%v", j["lang"], j["ok"])
		},
	}
	if err := c.RegisterBuiltInLibrary("types_lib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
		t.Fatalf("RegisterBuiltInLibrary failed: %v", err)
	}

	script := `
val ints = echoInts([1, 2, 3])
println("INTS:" + ints[0] + "," + ints[2])

val flts = echoFloats([1.5, 2.5])
println("FLT:" + flts[1])

val s = echoSet(setOf("a", "b"))
println("SET_HAS_GO:" + s.contains("go") + ":" + s.size())

val m = echoMap(mapOf("x" to 10))
println("MAP:" + m["x"] + "," + m["added"])

val p = echoPerson(Person("An", 20, 9.5, null))
println("PERSON:" + p.name + ":" + p.age + ":" + (p.note ?? "none"))

val j = makeJson()
println("JSON:" + readJson(j))
`
	if !c.CompileAndRun("types.al", script) {
		exc, _ := c.GetException()
		t.Fatalf("failed: err=%v exc=%q out=%q", c.HasError(), exc, c.GetOutput())
	}
	out := c.GetOutput()
	for _, want := range []string{"INTS:2,6", "FLT:2.5", "SET_HAS_GO:1:3", "MAP:10,99", "PERSON:An:21:updated", "JSON:go:true"} {
		if !strings.Contains(out, want) {
			t.Fatalf("missing %q in output:\n%s", want, out)
		}
	}
	_ = math.Abs(0)
}

func TestLimitsAndFileSecurity(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	c.SetLimitOpcodeCount(500)
	if c.CompileAndRun("inf.al", "var i = 0; while (true) { i = i + 1 }") {
		t.Fatalf("expected opcode limit failure")
	}
	if !c.HasException() {
		t.Fatalf("expected exception on opcode limit")
	}

	c2, err := autolang.NewCompiler(`{"libraries":{"file":{"enabled":true,"allowRead":false,"allowWrite":false,"allowDelete":false}}}`)
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c2.Close()
	if c2.CompileAndRun("sec.al", "@import(\"std/file\")\nval content = File.read(\"README.md\")") {
		t.Fatalf("expected file read permission denial")
	}
}

func TestReflectionAndSemanticAPIs(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	libs, err := c.GetLibraries()
	if err != nil || len(libs) == 0 {
		t.Fatalf("GetLibraries failed: len=%d err=%v", len(libs), err)
	}
	foundGoBuiltin := false
	for _, l := range libs {
		if l.Name == "go/builtin" {
			foundGoBuiltin = true
		}
	}
	if !foundGoBuiltin {
		t.Fatalf("expected go/builtin library registered")
	}

	check, err := c.CheckScript("val x = 42\nval y = x + 1\n")
	if err != nil || !check.OK {
		t.Fatalf("CheckScript expected OK, got ok=%v err=%v diags=%v", check.OK, err, check.Diagnostics)
	}

	badCheck, err := c.CheckScript("val x = unknownSymbol()\n")
	if err != nil || badCheck.OK || len(badCheck.Diagnostics) == 0 {
		t.Fatalf("expected CheckScript diagnostic for unknown symbol, got %+v err=%v", badCheck, err)
	}

	syms, err := c.GetScriptSymbols("val num: Int = 10\nfun greet(name: String): String = name\n")
	if err != nil || syms == nil || len(syms.Functions) == 0 || len(syms.Globals) == 0 {
		t.Fatalf("GetScriptSymbols unexpected result: %+v err=%v", syms, err)
	}

	tm, err := c.TypeOf("val num = 123\nprintln(num)\n", 2, 12)
	if err != nil || tm == nil || tm.Name != "Int" {
		t.Fatalf("TypeOf unexpected result: %+v err=%v", tm, err)
	}

	scope, err := c.ScopeAt("fun f() {\n  val inner = 1\n  val z = inner\n}\n", 3, 10)
	if err != nil {
		t.Fatalf("ScopeAt error: %v", err)
	}
	foundInner := false
	for _, v := range scope {
		if v.Name == "inner" {
			foundInner = true
		}
	}
	if !foundInner {
		t.Fatalf("expected 'inner' in ScopeAt result, got %+v", scope)
	}
}

func TestConcurrentGoroutines(t *testing.T) {
	before := autolang.ActiveHostHandleCount()
	const workers = 8
	var wg sync.WaitGroup
	errs := make(chan error, workers)

	for w := 0; w < workers; w++ {
		wg.Add(1)
		go func(id int) {
			defer wg.Done()
			c, err := autolang.NewCompiler()
			if err != nil {
				errs <- err
				return
			}
			defer c.Close()

			header := `
@go_object
class WorkerCounter {
    @native("w_new")
    static fun make(n: Int): WorkerCounter
    @native("w_add")
    fun add(x: Int): Int
}
`
			funcs := map[string]any{
				"w_new": func(n int64) *goCounter { return &goCounter{Value: n} },
				"w_add": (*goCounter).Add,
			}
			if err := c.RegisterBuiltInLibrary("wlib", header, autolang.LibraryConfig{AutoImport: true}, funcs); err != nil {
				errs <- err
				return
			}

			script := fmt.Sprintf("val wc = WorkerCounter.make(%d)\nprintln(\"W:%d=\" + wc.add(100))", id, id)
			if !c.CompileAndRun("w.al", script) {
				exc, _ := c.GetException()
				errs <- fmt.Errorf("worker %d failed: hasErr=%v exc=%q out=%q", id, c.HasError(), exc, c.GetOutput())
				return
			}
			want := fmt.Sprintf("W:%d=%d", id, id+100)
			if !strings.Contains(c.GetOutput(), want) {
				errs <- fmt.Errorf("worker %d output mismatch: want %q got %q", id, want, c.GetOutput())
			}
		}(w)
	}

	wg.Wait()
	close(errs)
	for err := range errs {
		t.Error(err)
	}
	if after := autolang.ActiveHostHandleCount(); after != before {
		t.Fatalf("concurrent handle leak: before=%d after=%d", before, after)
	}
}

func TestBindingParityAPIs(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	defer c.Close()

	// 1. CheckScriptWithPath preserves virtual filename and range
	res, err := c.CheckScriptWithPath("main.atl", "println(unknownName)")
	if err != nil {
		t.Fatalf("CheckScriptWithPath failed: %v", err)
	}
	if res.OK || len(res.Diagnostics) == 0 {
		t.Fatalf("expected diagnostic error, got %+v", res)
	}
	d := res.Diagnostics[0]
	if d.File != "main.atl" || d.Line != 1 || d.Col != 9 || d.EndCol != 20 || d.Code != "UNRESOLVED_NAME" || d.Severity != "error" {
		t.Fatalf("unexpected diagnostic: %+v", d)
	}

	// 2. GetDiagnostics & ClearDiagnostics
	diags, err := c.GetDiagnostics()
	if err != nil || len(diags) == 0 {
		t.Fatalf("expected GetDiagnostics to return diagnostics, got %+v (err=%v)", diags, err)
	}
	c.ClearDiagnostics()
	diags, err = c.GetDiagnostics()
	if err != nil || len(diags) != 0 {
		t.Fatalf("expected empty diagnostics after ClearDiagnostics, got %+v (err=%v)", diags, err)
	}

	// 3. @json validation reports source file instead of stdlib
	jres, err := c.CheckScriptWithPath("json_generic_class.atl", "@json\nclass Box<T>(val value: T)\n")
	if err != nil {
		t.Fatalf("CheckScriptWithPath @json failed: %v", err)
	}
	if jres.OK || len(jres.Diagnostics) == 0 {
		t.Fatalf("expected @json generic class error, got %+v", jres)
	}
	if jres.Diagnostics[0].File != "json_generic_class.atl" {
		t.Fatalf("expected file json_generic_class.atl, got %q", jres.Diagnostics[0].File)
	}

	// 4. GetScriptSymbolsWithPath
	syms, err := c.GetScriptSymbolsWithPath("symbols.atl", "class Person(val name: String)\nfun hi(): String { return \"ok\" }\nval count = 1\n")
	if err != nil || syms == nil {
		t.Fatalf("GetScriptSymbolsWithPath failed: syms=%+v err=%v", syms, err)
	}
	if len(syms.Classes) == 0 || len(syms.Functions) == 0 || len(syms.Globals) == 0 {
		t.Fatalf("expected classes, functions, globals in symbols, got %+v", syms)
	}

	// 5. Structured runtime exception & stack trace
	ok := c.CompileAndRun("bounds.atl", "val a = [1, 2]\nprintln(a[5])")
	if ok || !c.HasException() {
		t.Fatalf("expected runtime exception")
	}
	ex, hasEx := c.GetExceptionInfo()
	if !hasEx || ex == nil {
		t.Fatalf("expected structured ExceptionInfo")
	}
	if !strings.Contains(ex.Message, "index out of range") {
		t.Fatalf("unexpected exception message: %q", ex.Message)
	}
	if ex.File != "bounds.atl" || ex.Line != 2 {
		t.Fatalf("unexpected exception location: %+v", ex)
	}
	if len(ex.StackTrace) == 0 {
		t.Fatalf("expected non-empty stack trace, got %+v", ex)
	}
	foundMain := false
	for _, f := range ex.StackTrace {
		if f.FunctionName == ".main" && f.File == "bounds.atl" && f.Line == 2 {
			foundMain = true
			break
		}
	}
	if !foundMain {
		t.Fatalf("expected .main frame at bounds.atl:2 in stackTrace: %+v", ex.StackTrace)
	}
}
