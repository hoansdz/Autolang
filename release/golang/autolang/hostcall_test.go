package autolang_test

import (
	"errors"
	"runtime"
	"strings"
	"sync"
	"testing"

	autolang "github.com/hoansdz/autolang-compiler"
)

func keepAliveCompiler(t *testing.T, code string) *autolang.Compiler {
	t.Helper()
	c, err := autolang.NewCompiler(`{"keepAliveAfterRun": true}`)
	if err != nil {
		t.Fatalf("NewCompiler failed: %v", err)
	}
	t.Cleanup(c.Close)
	if code != "" && !c.CompileAndRun("main.al", code) {
		t.Fatalf("program failed: %q", c.GetOutput())
	}
	return c
}

func mustCall(t *testing.T, c *autolang.Compiler, name string, args ...any) any {
	t.Helper()
	out, err := c.CallFunction(name, args...)
	if err != nil {
		t.Fatalf("%s failed: %v", name, err)
	}
	return out
}

func wantCallError(t *testing.T, err error, part string) {
	t.Helper()
	var callErr *autolang.CallError
	if !errors.As(err, &callErr) {
		t.Fatalf("expected a CallError, got %T: %v", err, err)
	}
	if !strings.Contains(strings.ToLower(callErr.Message), part) {
		t.Fatalf("expected %q in %q", part, callErr.Message)
	}
}

const counterProgram = `
var total = 0
fun add(n: Int): Int {
    total += n
    return total
}
fun greet(name: String?): String {
    if (name == null) {
        return "nobody"
    }
    return "Hi " + name
}
fun fail(n: Int): Int {
    if (n > 1) {
        throw Exception("too big")
    }
    return n
}
fun show(text: String) { println(text) }
fun makeAdder(step: Int): (Int) -> Int {
    return { x: Int -> x + step }
}
`

func TestKeepAliveIsOffByDefault(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	if c.GetKeepAliveAfterRun() {
		t.Fatal("keep alive must be off by default")
	}
	if !c.CompileAndRun("main.al", counterProgram) || c.IsProgramAlive() {
		t.Fatal("the program must end after the run")
	}
	_, err = c.CallFunction("add", 1)
	wantCallError(t, err, "")

	c.SetKeepAliveAfterRun(true)
	if !c.CompileAndRun("main.al", counterProgram) || !c.IsProgramAlive() {
		t.Fatal("the program must be kept")
	}
	if got := mustCall(t, c, "add", 2); got != int64(2) {
		t.Fatalf("unexpected result %v", got)
	}
}

func TestCallFunctionKeepsState(t *testing.T) {
	c := keepAliveCompiler(t, counterProgram)
	mustCall(t, c, "add", 5)
	if got := mustCall(t, c, "add", int64(7)); got != int64(12) {
		t.Fatalf("globals were not kept: %v", got)
	}
	if got := mustCall(t, c, "greet", nil); got != "nobody" {
		t.Fatalf("null argument: %v", got)
	}
	if got := mustCall(t, c, "greet", "Lan"); got != "Hi Lan" {
		t.Fatalf("string argument: %v", got)
	}
	c.ClearOutput()
	if got := mustCall(t, c, "show", "from Go"); got != nil {
		t.Fatalf("a function without result must return nil, got %v", got)
	}
	if !strings.Contains(c.GetOutput(), "from Go") {
		t.Fatalf("output was lost: %q", c.GetOutput())
	}

	c.CollectGarbage()
	if got := mustCall(t, c, "add", 0); got != int64(12) {
		t.Fatalf("garbage collection lost the globals: %v", got)
	}
	if err := c.ReleaseProgram(); err != nil {
		t.Fatal(err)
	}
	if c.IsProgramAlive() {
		t.Fatal("the program must have ended")
	}
	_, err := c.CallFunction("add", 1)
	wantCallError(t, err, "")
}

func TestCallFunctionErrors(t *testing.T) {
	c := keepAliveCompiler(t, counterProgram)
	_, err := c.CallFunction("missing")
	wantCallError(t, err, "missing")
	_, err = c.CallFunction("add")
	wantCallError(t, err, "argument")
	_, err = c.CallFunction("add", nil)
	wantCallError(t, err, "null")
	if _, err = c.CallFunction("add", "text"); err == nil {
		t.Fatal("a wrong argument type must fail")
	}

	_, err = c.CallFunction("fail", 5)
	var thrown *autolang.ProgramException
	if !errors.As(err, &thrown) {
		t.Fatalf("expected a ProgramException, got %T: %v", err, err)
	}
	if thrown.Info.Message != "too big" || thrown.Info.Line != 15 {
		t.Fatalf("unexpected exception: %+v", thrown.Info)
	}
	if got := mustCall(t, c, "fail", 1); got != int64(1) {
		t.Fatalf("the program must survive an exception, got %v", got)
	}
}

func TestCallFunctionByID(t *testing.T) {
	c := keepAliveCompiler(t, "fun pick(n: Int): String { return \"int\" }\nfun pick(s: String): String { return \"text\" }\n")
	functions, err := c.GetFunctions()
	if err != nil {
		t.Fatal(err)
	}
	seen := map[any]bool{}
	for _, f := range functions {
		if f.Name != "pick" {
			continue
		}
		var arg any = 1
		if f.Params[0].Type.Name == "String" {
			arg = "x"
		}
		out, err := c.CallFunctionByID(f.ID, arg)
		if err != nil {
			t.Fatal(err)
		}
		seen[out] = true
	}
	if !seen["int"] || !seen["text"] {
		t.Fatalf("not every overload was called: %v", seen)
	}
}

func TestHeldFunctions(t *testing.T) {
	c := keepAliveCompiler(t, counterProgram)
	add := mustCall(t, c, "makeAdder", 10).(*autolang.Function)
	if add.ParamCount() != 1 || !add.IsAlive() {
		t.Fatalf("unexpected function: params=%d alive=%v", add.ParamCount(), add.IsAlive())
	}
	c.CollectGarbage()
	if out, err := add.Call(5); err != nil || out != int64(15) {
		t.Fatalf("closure call: %v, %v", out, err)
	}
	_, err := add.Call()
	wantCallError(t, err, "argument")

	add.Release()
	add.Release()
	if add.IsAlive() {
		t.Fatal("a released function must not be alive")
	}
	_, err = add.Call(1)
	wantCallError(t, err, "released")

	old := mustCall(t, c, "makeAdder", 1).(*autolang.Function)
	c.Refresh()
	if old.IsAlive() {
		t.Fatal("a function must end with its program")
	}
	_, err = old.Call(1)
	wantCallError(t, err, "")

	c.Close()
	_, err = old.Call(1)
	wantCallError(t, err, "closed")
	old.Release()
}

func TestForgottenFunctionsAreReleased(t *testing.T) {
	c := keepAliveCompiler(t, counterProgram)
	for i := 0; i < 200; i++ {
		mustCall(t, c, "makeAdder", i)
		if i%50 == 0 {
			runtime.GC()
		}
	}
	runtime.GC()
	if got := mustCall(t, c, "add", 1); got != int64(1) {
		t.Fatalf("unexpected result %v", got)
	}
}

func TestNativeReceivesClosure(t *testing.T) {
	c := keepAliveCompiler(t, "")
	var saved *autolang.Function
	var nestedErr error
	err := c.RegisterBuiltInLibrary("ui", `
@native("on_click")
fun onClick(action: (Int) -> Int): Int
@native("rerun")
fun rerun()
`, autolang.LibraryConfig{AutoImport: true}, map[string]any{
		"on_click": func(f *autolang.Function) (any, error) {
			saved = f
			return f.Call(1)
		},
		"rerun": func() {
			nestedErr = c.ReleaseProgram()
			c.Refresh()
			_, _ = c.CheckScript("val a = 1")
			c.CollectGarbage()
		},
	})
	if err != nil {
		t.Fatal(err)
	}
	if !c.CompileAndRun("main.al", "var clicks = 0\nval first = onClick({ n: Int -> clicks += n\n clicks })\nprintln(\"first \" + first)\nrerun()\nprintln(\"done\")\n") {
		t.Fatalf("program failed: %q", c.GetOutput())
	}
	if out := c.GetOutput(); !strings.Contains(out, "first 1") || !strings.Contains(out, "done") {
		t.Fatalf("unexpected output: %q", out)
	}
	wantCallError(t, nestedErr, "")
	if out, err := saved.Call(4); err != nil || out != int64(5) {
		t.Fatalf("the saved closure: %v, %v", out, err)
	}
}

func TestCloseDuringExecution(t *testing.T) {
	c, err := autolang.NewCompiler()
	if err != nil {
		t.Fatal(err)
	}
	err = c.RegisterBuiltInLibrary("host", "@native(\"stop\")\nfun stop()\n",
		autolang.LibraryConfig{AutoImport: true}, map[string]any{"stop": func() { c.Close() }})
	if err != nil {
		t.Fatal(err)
	}
	if !c.CompileAndRun("main.al", "stop()\nval a = 1\nprintln(a)") {
		t.Fatal("closing from inside a program must wait for it")
	}
	_, err = c.CallFunction("anything")
	wantCallError(t, err, "closed")
}

func TestCallsFromManyGoroutines(t *testing.T) {
	c := keepAliveCompiler(t, counterProgram)
	var wg sync.WaitGroup
	for i := 0; i < 8; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for j := 0; j < 25; j++ {
				if _, err := c.CallFunction("add", 1); err != nil {
					t.Error(err)
					return
				}
			}
		}()
	}
	wg.Wait()
	if got := mustCall(t, c, "add", 0); got != int64(200) {
		t.Fatalf("lost calls: %v", got)
	}
}
