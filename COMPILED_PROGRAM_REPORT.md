# COMPILED_PROGRAM_REPORT — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. Existing Implementation Audit & Reused Features

Xem chi tiết tại [COMPILED_PROGRAM_AUDIT.md](file:///D:/code/AutoLangC/COMPILED_PROGRAM_AUDIT.md) và [COMPILED_PROGRAM_DESIGN.md](file:///D:/code/AutoLangC/COMPILED_PROGRAM_DESIGN.md).

Các thành phần sẵn có đã được tái sử dụng (không tạo bản sao trùng lặp):
- `StandardLibraryCatalog`, `CompilerBaseline`, `BaselineUndoLog` (giữ nguyên tối ưu phân tích thư viện chuẩn 1 lần).
- `HostCall` (`src/frontend/HostCall.hpp/.cpp`) và `AVM::callFunction()` cho việc gọi hàm đã biên dịch.
- Lexer và `loadClassDeclaration` của compiler để phân tích biểu thức kiểu đầu vào (`inputs`).
- `ExecutionReport`, `ExecutionTrace`, `CapabilityPolicy`, `NativeCallLimitConfig`, `NativeMockEntry`, `StructuredDiagnostics` (`AL_*`).
- `RuntimeIntelligenceJson`, `NativeMockJson`, `ProgramJson`.

## 2. Architecture Before vs After

- **Trước**: Mỗi lần chạy kịch bản đều phải `compileAndRun()` (lex → parse → semantic → codegen → run), không có handle `ProgramHandle` tách rời, không có typed runtime input khai báo ở compile time, output phải đọc từ buffer `print()` hoặc giữ sống toàn bộ VM qua `keepAliveAfterRun`, và `bindNativeMetadataAndMocks` / `bindAndValidateNativeLimits` duyệt tuyến tính ~3.020 hàm mỗi lần chạy.
- **Sau**:
  - `ACompiler::compileProgram()` tạo `std::shared_ptr<ProgramHandle>` lưu delta snapshot nhỏ gọn (**~1,2 KB** dữ liệu snapshot ước tính / chương trình, so với ~7,3 MB của một `ACompiler`) trên nền `CompilerBaseline`.
  - Hỗ trợ nhiều chương trình đồng tồn tại trên cùng một `ACompiler` (`A -> B -> A -> B`), tự động hoàn tác/khôi phục snapshot khi chuyển chương trình và bỏ qua restore trên hot path cùng chương trình (`activeProgramId`).
  - `ProgramExecutionResult` trả về `RuntimeValue` thuộc sở hữu host (sống độc lập sau khi reset VM, chạy lại, hủy program hoặc hủy compiler).
  - `ProgramFunctionHandle` giữ `FunctionId` và metadata chữ ký đã phân giải sẵn, không tìm theo tên ở mỗi lần gọi.
  - `NativeBindingIndex` lập chỉ mục hàm host-native, alias group và bảng metadata theo phiên bản, giảm chi phí ràng buộc metadata ấm từ `0,4546 ms` xuống **`0,0000439 ms`**.

## 3. Program Ownership, Lifetime & Invalidation

- `ACompiler` sở hữu `std::shared_ptr<CompilerAliveState>` (`alive`, `compilerGeneration`, `libraryGeneration`, `compiler`).
- `ProgramHandle` giữ `std::shared_ptr<CompilerAliveState>` (không giữ raw `ACompiler*` trôi nổi).
- `ProgramFunctionHandle` giữ `std::weak_ptr<ProgramHandle>` (an toàn khi program bị hủy trước function handle).
- `RuntimeValue` là giá trị độc lập thuộc host, không rò rỉ `AObject*`.
- Mã lỗi hợp lệ hóa:
  - `AL_PROGRAM_DISPOSED` khi chương trình đã gọi `dispose()`.
  - `AL_COMPILER_DISPOSED` khi `ACompiler` đã bị hủy trước program/function handle.
  - `AL_PROGRAM_BINDING_MISMATCH` khi đăng ký/thay đổi thư viện hoặc hàm native (`libraryGeneration++`).
  - `AL_PROGRAM_INVALIDATED` khi cấu hình nền thay đổi (`compilerGeneration++`, ví dụ `kotlinCompat`).
  - `AL_INPUT_MISSING`, `AL_INPUT_TYPE_MISMATCH`, `AL_INPUT_VALIDATION_ERROR` cho kiểm tra đầu vào nghiêm ngặt trước opcode đầu tiên.
- Chính sách động (không vô hiệu hóa program, luôn kiểm tra lại lúc chạy): `CapabilityPolicy`, `NativeCallLimitConfig`, `TraceConfig`, `NativeMockEntry`, giới hạn opcode/memory/timeout.

## 4. Typed Input & Typed Output

- Khai báo `inputs` tại `compileProgram`, được nạp qua `injectPendingInputs()` thành biến `isGlobal=true, isVal=true` trong `mainScope0` (chỉ chạy khi `!buildingBaseline`).
- Phân biệt rõ: thiếu input (`AL_INPUT_MISSING`), `null` tường minh (chỉ hợp lệ với kiểu nullable; nullable **không** tự động đồng nghĩa optional), sai kiểu (`AL_INPUT_TYPE_MISMATCH`), input dư (`AL_INPUT_VALIDATION_ERROR`).
- Hỗ trợ `Void`, `Null`, `Int` (`int64_t` / JS `BigInt` ngoài safe integer range), `Float`, `Bool`, `Char`, `String`, `Bytes`, `Enum`, `Array`, `Set`, `Map`, `Object`, `Json` với giới hạn độ sâu, kích thước và phát hiện chu trình.
- Đã sửa lỗi `AArray(ClassId key, uint32_t initialCapacity)` đặt `size = initialCapacity` gây nhân đôi số phần tử trong `RuntimeValue.hpp` và `NativeMockJson.hpp`.

## 5. Native Benchmark Comparison (Release, no background builds)

Dữ liệu gốc: [program-before.json](file:///D:/code/AutoLangC/benchmarks/results/program-before.json) và [program-after.json](file:///D:/code/AutoLangC/benchmarks/results/program-after.json).

| Metric | Before (median) | After (median) | Improvement | Target |
| --- | ---: | ---: | ---: | --- |
| `compileTiny` | 0,00890 ms | 0,00784 ms | 1,14x (không regression) | Không regression |
| `programDryRun` | 0,50750 ms | 0,00570 ms | **89,0x** | < 0,15 ms |
| `bindNativeMetadataWarm` | 0,45460 ms | 0,0000439 ms | **~10.355x** | < 0,05 ms |
| `programRunTiny` | Chưa đo | 0,00276 ms | Mới | < 0,01 ms |
| `programRunPrimInputs` | Chưa đo | 0,00334 ms | Mới | < 0,01 ms |
| `programCallFormula` | Chưa đo | 0,00165 ms | Mới | < 0,005 ms |
| `functionHandleCallFormula` | Chưa đo | 0,00155 ms | Mới | < 0,005 ms |
| `programCallCollection` | Chưa đo | 0,00166 ms | Mới | < 0,01 ms |

### Compilation Reuse Proof Counters

Sau vòng benchmark 10.000+ lượt chạy trên cùng program:
- `lexCountAfterBench`: `1`
- `parseCountAfterBench`: `1`
- `codegenCountAfterBench`: `1`
- `nativeBindingRebuilds`: `1`
- `nativeBindingFastHits`: `30010`

### Matrix Total Time (ms) — Native C++

| Operation | 1 Run | 10 Runs | 100 Runs | 1.000 Runs | 10.000 Runs |
| --- | ---: | ---: | ---: | ---: | ---: |
| `compileAndRun` | 0,0745 | 0,1433 | 1,3073 | 13,0965 | 132,8228 |
| `compileProgram + run` | 0,0209 | 0,0198 | 0,1522 | 1,4592 | **14,6586** (9,1x) |
| `program.call` | 0,0060 | 0,0177 | 0,1616 | 1,6428 | **16,1122** (8,2x) |
| `Function Handle` | 0,0032 | 0,0164 | 0,1548 | 1,5430 | **15,3128** (8,7x) |

### Memory per Program (100 coexisting programs)

- `avgSnapshotEstimatedBytes`: **1.232,9 B** (~1,2 KB)
- `avgPrivateDeltaBytes`: **33.218,6 B** (~32,4 KB, so với ~7.309,6 KB cho mỗi `ACompiler`)

## 6. WASM Benchmark Summary (`D:\code\AutoLangNpm`)

Artifact: `dist/autolang.wasm` (`7.658.544 bytes`, `sha256=85a5b23bdb68...`).

| Metric | Before (median) | After (median) | Target |
| --- | ---: | ---: | --- |
| `compiledSimpleRun` | Chưa đo | 0,1833 ms | < 0,2 ms |
| `compiledFunctionCall` | Chưa đo | 0,2271 ms | < 0,2 ms |
| `resolvedFunctionHandleCall` | Chưa đo | 0,1973 ms | < 0,2 ms |
| `strictDryRunProgram` | 3,559 ms | **0,5745 ms** (6,2x) | < 2 ms |
| `analyzeAndInspect` | 4,852 ms | **2,9806 ms** | Không regression |
| `format` | 0,044 ms | 0,045 ms | Không regression |
| `schemaExportWarm` | 0,050 ms | **0,0268 ms** | < 0,2 ms |

Lưu ý kỹ thuật: trên WASM, `compileAndRunTiny` (chỉ trả `bool`) đạt `0,1456 ms`, trong khi `progTiny.run()` (`0,1833 ms`) đóng gói và parse JSON `ProgramExecutionResult` đầy đủ (report, diagnostics, trace, output) qua ranh giới JS/WASM. Ở quy mô 100 lượt chạy, `compileProgramAndRun` (`8,92 ms`) nhanh gần gấp đôi `compileAndRun` (`16,265 ms`).

## 7. Bugs Found and Fixed

1. **`AArray(ClassId key, uint32_t initialCapacity)` đặt `size = initialCapacity`**: gây nhân đôi phần tử `[0,0,0,1,2,3]` trong `RuntimeValue.hpp` và `NativeMockJson.hpp`. Đã sửa bằng cách tạo capacity 0 rồi gọi `reallocate(n)` + `addManagedMemory(n * 8)`.
2. **Đụng độ tên hàm `entryPoint` với hàm stdlib (`fun check()`)**: khi script định nghĩa `fun check(): String`, `exportedByName["check"]` chứa hàm stdlib `check(cond, msg)` trước hàm người dùng. Đã sửa trong `ProgramHandle.cpp` để sắp xếp ưu tiên hàm người dùng (`fid >= baseFunctions`) trước hàm baseline và ưu tiên overload 0 tham số cho `entryPoint`.
3. **Clamping `maxDeclaration` trong `captureProgramSnapshot()`**: bảo đảm `maxDeclaration >= max(functionInfo->declaration, maxInputSlotId + 1)` tránh lỗi truy cập slot vượt biên khi script không khai báo thêm biến cục bộ.
4. **Guard `buildingBaseline` cho `injectPendingInputs()`**: ngăn nạp input người dùng trong quá trình dựng `CompilerBaseline`.
5. **Tiền tố `":"` và loại bỏ `END_OF_FILE`/`END_IMPORT`** khi phân tích kiểu đầu vào bằng `loadClassDeclaration`.
6. **Cập nhật `DryRunCallRecord` → `DryRunCall`** trong Go binding (`program.go`).
7. **Sửa kiểm tra `nullable != optional`** trong `tests/compiled-program.test.ts` và định dạng float `IN:21.000000` / kiểu `AProgramFunction<number> | null` trong `scripts/test-consumers.mjs`.

## 8. Cross-Binding Verification Status

- **C++ Core (`build-program-release`, Clang 21.1.0, Release)**: 6/6 target build thành công; CTest **12/12 suites PASSED** (`7,20 s`); `compiled_program_examples.exe` đạt (`Transformed count: 3`).
- **C ABI & Go (`build-go-windows-amd64`, MinGW static)**: `autolang_cabi.dll` build thành công; `go test -count=1 ./...` **28/28 tests PASSED** (`4,043 s`).
- **WASM & TypeScript (`D:\code\AutoLangNpm`)**: `tsc --noEmit` PASS; Vitest **12/12 tệp, 97/97 tests PASSED**; tarball `.tgz` (**1,93 MB** nén / **7,9 MB** giải nén, 9 tệp); `consumer-node-esm`, `consumer-node-cjs`, `consumer-typescript` (`strict: true`, `skipLibCheck: false`) **PASSED**; `vite-dev` + `vite-preview` Chromium headless + Web Worker + `terminate()` **PASSED**.
- **Python (`release/pybind11/release`)**: `autolang.cp313-win_amd64.pyd` (`8.400.896 bytes`, 0 phụ thuộc MinGW DLL); `test_compiled_program.py` **5/5 PASSED (`0,124 s`)** và `test_ai_dx.py` **PASSED** khi loại bỏ `mingw` khỏi `PATH`.

## 9. Remaining Limitations & Next Steps

1. Chưa triển khai trong phạm vi đợt này: persistent disk bytecode cache, automatic global program cache, Compiler Pool, distributed execution, JIT, computed goto, async/await.
2. Trên WASM, các lệnh `run()`/`call()` truyền JSON có kiểu (hỗ trợ `BigInt`, `Set`, `Map`, `Uint8Array`, `Void` vs `Null`); có thể bổ sung fast-path bỏ qua trace/report serialization khi không cần ở đợt tối ưu tiếp theo.
3. `compileAndRun` trên WASM vẫn chịu chi phí phân tích nhỏ nhờ `CompilerBaseline`; với workflow gọi lại nhiều lần, `ProgramHandle` và `ProgramFunctionHandle` nên là API khuyến nghị.
4. Chưa thực hiện `git commit`, `git push`, bump version hay publish npm/PyPI.
