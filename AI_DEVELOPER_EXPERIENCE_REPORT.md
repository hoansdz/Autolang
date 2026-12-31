# Báo cáo Release Hardening & AI Developer Experience — AutoLangC

Ngày hoàn thành: 2026-12-30  
Repository chính: `D:\code\AutoLangC`  
TypeScript Wrapper: `D:\code\AutoLangNpm` (`autolang-compiler` v0.0.40)

## 1. Executive Summary

Đã hoàn thành đầy đủ cả **PART A (Release Hardening)** và **PART B (AI Developer Experience)**, cùng đồng bộ **PART C (Shared Architecture)**, **PART D (Binding Parity)**, **PART E (Testing & Benchmark)** và **PART F (Documentation & Reports)** trên toàn bộ 6 môi trường binding (`Core C++`, `C ABI`, `Go`, `Python`, `WebAssembly`, `TypeScript`).

Tất cả các bài kiểm thử đều đạt 100% trên artifact vừa biên dịch từ source:
- **C++ Core (`autolang.exe`)**: **225/225 passed** (34.936 ms) — tăng từ baseline 219/219.
- **CTest**: **10/10 suites passed (100%)** (37,25 s) — gồm suite mới `autolang_ai_integration` (6/6 passed).
- **Go (`go test -v -count=1 ./...`)**: **25/25 passed** (6,568 s) trên `autolang_cabi.dll` mới.
- **WebAssembly + TypeScript (`smoke_ai_dx.mjs`)**: **PASSED** (`WASM_TS_AI_DX_SMOKE_PASSED`).
- **TypeScript (`AutoLangNpm`, `vitest run`)**: **10/10 test files, 82/82 tests passed (100%)**.
- **Python (`release/pybind11/test/test_ai_dx.py`)**: **PASSED** trên `autolang.cp313-win_amd64.pyd` vừa build từ source (6.683.648 bytes).

## 2. Existing Feature Audit

Chi tiết đầy đủ tại [AI_DEVELOPER_EXPERIENCE_AUDIT.md](file:///D:/code/AutoLangC/AI_DEVELOPER_EXPERIENCE_AUDIT.md).

## 3. Release Hardening Results

- Xác minh baseline trước khi sửa: 219/219 C++ tests, 9/9 CTest suites, 23/23 Go tests.
- Sửa race condition trong `CompileAndRunContext()` (Go) bằng execution-scoped `AutolangCancelToken` + `sync.WaitGroup` + `enter()/leave()`.
- Loại bỏ logic đoán mã lỗi runtime bằng chuỗi (`msg.find(...)`) trong `StructuredDiagnostics::buildRuntimeDiagnostic()`, truyền `ErrorCode` trực tiếp từ nơi phát sinh lỗi.
- Chuẩn hóa thứ tự ưu tiên termination reason (`terminationReasonPriority`).
- Bổ sung cache theo instance cho `ApiSchemaExporter` với invalidation tự động khi đăng ký thư viện hoặc thay đổi metadata/chính sách quyền.
- Build và kiểm thử trực tiếp artifact mới cho cả Python (`.pyd`), Go (`autolang_cabi.dll`), WASM (`autolang.wasm` + `autolang.js`) và TypeScript (`dist/index.{js,mjs,d.ts,d.mts}`).

## 4. Bugs Found and Fixed

1. **Go Cancellation Race & Stale Report (`release/golang/autolang/compiler.go`)**: Goroutine theo dõi `ctx.Done()` trước đây không được chờ kết thúc trước khi hàm trả về và truy cập `c.ptr` không có execution guard; context bị hủy trước khi chạy không tạo report mới. Đã sửa bằng execution-scoped token handle (`al_cancel_token_*`), `sync.WaitGroup` và `enter()/leave()`.
2. **Late Cancellation Poisoning Next Run (`src/frontend/ACompiler.cpp`)**: `defaultCancelToken` trước đây chỉ reset khi `terminationReason == Cancelled`; nếu cancel đến sát lúc kết thúc/timeout/runtime error thì lần chạy kế tiếp sẽ bị hủy oan. Đã sửa để luôn reset `defaultCancelToken` khi kết thúc lần chạy dùng token nội bộ.
3. **Double Class Prefix (`Order.Order.get` / `Email.Email.send`)**: `Function::getName()` đã bao gồm tiền tố tên lớp đối với method, khiến `LanguageIntelligence.hpp`, `ACompiler.cpp` và `ApiSchemaExporter.hpp` ghép trùng tên lớp. Đã sửa cả ba nơi và xác minh qua test C++, Go và WASM/TS.
4. **Runtime Error Message Guessing (`StructuredDiagnostics.hpp`, `ErrorCodes.hpp`)**: Loại bỏ việc suy đoán `Division by zero`, `Stack Overflow`, `Index out of bounds`, `checking only` từ nội dung message; truyền `ErrorCode` trực tiếp tại `ArithmeticOperator.cpp`, `AssignOperator.cpp`, `bytes.cpp`, `json.cpp`, `array.cpp`, `StringFunctions.hpp`, `AVM_run.cpp` và `ACompiler.cpp`.
5. **Test Suite Registration (`tests/main.cpp`)**: Bổ sung `ai_integration` vào `isValidSuiteName()`.

## 5. Cancellation Lifecycle

- Execution-scoped `CancellationToken` trong C ABI (`al_cancel_token_create/destroy/cancel/reset/is_cancelled`, `al_compiler_run_with_token`, `al_compiler_compile_and_run_with_token`).
- Thứ tự ưu tiên xác định: `Cancelled` > `ExecutionTimeout` > `OpcodeLimitExceeded` > `MemoryLimitExceeded` > `CapabilityDenied` > `NativeCallLimitExceeded` > `DryRunViolation` > `RuntimeError` > `InternalError` > `CompileError` > `Completed` > `NotStarted`.
- Explicit token bị hủy trước khi chạy dừng ngay trước bước biên dịch và ghi `ExecutionReport` mới (`AL_CANCELLED`, `executedOpcodes: 0`).
- Python nhả GIL trong `run()` và lấy lại GIL trong `callPyFunction()`; kiểm thử đa luồng đã xác minh.
- Ghi rõ giới hạn single-threaded cho WASM/JS event loop.

## 6. Structured Error Propagation

- `ErrorCodes.hpp` hợp nhất về một bảng đăng ký duy nhất `getErrorCodeInfo(ErrorCode)`.
- Bổ sung 5 mã lỗi mới: `AL_CAPABILITY_DENIED`, `AL_CAPABILITY_UNKNOWN`, `AL_DRY_RUN_MOCK_MISSING`, `AL_DRY_RUN_INVALID_MOCK`, `AL_DRY_RUN_UNSUPPORTED_OPERATION`.
- `ANotifier::throwException(ErrorCode, msg)` và `throwFatalException(ErrorCode, msg)` giữ nguyên tương thích với các overload chuỗi cũ.
- Lỗi từ callback legacy chỉ truyền chuỗi được phân loại an toàn là `AL_NATIVE_ERROR` (đã có test chống đoán nhầm khi chuỗi chứa `"Division by zero"`).

## 7. Unified Native Metadata

- `src/shared/NativeMetadata.hpp` định nghĩa `SideEffect`, `NativeFunctionMetadata`, `CapabilityPolicy`, `NativeMetadataRegistry`.
- Resolve trước thành chỉ số `Function::nativeMetaId` (không lookup chuỗi trong hot path) và lan truyền qua alias dùng chung `ANativeFunctionData*`.
- Khởi tạo metadata mặc định cho thư viện chuẩn (`std/math`, `std/json`, `std/regex`, `std/bytes`, `stdlib`, `std/file`, `std/http`, `std/date`, `std/time`).

## 8. Execution Trace

- `src/shared/ExecutionTrace.hpp` với mặc định `enabled = false` (không cấp phát bộ nhớ khi tắt).
- Bounded buffer (`maxEvents`, `maxBytes`, `truncated`, `droppedEventCount`).
- Snapshot giá trị an toàn (`AVM::snapshotValueForTrace`): không giữ `AObject*`, không đổi `refCount`, không gọi hàm người dùng, phát hiện `<circular>`, cắt ngắn chuỗi/collection, che `<redacted>` cho tham số/giá trị nhạy cảm.

## 9. Dependency Analysis

- `src/frontend/reflection/ScriptAnalysis.hpp` tích hợp trực tiếp vào `AnalysisSnapshot` (có `id` riêng, giới hạn lưu giữ `kMaxRetainedAnalyses = 16`, giải phóng bằng `disposeAnalysis(id)`).
- Xây dựng call graph trong `LanguageIntelligenceEngine::analyzeSource()`, duyệt BFS với tập đã thăm (xử lý an toàn đệ quy và đệ quy tương hỗ), phân biệt `importedLibraries`, `libraries`, `unusedImports`, `directDependencies`, `transitiveDependencies`, `unreachableFunctions`, `unresolvedDependencies`, `dynamicCalls`, `complete`.

## 10. Capability Manifest

- `getRequiredCapabilities(analysisId)` tái sử dụng trực tiếp kết quả `computeDependencies`.
- Thực thi chính sách `CapabilityPolicy` tại choke point `AVM::invokeNativeFunction()` trước khi trừ quota, chạy callback hoặc dùng mock.
- Strict mode fail closed (`AL_CAPABILITY_UNKNOWN`) với hàm native chưa có metadata.
- `ApiSchemaExporter` tự động ẩn API vượt quyền và vô hiệu hóa cache khi chính sách thay đổi.

## 11. Side Effect Analysis

- `getSideEffects(analysisId)` lan truyền fixed-point qua call graph (xử lý đệ quy/đệ quy tương hỗ không lặp vô hạn).
- Hàm native thiếu metadata hoặc lời gọi động/chưa giải quyết được đánh dấu `unknown` (`complete = false`).

## 12. Mock Native Functions

- `src/shared/NativeMock.hpp` và `src/shared/NativeMockJson.hpp` hỗ trợ `JsonValue`, `Sequence`, `Null`, `Void`, `Error`, `Callback`.
- Kiểm tra kiểu nghiêm ngặt theo kiểu trả về thực tế bằng `ANotifier`; không thay đổi `LibraryData::nativeFuncMap`; không giữ `AObject*` giữa các execution.

## 13. Dry Run

- Thực thi trực tiếp trên `AVM` hiện có (không tạo interpreter thứ hai) với `DryRunGuard` khôi phục toàn bộ trạng thái khi hoàn tất hoặc lỗi.
- Chế độ strict mặc định chặn mọi callback thật có tác động ngoài/unknown khi thiếu mock (`AL_DRY_RUN_MOCK_MISSING`, `AL_DRY_RUN_INVALID_MOCK`, `AL_DRY_RUN_UNSUPPORTED_OPERATION`).

## 14. Architecture Decisions

- Một choke point duy nhất cho native dispatch: `AVM::invokeNativeFunction()`.
- Một registry metadata thống nhất: `NativeMetadataRegistry`.
- Một snapshot phân tích mở rộng: `AnalysisSnapshot`.
- Tách phần tuần tự hóa JSON khỏi core hot path (`RuntimeIntelligenceJson.hpp`, `NativeMockJson.hpp`).

## 15. Public API Changes

- Đồng bộ các nhóm API mới trên C++, C ABI, Go, Python, WASM và TypeScript:
  - Execution Trace, Native Metadata, Capability Policy, Dependency Analysis, Capability Manifest, Side Effect Analysis, Native Mocks, Dry Run, Execution-scoped Cancellation Token.
  - Không thay đổi hay xóa bất kỳ API/ABI hiện có nào.

## 16. Backward Compatibility

- 100% test cũ (219/219 C++, 9/9 CTest, 23/23 Go, 82/82 TS) tiếp tục vượt qua.
- `traceConfig.enabled`, `capabilityPolicy.enabled`, `dryRunMode` đều mặc định `false`.
- `Diagnostic::code` legacy được bảo toàn song song với `Diagnostic::errorCode` (`AL_*`).

## 17. Binding Parity Matrix

Đã cập nhật chi tiết tại [BINDING_PARITY_REPORT.md](file:///D:/code/AutoLangC/BINDING_PARITY_REPORT.md). Cả 6 binding đều đạt trạng thái **Runtime Verified** (riêng cancellation trên WASM/TS ghi rõ `Partially Supported` do đặc thù single-threaded event loop).

## 18. Files Added

- `AI_DEVELOPER_EXPERIENCE_AUDIT.md`
- `AI_DEVELOPER_EXPERIENCE_REPORT.md`
- `src/shared/ExecutionTrace.hpp`
- `src/shared/NativeMetadata.hpp`
- `src/shared/NativeMock.hpp`
- `src/shared/NativeMockJson.hpp`
- `src/frontend/reflection/ScriptAnalysis.hpp`
- `tests/ai/ai_integration_tests.cpp`
- `release/golang/autolang/ai_dx_test.go`
- `release/pybind11/test/test_ai_dx.py`
- `examples/ai_agent_workflow.cpp`
- `docs/runtime/execution-trace.md`
- `docs/ai/dependency-analysis.md`
- `docs/ai/capability-manifest.md`
- `docs/ai/side-effect-analysis.md`
- `docs/ai/native-mocks.md`
- `docs/ai/dry-run.md`
- `docs/ai/agent-workflow.md`

## 19. Files Modified

- Core: `src/shared/ErrorCodes.hpp`, `src/shared/RuntimeIntelligence.hpp`, `src/shared/RuntimeIntelligenceJson.hpp`, `src/shared/Function.hpp`, `src/backend/vm/ANotifier.hpp`, `src/backend/vm/AVM.hpp`, `src/backend/vm/AVM.cpp`, `src/backend/vm/AVM_run.cpp`, `src/frontend/ACompiler.hpp`, `src/frontend/ACompiler.cpp`, `src/frontend/reflection/StructuredDiagnostics.hpp`, `src/frontend/reflection/ApiSchemaExporter.hpp`, `src/frontend/reflection/LanguageIntelligence.hpp`, `src/frontend/reflection/LanguageIntelligenceJson.hpp`
- Runtime error propagation: `src/shared/operators/ArithmeticOperator.cpp`, `src/shared/operators/AssignOperator.cpp`, `src/frontend/libs/bytes.cpp`, `src/frontend/libs/json.cpp`, `src/backend/libs/array.cpp`, `src/shared/default_functions/StringFunctions.hpp`
- Bindings: `release/golang/cabi/autolang_cabi.h`, `release/golang/cabi/autolang_cabi.cpp`, `release/golang/autolang/cabi_windows_amd64.c`, `release/golang/autolang/compiler.go`, `release/golang/autolang/libs/windows_amd64/autolang_cabi.dll`, `release/pybind11/main.cpp`, `release/wasm/main.cpp`, `D:\code\AutoLangNpm\src\types.ts`, `D:\code\AutoLangNpm\src\index.ts`
- Tests/Build/Docs: `CMakeLists.txt`, `tests/main.cpp`, `tests/test_support.hpp`, `docs/runtime/cancellation.md`, `README.md`, `llms.txt`, `BINDING_PARITY_REPORT.md`, `PERFORMANCE_REPORT.md`

## 20. Duplicate Code Avoided

- Không tạo VM thứ hai cho Dry Run hay Execution Trace.
- Không tạo registry metadata thứ hai cho Capability/Side Effect/Schema/Trace.
- Không tạo bộ chuyển đổi kiểu dữ liệu thứ hai cho Mock (dùng trực tiếp `ANotifier` và `NativeBindingCommon`).
- Hợp nhất các switch mapping `ErrorCode` vào một bảng `getErrorCodeInfo()`.

## 21. Test Results

- `.\build\autolang.exe`: **225/225 passed** (34.936 ms).
- `.\build\autolang.exe --suite ai_integration`: **6/6 passed** (858 ms).
- `ctest --test-dir build -C Release --output-on-failure`: **10/10 suites passed (100%)** (37,25 s).
- `go test -v -count=1 -timeout 60s ./...`: **25/25 passed (100%)** (6,568 s).
- `node smoke_ai_dx.mjs` (WASM + TypeScript): **PASSED** (`WASM_TS_AI_DX_SMOKE_PASSED`).
- `npm test` (`D:\code\AutoLangNpm`, `vitest run`): **10/10 test files, 82/82 tests passed (100%)** (59,49 s).
- `python release/pybind11/test/test_ai_dx.py`: **PASSED** trên `autolang.cp313-win_amd64.pyd` mới (6.683.648 bytes).

## 22. Benchmark Results

Chi tiết đầy đủ tại [PERFORMANCE_REPORT.md](file:///D:/code/AutoLangC/PERFORMANCE_REPORT.md). Các điểm chính (Release, MinGW GCC, đo sơ bộ):
- `NativeCall_10k_default`: `9,491 ms` vs `NativeCall_10k_capability_on`: `9,143 ms` (chi phí kiểm tra quyền qua `nativeMetaId` ~0).
- `ApiSchemaExport_JSON_cache_hit`: `0,001 ms`.
- `GetDependencies_cached_snap`: `0,078 ms`; `GetCapabilities_cached_snap`: `0,025 ms`; `GetSideEffects_cached_snap`: `0,055 ms`.

## 23. Known Limitations

- Trên JS/WASM đơn luồng, `requestCancel()` chỉ có hiệu lực tại safe point bất đồng bộ (Asyncify/Promise) hoặc từ Web Worker chia sẻ bộ nhớ.
- Mock `Enum` và `host_object` trả `AL_DRY_RUN_UNSUPPORTED_OPERATION`.
- `ApiSchemaExporter` chỉ xuất các thư viện đã được load/phân tích vào `ReflectionEngine`.
- Chạy `test_ai_dx.py` với bản MinGW `.pyd` trên Windows cần `os.add_dll_directory(r"D:\mingw64\bin")` nếu DLL runtime MinGW không nằm trong `PATH` mặc định.

## 24. Remaining Technical Debt

- Một số cảnh báo cũ của trình biên dịch (`-Wtrigraphs` trong `CallNode.cpp`/`NullCoalescingNode.cpp`, `-Wc++20-extensions` trong `map.cpp`).
- Các helper nội bộ lớn như `CallNode.cpp` chưa tách module.
- Đo lại benchmark trong trạng thái máy rảnh hoàn toàn để thu số liệu tuyệt đối có phương sai thấp hơn.

## 25. Recommended Next Steps

- Bắt đầu đợt phát triển ngôn ngữ tiếp theo theo kế hoạch: kiểm kê và hoàn thiện Named Arguments, Type Alias, Enum, Formatter, Linter và LSP Server.
- Xem xét đóng gói tĩnh `libstdc++`/`libgcc` cho wheel Python trên Windows để bỏ yêu cầu `add_dll_directory`.
- Không tự động commit, push hay tạo release; để người dùng rà soát `git diff` trước khi xuất bản.
