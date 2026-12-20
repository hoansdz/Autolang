package autolang

/*
#include "autolang_cabi.h"
*/
import "C"

import (
	"fmt"
	"reflect"
	"unicode"
)

// LibraryConfig controls how a registered native library is exposed to AutoLang scripts.
type LibraryConfig struct {
	AutoImport            bool
	AllowLateinitKeyword  bool
	AllowNonNullAssertion bool
}

// CallContext provides low-level invocation context for RawFunc callbacks.
type CallContext struct {
	Notifier *C.AutolangNotifier
	Args     []any
	IsStatic bool
}

// This returns the receiver object (args[0]) for non-static method calls, or nil otherwise.
func (c *CallContext) This() any {
	if c.IsStatic || len(c.Args) == 0 {
		return nil
	}
	return c.Args[0]
}

// Throw raises a runtime exception in the AutoLang VM.
func (c *CallContext) Throw(msg string) {
	throwNotifierException(c.Notifier, msg)
}

// RawFunc is a low-level native Go callback signature that receives converted arguments
// (with receiver `this` at Args[0] for non-static methods).
type RawFunc func(ctx *CallContext) (any, error)

// BindMethods inspects exported methods on prototype (typically a typed nil pointer like (*Counter)(nil))
// and returns a map of native function names to Go method expressions.
// For each method `Foo`, both `prefix + "Foo"` and `prefix + "foo"` are registered so
// AutoLang headers can reference either naming style.
func BindMethods(prefix string, prototype any) map[string]any {
	out := make(map[string]any)
	if prototype == nil {
		return out
	}
	t := reflect.TypeOf(prototype)
	for i := 0; i < t.NumMethod(); i++ {
		m := t.Method(i)
		if !m.IsExported() {
			continue
		}
		expr := m.Func.Interface()
		out[prefix+m.Name] = expr
		lower := lowerFirst(m.Name)
		if lower != m.Name {
			out[prefix+lower] = expr
		}
	}
	return out
}

func lowerFirst(s string) string {
	if s == "" {
		return s
	}
	rs := []rune(s)
	rs[0] = unicode.ToLower(rs[0])
	return string(rs)
}

func invokeRegisteredFunc(
	fn any,
	n *C.AutolangNotifier,
	rawArgs []*C.AutolangObject,
	isStatic bool,
	returnClassID C.uint32_t,
	returnNullable bool,
) *C.AutolangObject {
	goArgs := make([]any, len(rawArgs))
	for i, arg := range rawArgs {
		v, err := aobjectToGo(n, arg)
		if err != nil {
			throwNotifierException(n, fmt.Sprintf("Failed to convert argument %d: %v", i, err))
			return nil
		}
		goArgs[i] = v
	}

	if rf, ok := fn.(RawFunc); ok {
		ctx := &CallContext{
			Notifier: n,
			Args:     goArgs,
			IsStatic: isStatic,
		}
		res, err := rf(ctx)
		if err != nil {
			throwNotifierException(n, err.Error())
			return nil
		}
		if C.al_notifier_has_exception(n) != 0 {
			return nil
		}
		return goValueToAObject(n, res, returnClassID, returnNullable)
	}
	if rf, ok := fn.(func(*CallContext) (any, error)); ok {
		ctx := &CallContext{
			Notifier: n,
			Args:     goArgs,
			IsStatic: isStatic,
		}
		res, err := rf(ctx)
		if err != nil {
			throwNotifierException(n, err.Error())
			return nil
		}
		if C.al_notifier_has_exception(n) != 0 {
			return nil
		}
		return goValueToAObject(n, res, returnClassID, returnNullable)
	}

	rv := reflect.ValueOf(fn)
	if !rv.IsValid() || rv.Kind() != reflect.Func {
		throwNotifierException(n, fmt.Sprintf("Registered native entry is not a function: %T", fn))
		return nil
	}

	ft := rv.Type()
	isVariadic := ft.IsVariadic()
	numIn := ft.NumIn()

	if !isVariadic && len(goArgs) != numIn {
		throwNotifierException(n, fmt.Sprintf("Go function expected %d argument(s), got %d", numIn, len(goArgs)))
		return nil
	}
	if isVariadic && len(goArgs) < numIn-1 {
		throwNotifierException(n, fmt.Sprintf("Go variadic function expected at least %d argument(s), got %d", numIn-1, len(goArgs)))
		return nil
	}

	callArgs := make([]reflect.Value, len(goArgs))
	for i, arg := range goArgs {
		var paramType reflect.Type
		if isVariadic && i >= numIn-1 {
			paramType = ft.In(numIn - 1).Elem()
		} else {
			paramType = ft.In(i)
		}
		cv, err := convertGoArgToParam(arg, paramType)
		if err != nil {
			throwNotifierException(n, fmt.Sprintf("Argument %d conversion error: %v", i, err))
			return nil
		}
		callArgs[i] = cv
	}

	results := rv.Call(callArgs)
	if C.al_notifier_has_exception(n) != 0 {
		return nil
	}

	errType := reflect.TypeOf((*error)(nil)).Elem()
	var retVal any
	switch len(results) {
	case 0:
		retVal = nil
	case 1:
		if results[0].Type().Implements(errType) {
			if !results[0].IsNil() {
				throwNotifierException(n, results[0].Interface().(error).Error())
				return nil
			}
			retVal = nil
		} else {
			retVal = results[0].Interface()
		}
	case 2:
		if results[1].Type().Implements(errType) && !results[1].IsNil() {
			throwNotifierException(n, results[1].Interface().(error).Error())
			return nil
		}
		retVal = results[0].Interface()
	default:
		throwNotifierException(n, fmt.Sprintf("Go function returned unsupported number of values (%d)", len(results)))
		return nil
	}

	return goValueToAObject(n, retVal, returnClassID, returnNullable)
}
