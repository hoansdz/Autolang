package autolang

/*
#include <stdlib.h>
#include "autolang_cabi.h"

extern AutolangObject *goInvokeNative(
    uintptr_t func_handle,
    AutolangNotifier *notifier,
    AutolangObject **args,
    uint32_t arg_size,
    int is_static,
    uint32_t return_class_id,
    int return_nullable);

extern void goReleaseHandle(uintptr_t handle);
extern void goReleaseHostObject(uintptr_t handle);
extern void goLogCallback(uintptr_t handle, char *message, size_t len);
*/
import "C"

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"reflect"
	"runtime"
	"runtime/cgo"
	"sync"
	"unsafe"
)

// AllowRuleType specifies matching mode for HTTP domain and file path allowlists.
type AllowRuleType int

const (
	AllowRulePlainPrefix AllowRuleType = 0
	AllowRuleRegex       AllowRuleType = 1
)

// Compiler wraps an isolated AutoLang compiler and VM instance.
type Compiler struct {
	ptr *C.AutolangCompiler

	// mu guards the fields below, and ptr against Close
	mu         sync.Mutex
	executions int
	closing    bool
}

// LibraryMeta describes a registered AutoLang library.
type LibraryMeta struct {
	Name       string `json:"name"`
	AutoImport bool   `json:"autoImport"`
	Loaded     bool   `json:"loaded"`
}

// TypeMeta describes a resolved AutoLang type.
type TypeMeta struct {
	ClassID   *uint32    `json:"classId"`
	Name      string     `json:"name"`
	Nullable  bool       `json:"nullable"`
	IsGeneric bool       `json:"isGeneric"`
	Inputs    []TypeMeta `json:"inputs"`
}

// SourceRange represents a 1-based source span with exclusive endCol.
type SourceRange struct {
	File    string `json:"file"`
	Line    uint32 `json:"line"`
	Col     uint32 `json:"col"`
	EndLine uint32 `json:"endLine"`
	EndCol  uint32 `json:"endCol"`
}

// VarMeta describes a variable or parameter.
type VarMeta struct {
	ID             string       `json:"id,omitempty"`
	Name           string       `json:"name"`
	Kind           string       `json:"kind,omitempty"`
	Module         string       `json:"module,omitempty"`
	ParentID       string       `json:"parentId,omitempty"`
	Type           TypeMeta     `json:"type"`
	IsStatic       bool         `json:"isStatic"`
	IsVal          bool         `json:"isVal"`
	IsLateinit     bool         `json:"isLateinit"`
	HasDefault     bool         `json:"hasDefault"`
	Range          *SourceRange `json:"range,omitempty"`
	SelectionRange *SourceRange `json:"selectionRange,omitempty"`
}

// GenericMeta describes a generic type parameter.
type GenericMeta struct {
	Name          string  `json:"name"`
	MustBeExtends bool    `json:"mustBeExtends"`
	ExtendClassID *uint32 `json:"extendClassId"`
}

// FunctionMeta describes a function signature and metadata.
type FunctionMeta struct {
	ID                 uint32        `json:"id"`
	SymbolID           string        `json:"symbolId,omitempty"`
	Name               string        `json:"name"`
	Kind               string        `json:"kind,omitempty"`
	Library            string        `json:"library"`
	Module             string        `json:"module,omitempty"`
	ParentID           string        `json:"parentId,omitempty"`
	OwnerClassID       *uint32       `json:"ownerClassId"`
	IsStatic           bool          `json:"isStatic"`
	HasTrailingClosure bool          `json:"hasTrailingClosure"`
	IsInfix            bool          `json:"isInfix"`
	InfixPrecedence    int           `json:"infixPrecedence"`
	Params             []VarMeta     `json:"params"`
	ReturnType         TypeMeta      `json:"returnType"`
	Description        string        `json:"description"`
	Generics           []GenericMeta `json:"generics"`
	Range              *SourceRange  `json:"range,omitempty"`
	SelectionRange     *SourceRange  `json:"selectionRange,omitempty"`
}

// ClassMeta describes a class definition.
type ClassMeta struct {
	ClassID        uint32                    `json:"classId"`
	SymbolID       string                    `json:"symbolId,omitempty"`
	Name           string                    `json:"name"`
	Kind           string                    `json:"kind,omitempty"`
	Library        string                    `json:"library"`
	Module         string                    `json:"module,omitempty"`
	Generics       []GenericMeta             `json:"generics"`
	Properties     []VarMeta                 `json:"properties"`
	Functions      map[string][]FunctionMeta `json:"functions"`
	EnumEntries    []string                  `json:"enumEntries"`
	Description    string                    `json:"description"`
	Range          *SourceRange              `json:"range,omitempty"`
	SelectionRange *SourceRange              `json:"selectionRange,omitempty"`
}

// SymbolLocation describes a resolved symbol declaration.
type SymbolLocation struct {
	SymbolID       string       `json:"symbolId"`
	Name           string       `json:"name"`
	Kind           string       `json:"kind"`
	Module         string       `json:"module"`
	Type           string       `json:"type,omitempty"`
	Signature      string       `json:"signature,omitempty"`
	Description    string       `json:"description,omitempty"`
	IsBuiltin      bool         `json:"isBuiltin"`
	Range          *SourceRange `json:"range,omitempty"`
	SelectionRange *SourceRange `json:"selectionRange,omitempty"`
}

// ReferenceItem describes a single reference to a symbol.
type ReferenceItem struct {
	SymbolID string      `json:"symbolId"`
	Range    SourceRange `json:"range"`
	Kind     string      `json:"kind"`
}

// TextEdit describes a replacement edit returned by rename APIs.
type TextEdit struct {
	Range   SourceRange `json:"range"`
	NewText string      `json:"newText"`
}

// PrepareRenameResult indicates whether a symbol can be renamed.
type PrepareRenameResult struct {
	CanRename   bool         `json:"canRename"`
	Placeholder string       `json:"placeholder,omitempty"`
	Range       *SourceRange `json:"range,omitempty"`
	Reason      string       `json:"reason,omitempty"`
}

// RenameResult holds text edits or a rejection reason.
type RenameResult struct {
	OK     bool       `json:"ok"`
	Edits  []TextEdit `json:"edits"`
	Reason string     `json:"reason,omitempty"`
}

// CompletionItem represents a single context-aware completion suggestion.
type CompletionItem struct {
	Label         string `json:"label"`
	Kind          string `json:"kind"`
	Detail        string `json:"detail,omitempty"`
	Documentation string `json:"documentation,omitempty"`
	InsertText    string `json:"insertText"`
	IsStatic      bool   `json:"isStatic"`
	IsVal         bool   `json:"isVal"`
}

// SignatureParameterInfo describes a parameter in signature help.
type SignatureParameterInfo struct {
	Label      string `json:"label"`
	Type       string `json:"type"`
	HasDefault bool   `json:"hasDefault"`
}

// SignatureInfo describes a callable overload signature.
type SignatureInfo struct {
	Label         string                   `json:"label"`
	Documentation string                   `json:"documentation,omitempty"`
	ReturnType    string                   `json:"returnType"`
	Parameters    []SignatureParameterInfo `json:"parameters"`
}

// SignatureHelpResult holds overload signatures and active parameter index.
type SignatureHelpResult struct {
	Signatures      []SignatureInfo `json:"signatures"`
	ActiveSignature uint32          `json:"activeSignature"`
	ActiveParameter uint32          `json:"activeParameter"`
}

// AnalysisResult holds the summary returned by Analyze / AnalyzeProject.
type AnalysisResult struct {
	ID          uint64        `json:"id"`
	OK          bool          `json:"ok"`
	File        string        `json:"file"`
	Diagnostics []Diagnostic  `json:"diagnostics"`
	Symbols     ScriptSymbols `json:"symbols"`
}

// StackFrame represents a single frame in a runtime exception stack trace.
type StackFrame struct {
	FunctionName string `json:"functionName"`
	File         string `json:"file,omitempty"`
	Line         uint32 `json:"line,omitempty"`
	Col          uint32 `json:"col,omitempty"`
	Native       bool   `json:"native"`
}

// ExceptionInfo represents a structured runtime exception with stack trace.
type ExceptionInfo struct {
	Message    string       `json:"message"`
	Type       string       `json:"type,omitempty"`
	File       string       `json:"file,omitempty"`
	Line       uint32       `json:"line,omitempty"`
	Col        uint32       `json:"col,omitempty"`
	StackTrace []StackFrame `json:"stackTrace,omitempty"`
}

// Diagnostic represents a compiler diagnostic item.
type Diagnostic struct {
	File     string `json:"file"`
	Line     uint32 `json:"line"`
	Col      uint32 `json:"col"`
	EndLine  uint32 `json:"endLine"`
	EndCol   uint32 `json:"endCol"`
	Code     string `json:"code"`
	Message  string `json:"message"`
	Severity string `json:"severity"`
	// Suggestions lists existing names close to a misspelled one, closest first.
	Suggestions []string `json:"suggestions"`
	// ExpectedType and ActualType are set for type mismatches only.
	ExpectedType string `json:"expectedType"`
	ActualType   string `json:"actualType"`
}

// CheckResult holds the output of CheckScript.
type CheckResult struct {
	OK          bool         `json:"ok"`
	Diagnostics []Diagnostic `json:"diagnostics"`
}

// ScriptSymbols holds declarations discovered in a script.
type ScriptSymbols struct {
	Classes   []ClassMeta    `json:"classes"`
	Functions []FunctionMeta `json:"functions"`
	Globals   []VarMeta      `json:"globals"`
}

// NewCompiler creates a new AutoLang compiler/VM instance configured by an optional JSON string.
func NewCompiler(configJSON ...string) (*Compiler, error) {
	if err := ensureWindowsDLLLoaded(); err != nil {
		return nil, err
	}
	cfg := "{}"
	if len(configJSON) > 0 && configJSON[0] != "" {
		cfg = configJSON[0]
	}
	cCfg := C.CString(cfg)
	defer C.free(unsafe.Pointer(cCfg))
	ptr := C.al_compiler_create(cCfg)
	if ptr == nil {
		return nil, errors.New("failed to create AutoLang compiler (invalid config JSON?)")
	}
	C.al_compiler_set_host_object_destructor(ptr, C.AlHandleReleaseCallback(C.goReleaseHostObject))
	c := &Compiler{ptr: ptr}
	runtime.SetFinalizer(c, (*Compiler).Close)
	return c, nil
}

// NewCompilerWithConfig creates a new AutoLang compiler/VM instance from a Go configuration map.
func NewCompilerWithConfig(cfg map[string]any) (*Compiler, error) {
	if cfg == nil {
		return NewCompiler()
	}
	b, err := json.Marshal(cfg)
	if err != nil {
		return nil, err
	}
	return NewCompiler(string(b))
}

// Close releases all native resources associated with this compiler and VM instance.
// While the compiler is executing, they are released as soon as it finishes.
func (c *Compiler) Close() {
	if c == nil {
		return
	}
	c.mu.Lock()
	if c.ptr == nil || c.closing {
		c.mu.Unlock()
		return
	}
	runtime.SetFinalizer(c, nil)
	c.closing = true
	if c.executions > 0 {
		c.mu.Unlock()
		return
	}
	ptr := c.ptr
	c.ptr = nil
	c.mu.Unlock()
	C.al_compiler_destroy(ptr)
}

func boolToInt(b bool) C.int {
	if b {
		return 1
	}
	return 0
}

func takeCString(p *C.char) string {
	if p == nil {
		return ""
	}
	defer C.al_string_free(p)
	return C.GoString(p)
}

func (c *Compiler) Compile(path, code string) bool {
	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	return C.al_compiler_compile(c.ptr, cPath, cCode) != 0
}

func (c *Compiler) Run() bool {
	ptr := c.enter()
	if ptr == nil {
		return false
	}
	defer c.leave()
	return C.al_compiler_run(ptr) != 0
}

func (c *Compiler) CompileAndRun(path, code string) bool {
	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	ptr := c.enter()
	if ptr == nil {
		return false
	}
	defer c.leave()
	return C.al_compiler_compile_and_run(ptr, cPath, cCode) != 0
}

func (c *Compiler) Refresh() {
	C.al_compiler_refresh(c.ptr)
}

func (c *Compiler) LoadBuiltInLibraries() {
	C.al_compiler_load_builtin_libraries(c.ptr)
}

func (c *Compiler) GetOutput() string {
	return takeCString(C.al_compiler_get_output(c.ptr))
}

func (c *Compiler) SetOutput(output string) {
	cOut := C.CString(output)
	defer C.free(unsafe.Pointer(cOut))
	C.al_compiler_set_output(c.ptr, cOut)
}

func (c *Compiler) ClearOutput() {
	C.al_compiler_clear_output(c.ptr)
}

// TakeOutput returns the accumulated output buffer and clears it atomically.
// Use this when you want isolated output per run instead of GetOutput().
func (c *Compiler) TakeOutput() string {
	out := c.GetOutput()
	c.ClearOutput()
	return out
}

func (c *Compiler) HasError() bool {
	return C.al_compiler_has_error(c.ptr) != 0
}

func (c *Compiler) HasCompilerError() bool {
	return C.al_compiler_has_error(c.ptr) != 0
}

func (c *Compiler) HasException() bool {
	return C.al_compiler_has_exception(c.ptr) != 0
}

func (c *Compiler) GetException() (string, bool) {
	p := C.al_compiler_get_exception_message(c.ptr)
	if p == nil {
		return "", false
	}
	return takeCString(p), true
}

func (c *Compiler) GetExceptionInfo() (*ExceptionInfo, bool) {
	raw := takeCString(C.al_compiler_get_exception_json(c.ptr))
	if raw == "" || raw == "null" {
		return nil, false
	}
	var out ExceptionInfo
	if err := json.Unmarshal([]byte(raw), &out); err != nil {
		return nil, false
	}
	return &out, true
}

func (c *Compiler) ThrowException(msg string) {
	cMsg := C.CString(msg)
	defer C.free(unsafe.Pointer(cMsg))
	C.al_compiler_throw_exception(c.ptr, cMsg)
}

func (c *Compiler) SetOnError(fn func(string)) {
	if fn == nil {
		C.al_compiler_set_on_error(c.ptr, 0, nil, nil)
		return
	}
	h := cgo.NewHandle(fn)
	C.al_compiler_set_on_error(
		c.ptr,
		C.uintptr_t(h),
		C.AlLogCallback(C.goLogCallback),
		C.AlHandleReleaseCallback(C.goReleaseHandle),
	)
}

func (c *Compiler) SetOnWarning(fn func(string)) {
	if fn == nil {
		C.al_compiler_set_on_warning(c.ptr, 0, nil, nil)
		return
	}
	h := cgo.NewHandle(fn)
	C.al_compiler_set_on_warning(
		c.ptr,
		C.uintptr_t(h),
		C.AlLogCallback(C.goLogCallback),
		C.AlHandleReleaseCallback(C.goReleaseHandle),
	)
}

func (c *Compiler) SetStrictMode(enable bool) { C.al_compiler_set_strict_mode(c.ptr, boolToInt(enable)) }
func (c *Compiler) GetStrictMode() bool       { return C.al_compiler_get_strict_mode(c.ptr) != 0 }
func (c *Compiler) SetKotlinCompat(enable bool) {
	C.al_compiler_set_kotlin_compat(c.ptr, boolToInt(enable))
}
func (c *Compiler) SetShowWarnings(enable bool) {
	C.al_compiler_set_show_warnings(c.ptr, boolToInt(enable))
}
func (c *Compiler) GetShowWarnings() bool { return C.al_compiler_get_show_warnings(c.ptr) != 0 }
func (c *Compiler) SetAllowImplicitVarDeclaration(enable bool) {
	C.al_compiler_set_allow_implicit_var_declaration(c.ptr, boolToInt(enable))
}
func (c *Compiler) GetAllowImplicitVarDeclaration() bool {
	return C.al_compiler_get_allow_implicit_var_declaration(c.ptr) != 0
}
func (c *Compiler) SetMainSourceConfig(allowLateinit, allowNonNullAssertion bool) {
	C.al_compiler_set_main_source_config(c.ptr, boolToInt(allowLateinit), boolToInt(allowNonNullAssertion))
}

func (c *Compiler) SetLimitOpcodeCount(count uint32) {
	C.al_compiler_set_limit_opcode_count(c.ptr, C.uint32_t(count))
}
func (c *Compiler) GetLimitOpcodeCount() uint32 {
	return uint32(C.al_compiler_get_limit_opcode_count(c.ptr))
}
func (c *Compiler) SetMaxManagedMemory(limit uint64) {
	C.al_compiler_set_max_managed_memory(c.ptr, C.size_t(limit))
}
func (c *Compiler) GetMaxManagedMemory() uint64 {
	return uint64(C.al_compiler_get_max_managed_memory(c.ptr))
}
func (c *Compiler) GetCurrentManagedMemory() uint64 {
	return uint64(C.al_compiler_get_current_managed_memory(c.ptr))
}
func (c *Compiler) SetEnableGC(enable bool) { C.al_compiler_set_enable_gc(c.ptr, boolToInt(enable)) }
func (c *Compiler) GetEnableGC() bool       { return C.al_compiler_get_enable_gc(c.ptr) != 0 }
func (c *Compiler) CollectGarbage() uint64  { return uint64(C.al_compiler_collect_garbage(c.ptr)) }
func (c *Compiler) SetExecutionTimeoutMs(ms uint32) {
	C.al_compiler_set_execution_timeout_ms(c.ptr, C.uint32_t(ms))
}
func (c *Compiler) GetExecutionTimeoutMs() uint32 {
	return uint32(C.al_compiler_get_execution_timeout_ms(c.ptr))
}

func (c *Compiler) ClearDomainRules() { C.al_compiler_clear_domain_rules(c.ptr) }
func (c *Compiler) AddDomainRule(ruleType AllowRuleType, value string) {
	cVal := C.CString(value)
	defer C.free(unsafe.Pointer(cVal))
	C.al_compiler_add_domain_rule(c.ptr, C.int(ruleType), cVal)
}
func (c *Compiler) ApplyDomainRules()           { C.al_compiler_apply_domain_rules(c.ptr) }
func (c *Compiler) SetAllowFileRead(allow bool) { C.al_compiler_set_allow_file_read(c.ptr, boolToInt(allow)) }
func (c *Compiler) SetAllowFileWrite(allow bool) {
	C.al_compiler_set_allow_file_write(c.ptr, boolToInt(allow))
}
func (c *Compiler) SetAllowFileDelete(allow bool) {
	C.al_compiler_set_allow_file_delete(c.ptr, boolToInt(allow))
}
func (c *Compiler) ClearPathRules() { C.al_compiler_clear_path_rules(c.ptr) }
func (c *Compiler) AddPathRule(ruleType AllowRuleType, value string) {
	cVal := C.CString(value)
	defer C.free(unsafe.Pointer(cVal))
	C.al_compiler_add_path_rule(c.ptr, C.int(ruleType), cVal)
}
func (c *Compiler) ApplyPathRules() { C.al_compiler_apply_path_rules(c.ptr) }
func (c *Compiler) SetFileBasePath(path string) {
	cPath := C.CString(path)
	defer C.free(unsafe.Pointer(cPath))
	C.al_compiler_set_file_base_path(c.ptr, cPath)
}

// RegisterBuiltInLibrary registers a native Go library with an AutoLang header declaration
// and a map of native function implementations.
func (c *Compiler) RegisterBuiltInLibrary(name, headerSource string, cfg LibraryConfig, funcs map[string]any) error {
	cName := C.CString(name)
	cHeader := C.CString(headerSource)
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cHeader))

	var entries []C.AlNativeFuncEntry
	var allocatedNames []*C.char
	var handles []cgo.Handle

	defer func() {
		for _, p := range allocatedNames {
			C.free(unsafe.Pointer(p))
		}
	}()

	for k, fn := range funcs {
		if fn == nil {
			continue
		}
		if _, isRaw := fn.(RawFunc); !isRaw {
			if _, isRawFn := fn.(func(*CallContext) (any, error)); !isRawFn {
				if reflect.TypeOf(fn).Kind() != reflect.Func {
					for _, h := range handles {
						h.Delete()
					}
					return fmt.Errorf("native library entry %q is not a function (%T)", k, fn)
				}
			}
		}
		ck := C.CString(k)
		allocatedNames = append(allocatedNames, ck)
		h := cgo.NewHandle(fn)
		handles = append(handles, h)
		entries = append(entries, C.AlNativeFuncEntry{
			name:        ck,
			func_handle: C.uintptr_t(h),
		})
	}

	var entriesPtr *C.AlNativeFuncEntry
	if len(entries) > 0 {
		entriesPtr = &entries[0]
	}

	ok := C.al_compiler_register_builtin_library(
		c.ptr,
		cName,
		cHeader,
		boolToInt(cfg.AutoImport),
		boolToInt(cfg.AllowLateinitKeyword),
		boolToInt(cfg.AllowNonNullAssertion),
		entriesPtr,
		C.size_t(len(entries)),
		C.AlNativeInvokeCallback(C.goInvokeNative),
		C.AlHandleReleaseCallback(C.goReleaseHandle),
	)
	if ok == 0 {
		for _, h := range handles {
			h.Delete()
		}
		return fmt.Errorf("failed to register built-in library %q", name)
	}
	return nil
}

func (c *Compiler) IsAvailableType(name string) bool {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	return C.al_compiler_is_available_type(c.ptr, cName) != 0
}
func (c *Compiler) IsAvailableFunction(name string) bool {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	return C.al_compiler_is_available_function(c.ptr, cName) != 0
}
func (c *Compiler) IsAvailableClass(name string) bool {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	return C.al_compiler_is_available_class(c.ptr, cName) != 0
}
func (c *Compiler) IsAvailableGlobalVariable(name string) bool {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	return C.al_compiler_is_available_global_variable(c.ptr, cName) != 0
}

func (c *Compiler) GetLibraries() ([]LibraryMeta, error) {
	raw := takeCString(C.al_compiler_get_libraries_json(c.ptr))
	var out []LibraryMeta
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetClasses() ([]ClassMeta, error) {
	raw := takeCString(C.al_compiler_get_classes_json(c.ptr))
	var out []ClassMeta
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetFunctions() ([]FunctionMeta, error) {
	raw := takeCString(C.al_compiler_get_functions_json(c.ptr))
	var out []FunctionMeta
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) CheckScript(code string) (CheckResult, error) {
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_check_script_json(c.ptr, cCode))
	var out CheckResult
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) CheckScriptWithPath(path, code string) (CheckResult, error) {
	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_check_script_with_path_json(c.ptr, cPath, cCode))
	var out CheckResult
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetDiagnostics() ([]Diagnostic, error) {
	raw := takeCString(C.al_compiler_get_diagnostics_json(c.ptr))
	var out []Diagnostic
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) ClearDiagnostics() {
	C.al_compiler_clear_diagnostics(c.ptr)
}

func (c *Compiler) GetScriptSymbols(code string) (*ScriptSymbols, error) {
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_get_script_symbols_json(c.ptr, cCode))
	if raw == "null" {
		return nil, nil
	}
	var out ScriptSymbols
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) GetScriptSymbolsWithPath(path, code string) (*ScriptSymbols, error) {
	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_get_script_symbols_with_path_json(c.ptr, cPath, cCode))
	if raw == "null" {
		return nil, nil
	}
	var out ScriptSymbols
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) TypeOf(code string, line, col uint32) (*TypeMeta, error) {
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_type_of_json(c.ptr, cCode, C.uint32_t(line), C.uint32_t(col)))
	if raw == "null" {
		return nil, nil
	}
	var out TypeMeta
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) ScopeAt(code string, line, col uint32) ([]VarMeta, error) {
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_scope_at_json(c.ptr, cCode, C.uint32_t(line), C.uint32_t(col)))
	var out []VarMeta
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) Analyze(path, code string) (*AnalysisResult, error) {
	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	raw := takeCString(C.al_compiler_analyze_json(c.ptr, cPath, cCode))
	if raw == "" || raw == "null" {
		return nil, nil
	}
	var out AnalysisResult
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) AnalyzeProject(entryPath string, files map[string]string) (*AnalysisResult, error) {
	filesBytes, err := json.Marshal(files)
	if err != nil {
		return nil, err
	}
	cEntry := C.CString(entryPath)
	cFiles := C.CString(string(filesBytes))
	defer C.free(unsafe.Pointer(cEntry))
	defer C.free(unsafe.Pointer(cFiles))
	raw := takeCString(C.al_compiler_analyze_project_json(c.ptr, cEntry, cFiles))
	if raw == "" || raw == "null" {
		return nil, nil
	}
	var out AnalysisResult
	err = json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) DisposeAnalysis() {
	C.al_compiler_dispose_analysis(c.ptr)
}

func (c *Compiler) GetTypeAtPosition(file string, line, col uint32) (*TypeMeta, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_get_type_at_position_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col)))
	if raw == "" || raw == "null" {
		return nil, nil
	}
	var out TypeMeta
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) GetDefinitionAtPosition(file string, line, col uint32) (*SymbolLocation, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_get_definition_at_position_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col)))
	if raw == "" || raw == "null" {
		return nil, nil
	}
	var out SymbolLocation
	err := json.Unmarshal([]byte(raw), &out)
	return &out, err
}

func (c *Compiler) FindReferences(file string, line, col uint32, includeDeclaration bool) ([]ReferenceItem, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_find_references_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col), boolToInt(includeDeclaration)))
	var out []ReferenceItem
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) PrepareRename(file string, line, col uint32) (PrepareRenameResult, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_prepare_rename_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col)))
	var out PrepareRenameResult
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetRenameEdits(file string, line, col uint32, newName string) (RenameResult, error) {
	cFile := C.CString(file)
	cName := C.CString(newName)
	defer C.free(unsafe.Pointer(cFile))
	defer C.free(unsafe.Pointer(cName))
	raw := takeCString(C.al_compiler_get_rename_edits_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col), cName))
	var out RenameResult
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetCompletions(file string, line, col uint32) ([]CompletionItem, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_get_completions_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col)))
	var out []CompletionItem
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetSignatureHelp(file string, line, col uint32) (SignatureHelpResult, error) {
	cFile := C.CString(file)
	defer C.free(unsafe.Pointer(cFile))
	raw := takeCString(C.al_compiler_get_signature_help_json(c.ptr, cFile, C.uint32_t(line), C.uint32_t(col)))
	var out SignatureHelpResult
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

// ExecutionReport captures structured runtime and resource usage metrics for a run.
type ExecutionReport struct {
	Success                 bool              `json:"success"`
	TerminationReason       string            `json:"terminationReason"`
	CompilationTimeMs       *float64          `json:"compilationTimeMs"`
	ExecutionTimeMs         float64           `json:"executionTimeMs"`
	TotalTimeMs             float64           `json:"totalTimeMs"`
	ExecutedOpcodes         uint64            `json:"executedOpcodes"`
	PeakMemoryBytes         uint64            `json:"peakMemoryBytes"`
	CurrentMemoryBytes      uint64            `json:"currentMemoryBytes"`
	AllocatedBytes          *uint64           `json:"allocatedBytes"`
	FreedBytes              *uint64           `json:"freedBytes"`
	GCCount                 uint64            `json:"gcCount"`
	GCTimeMs                *float64          `json:"gcTimeMs"`
	NativeCallCount         uint64            `json:"nativeCallCount"`
	RejectedNativeCallCount uint64            `json:"rejectedNativeCallCount"`
	NativeExecutionTimeMs   *float64          `json:"nativeExecutionTimeMs"`
	NativeCallsByFunction   map[string]uint64 `json:"nativeCallsByFunction"`
	MaxCallDepth            uint32            `json:"maxCallDepth"`
	RemainingOpcodeBudget   *uint64           `json:"remainingOpcodeBudget"`
	Limit                   *uint64           `json:"limit,omitempty"`
	Function                *string           `json:"function,omitempty"`
	ErrorCode               *string           `json:"errorCode"`
	ErrorMessage            *string           `json:"errorMessage"`
}

// NativeCallLimitConfig configures global and per-function native call quotas.
type NativeCallLimitConfig struct {
	MaxNativeCalls                  *uint64           `json:"maxNativeCalls,omitempty"`
	NativeFunctionLimits            map[string]uint64 `json:"nativeFunctionLimits,omitempty"`
	CountStandardLibraryNativeCalls bool              `json:"countStandardLibraryNativeCalls,omitempty"`
}

// ApiSchemaOptions configures filtering and format for ExportApiSchema.
type ApiSchemaOptions struct {
	Format                 string   `json:"format,omitempty"`
	IncludeBuiltins        *bool    `json:"includeBuiltins,omitempty"`
	IncludeStandardLibrary *bool    `json:"includeStandardLibrary,omitempty"`
	IncludeNativeLibraries *bool    `json:"includeNativeLibraries,omitempty"`
	IncludeDocumentation   *bool    `json:"includeDocumentation,omitempty"`
	IncludePrivate         *bool    `json:"includePrivate,omitempty"`
	Libraries              []string `json:"libraries,omitempty"`
	Classes                []string `json:"classes,omitempty"`
}

// StructuredPosition represents a 1-based line and Unicode code point column.
type StructuredPosition struct {
	Line   uint32 `json:"line"`
	Column uint32 `json:"column"`
}

// StructuredRange represents a start/end range in source text.
type StructuredRange struct {
	Start StructuredPosition `json:"start"`
	End   StructuredPosition `json:"end"`
}

// StructuredTextEdit represents a suggested replacement edit.
type StructuredTextEdit struct {
	Range   StructuredRange `json:"range"`
	NewText string          `json:"newText"`
}

// StructuredSuggestion describes a remediation hint with an optional edit.
type StructuredSuggestion struct {
	Message string              `json:"message"`
	Edit    *StructuredTextEdit `json:"edit,omitempty"`
}

// StructuredRelatedInfo points to a related frame or location.
type StructuredRelatedInfo struct {
	Range   StructuredRange `json:"range"`
	File    string          `json:"file"`
	Message string          `json:"message"`
}

// StructuredDiagnostic represents a normalized compile or runtime diagnostic.
type StructuredDiagnostic struct {
	Code               string                  `json:"code"`
	LegacyCode         string                  `json:"legacyCode"`
	Severity           string                  `json:"severity"`
	Category           string                  `json:"category"`
	Phase              string                  `json:"phase"`
	Message            string                  `json:"message"`
	File               string                  `json:"file"`
	Range              StructuredRange         `json:"range"`
	Expected           *string                 `json:"expected"`
	Actual             *string                 `json:"actual"`
	Suggestions        []StructuredSuggestion  `json:"suggestions"`
	RelatedInformation []StructuredRelatedInfo `json:"relatedInformation"`
}

func (c *Compiler) GetExecutionReport() (ExecutionReport, error) {
	raw := takeCString(C.al_compiler_get_execution_report_json(c.ptr))
	var out ExecutionReport
	if raw == "" || raw == "null" {
		return out, errors.New("execution report unavailable")
	}
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetExecutionReportJSON() string {
	return takeCString(C.al_compiler_get_execution_report_json(c.ptr))
}

func (c *Compiler) SetCollectDetailedMetrics(enable bool) {
	C.al_compiler_set_collect_detailed_metrics(c.ptr, boolToInt(enable))
}

func (c *Compiler) GetCollectDetailedMetrics() bool {
	return C.al_compiler_get_collect_detailed_metrics(c.ptr) != 0
}

func (c *Compiler) SetMaxNativeCalls(limit uint64) {
	C.al_compiler_set_max_native_calls(c.ptr, C.uint64_t(limit))
}

func (c *Compiler) ClearMaxNativeCalls() {
	C.al_compiler_clear_max_native_calls(c.ptr)
}

func (c *Compiler) GetMaxNativeCalls() (uint64, bool) {
	var out C.uint64_t
	if C.al_compiler_has_max_native_calls(c.ptr, &out) != 0 {
		return uint64(out), true
	}
	return 0, false
}

func (c *Compiler) SetNativeFunctionLimit(name string, limit uint64) {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	C.al_compiler_set_native_function_limit(c.ptr, cName, C.uint64_t(limit))
}

func (c *Compiler) ClearNativeCallLimits() {
	C.al_compiler_clear_native_call_limits(c.ptr)
}

func (c *Compiler) SetNativeCallLimits(cfg NativeCallLimitConfig) error {
	b, err := json.Marshal(cfg)
	if err != nil {
		return err
	}
	cJSON := C.CString(string(b))
	defer C.free(unsafe.Pointer(cJSON))
	if errMsg := takeCString(C.al_compiler_set_native_call_limits_json(c.ptr, cJSON)); errMsg != "" {
		return errors.New(errMsg)
	}
	return nil
}

// RequestCancel requests cooperative cancellation from any goroutine while executing.
func (c *Compiler) RequestCancel() {
	if c == nil {
		return
	}
	c.mu.Lock()
	ptr := c.ptr
	if ptr == nil {
		c.mu.Unlock()
		return
	}
	C.al_compiler_request_cancel(ptr)
	c.mu.Unlock()
}

// ResetCancel clears any pending cancellation request.
func (c *Compiler) ResetCancel() {
	if c == nil {
		return
	}
	c.mu.Lock()
	ptr := c.ptr
	if ptr == nil {
		c.mu.Unlock()
		return
	}
	C.al_compiler_reset_cancel(ptr)
	c.mu.Unlock()
}

// IsCancelled reports whether cancellation has been requested.
func (c *Compiler) IsCancelled() bool {
	if c == nil {
		return false
	}
	c.mu.Lock()
	ptr := c.ptr
	if ptr == nil {
		c.mu.Unlock()
		return false
	}
	res := C.al_compiler_is_cancelled(ptr) != 0
	c.mu.Unlock()
	return res
}

// CompileAndRunContext runs code with an execution-scoped cooperative cancellation
// token bound to ctx. The watcher goroutine is always joined before returning,
// and the token is completely isolated from subsequent runs on this compiler.
func (c *Compiler) CompileAndRunContext(ctx context.Context, path, code string) bool {
	if ctx == nil {
		return c.CompileAndRun(path, code)
	}
	tok := C.al_cancel_token_create()
	if tok == nil {
		return false
	}
	defer C.al_cancel_token_destroy(tok)

	cPath := C.CString(path)
	cCode := C.CString(code)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))

	ptr := c.enter()
	if ptr == nil {
		return false
	}
	defer c.leave()

	if ctx.Err() != nil {
		C.al_cancel_token_cancel(tok)
		return C.al_compiler_compile_and_run_with_token(ptr, cPath, cCode, tok) != 0
	}

	done := make(chan struct{})
	var wg sync.WaitGroup
	wg.Add(1)
	go func() {
		defer wg.Done()
		select {
		case <-ctx.Done():
			C.al_cancel_token_cancel(tok)
		case <-done:
		}
	}()

	ok := C.al_compiler_compile_and_run_with_token(ptr, cPath, cCode, tok) != 0
	close(done)
	wg.Wait()
	return ok
}

// TraceLocation describes a source location in an execution trace event.
type TraceLocation struct {
	File   string `json:"file"`
	Line   uint32 `json:"line"`
	Column uint32 `json:"column"`
}

// TraceEvent captures a single runtime event in chronological order.
type TraceEvent struct {
	Sequence       uint64         `json:"sequence"`
	Type           string         `json:"type"`
	TimestampUs    uint64         `json:"timestampUs"`
	Function       string         `json:"function,omitempty"`
	Depth          uint32         `json:"depth,omitempty"`
	Location       *TraceLocation `json:"location,omitempty"`
	DurationUs     *uint64        `json:"durationUs,omitempty"`
	Mocked         bool           `json:"mocked,omitempty"`
	ErrorCode      *string        `json:"errorCode,omitempty"`
	Message        *string        `json:"message,omitempty"`
	Arguments      []any          `json:"arguments,omitempty"`
	ReturnValue    any            `json:"returnValue,omitempty"`
	CollectedBytes *uint64        `json:"collectedBytes,omitempty"`
}

// ExecutionTrace holds bounded trace events for an execution.
type ExecutionTrace struct {
	Events            []TraceEvent `json:"events"`
	Truncated         bool         `json:"truncated"`
	DroppedEventCount uint64       `json:"droppedEventCount"`
}

// TraceConfig configures execution trace recording.
type TraceConfig struct {
	Enabled               bool   `json:"enabled"`
	MaxEvents             uint32 `json:"maxEvents,omitempty"`
	MaxBytes              uint64 `json:"maxBytes,omitempty"`
	IncludeArguments      bool   `json:"includeArguments,omitempty"`
	IncludeReturnValues   bool   `json:"includeReturnValues,omitempty"`
	IncludeInternalCalls  bool   `json:"includeInternalCalls,omitempty"`
	IncludeSourceLocation *bool  `json:"includeSourceLocation,omitempty"`
	NativeCallsOnly       bool   `json:"nativeCallsOnly,omitempty"`
	MaxValueDepth         uint32 `json:"maxValueDepth,omitempty"`
	MaxStringLength       uint32 `json:"maxStringLength,omitempty"`
	MaxCollectionItems    uint32 `json:"maxCollectionItems,omitempty"`
}

// FunctionDependency describes a resolved function dependency from static analysis.
type FunctionDependency struct {
	Name        string            `json:"name"`
	Library     string            `json:"library"`
	Native      bool              `json:"native"`
	HostNative  bool              `json:"hostNative"`
	Constructor bool              `json:"constructor"`
	Static      bool              `json:"static"`
	Direct      bool              `json:"direct"`
	CallSites   uint32            `json:"callSites"`
	Locations   []StructuredRange `json:"locations"`
}

// DependencyReport holds static dependency and call-graph analysis results.
type DependencyReport struct {
	ImportedLibraries      []string             `json:"importedLibraries"`
	Libraries              []string             `json:"libraries"`
	UnusedImports          []string             `json:"unusedImports"`
	Classes                []string             `json:"classes"`
	Functions              []FunctionDependency `json:"functions"`
	DirectDependencies     []string             `json:"directDependencies"`
	TransitiveDependencies []string             `json:"transitiveDependencies"`
	UnreachableFunctions   []string             `json:"unreachableFunctions"`
	UnresolvedDependencies []string             `json:"unresolvedDependencies"`
	DynamicCalls           []string             `json:"dynamicCalls"`
	Complete               bool                 `json:"complete"`
}

// FunctionCapability describes capabilities required by a native function.
type FunctionCapability struct {
	Name         string   `json:"name"`
	Capabilities []string `json:"capabilities"`
	Unknown      bool     `json:"unknown"`
}

// CapabilityManifest lists capabilities required by a script.
type CapabilityManifest struct {
	RequiredCapabilities []string             `json:"requiredCapabilities"`
	UnknownCapabilities  []string             `json:"unknownCapabilities"`
	Complete             bool                 `json:"complete"`
	Functions            []FunctionCapability `json:"functions"`
}

// SideEffectDetail describes side effects attributed to a native function.
type SideEffectDetail struct {
	Function  string            `json:"function"`
	Effects   []string          `json:"effects"`
	Locations []StructuredRange `json:"locations"`
}

// SideEffectReport summarizes static side effects propagated across the call graph.
type SideEffectReport struct {
	Effects             []string           `json:"effects"`
	ReadsData           bool               `json:"readsData"`
	WritesData          bool               `json:"writesData"`
	DeletesData         bool               `json:"deletesData"`
	ReadsFile           bool               `json:"readsFile"`
	WritesFile          bool               `json:"writesFile"`
	MakesNetworkRequest bool               `json:"makesNetworkRequest"`
	SendsMessage        bool               `json:"sendsMessage"`
	HasExternalCall     bool               `json:"hasExternalCall"`
	IsTimeDependent     bool               `json:"isTimeDependent"`
	IsRandom            bool               `json:"isRandom"`
	HasUnknownEffects   bool               `json:"hasUnknownEffects"`
	Complete            bool               `json:"complete"`
	Details             []SideEffectDetail `json:"details"`
}

// CapabilityPolicy configures runtime capability enforcement.
type CapabilityPolicy struct {
	Enabled             bool     `json:"enabled"`
	Strict              bool     `json:"strict,omitempty"`
	AllowedCapabilities []string `json:"allowedCapabilities,omitempty"`
}

// DryRunCall describes a single call observed during a dry run.
type DryRunCall struct {
	Function   string `json:"function"`
	Mocked     bool   `json:"mocked"`
	DurationUs uint64 `json:"durationUs,omitempty"`
}

// DryRunOptions configures a strict dry-run execution.
type DryRunOptions struct {
	Strict       *bool          `json:"strict,omitempty"`
	IncludeTrace *bool          `json:"includeTrace,omitempty"`
	Mocks        map[string]any `json:"mocks,omitempty"`
}

// DryRunReport holds the structured output of DryRun.
type DryRunReport struct {
	Success         bool                   `json:"success"`
	Mode            string                 `json:"mode"`
	Simulated       bool                   `json:"simulated"`
	Calls           []DryRunCall           `json:"calls"`
	ExecutionReport ExecutionReport        `json:"executionReport"`
	ExecutionTrace  ExecutionTrace         `json:"executionTrace"`
	Diagnostics     []StructuredDiagnostic `json:"diagnostics"`
}

func (c *Compiler) SetTraceConfig(cfg TraceConfig) error {
	b, err := json.Marshal(cfg)
	if err != nil {
		return err
	}
	cJSON := C.CString(string(b))
	defer C.free(unsafe.Pointer(cJSON))
	C.al_compiler_set_trace_config_json(c.ptr, cJSON)
	return nil
}

func (c *Compiler) GetExecutionTrace() (ExecutionTrace, error) {
	raw := takeCString(C.al_compiler_get_execution_trace_json(c.ptr))
	var out ExecutionTrace
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetExecutionTraceJSON() string {
	return takeCString(C.al_compiler_get_execution_trace_json(c.ptr))
}

func (c *Compiler) ClearExecutionTrace() {
	C.al_compiler_clear_execution_trace(c.ptr)
}

func (c *Compiler) RegisterNativeMetadata(meta map[string]any) error {
	b, err := json.Marshal(meta)
	if err != nil {
		return err
	}
	cJSON := C.CString(string(b))
	defer C.free(unsafe.Pointer(cJSON))
	if msg := takeCString(C.al_compiler_register_native_metadata_json(c.ptr, cJSON)); msg != "" {
		return errors.New(msg)
	}
	return nil
}

func (c *Compiler) ClearNativeMetadata() {
	C.al_compiler_clear_native_metadata(c.ptr)
}

func (c *Compiler) SetCapabilityPolicy(policy CapabilityPolicy) error {
	b, err := json.Marshal(policy)
	if err != nil {
		return err
	}
	cJSON := C.CString(string(b))
	defer C.free(unsafe.Pointer(cJSON))
	if msg := takeCString(C.al_compiler_set_capability_policy_json(c.ptr, cJSON)); msg != "" {
		return errors.New(msg)
	}
	return nil
}

func (c *Compiler) AllowCapability(cap string) {
	cCap := C.CString(cap)
	defer C.free(unsafe.Pointer(cCap))
	C.al_compiler_allow_capability(c.ptr, cCap)
}

func (c *Compiler) ClearCapabilityPolicy() {
	C.al_compiler_clear_capability_policy(c.ptr)
}

func (c *Compiler) GetDependencies(analysisID uint64) (DependencyReport, error) {
	raw := takeCString(C.al_compiler_get_dependencies_json(c.ptr, C.uint64_t(analysisID)))
	var out DependencyReport
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetRequiredCapabilities(analysisID uint64) (CapabilityManifest, error) {
	raw := takeCString(C.al_compiler_get_required_capabilities_json(c.ptr, C.uint64_t(analysisID)))
	var out CapabilityManifest
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetSideEffects(analysisID uint64) (SideEffectReport, error) {
	raw := takeCString(C.al_compiler_get_side_effects_json(c.ptr, C.uint64_t(analysisID)))
	var out SideEffectReport
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) DisposeAnalysisByID(analysisID uint64) {
	C.al_compiler_dispose_analysis_by_id(c.ptr, C.uint64_t(analysisID))
}

func (c *Compiler) SetNativeMock(name string, value any) error {
	b, err := json.Marshal(value)
	if err != nil {
		return err
	}
	cName := C.CString(name)
	cVal := C.CString(string(b))
	defer C.free(unsafe.Pointer(cName))
	defer C.free(unsafe.Pointer(cVal))
	if msg := takeCString(C.al_compiler_set_native_mock_json(c.ptr, cName, cVal)); msg != "" {
		return errors.New(msg)
	}
	return nil
}

func (c *Compiler) ClearNativeMocks() {
	C.al_compiler_clear_native_mocks(c.ptr)
}

func (c *Compiler) DryRun(path, code string, opts *DryRunOptions) (DryRunReport, error) {
	rawOpts := "{}"
	if opts != nil {
		b, err := json.Marshal(opts)
		if err != nil {
			return DryRunReport{}, err
		}
		rawOpts = string(b)
	}
	cPath := C.CString(path)
	cCode := C.CString(code)
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cCode))
	defer C.free(unsafe.Pointer(cOpts))

	ptr := c.enter()
	if ptr == nil {
		return DryRunReport{}, errors.New("the compiler is closed")
	}
	defer c.leave()

	raw := takeCString(C.al_compiler_dry_run_json(ptr, cPath, cCode, cOpts))
	var out DryRunReport
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) ExportApiSchema(opts *ApiSchemaOptions) (string, error) {
	var rawOpts string
	if opts != nil {
		b, err := json.Marshal(opts)
		if err != nil {
			return "", err
		}
		rawOpts = string(b)
	} else {
		rawOpts = "{}"
	}
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cOpts))
	return takeCString(C.al_compiler_export_api_schema_json(c.ptr, cOpts)), nil
}

func (c *Compiler) ExportApiMarkdown(opts *ApiSchemaOptions) (string, error) {
	var rawOpts string
	if opts != nil {
		b, err := json.Marshal(opts)
		if err != nil {
			return "", err
		}
		rawOpts = string(b)
	} else {
		rawOpts = "{}"
	}
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cOpts))
	return takeCString(C.al_compiler_export_api_markdown(c.ptr, cOpts)), nil
}

func (c *Compiler) ExportCompactSchema(opts *ApiSchemaOptions) (string, error) {
	var rawOpts string
	if opts != nil {
		b, err := json.Marshal(opts)
		if err != nil {
			return "", err
		}
		rawOpts = string(b)
	} else {
		rawOpts = "{}"
	}
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cOpts))
	return takeCString(C.al_compiler_export_compact_schema(c.ptr, cOpts)), nil
}

func (c *Compiler) GetStructuredDiagnostics() ([]StructuredDiagnostic, error) {
	raw := takeCString(C.al_compiler_get_structured_diagnostics_json(c.ptr))
	var out []StructuredDiagnostic
	err := json.Unmarshal([]byte(raw), &out)
	return out, err
}

func (c *Compiler) GetStructuredDiagnosticsJSON() string {
	return takeCString(C.al_compiler_get_structured_diagnostics_json(c.ptr))
}

// FormatOptions configures source code formatting.
type FormatOptions struct {
	IndentSize   uint32 `json:"indentSize,omitempty"`
	UseTabs      bool   `json:"useTabs,omitempty"`
	LineWidth    uint32 `json:"lineWidth,omitempty"`
	Newline      string `json:"newline,omitempty"`
	FinalNewline *bool  `json:"finalNewline,omitempty"`
}

// Format formats AutoLang source code deterministically.
func Format(source string, opts *FormatOptions) string {
	if err := ensureWindowsDLLLoaded(); err != nil {
		return source
	}
	rawOpts := "{}"
	if opts != nil {
		if b, err := json.Marshal(opts); err == nil {
			rawOpts = string(b)
		}
	}
	cSrc := C.CString(source)
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cSrc))
	defer C.free(unsafe.Pointer(cOpts))
	return takeCString(C.al_format_source(cSrc, cOpts))
}

// FormatRange formats a 1-based inclusive line range within AutoLang source code.
func FormatRange(source string, startLine, endLine uint32, opts *FormatOptions) string {
	if err := ensureWindowsDLLLoaded(); err != nil {
		return source
	}
	rawOpts := "{}"
	if opts != nil {
		if b, err := json.Marshal(opts); err == nil {
			rawOpts = string(b)
		}
	}
	cSrc := C.CString(source)
	cOpts := C.CString(rawOpts)
	defer C.free(unsafe.Pointer(cSrc))
	defer C.free(unsafe.Pointer(cOpts))
	return takeCString(C.al_format_range(cSrc, C.uint32_t(startLine), C.uint32_t(endLine), cOpts))
}

// LintJSON runs static lint rules on source and returns machine-readable JSON.
func (c *Compiler) LintJSON(path, source string) string {
	cPath := C.CString(path)
	cSrc := C.CString(source)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cSrc))
	return takeCString(C.al_compiler_lint_json(c.ptr, cPath, cSrc))
}

// GetCodeActionsJSON returns structured quick fixes and formatting actions as JSON.
func (c *Compiler) GetCodeActionsJSON(path, source string, startLine, endLine uint32) string {
	cPath := C.CString(path)
	cSrc := C.CString(source)
	defer C.free(unsafe.Pointer(cPath))
	defer C.free(unsafe.Pointer(cSrc))
	return takeCString(C.al_compiler_get_code_actions_json(c.ptr, cPath, cSrc, C.uint32_t(startLine), C.uint32_t(endLine)))
}
