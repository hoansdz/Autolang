package autolang

/*
#include <stdlib.h>
#include "autolang_cabi.h"

extern AutolangObject *goHostArgument(uintptr_t call, AutolangNotifier *notifier,
                                      uint32_t index, uint32_t expected_class_id);
extern void goHostReturn(uintptr_t call, AutolangNotifier *notifier,
                         AutolangObject *value);
*/
import "C"

import (
	"encoding/json"
	"fmt"
	"runtime"
	"runtime/cgo"
	"sync"
	"sync/atomic"
	"unsafe"
)

// CallError reports a call that never started: the program is no longer alive,
// the function does not exist, or the arguments do not fit.
type CallError struct {
	Message string
}

func (e *CallError) Error() string { return e.Message }

// ProgramException reports an exception thrown by the program during a call.
type ProgramException struct {
	Info ExceptionInfo
}

func (e *ProgramException) Error() string { return e.Info.Message }

// runningCompilers maps the C pointer of every compiler that is executing code
// to its Go wrapper, so native callbacks can find it. An entry also keeps the
// wrapper from being finalized in the middle of an execution.
var (
	runningMu        sync.Mutex
	runningCompilers = map[*C.AutolangCompiler]*Compiler{}
)

// enter marks the start of an execution. It returns nil on a closed compiler.
func (c *Compiler) enter() *C.AutolangCompiler {
	if c == nil {
		return nil
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.ptr == nil || c.closing {
		return nil
	}
	if c.executions == 0 {
		runningMu.Lock()
		runningCompilers[c.ptr] = c
		runningMu.Unlock()
	}
	c.executions++
	return c.ptr
}

// leave ends an execution, and finishes a Close that arrived meanwhile.
func (c *Compiler) leave() {
	c.mu.Lock()
	c.executions--
	var closed *C.AutolangCompiler
	if c.executions == 0 {
		runningMu.Lock()
		delete(runningCompilers, c.ptr)
		runningMu.Unlock()
		if c.closing {
			closed, c.ptr = c.ptr, nil
		}
	}
	c.mu.Unlock()
	if closed != nil {
		C.al_compiler_destroy(closed)
	}
}

func compilerOf(n *C.AutolangNotifier) *Compiler {
	ptr := C.al_notifier_get_compiler(n)
	runningMu.Lock()
	defer runningMu.Unlock()
	return runningCompilers[ptr]
}

// Function is an AutoLang closure or function object held by Go. It can be
// called while the program that created it is running, or afterwards when the
// compiler keeps the program alive (see SetKeepAliveAfterRun). Once the program
// has ended, Call returns a *CallError.
type Function struct {
	owner      *Compiler
	handle     C.uint64_t
	paramCount int
	released   atomic.Bool
}

func holdFunction(n *C.AutolangNotifier, obj *C.AutolangObject) (*Function, error) {
	owner := compilerOf(n)
	if owner == nil {
		return nil, fmt.Errorf("cannot pass a function outside of an execution")
	}
	handle := C.al_notifier_hold_function(n, obj)
	if handle == 0 {
		return nil, fmt.Errorf("cannot pass this function to Go")
	}
	f := &Function{
		owner:      owner,
		handle:     handle,
		paramCount: int(C.al_compiler_get_held_function_param_count(owner.ptr, handle)),
	}
	runtime.SetFinalizer(f, (*Function).Release)
	return f, nil
}

// Call runs the function. The error is a *ProgramException when the program
// threw, and a *CallError when the call could not start.
func (f *Function) Call(args ...any) (any, error) {
	if f == nil || f.released.Load() {
		return nil, &CallError{Message: "The function was released"}
	}
	defer runtime.KeepAlive(f)
	return f.owner.hostCall(args, func(ptr *C.AutolangCompiler, call C.uintptr_t, errOut, infoOut **C.char) C.AlCallStatus {
		return C.al_compiler_call_held_function(ptr, f.handle, C.uint32_t(len(args)), call,
			C.AlHostArgumentCallback(C.goHostArgument), C.AlHostReturnCallback(C.goHostReturn), errOut, infoOut)
	})
}

// ParamCount returns the number of parameters the function takes.
func (f *Function) ParamCount() int { return f.paramCount }

// IsAlive reports whether the function can still be called.
func (f *Function) IsAlive() bool {
	if f == nil || f.released.Load() {
		return false
	}
	defer runtime.KeepAlive(f)
	ptr := f.owner.enter()
	if ptr == nil {
		return false
	}
	defer f.owner.leave()
	return C.al_compiler_is_function_held(ptr, f.handle) != 0
}

// Release lets the program free the function. It is called automatically once
// the Function is garbage collected.
func (f *Function) Release() {
	if f == nil || !f.released.CompareAndSwap(false, true) {
		return
	}
	runtime.SetFinalizer(f, nil)
	// The lock keeps Close from destroying the compiler meanwhile. Dropping
	// itself never waits for a running program.
	f.owner.mu.Lock()
	defer f.owner.mu.Unlock()
	if f.owner.ptr != nil {
		C.al_compiler_drop_function(f.owner.ptr, f.handle)
	}
}

// SetKeepAliveAfterRun keeps globals and objects after a successful Run, so
// CallFunction and Function.Call work afterwards. The program ends at the next
// Compile, Run, Refresh or analysis of the same compiler, at ReleaseProgram, or
// when a call exceeds a limit. Off by default.
func (c *Compiler) SetKeepAliveAfterRun(enable bool) {
	C.al_compiler_set_keep_alive_after_run(c.ptr, boolToInt(enable))
}

// GetKeepAliveAfterRun reports whether programs are kept after a run.
func (c *Compiler) GetKeepAliveAfterRun() bool {
	return C.al_compiler_get_keep_alive_after_run(c.ptr) != 0
}

// IsProgramAlive reports whether a finished program is still kept.
func (c *Compiler) IsProgramAlive() bool {
	return C.al_compiler_is_program_alive(c.ptr) != 0
}

// ReleaseProgram frees everything a kept program still holds. It returns a
// *CallError when called while the program is executing.
func (c *Compiler) ReleaseProgram() error {
	if msg := C.al_compiler_release_program(c.ptr); msg != nil {
		return &CallError{Message: takeCString(msg)}
	}
	return nil
}

// CallFunction calls a global function, or the function object stored in a
// global variable, of the program kept by SetKeepAliveAfterRun.
func (c *Compiler) CallFunction(name string, args ...any) (any, error) {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	return c.hostCall(args, func(ptr *C.AutolangCompiler, call C.uintptr_t, errOut, infoOut **C.char) C.AlCallStatus {
		return C.al_compiler_call_function(ptr, cName, C.uint32_t(len(args)), call,
			C.AlHostArgumentCallback(C.goHostArgument), C.AlHostReturnCallback(C.goHostReturn), errOut, infoOut)
	})
}

// CallFunctionByID calls the function with this FunctionMeta.ID. Use it to pick
// one of several overloads.
func (c *Compiler) CallFunctionByID(id uint32, args ...any) (any, error) {
	return c.hostCall(args, func(ptr *C.AutolangCompiler, call C.uintptr_t, errOut, infoOut **C.char) C.AlCallStatus {
		return C.al_compiler_call_function_by_id(ptr, C.uint32_t(id), C.uint32_t(len(args)), call,
			C.AlHostArgumentCallback(C.goHostArgument), C.AlHostReturnCallback(C.goHostReturn), errOut, infoOut)
	})
}

// hostCallState carries one call through the C callbacks.
type hostCallState struct {
	args   []any
	result any
	err    error
}

type hostInvoke func(ptr *C.AutolangCompiler, call C.uintptr_t, errOut, infoOut **C.char) C.AlCallStatus

func (c *Compiler) hostCall(args []any, invoke hostInvoke) (any, error) {
	ptr := c.enter()
	if ptr == nil {
		return nil, &CallError{Message: "The compiler is closed"}
	}
	defer c.leave()

	state := &hostCallState{args: args}
	handle := cgo.NewHandle(state)
	defer handle.Delete()

	var cErr, cInfo *C.char
	status := invoke(ptr, C.uintptr_t(handle), &cErr, &cInfo)
	message, rawInfo := takeCString(cErr), takeCString(cInfo)
	switch status {
	case C.AL_CALL_OK:
		return state.result, state.err
	case C.AL_CALL_EXCEPTION:
		info := ExceptionInfo{Message: message}
		if rawInfo != "" {
			if err := json.Unmarshal([]byte(rawInfo), &info); err != nil {
				info = ExceptionInfo{Message: message}
			}
		}
		return nil, &ProgramException{Info: info}
	default:
		return nil, &CallError{Message: message}
	}
}

//export goHostArgument
func goHostArgument(call C.uintptr_t, n *C.AutolangNotifier, index C.uint32_t, expected C.uint32_t) (res *C.AutolangObject) {
	defer func() {
		if r := recover(); r != nil {
			throwNotifierException(n, fmt.Sprintf("Go panic: %v", r))
			res = nil
		}
	}()
	state := cgo.Handle(call).Value().(*hostCallState)
	return goValueToAObject(n, state.args[int(index)], expected, true)
}

//export goHostReturn
func goHostReturn(call C.uintptr_t, n *C.AutolangNotifier, value *C.AutolangObject) {
	state := cgo.Handle(call).Value().(*hostCallState)
	defer func() {
		if r := recover(); r != nil {
			state.err = fmt.Errorf("Go panic: %v", r)
		}
	}()
	state.result, state.err = aobjectToGo(n, value)
}
