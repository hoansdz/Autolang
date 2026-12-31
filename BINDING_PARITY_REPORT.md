# BINDING_PARITY_REPORT

Bảng đối chiếu trạng thái thực tế của các API sau đợt Language Intelligence & Release Hardening (`0.0.37` / `v0.0.4`).

| Feature | Core C++ | C ABI | Go | WASM | TypeScript | Tested |
|---|---|---|---|---|---|---|
| Compile / Run / CompileAndRun | Có | Có | Có | Có | Có | Core (0.0.36 verified) |
| CheckScript & Diagnostics | Có | Có | Có | Có | Có | Core (0.0.36 verified) |
| GetOutput / ClearOutput | Có | Có | Có | Có | Có | Core |
| TakeOutput (isolated per run) | N/A (buffer ở wrapper) | Dùng Get+Clear | Có (`TakeOutput`) | Dùng get+clear | Có (`takeOutput`) | Source updated |
| ScriptSymbols + SourceSpan + SymbolID | Có | Có | Có | Có | Có | Build pending |
| TypeOf (innermost usage position) | Có | Có | Có | Có | Có | Build pending |
| Analyze (AnalysisSnapshot reuse) | Có | `al_compiler_analyze_json` | `Analyze` | `analyzeJson` | `analyze` | Build pending |
| AnalyzeProject (multi-file in memory) | Có | `al_compiler_analyze_project_json` | `AnalyzeProject` | `analyzeProjectJson` | `analyzeProject` | Build pending |
| DisposeAnalysis | Có | `al_compiler_dispose_analysis` | `DisposeAnalysis` | `disposeAnalysis` | `disposeAnalysis` | Build pending |
| GetTypeAtPosition | Có | `al_compiler_get_type_at_position_json` | `GetTypeAtPosition` | `getTypeAtPositionJson` | `getTypeAtPosition` | Build pending |
| GetDefinitionAtPosition | Có | `al_compiler_get_definition_at_position_json` | `GetDefinitionAtPosition` | `getDefinitionAtPositionJson` | `getDefinitionAtPosition` | Build pending |
| FindReferences | Có | `al_compiler_find_references_json` | `FindReferences` | `findReferencesJson` | `findReferences` | Build pending |
| PrepareRename / GetRenameEdits | Có | `al_compiler_prepare_rename_json` / `al_compiler_get_rename_edits_json` | `PrepareRename` / `GetRenameEdits` | `prepareRenameJson` / `getRenameEditsJson` | `prepareRename` / `getRenameEdits` | Build pending |
| GetCompletions | Có | `al_compiler_get_completions_json` | `GetCompletions` | `getCompletionsJson` | `getCompletions` | Build pending |
| GetSignatureHelp | Có | `al_compiler_get_signature_help_json` | `GetSignatureHelp` | `getSignatureHelpJson` | `getSignatureHelp` | Build pending |
| Unicode Lexer Diagnostics | Có | Kế thừa Core | Kế thừa Core | Kế thừa Core | Kế thừa Core | Build pending |
| TS `Symbol.dispose` compatibility | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |
| TS `AutolangNativeFunc` semantics | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |
| `ADiagnostic.severity` union type | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |

Lưu ý: Không có artifact nào được publish hay gắn tag trong đợt này. Cần rebuild WASM (`build_wasm.ps1`) và Go shared libraries trước khi phát hành `0.0.37` / `v0.0.4`.

## Runtime Intelligence & AI Developer Experience Parity

| Feature | Core C++ | C ABI | Python | WASM | TypeScript | Go | Tested |
|---|---|---|---|---|---|---|---|
| Execution Report (`getExecutionReport` / JSON) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Detailed Execution Metrics toggle (`collectDetailedMetrics`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Native Call Limits (`maxNativeCalls` & `nativeFunctionLimits`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| API Schema Export (`JSON`, `Markdown`, `Compact` + Cache) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Structured Diagnostics (`AL_*` error codes, direct propagation) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Cancellation Token (execution-scoped + Go `CompileAndRunContext`) | Runtime Verified | Runtime Verified | Runtime Verified (GIL-safe release) | Partially Supported (single-threaded safe points only) | Partially Supported (single-threaded safe points only) | Runtime Verified (race-free join) | Core + C ABI + Python + Go |
| Execution Trace (`setTraceConfig` / `getExecutionTrace` / redaction) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Dependency Analysis (`getDependencies` / call graph) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Capability Manifest & Enforcement (`AL_CAPABILITY_*`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Side Effect Analysis (`getSideEffects` / fixed-point) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Native Mocks (constant, sequence, null, void, error, callback, enum) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Dry Run (strict default, zero real external callbacks) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Code Formatter (`format` / `formatRange`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Static Linter (`AL_LINT_*`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Code Actions & Quick Fix | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Enum <-> string/str conversion | Runtime Verified | N/A (host handle) | Runtime Verified | Runtime Verified | Runtime Verified | N/A | C++ / PY / WASM / TS |
| Int64 <-> JS `BigInt` safe precision | N/A | N/A | N/A | Runtime Verified | Runtime Verified | N/A | WASM / TS (`9007199254740993n`) |
| Standalone LSP Server (`autolang_lsp`, stdio JSON-RPC) | Runtime Verified | N/A | N/A | N/A | N/A | N/A | `tests/scripts/test_lsp.mjs` |
| CLI `format` / `lint` / `repl` | Runtime Verified | N/A | N/A | N/A | N/A | N/A | `autolang_cli.exe` |

Ghi chú trạng thái môi trường cập nhật (2026-12-30):
- CTest: **11/11 suites passed (100%)** (128,94 s).
- Go `go test -count=1 ./...`: **PASS** (10,144 s) trên `autolang_cabi.dll` mới (11.098.401 bytes, liên kết tĩnh hoàn toàn).
- Python `release/pybind11/release/autolang.cp313-win_amd64.pyd` (7.877.120 bytes): đã liên kết tĩnh `libgcc_s_seh-1.dll` và `libstdc++-6.dll`; còn lại `libwinpthread-1.dll` từ MinGW pthreads. Kiểm thử `test_ai_dx.py` đạt `PY_EXIT=0` khi cung cấp `AUTOLANG_EXTRA_DLL_DIR=D:\mingw64\bin`.
- WASM `dist/autolang.wasm` (7.019.426 bytes) và `AutoLangNpm`: **11/11 test files, 88/88 Vitest tests passed**; kiểm thử tarball `.tgz` độc lập (`consumer-node-esm`, `consumer-node-cjs`, `consumer-typescript`) đạt toàn bộ; dung lượng gói giảm xuống **7,3 MB unpacked / 1,75 MB compressed** (9 tệp).


## Cập nhật xác minh phát hành (2026-12-30)

- CTest: **11/11 suites passed** (`81,50 s`).
- Go `go test -count=1 ./...`: **PASS** (`17,862 s`) trên `autolang_cabi.dll` mới (`11.208.425 bytes`, 0 phụ thuộc MinGW DLL).
- Python `release/pybind11/release/autolang.cp313-win_amd64.pyd` (`7.923.200 bytes`): đã liên kết tĩnh hoàn toàn (`-static -static-libgcc -static-libstdc++`), loại bỏ `libwinpthread-1.dll`, `libstdc++-6.dll` và `libgcc_s_seh-1.dll`; đã kiểm thử `test_ai_dx.py` và `import autolang` trong Python venv độc lập không có MinGW trong `PATH` (`EX1=0 EX2=0`).
- WASM (`7.059.479 bytes`) & `AutoLangNpm`: **11/11 tệp, 89/89 Vitest passed (21,41 s)**, consumer Node ESM/CJS/TS passed, **Vite dev/preview trên Chromium headless và Web Worker passed**.

## Cập nhật sau tối ưu StandardLibraryCatalog & CompilerBaseline (2026-12-31)

- CTest: **11/11 suites passed** (`7,73 s`, giảm từ `81,50 s`).
- LSP (`tests/scripts/test_lsp.mjs`): **PASS** (`LSP_JSON_RPC_INTEGRATION_PASSED`), đã bổ sung giữ `AnalysisSnapshot` theo URI.
- Go `go test -count=1 ./...`: **PASS** (`5,382 s`) trên `autolang_cabi.dll` mới (`11.423.071 bytes`, 0 phụ thuộc MinGW DLL).
- Python `release/pybind11/release/autolang.cp313-win_amd64.pyd` (`8.057.344 bytes`, 0 phụ thuộc MinGW DLL): **PASS** (`test_ai_dx.py`, `test_p7.py`, `test_features.py` chạy cô lập qua `PYTHONPATH`).
- WASM (`7.176.845 bytes`, `sha256=85ca88a5dcda...`, bao gồm bản sửa idempotence `Formatter.hpp` trên chuỗi chưa đóng) & `AutoLangNpm`: **11/11 tệp, 89/89 Vitest passed (`11,61 s`)**, consumer Node ESM/CJS/TypeScript (`strict`, `skipLibCheck: false`) **PASS**, Vite dev/preview Chromium + Web Worker **PASS**.

## Cập nhật Compiled Program Reuse, Typed I/O & Native Binding Index (2026-12-31)

| Feature | Core C++ | C ABI | Go | Python | WASM | TypeScript | Tested |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `compileProgram` (Compile Once, Run Many) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Typed Runtime Input (`inputs`, strict validation) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Typed Runtime Output (`RuntimeValue`, `Void`/`Null`, `BigInt`, collections) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| `program.call` / `program.callNamed` | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| `program.getFunction` (`ProgramFunctionHandle`) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| `program.dryRun` (scoped mocks, no recompile) | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | C++ / Go / WASM / TS / PY |
| `program.introspect` / `program.getCounters` | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | C++ / Go / WASM / TS / PY |
| `NativeBindingIndex` optimization | Runtime Verified | Kế thừa Core | Kế thừa Core | Kế thừa Core | Kế thừa Core | Kế thừa Core | C++ / WASM |
| Program invalidation & safe disposal | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |

Ghi chú xác minh (2026-12-31):
- CTest (`build-program-release`): **12/12 suites passed (`7,20 s`)**; `autolang_compiled_program` đạt lại sau bản sửa `entryPoint` (`0,97 s`).
- Go (`build-go-windows-amd64`, `autolang_cabi.dll` `11.951.347 bytes`): **28/28 tests passed (`4,043 s`)**.
- Python (`autolang.cp313-win_amd64.pyd` `8.400.896 bytes`, 0 phụ thuộc MinGW DLL): `test_compiled_program.py` **5/5 passed (`0,124 s`)** và `test_ai_dx.py` **PASS** (đã loại bỏ `mingw` khỏi `PATH`).
- WASM (`7.658.544 bytes`, `sha256=85a5b23bdb68...`) & `AutoLangNpm`: **12/12 tệp, 97/97 Vitest passed (`17,65 s`)**, consumer `.tgz` (`1,93 MB` nén / `7,9 MB` giải nén, 9 tệp) Node ESM/CJS/TS strict **PASS**, Vite dev/preview Chromium + Web Worker **PASS**.

## Cập nhật Fast Execution API & Batch Processing (2026-12-31)

| Feature | Core C++ | C ABI | Go | Python | WASM | TypeScript | Tested |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `runValue` / `callValue` / `fn.callValue` | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Scalar fast path (zero JSON) | `callFast0` / `Float2` / `Int2` | `al_program_function_call_fast_*` | `CallFloat64` | Pending | Protocol v1 header 16B | Auto-dispatch | C++ / C ABI / Go / WASM / TS |
| `runBatch` / `callBatch` / `fn.callBatch` | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | Runtime Verified | All 6 bindings |
| Numeric columnar batch (`TypedArray` / slice) | Runtime Verified | `al_program_function_call_batch_f64_2` | `CallBatchFloat64` | Pending | `callBatchColumns` / `runBatchColumns` | `Float64Array`/`Int32Array`/`BigInt64Array`/`Uint8Array` | C++ / C ABI / Go / WASM / TS |
| `runBatchAsync` (chunked + `AbortSignal`) | N/A | N/A | N/A (dùng `RunBatchContext`) | N/A | Runtime Verified | Runtime Verified | Vitest |
