//go:build windows && amd64

package autolang

/*
extern const char *al_cabi_init_from_handle(void *hmodule);
*/
import "C"

import (
	"crypto/sha256"
	_ "embed"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"sync"
	"syscall"
	"unsafe"
)

//go:embed libs/windows_amd64/autolang_cabi.dll
var embeddedWindowsDLL []byte

var (
	windowsDLLOnce sync.Once
	windowsDLLErr  error
	windowsDLLRef  *syscall.DLL
)

func ensureWindowsDLLLoaded() error {
	windowsDLLOnce.Do(func() {
		if len(embeddedWindowsDLL) == 0 {
			windowsDLLErr = fmt.Errorf("embedded autolang_cabi.dll is empty")
			return
		}
		sum := sha256.Sum256(embeddedWindowsDLL)
		hashDir := hex.EncodeToString(sum[:8])
		baseDir := filepath.Join(os.TempDir(), "autolang-cabi", hashDir)
		if err := os.MkdirAll(baseDir, 0o755); err != nil {
			windowsDLLErr = fmt.Errorf("failed to create cache dir for autolang_cabi.dll: %w", err)
			return
		}
		dllPath := filepath.Join(baseDir, "autolang_cabi.dll")
		needWrite := true
		if fi, err := os.Stat(dllPath); err == nil && fi.Size() == int64(len(embeddedWindowsDLL)) {
			needWrite = false
		}
		if needWrite {
			tmpPath := fmt.Sprintf("%s.%d.tmp", dllPath, os.Getpid())
			if err := os.WriteFile(tmpPath, embeddedWindowsDLL, 0o755); err != nil {
				windowsDLLErr = fmt.Errorf("failed to extract autolang_cabi.dll: %w", err)
				return
			}
			if err := os.Rename(tmpPath, dllPath); err != nil {
				// Another process may have finished extracting the exact same DLL.
				_ = os.Remove(tmpPath)
				if fi, statErr := os.Stat(dllPath); statErr != nil || fi.Size() != int64(len(embeddedWindowsDLL)) {
					windowsDLLErr = fmt.Errorf("failed to place autolang_cabi.dll: %w", err)
					return
				}
			}
		}

		dll, err := syscall.LoadDLL(dllPath)
		if err != nil {
			windowsDLLErr = fmt.Errorf("failed to load autolang_cabi.dll from %s: %w", dllPath, err)
			return
		}
		if missing := C.al_cabi_init_from_handle(unsafe.Pointer(dll.Handle)); missing != nil {
			_ = dll.Release()
			windowsDLLErr = fmt.Errorf("autolang_cabi.dll is missing required symbol: %s", C.GoString(missing))
			return
		}
		windowsDLLRef = dll
	})
	return windowsDLLErr
}
