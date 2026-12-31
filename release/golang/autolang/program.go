package autolang

/*
#include <stdlib.h>
#include "autolang_cabi.h"
*/
import "C"

import (
	"context"
	"encoding/json"
	"errors"
	"runtime"
	"sync"
	"unsafe"
)

// ProgramCompileOptions configures CompileProgram.
type ProgramCompileOptions struct {
	Inputs                map[string]any `json:"inputs,omitempty"`
	EntryPoint            string         `json:"entryPoint,omitempty"`
	AllowLateinitKeyword  *bool          `json:"allowLateinitKeyword,omitempty"`
	AllowNonNullAssertion *bool          `json:"allowNonNullAssertion,omitempty"`
	StrictInputs          *bool          `json:"strictInputs,omitempty"`
}

// ProgramExecutionLimits configures per-execution ceilings.
// Execution options may tighten configured compiler limits, never relax them.
type ProgramExecutionLimits struct {
	MaxOpcodeCount       *uint32           `json:"maxOpcodeCount,omitempty"`
	MaxMemoryBytes       *uint64           `json:"maxMemoryBytes,omitempty"`
	ExecutionTimeoutMs   *uint32           `json:"executionTimeoutMs,omitempty"`
	MaxNativeCalls       *uint64           `json:"maxNativeCalls,omitempty"`
	NativeFunctionLimits map[string]uint64 `json:"nativeFunctionLimits,omitempty"`
}

// ProgramExecutionOptions configures a single Run / Call / Function invocation.
type ProgramExecutionOptions struct {
	Limits           *ProgramExecutionLimits `json:"limits,omitempty"`
	Trace            *TraceConfig            `json:"trace,omitempty"`
	CapabilityPolicy *CapabilityPolicy       `json:"capabilityPolicy,omitempty"`
	Mocks            map[string]any          `json:"mocks,omitempty"`
	CaptureOutput    *bool                   `json:"captureOutput,omitempty"`
	EntryPoint       string                  `json:"entryPoint,omitempty"`
}

// ProgramDryRunOptions configures a dry run over an already compiled program.
type ProgramDryRunOptions struct {
	Strict           *bool                   `json:"strict,omitempty"`
	IncludeTrace     *bool                   `json:"includeTrace,omitempty"`
	Mocks            map[string]any          `json:"mocks,omitempty"`
	Limits           *ProgramExecutionLimits `json:"limits,omitempty"`
	CapabilityPolicy *CapabilityPolicy       `json:"capabilityPolicy,omitempty"`
	EntryPoint       string                  `json:"entryPoint,omitempty"`
}

// ProgramParamInfo describes a parameter of an exported function.
type ProgramParamInfo struct {
	Name       string `json:"name"`
	Type       string `json:"type"`
	Nullable   bool   `json:"nullable"`
	HasDefault bool   `json:"hasDefault"`
}

// ProgramFunctionInfo describes an exported function in a compiled program.
type ProgramFunctionInfo struct {
	ID             uint32             `json:"id"`
	Name           string             `json:"name"`
	QualifiedName  string             `json:"qualifiedName"`
	Params         []ProgramParamInfo `json:"params"`
	ReturnType     string             `json:"returnType"`
	ReturnNullable bool               `json:"returnNullable"`
	IsStatic       bool               `json:"isStatic"`
	IsNative       bool               `json:"isNative"`
	IsHostCallable bool               `json:"isHostCallable"`
}

// ProgramInputInfo describes a compile-time resolved typed input slot.
type ProgramInputInfo struct {
	Name     string `json:"name"`
	Type     string `json:"type"`
	Nullable bool   `json:"nullable"`
	Required bool   `json:"required"`
	SlotID   uint32 `json:"slotId"`
}

// ProgramIntrospection holds metadata extracted from a compiled program without re-parsing.
type ProgramIntrospection struct {
	ProgramID            uint64                `json:"programId"`
	SourcePath           string                `json:"sourcePath"`
	EntryPoint           string                `json:"entryPoint"`
	Valid                bool                  `json:"valid"`
	InvalidReason        string                `json:"invalidReason"`
	Inputs               []ProgramInputInfo    `json:"inputs"`
	OutputType           string                `json:"outputType"`
	ExportedFunctions    []ProgramFunctionInfo `json:"exportedFunctions"`
	ImportedLibraries    []string              `json:"importedLibraries"`
	RequiredCapabilities []string              `json:"requiredCapabilities"`
	SideEffects          []string              `json:"sideEffects"`
	BytecodeSize         uint64                `json:"bytecodeSize"`
	SnapshotBytes        uint64                `json:"snapshotBytes"`
	FunctionCount        uint64                `json:"functionCount"`
	ClassCount           uint64                `json:"classCount"`
}

// ProgramCounters reports compile-reuse verification counters.
type ProgramCounters struct {
	LexCount                uint64 `json:"lexCount"`
	ParseCount              uint64 `json:"parseCount"`
	CodegenCount            uint64 `json:"codegenCount"`
	RunCount                uint64 `json:"runCount"`
	CallCount               uint64 `json:"callCount"`
	FunctionHandleCallCount uint64 `json:"functionHandleCallCount"`
	FunctionNameLookupCount uint64 `json:"functionNameLookupCount"`
	SnapshotRestoreCount    uint64 `json:"snapshotRestoreCount"`
	SnapshotSkipCount       uint64 `json:"snapshotSkipCount"`
}

// ProgramExecutionResult holds the structured result and typed output of an execution.
type ProgramExecutionResult struct {
	Success        bool                   `json:"success"`
	ValueKind      string                 `json:"valueKind"`
	Value          any                    `json:"value"`
	Output         string                 `json:"output"`
	Report         ExecutionReport        `json:"report"`
	Diagnostics    []StructuredDiagnostic `json:"diagnostics"`
	ExecutionTrace ExecutionTrace         `json:"executionTrace"`
	ErrorCode      string                 `json:"errorCode,omitempty"`
	ErrorMessage   string                 `json:"errorMessage,omitempty"`
	Exception      *ExceptionInfo         `json:"exception,omitempty"`
}

// ProgramDryRunResult holds the simulated dry-run result for a compiled program.
type ProgramDryRunResult struct {
	Success         bool                   `json:"success"`
	Mode            string                 `json:"mode"`
	Simulated       bool                   `json:"simulated"`
	ValueKind       string                 `json:"valueKind"`
	Value           any                    `json:"value"`
	Output          string                 `json:"output"`
	Calls           []DryRunCall           `json:"calls"`
	ExecutionReport ExecutionReport        `json:"executionReport"`
	ExecutionTrace  ExecutionTrace         `json:"executionTrace"`
	Diagnostics     []StructuredDiagnostic `json:"diagnostics"`
	ErrorCode       string                 `json:"errorCode,omitempty"`
	ErrorMessage    string                 `json:"errorMessage,omitempty"`
}

// Program represents a reusable compiled AutoLang program bound to its owning Compiler.
type Program struct {
	mu  sync.Mutex
	ptr *C.AutolangProgram
}

// ProgramFunction represents a pre-resolved function handle on a Program.
type ProgramFunction struct {
	mu   sync.Mutex
	ptr  *C.AutolangProgramFunction
	info ProgramFunctionInfo
}

func marshalOptionalJSON(v any) (string, error) {
	if v == nil {
		return "{}", nil
	}
	b, err := json.Marshal(v)
	if err != nil {
		return "", err
	}
	return string(b), nil
}

func bindContextCancel(ctx context.Context) (*C.AutolangCancelToken, func()) {
	if ctx == nil || ctx.Done() == nil {
		return nil, func() {}
	}
	tok := C.al_cancel_token_create()
	if tok == nil {
		return nil, func() {}
	}
	if ctx.Err() != nil {
		C.al_cancel_token_cancel(tok)
		return tok, func() {
			C.al_cancel_token_destroy(tok)
		}
	}
	done := make(chan struct{})
	go func() {
		select {
		case <-ctx.Done():
			C.al_cancel_token_cancel(tok)
		case <-done:
		}
	}()
	return tok, func() {
		close(done)
		C.al_cancel_token_destroy(tok)
	}
}

// CompileProgram compiles source once into a reusable Program handle.
func (c *Compiler) CompileProgram(source string, options ...ProgramCompileOptions) (*Program, error) {
	return c.CompileProgramWithPath("main.atl", source, options...)
}

// CompileProgramWithPath compiles source with an explicit virtual path into a reusable Program handle.
func (c *Compiler) CompileProgramWithPath(path, source string, options ...ProgramCompileOptions) (*Program, error) {
	c.mu.Lock()
	if c.ptr == nil || c.closing {
		c.mu.Unlock()
		return nil, errors.New("compiler has been closed")
	}
	cPtr := c.ptr
	c.mu.Unlock()

	var optJSON string = "{}"
	if len(options) > 0 {
		var err error
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}

	cPath := C.CString(path)
	cSource := C.CString(source)
	cOpts := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cSource))
	defer C.free(unsafe.Pointer(cOpts))

	var cErr *C.char
	ptr := C.al_compiler_compile_program(cPtr, cPath, cSource, cOpts, &cErr)
	if ptr == nil {
		errMsg := takeCString(cErr)
		if errMsg == "" {
			errMsg = "failed to compile program"
		}
		return nil, errors.New(errMsg)
	}
	p := &Program{ptr: ptr}
	runtime.SetFinalizer(p, (*Program).Close)
	return p, nil
}

// Close releases the compiled program handle safely (idempotent).
func (p *Program) Close() {
	if p == nil {
		return
	}
	p.mu.Lock()
	ptr := p.ptr
	p.ptr = nil
	p.mu.Unlock()
	if ptr != nil {
		runtime.SetFinalizer(p, nil)
		C.al_program_destroy(ptr)
	}
}

// IsValid reports whether the program and its owning compiler/bindings remain valid.
func (p *Program) IsValid() bool {
	if p == nil {
		return false
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return false
	}
	return C.al_program_is_valid(ptr) != 0
}

// Run executes the compiled program with isolated state and optional typed inputs.
func (p *Program) Run(inputs map[string]any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	return p.RunContext(context.Background(), inputs, options...)
}

// RunContext executes the compiled program with context cancellation support.
func (p *Program) RunContext(ctx context.Context, inputs map[string]any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}

	inJSON, err := marshalOptionalJSON(inputs)
	if err != nil {
		return nil, err
	}
	var optJSON string = "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}

	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()

	cIn := C.CString(inJSON)
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cIn))
	defer C.free(unsafe.Pointer(cOpt))

	raw := takeCString(C.al_program_run_json(ptr, cIn, cOpt, tok))
	var res ProgramExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// Call invokes an exported function by name on the compiled program without recompiling.
func (p *Program) Call(funcName string, args []any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	return p.CallContext(context.Background(), funcName, args, options...)
}

// CallContext invokes an exported function with context cancellation support.
func (p *Program) CallContext(ctx context.Context, funcName string, args []any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	if args == nil {
		args = []any{}
	}
	argsBytes, err := json.Marshal(args)
	if err != nil {
		return nil, err
	}
	var optJSON string = "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}

	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()

	cName := C.CString(funcName)
	cArgs := C.CString(string(argsBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cArgs))
	defer C.free(unsafe.Pointer(cOpt))

	raw := takeCString(C.al_program_call_json(ptr, cName, cArgs, cOpt, tok))
	var res ProgramExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// CallNamed invokes an exported function using named arguments.
func (p *Program) CallNamed(funcName string, namedArgs map[string]any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	argsJSON, err := marshalOptionalJSON(namedArgs)
	if err != nil {
		return nil, err
	}
	var optJSON string = "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}

	cName := C.CString(funcName)
	cArgs := C.CString(argsJSON)
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cArgs))
	defer C.free(unsafe.Pointer(cOpt))

	raw := takeCString(C.al_program_call_named_json(ptr, cName, cArgs, cOpt, nil))
	var res ProgramExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// DryRun simulates execution of the compiled program with scoped mocks without recompiling.
func (p *Program) DryRun(inputs map[string]any, options ...ProgramDryRunOptions) (*ProgramDryRunResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	inJSON, err := marshalOptionalJSON(inputs)
	if err != nil {
		return nil, err
	}
	var optJSON string = "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	cIn := C.CString(inJSON)
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cIn))
	defer C.free(unsafe.Pointer(cOpt))

	raw := takeCString(C.al_program_dry_run_json(ptr, cIn, cOpt, nil))
	var res ProgramDryRunResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// Introspect returns metadata about the compiled program without re-parsing source.
func (p *Program) Introspect() (*ProgramIntrospection, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	raw := takeCString(C.al_program_introspect_json(ptr))
	if raw == "" || raw == "null" {
		return nil, errors.New("failed to introspect program")
	}
	var info ProgramIntrospection
	if err := json.Unmarshal([]byte(raw), &info); err != nil {
		return nil, err
	}
	return &info, nil
}

// GetCounters returns compilation-reuse counters for verification and profiling.
func (p *Program) GetCounters() (*ProgramCounters, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	raw := takeCString(C.al_program_get_counters_json(ptr))
	var c ProgramCounters
	if err := json.Unmarshal([]byte(raw), &c); err != nil {
		return nil, err
	}
	return &c, nil
}

// GetFunction resolves a function once and returns a reusable handle.
func (p *Program) GetFunction(name string, argCount ...int) (*ProgramFunction, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: compiled program has been closed")
	}
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	var ac C.int32_t = -1
	if len(argCount) > 0 && argCount[0] >= 0 {
		ac = C.int32_t(argCount[0])
	}
	fnPtr := C.al_program_get_function(ptr, cName, ac)
	if fnPtr == nil {
		return nil, errors.New("function not found: " + name)
	}
	var info ProgramFunctionInfo
	rawInfo := takeCString(C.al_program_function_info_json(fnPtr))
	_ = json.Unmarshal([]byte(rawInfo), &info)
	fn := &ProgramFunction{ptr: fnPtr, info: info}
	runtime.SetFinalizer(fn, (*ProgramFunction).Close)
	return fn, nil
}

// Close releases the resolved function handle safely (idempotent).
func (f *ProgramFunction) Close() {
	if f == nil {
		return
	}
	f.mu.Lock()
	ptr := f.ptr
	f.ptr = nil
	f.mu.Unlock()
	if ptr != nil {
		runtime.SetFinalizer(f, nil)
		C.al_program_function_destroy(ptr)
	}
}

// Info returns the resolved signature metadata for this function handle.
func (f *ProgramFunction) Info() ProgramFunctionInfo {
	return f.info
}

// IsValid reports whether the function handle and its owning program remain valid.
func (f *ProgramFunction) IsValid() bool {
	if f == nil {
		return false
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return false
	}
	return C.al_program_function_is_valid(ptr) != 0
}

// Call invokes the pre-resolved function handle without repeating name lookup.
func (f *ProgramFunction) Call(args []any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	return f.CallContext(context.Background(), args, options...)
}

// CallContext invokes the pre-resolved function handle with context cancellation support.
func (f *ProgramFunction) CallContext(ctx context.Context, args []any, options ...ProgramExecutionOptions) (*ProgramExecutionResult, error) {
	if f == nil {
		return nil, errors.New("program function is nil")
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return nil, errors.New("AL_PROGRAM_DISPOSED: function handle has been closed")
	}
	if args == nil {
		args = []any{}
	}
	argsBytes, err := json.Marshal(args)
	if err != nil {
		return nil, err
	}
	var optJSON string = "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()

	cArgs := C.CString(string(argsBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cArgs))
	defer C.free(unsafe.Pointer(cOpt))

	raw := takeCString(C.al_program_function_call_json(ptr, cArgs, cOpt, tok))
	var res ProgramExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// ---- Fast Value-Only & Batch Execution APIs ----

// ValueError represents a typed execution error from value-only APIs.
type ValueError struct {
	Code    string
	Message string
}

func (e *ValueError) Error() string {
	if e.Code != "" {
		return e.Code + ": " + e.Message
	}
	return e.Message
}

// BatchExecutionOptions configures batch execution over a compiled program or function.
type BatchExecutionOptions struct {
	ContinueOnError      bool                    `json:"continueOnError,omitempty"`
	ResultMode           string                  `json:"resultMode,omitempty"`
	MaxItems             int                     `json:"maxItems,omitempty"`
	TotalTimeoutMs       uint32                  `json:"totalTimeoutMs,omitempty"`
	TotalOpcodeBudget    uint64                  `json:"totalOpcodeBudget,omitempty"`
	TotalNativeCallBudget uint64                 `json:"totalNativeCallBudget,omitempty"`
	MaxResultBytes       uint64                  `json:"maxResultBytes,omitempty"`
	ValidateAllBeforeRun bool                    `json:"validateAllBeforeRun,omitempty"`
	CaptureOutput        bool                    `json:"captureOutput,omitempty"`
	EntryPoint           string                  `json:"entryPoint,omitempty"`
	Limits               *ProgramExecutionLimits `json:"limits,omitempty"`
	CapabilityPolicy     *CapabilityPolicy       `json:"capabilityPolicy,omitempty"`
	Mocks                map[string]any          `json:"mocks,omitempty"`
}

// BatchItemResult holds the per-item outcome of a batch execution.
type BatchItemResult struct {
	Index        int              `json:"index"`
	Success      bool             `json:"success"`
	Skipped      bool             `json:"skipped,omitempty"`
	Cancelled    bool             `json:"cancelled,omitempty"`
	ValueKind    string           `json:"valueKind,omitempty"`
	Value        any              `json:"value,omitempty"`
	Output       string           `json:"output,omitempty"`
	ErrorCode    string           `json:"errorCode,omitempty"`
	ErrorMessage string           `json:"errorMessage,omitempty"`
	Report       *ExecutionReport `json:"report,omitempty"`
}

// BatchExecutionSummary aggregates batch-level counters and termination state.
type BatchExecutionSummary struct {
	Success                bool    `json:"success"`
	TotalCount             int     `json:"totalCount"`
	CompletedCount         int     `json:"completedCount"`
	SuccessCount           int     `json:"successCount"`
	FailedCount            int     `json:"failedCount"`
	SkippedCount           int     `json:"skippedCount"`
	CancelledCount         int     `json:"cancelledCount"`
	TotalExecutionTimeMs   float64 `json:"totalExecutionTimeMs"`
	TotalExecutedOpcodes   uint64  `json:"totalExecutedOpcodes"`
	TotalNativeCalls       uint64  `json:"totalNativeCalls"`
	RejectedNativeCalls    uint64  `json:"rejectedNativeCalls"`
	PeakManagedMemoryBytes uint64  `json:"peakManagedMemoryBytes"`
	TerminationReason      string  `json:"terminationReason"`
	Cancelled              bool    `json:"cancelled"`
	Truncated              bool    `json:"truncated"`
	ErrorCode              string  `json:"errorCode,omitempty"`
	ErrorMessage           string  `json:"errorMessage,omitempty"`
}

// BatchExecutionResult contains summary statistics and ordered per-item results.
type BatchExecutionResult struct {
	Summary BatchExecutionSummary `json:"summary"`
	Results []BatchItemResult     `json:"results"`
}

type valueOnlyEnvelope struct {
	OK   bool   `json:"ok"`
	Kind string `json:"k"`
	Val  any    `json:"v"`
	Code string `json:"code"`
	Msg  string `json:"msg"`
}

func decodeValueEnvelope(raw string) (any, error) {
	var env valueOnlyEnvelope
	if err := json.Unmarshal([]byte(raw), &env); err != nil {
		return nil, err
	}
	if !env.OK {
		return nil, &ValueError{Code: env.Code, Message: env.Msg}
	}
	if env.Kind == "void" || env.Kind == "null" {
		return nil, nil
	}
	return env.Val, nil
}

// RunValue executes the compiled program and returns only the value (or typed *ValueError).
func (p *Program) RunValue(inputs map[string]any, options ...ProgramExecutionOptions) (any, error) {
	return p.RunValueContext(context.Background(), inputs, options...)
}

// RunValueContext executes RunValue with context cancellation.
func (p *Program) RunValueContext(ctx context.Context, inputs map[string]any, options ...ProgramExecutionOptions) (any, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "compiled program has been closed"}
	}
	inJSON, err := marshalOptionalJSON(inputs)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cIn := C.CString(inJSON)
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cIn))
	defer C.free(unsafe.Pointer(cOpt))
	return decodeValueEnvelope(takeCString(C.al_program_run_value_json(ptr, cIn, cOpt, tok)))
}

// CallValue invokes an exported function and returns only its value (or *ValueError).
func (p *Program) CallValue(funcName string, args []any, options ...ProgramExecutionOptions) (any, error) {
	return p.CallValueContext(context.Background(), funcName, args, options...)
}

// CallValueContext invokes CallValue with context cancellation.
func (p *Program) CallValueContext(ctx context.Context, funcName string, args []any, options ...ProgramExecutionOptions) (any, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "compiled program has been closed"}
	}
	if args == nil {
		args = []any{}
	}
	argsBytes, err := json.Marshal(args)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cName := C.CString(funcName)
	cArgs := C.CString(string(argsBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cArgs))
	defer C.free(unsafe.Pointer(cOpt))
	return decodeValueEnvelope(takeCString(C.al_program_call_value_json(ptr, cName, cArgs, cOpt, tok)))
}

// CallValue invokes the pre-resolved function handle and returns only its value.
func (f *ProgramFunction) CallValue(args []any, options ...ProgramExecutionOptions) (any, error) {
	return f.CallValueContext(context.Background(), args, options...)
}

// CallValueContext invokes CallValue with context cancellation.
func (f *ProgramFunction) CallValueContext(ctx context.Context, args []any, options ...ProgramExecutionOptions) (any, error) {
	if f == nil {
		return nil, errors.New("program function is nil")
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "function handle has been closed"}
	}
	if args == nil {
		args = []any{}
	}
	argsBytes, err := json.Marshal(args)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cArgs := C.CString(string(argsBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cArgs))
	defer C.free(unsafe.Pointer(cOpt))
	return decodeValueEnvelope(takeCString(C.al_program_function_call_value_json(ptr, cArgs, cOpt, tok)))
}

// RunBatch executes a compiled program over a slice of input maps in a single native Cgo call.
func (p *Program) RunBatch(batch []map[string]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	return p.RunBatchContext(context.Background(), batch, options...)
}

// RunBatchContext executes RunBatch with context cancellation.
func (p *Program) RunBatchContext(ctx context.Context, batch []map[string]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "compiled program has been closed"}
	}
	if batch == nil {
		batch = []map[string]any{}
	}
	batchBytes, err := json.Marshal(batch)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cBatch := C.CString(string(batchBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cBatch))
	defer C.free(unsafe.Pointer(cOpt))
	raw := takeCString(C.al_program_run_batch_json(ptr, cBatch, cOpt, tok))
	var res BatchExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// CallBatch invokes a function across multiple argument sets in a single native Cgo call.
func (p *Program) CallBatch(funcName string, argsBatch [][]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	return p.CallBatchContext(context.Background(), funcName, argsBatch, options...)
}

// CallBatchContext invokes CallBatch with context cancellation.
func (p *Program) CallBatchContext(ctx context.Context, funcName string, argsBatch [][]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	if p == nil {
		return nil, errors.New("program is nil")
	}
	p.mu.Lock()
	ptr := p.ptr
	p.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "compiled program has been closed"}
	}
	if argsBatch == nil {
		argsBatch = [][]any{}
	}
	batchBytes, err := json.Marshal(argsBatch)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cName := C.CString(funcName)
	cBatch := C.CString(string(batchBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cBatch))
	defer C.free(unsafe.Pointer(cOpt))
	raw := takeCString(C.al_program_call_batch_json(ptr, cName, cBatch, cOpt, tok))
	var res BatchExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// CallBatch invokes a pre-resolved function handle across multiple argument sets in one Cgo call.
func (f *ProgramFunction) CallBatch(argsBatch [][]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	return f.CallBatchContext(context.Background(), argsBatch, options...)
}

// CallBatchContext invokes CallBatch with context cancellation.
func (f *ProgramFunction) CallBatchContext(ctx context.Context, argsBatch [][]any, options ...BatchExecutionOptions) (*BatchExecutionResult, error) {
	if f == nil {
		return nil, errors.New("program function is nil")
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "function handle has been closed"}
	}
	if argsBatch == nil {
		argsBatch = [][]any{}
	}
	batchBytes, err := json.Marshal(argsBatch)
	if err != nil {
		return nil, err
	}
	optJSON := "{}"
	if len(options) > 0 {
		optJSON, err = marshalOptionalJSON(options[0])
		if err != nil {
			return nil, err
		}
	}
	tok, cleanup := bindContextCancel(ctx)
	defer cleanup()
	cBatch := C.CString(string(batchBytes))
	cOpt := C.CString(optJSON)
	defer C.free(unsafe.Pointer(cBatch))
	defer C.free(unsafe.Pointer(cOpt))
	raw := takeCString(C.al_program_function_call_batch_json(ptr, cBatch, cOpt, tok))
	var res BatchExecutionResult
	if err := json.Unmarshal([]byte(raw), &res); err != nil {
		return nil, err
	}
	return &res, nil
}

// CallFloat64 calls a 2-argument numeric function with zero JSON overhead.
func (f *ProgramFunction) CallFloat64(a, b float64, secondIsInt bool) (float64, error) {
	if f == nil {
		return 0, errors.New("program function is nil")
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return 0, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "function handle has been closed"}
	}
	var outKind C.AlValueKind
	var outF64 C.double
	var outI64 C.int64_t
	var cCode, cMsg *C.char
	si := C.int(0)
	if secondIsInt {
		si = 1
	}
	ok := C.al_program_function_call_fast_f64_2(ptr, C.double(a), C.double(b), si, &outKind, &outF64, &outI64, &cCode, &cMsg)
	if ok == 0 {
		return 0, &ValueError{Code: takeCString(cCode), Message: takeCString(cMsg)}
	}
	return float64(outF64), nil
}

// CallBatchFloat64 executes a 2-column numeric batch with zero JSON overhead.
func (f *ProgramFunction) CallBatchFloat64(col0, col1 []float64, secondIsInt bool) ([]float64, []uint8, error) {
	if f == nil {
		return nil, nil, errors.New("program function is nil")
	}
	if len(col0) != len(col1) {
		return nil, nil, &ValueError{Code: "AL_INPUT_VALIDATION_ERROR", Message: "column lengths must match"}
	}
	n := len(col0)
	if n == 0 {
		return []float64{}, []uint8{}, nil
	}
	f.mu.Lock()
	ptr := f.ptr
	f.mu.Unlock()
	if ptr == nil {
		return nil, nil, &ValueError{Code: "AL_PROGRAM_DISPOSED", Message: "function handle has been closed"}
	}
	outF64 := make([]float64, n)
	outI64 := make([]int64, n)
	outStatuses := make([]uint8, n)
	outKinds := make([]uint8, n)
	var completed, succ, failed C.size_t
	var cCode, cMsg *C.char
	si := C.int(0)
	if secondIsInt {
		si = 1
	}
	ok := C.al_program_function_call_batch_f64_2(
		ptr,
		(*C.double)(unsafe.Pointer(&col0[0])),
		(*C.double)(unsafe.Pointer(&col1[0])),
		si,
		C.size_t(n),
		0,
		0,
		0,
		nil,
		(*C.double)(unsafe.Pointer(&outF64[0])),
		(*C.int64_t)(unsafe.Pointer(&outI64[0])),
		(*C.uint8_t)(unsafe.Pointer(&outStatuses[0])),
		(*C.uint8_t)(unsafe.Pointer(&outKinds[0])),
		&completed, &succ, &failed, &cCode, &cMsg,
	)
	if ok == 0 {
		return outF64, outStatuses, &ValueError{Code: takeCString(cCode), Message: takeCString(cMsg)}
	}
	return outF64, outStatuses, nil
}
