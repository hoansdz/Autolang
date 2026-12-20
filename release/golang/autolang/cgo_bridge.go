package autolang

/*
#cgo CFLAGS: -I${SRCDIR}/cabi -I${SRCDIR}/../cabi
#cgo windows,amd64 LDFLAGS: -L${SRCDIR}/libs/windows_amd64 -L${SRCDIR}/../../../build -L${SRCDIR}/../../../build/_deps/curl-build/lib -lautolang_cabi -lautolang_lib -lcurl -static-libgcc -static-libstdc++ -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic -lws2_32 -lbcrypt -ladvapi32 -lcrypt32 -lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32
#cgo linux,amd64 LDFLAGS: -L${SRCDIR}/libs/linux_amd64 -L${SRCDIR}/../../../build -L${SRCDIR}/../../../build/_deps/curl-build/lib -lautolang_cabi -lautolang_lib -lcurl -lstdc++ -lpthread -lm -ldl
#cgo darwin,amd64 LDFLAGS: -L${SRCDIR}/libs/darwin_amd64 -L${SRCDIR}/../../../build -L${SRCDIR}/../../../build/_deps/curl-build/lib -lautolang_cabi -lautolang_lib -lcurl -lc++ -framework Security -framework CoreFoundation -framework SystemConfiguration
#cgo darwin,arm64 LDFLAGS: -L${SRCDIR}/libs/darwin_arm64 -L${SRCDIR}/../../../build -L${SRCDIR}/../../../build/_deps/curl-build/lib -lautolang_cabi -lautolang_lib -lcurl -lc++ -framework Security -framework CoreFoundation -framework SystemConfiguration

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
	"fmt"
	"runtime/cgo"
	"sync/atomic"
	"unsafe"
)

var activeHostHandles int64

// ActiveHostHandleCount returns the number of currently live @go_object / GoObject handles
// owned by active AutoLang VM instances. It should return 0 once all objects are collected
// and all compilers are refreshed or closed.
func ActiveHostHandleCount() int64 {
	return atomic.LoadInt64(&activeHostHandles)
}

func newHostHandle(v any) C.uintptr_t {
	h := cgo.NewHandle(v)
	atomic.AddInt64(&activeHostHandles, 1)
	return C.uintptr_t(h)
}

//export goReleaseHandle
func goReleaseHandle(handle C.uintptr_t) {
	if handle == 0 {
		return
	}
	cgo.Handle(handle).Delete()
}

//export goReleaseHostObject
func goReleaseHostObject(handle C.uintptr_t) {
	if handle == 0 {
		return
	}
	atomic.AddInt64(&activeHostHandles, -1)
	cgo.Handle(handle).Delete()
}

//export goLogCallback
func goLogCallback(handle C.uintptr_t, message *C.char, length C.size_t) {
	if handle == 0 {
		return
	}
	fn, ok := cgo.Handle(handle).Value().(func(string))
	if !ok || fn == nil {
		return
	}
	msg := C.GoStringN(message, C.int(length))
	fn(msg)
}

//export goInvokeNative
func goInvokeNative(
	funcHandle C.uintptr_t,
	notifier *C.AutolangNotifier,
	args **C.AutolangObject,
	argSize C.uint32_t,
	isStatic C.int,
	returnClassID C.uint32_t,
	returnNullable C.int,
) (res *C.AutolangObject) {
	defer func() {
		if r := recover(); r != nil {
			throwNotifierException(notifier, fmt.Sprintf("Go panic: %v", r))
			res = nil
		}
	}()

	if funcHandle == 0 {
		throwNotifierException(notifier, "Invalid Go native function handle")
		return nil
	}

	fn := cgo.Handle(funcHandle).Value()
	var argSlice []*C.AutolangObject
	if argSize > 0 && args != nil {
		argSlice = unsafe.Slice(args, int(argSize))
	}

	return invokeRegisteredFunc(
		fn,
		notifier,
		argSlice,
		isStatic != 0,
		returnClassID,
		returnNullable != 0,
	)
}

func throwNotifierException(n *C.AutolangNotifier, msg string) {
	if n == nil {
		return
	}
	cMsg := C.CString(msg)
	defer C.free(unsafe.Pointer(cMsg))
	C.al_notifier_throw_exception(n, cMsg)
}
