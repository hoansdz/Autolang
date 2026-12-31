# AI Developer Experience & Release Hardening Audit — AutoLangC

Ngày kiểm kê: 2026-12-30  
Repository: `D:\code\AutoLangC`  
TypeScript Wrapper: `D:\code\AutoLangNpm` (`autolang-compiler` v0.0.40)

## 1. Baseline đã xác minh

- Git status: có thay đổi chưa commit từ hai đợt trước (Core Refactoring & Runtime Intelligence); được giữ nguyên toàn bộ.
- `.\build\autolang.exe`: **219/219 passed** (21.951 ms).
- `ctest --test-dir build -C Release --output-on-failure`: **9/9 suites passed** (16,49 s).
- `go test -v -count=1 ./...` (`release/golang/autolang`): **23/23 passed** (4,089 s).
- Toolchain hiện có: `cmake`, `ninja`, `g++` (MinGW), `clang++`, `go`, `python` (3.13), `node`, `D:\emsdk\emsdk_env.ps1`.

## 2. Phân loại từng tính năng & module

| Hạng mục | Trạng thái | Chi tiết thực tế trong source code |
| --- | --- | --- |
| **ACompiler** | Implemented | Quản lý pipeline biên dịch, limits, `AnalysisSnapshot`, `ExecutionReport`, `CancellationToken`, `ApiSchemaExporter`, `StructuredDiagnostics`. |
| **AVM** | Implemented | Single-dispatch switch VM (`AVM_run.cpp`), `invokeNativeFunction()` là choke point duy nhất cho native call. |
| **ANotifier** | Partially Implemented | `throwException(msg)` / `throwFatalException(msg)` chưa nhận `ErrorCode`; `throwMemoryLimitExceeded` chỉ kiểm tra `terminationReason == NotStarted`. |
| **AObject / ObjectManager** | Implemented | Đếm `peakManagedMemory`, `allocatedBytes`, `freedBytes`, `gcCount`, `gcTimeMs`. |
| **ReflectionEngine** | Implemented | Đã tái sử dụng cho `ApiSchemaExporter`; chưa có schema cache. |
| **ApiSchemaExporter** | Implemented | JSON/Markdown/Compact deterministic, chưa gắn capability/effect metadata và chưa lọc theo capability policy. |
| **LanguageIntelligence** | Implemented | `AnalysisSnapshot` có symbols, occurrences, scopeVars, indexes; chưa có dependency graph, capability manifest hay side effect analysis; chỉ lưu 1 `lastAnalysis` (chưa có `analysisId`). |
| **StructuredDiagnostics** | Partially Implemented | Vẫn còn `msg.find("Division by zero")` / `Stack Overflow` / `Index out of bounds` / `checking only` trong `StructuredDiagnostics.hpp` và `ErrorCodes.hpp`; chưa có registry tập trung. |
| **RuntimeIntelligence / Json** | Implemented | `TerminationReason`, `ExecutionReport`, `NativeCallLimitConfig`, `CancellationToken`; chưa có `CapabilityDenied`, `ExecutionTrace`, `DryRunReport`. |
| **ErrorCodes** | Partially Implemented | Có enum `ErrorCode` và các switch riêng lẻ; thiếu `AL_CAPABILITY_DENIED`, `AL_CAPABILITY_UNKNOWN`, `AL_DRY_RUN_MOCK_MISSING`, `AL_DRY_RUN_INVALID_MOCK`, `AL_DRY_RUN_UNSUPPORTED_OPERATION`. |
| **Go Cancellation (`CompileAndRunContext`)** | Partially Implemented (Có race) | Goroutine watcher trong `compiler.go` không được synchronize trước khi hàm trả về và truy cập `c.ptr` không có execution guard; context pre-cancelled không tạo report mới. |
| **C ABI** | Partially Implemented | Có 16 hàm Runtime Intelligence; chưa có execution-scoped cancel token handle và các API mới Part B. |
| **Python binding** | Implemented (Chưa rebuild/test trong đợt trước) | Đã nhả GIL khi `run()`, giữ GIL trong `callPyFunction` và destructor `pyObject`; cần rebuild từ source và kiểm thử đa luồng. |
| **WASM binding (`release/wasm/main.cpp`)** | Implemented (Chưa rebuild trong đợt trước) | Có đủ binding Runtime Intelligence; `emcc` sẵn có tại `D:\emsdk`. |
| **TypeScript wrapper (`D:\code\AutoLangNpm`)** | Inconsistent Across Bindings | Đã có Language Intelligence (`0.0.37`), nhưng **chưa** expose 5 tính năng Runtime Intelligence và các tính năng AI DX mới. |
| **Execution Trace** | Missing | Cần bổ sung trên choke point `AVM::invokeNativeFunction` + call enter/exit + exception/limit/cancel/GC, default disabled. |
| **Script Dependency Analysis** | Missing | Tận dụng `AnalysisSnapshot` + `CallNode`/`FunctionInfo`/`ClassInfo` để dựng call graph và phân tích dependency không thực thi script. |
| **Capability Manifest & Enforcement** | Missing | Cần unified metadata registry + runtime enforcement tại `AVM::invokeNativeFunction` + tích hợp schema export. |
| **Side Effect Analysis** | Missing | Tận dụng metadata registry + call graph của Dependency Analysis + metadata stdlib. |
| **Mock Native Functions** | Missing | Cần execution/compiler-scoped mocks với type validation qua `ANotifier`, không đụng `LibraryData::nativeFuncMap`. |
| **Dry Run** | Missing | Chạy trên VM hiện tại với strict mode mặc định, cấm thực thi callback có side effect/unknown khi thiếu mock. |

## 3. Kế hoạch tái sử dụng & tránh trùng lặp

- Một choke point duy nhất cho native dispatch: `AVM::invokeNativeFunction()`.
- Một registry metadata duy nhất cho native function/library: `NativeMetadataRegistry` (`src/shared/NativeMetadata.hpp`), resolve sang `Function::nativeMetaId` trước khi chạy.
- Một `AnalysisSnapshot` mở rộng với `id`, call graph, dependency analysis, capability manifest và side effect analysis — không compile lại source khi truy vấn.
- Không tạo VM thứ hai cho Dry Run hay Trace.
- Không tạo bộ chuyển đổi kiểu dữ liệu thứ hai cho Mock.
- Không thêm dependency bên ngoài.
