# GO_RELEASE_CHECKLIST — `github.com/hoansdz/autolang-compiler`

## 1. Current State
- Module path (`release/golang/autolang/go.mod`): `github.com/hoansdz/autolang-compiler`
- Go version: `go 1.21`
- Current git tags: None
- Native C ABI artifact verified: `autolang_cabi.dll` (12,139,115 bytes, static MinGW build, 0 MinGW DLL dependencies)
- Tests verified: `go test -count=1 ./...` PASS (4.543 s)
- Benchmarks verified (Intel i5-1235U): `BenchmarkFunctionHandleCallFloat64` = `3,048 ns/op`; `BenchmarkFunctionCallBatchFloat64_1000` = `1.28 ms` (`783,770 items/s`)

## 2. Subdirectory Tagging Note
Because `go.mod` resides inside `release/golang/autolang/`, Go module consumers expect tags prefixed with the subdirectory path if tagged from the repository root (`release/golang/autolang/vX.Y.Z`), **or** the module should be mirrored/published to its own repository matching `github.com/hoansdz/autolang-compiler` with root tag `vX.Y.Z`.

## 3. Recommended Next Version
- `v0.0.4` (if continuing previous `BINDING_PARITY_REPORT.md` milestone) or `v0.1.0` once standalone packaging is finalized.

## 4. Required Artifacts & Distribution Checks
- [ ] Confirm `release/golang/autolang/go.mod` module path matches target repository URL.
- [ ] Ensure `CGO_ENABLED=1` and platform C ABI shared library (`autolang_cabi.dll` / `.so` / `.dylib`) packaging instructions are clear for consumers outside this repository.
- [ ] Verify consumer module builds cleanly outside `D:\code\AutoLangC` without hardcoded local DLL paths.
- [ ] Run `go test -count=1 ./...`.
- [ ] Run `go vet ./...`.
- [ ] Confirm no unpublished changes are left uncommitted before tagging.

## 5. Exact Publish Procedure (Manual Only — Do Not Auto-Run)
1. Finalize release commit in the `autolang-compiler` Go repository.
2. Create release tag matching module layout (`vX.Y.Z` at module repo root).
3. Push tag and verify with `go get github.com/hoansdz/autolang-compiler@vX.Y.Z` in a clean temp directory.
4. Rollback: mark release deprecated in release notes and publish a patch version (avoid deleting public Go proxy tags).
