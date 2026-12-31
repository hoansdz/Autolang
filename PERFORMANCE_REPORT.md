# PERFORMANCE_REPORT

## Kiến trúc tái sử dụng kết quả phân tích

- Trước đây (`0.0.36`): Mỗi lần IDE gọi `checkScript()`, `getScriptSymbols()`, `typeOf()`, `scopeAt()`, compiler đều thực hiện `refresh() -> loadMainSource() -> generateBytecodes()` lại từ đầu.
- Hiện tại (`0.0.37` / `v0.0.4`):
  - `analyze(path, code)` (hoặc `analyzeProject`) chạy Lexer + Parser + Semantic Check **1 lần duy nhất** và lập chỉ mục vào `AnalysisSnapshot`.
  - Mọi truy vấn tiếp theo (`getTypeAtPosition`, `getDefinitionAtPosition`, `findReferences`, `prepareRename`, `getRenameEdits`, `getCompletions`, `getSignatureHelp`) chỉ đọc trên snapshot trong bộ nhớ mà không parse lại AST hay chạy bytecode.
  - `disposeAnalysis()` xóa sạch toàn bộ vector/map và giải phóng `std::shared_ptr<AnalysisSnapshot>`.

## Trạng thái Benchmark

- Benchmark định lượng (100/500/1.000/3.000 dòng, 10/50 module, WASM heap growth) chưa được chạy tự động trong phiên này vì đang hoàn tất biên dịch Core và chưa rebuild artifact WASM/Go DLL.
- Các con số benchmark thực tế cần được thu thập sau khi rebuild Release + WASM trên cùng máy benchmark.

## Khuyến nghị tích hợp cho IDE / Web Worker

1. Tạo một instance `ACompiler` duy nhất trong Web Worker.
2. Debounce `analyze(path, source)` (200-400 ms) khi người dùng nhập mã.
3. Thực hiện toàn bộ truy vấn hover, definition, references, completion, signature help trực tiếp trên snapshot vừa phân tích.
4. Gọi `disposeAnalysis()` trước khi đóng file lớn hoặc `dispose()` khi đóng workspace.

## Benchmark Runtime Intelligence (Release, MinGW GCC, 2026-12-30)

Môi trường: Windows 11, Intel Core i5 12th Gen, 16GB RAM, `CMAKE_BUILD_TYPE=Release`, `warmup=2`, `runs=7` (median).

### Micro-benchmark thực thi (ms)

| Benchmark | Default (median +/- sd) | Detailed Metrics | Native Call Limits | Timeout Guard | Compile (median) |
| --- | ---: | ---: | ---: | ---: | ---: |
| ArithmeticLoop (50k) | 5,475 (+/- 0,485) | 5,756 | 5,736 | 5,980 | 17,079 |
| FunctionCall (10k) | 2,964 (+/- 0,141) | 3,301 | 4,028 | 3,745 | 18,781 |
| NativeCall (10k) | 2,034 (+/- 0,056) | 4,372 | 1,909 | 1,805 | 18,738 |
| ArrayOps (5k) | 2,424 (+/- 0,084) | 2,294 | 2,356 | 2,525 | 14,110 |
| MapOps (3k) | 2,153 (+/- 0,056) | 2,647 | 3,946 | 3,907 | 17,434 |
| SetOps (3k) | 2,766 (+/- 0,670) | 3,051 | 2,164 | 1,991 | 26,184 |
| StringOps (1k) | 0,798 (+/- 0,180) | 0,865 | 0,908 | 0,808 | 18,069 |
| ObjectCreation (5k) | 4,777 (+/- 0,401) | 6,024 | 5,219 | 5,656 | 20,224 |

### API Schema Export & Structured Diagnostics (median)

- `ApiSchemaExport JSON` (full stdlib + built-ins): **20,856 ms**
- `ApiSchemaExport Markdown`: **6,540 ms**
- `ApiSchemaExport Compact`: **6,295 ms**
- `StructuredDiagnosticsJSON`: **0,025 ms**

### Benchmark `tests/correctness/main.atl` (`--benchmark`, Release)

- Compile (Built-in Stdlib Done): `4,681 ms`
- Compile (Main & Imports Tokenized): `119,303 ms`
- Compile (AST Nodes Created): `28,957 ms`
- Compile (Bytecodes Generated): `37,244 ms`
- Runtime (VM Execution Finished): `72,124 ms`
- Cleanup (Refresh Finished): `19,633 ms`
- Peak Working Set: `43,488 MB` | Peak Private Bytes: `37,773 MB`

Ghi chú phân tích:
- Chi phí mặc định của Native Call Limits dùng `nativeLimitId` resolve trước bằng số nguyên là không đáng kể (`1,909 ms` so với `2,034 ms` trên 10.000 lượt gọi).
- Bật `collectDetailedMetrics` chỉ tăng thời gian `NativeCall` (từ `2,034 ms` lên `4,372 ms` trên 10.000 lượt gọi) do đo `steady_clock` và ghi bảng đếm theo tên hàm; khi tắt thì hoàn toàn không phát sinh chi phí này.
- Kiểm tra `CancellationToken` gộp chung vào chu kỳ `TIMEOUT_CHECK_INTERVAL = 1024` opcode nên không thêm atomic load ở từng opcode.

## Benchmark AI Developer Experience (Release, MinGW GCC, 2026-12-30)

Lưu ý: Phép đo sơ bộ được chạy song song khi máy đang biên dịch WASM/Go/C++ nên độ biến động tuyệt đối cao hơn điều kiện nghỉ; tỷ lệ giữa các cấu hình phản ánh chính xác chi phí tương đối.

| Benchmark | Median | Min | Max |
| --- | ---: | ---: | ---: |
| `ArithmeticLoop_50k_default` | 13,894 ms | 13,008 ms | 16,616 ms |
| `ArithmeticLoop_50k_trace_on` | 14,827 ms | 13,782 ms | 19,317 ms |
| `NativeCall_10k_default` | 9,491 ms | 8,691 ms | 11,220 ms |
| `NativeCall_10k_capability_on` | 9,143 ms | 8,648 ms | 10,455 ms |
| `NativeCall_10k_trace_native` | 14,206 ms | 13,394 ms | 14,947 ms |
| `ApiSchemaExport_JSON_cold` (trước compile) | 0,013 ms | 0,012 ms | 7,579 ms |
| `ApiSchemaExport_JSON_cache_hit` | 0,001 ms | 0,001 ms | 0,001 ms |
| `Analyze_workflow` | 37,608 ms | 35,465 ms | 48,783 ms |
| `GetDependencies_cached_snap` | 0,078 ms | 0,074 ms | 0,081 ms |
| `GetCapabilities_cached_snap` | 0,025 ms | 0,025 ms | 0,076 ms |
| `GetSideEffects_cached_snap` | 0,055 ms | 0,052 ms | 0,057 ms |
| `DryRun_strict_mocked` | 37,672 ms | 35,645 ms | 40,686 ms |

Ghi chú:
- Kiểm tra `CapabilityPolicy` dùng chỉ số `nativeMetaId` resolve sẵn nên không tạo chi phí đáng kể trên hot path native call.
- Các truy vấn `getDependencies`, `getRequiredCapabilities`, `getSideEffects` đọc trực tiếp từ `AnalysisSnapshot` đã lập chỉ mục nên chỉ tốn 0,025–0,078 ms.
- `TraceConfig.enabled = false` mặc định chỉ là một nhánh boolean đơn, không phát sinh cấp phát bộ nhớ.

## Benchmark Precompiled Standard Library & CompilerBaseline (Release `-O3`, 2026-12-31)

Chi tiết đầy đủ tại [STANDARD_LIBRARY_OPTIMIZATION_REPORT.md](file:///D:/code/AutoLangC/STANDARD_LIBRARY_OPTIMIZATION_REPORT.md) và dữ liệu gốc [stdlib-before.json](file:///D:/code/AutoLangC/benchmarks/results/stdlib-before.json) / [stdlib-after.json](file:///D:/code/AutoLangC/benchmarks/results/stdlib-after.json).

| Chỉ số (30 samples, median) | Trước | Sau | Cải thiện |
| --- | ---: | ---: | ---: |
| Số token phải parse mỗi lần compile mã nhỏ | 17.271 | 6 | -99,965% |
| `compileEmpty` | 9,2648 ms | 0,0059 ms | 1.570x |
| `compileTiny` | 9,2048 ms | 0,0089 ms | 1.034x |
| `compileDiff` (40 script khác nhau) | 9,2174 ms | 0,0093 ms | 991x |
| `compileSmall` | 9,0315 ms | 0,0167 ms | 541x |
| `compileMedium` | 8,2559 ms | 0,5202 ms | 15,9x |
| `phaseGenBc` | 6,1975 ms | 0,0057 ms | 1.087x |
| `analyze` | 10,6793 ms | 1,4531 ms | 7,35x |
| `lintSource` | 8,1028 ms | 0,0693 ms | 116,9x |

## Benchmark Compiled Program Reuse & Native Binding Index (Release, 2026-12-31)

Chi tiết đầy đủ tại [COMPILED_PROGRAM_REPORT.md](file:///D:/code/AutoLangC/COMPILED_PROGRAM_REPORT.md), [NATIVE_BINDING_OPTIMIZATION_REPORT.md](file:///D:/code/AutoLangC/NATIVE_BINDING_OPTIMIZATION_REPORT.md) và dữ liệu gốc [program-after.json](file:///D:/code/AutoLangC/benchmarks/results/program-after.json).

| Chỉ số (Native Release, median) | Trước | Sau | Cải thiện |
| --- | ---: | ---: | ---: |
| `compileTiny` | 0,00890 ms | 0,00784 ms | 1,14x (không regression) |
| `programDryRun` | 0,50750 ms | **0,00570 ms** | **89,0x** |
| `bindNativeMetadataWarm` | 0,45460 ms | **0,0000439 ms** | **~10.355x** |
| `programRunTiny` | Chưa đo | **0,00276 ms** | Mới |
| `programRunPrimInputs` | Chưa đo | **0,00334 ms** | Mới |
| `programCallFormula` | Chưa đo | **0,00165 ms** | Mới |
| `functionHandleCallFormula` | Chưa đo | **0,00155 ms** | Mới |

Ma trận tổng thời gian trên 10.000 lượt chạy (Native C++):
- `compileAndRun`: **132,8228 ms**
- `compileProgram + run`: **14,6586 ms** (**9,1x nhanh hơn**)
- `program.call`: **16,1122 ms** (**8,2x nhanh hơn**)
- `Function Handle`: **15,3128 ms** (**8,7x nhanh hơn**)

Kiểm chứng không biên dịch lại: `lexCountAfterBench = 1`, `parseCountAfterBench = 1`, `codegenCountAfterBench = 1`, `nativeBindingRebuilds = 1`, `nativeBindingFastHits = 30.010`.
| `dryRun` (strict + trace) | 8,2411 ms | 0,5075 ms | 16,2x |
| `bindNativeMetadata` | 0,4929 ms | 0,4546 ms | 1,08x |
| `schemaExportWarm` | 0,0702 ms | 0,0699 ms | 1,00x |
| `lintSnapshot` | 0,0090 ms | 0,0090 ms | 1,00x |
| `format` | 0,0140 ms | 0,0140 ms | 1,00x |

Ghi chú WASM ([wasm-stdlib-after.json](file:///D:/code/AutoLangC/benchmarks/results/wasm-stdlib-after.json)): `repeatedCompileAndRun200Calls` đạt **7,082 ms**, `analyzeAndInspect` **4,852 ms**, `dryRunStrict` **3,559 ms**, `lint` **0,400 ms**, `subsequentCreate` median **8,007 ms** (min **4,882 ms**), `coldInitAndFirstCreateMs` **93,838 ms**.

## Benchmark Fast Execution API, Binary Protocol v1 & Batch Processing (2026-12-31)

Chi tiết đầy đủ tại [FAST_EXECUTION_REPORT.md](file:///D:/code/AutoLangC/FAST_EXECUTION_REPORT.md), [BATCH_EXECUTION_REPORT.md](file:///D:/code/AutoLangC/BATCH_EXECUTION_REPORT.md) và [WASM_BOUNDARY_OPTIMIZATION_REPORT.md](file:///D:/code/AutoLangC/WASM_BOUNDARY_OPTIMIZATION_REPORT.md).

- Native C++: `functionHandleFastInt2` **0,00127 ms**, `functionHandleFastFloat2` **0,00148 ms**, `programRunTinyValue` **0,00208 ms**, `programDryRun` **0,00521 ms**, `numericBatch(1k)` **0,9393 ms**, `numericBatch(10k)` **13,8440 ms**, `callBatch(10k)` **23,0000 ms**.
- WASM: `runValue` **0,01510 ms** (12,1x), `callValue` **0,01839 ms** (12,3x), `fn.callValue` **0,01380 ms** (14,3x), `strictDryRunProgram` **0,25106 ms** (2,29x), `runBatch(1k)` **18,280 ms**, `callBatch(1k)` **10,507 ms**, `numericBatch(1k)` **6,843 ms**, `runBatch(10k)` **109,030 ms**, `callBatch(10k)` **82,682 ms**, `numericBatch(10k)` **37,498 ms**.
- Go (cgo): `BenchmarkFunctionHandleCallFloat64` **3.048 ns/op**, `BenchmarkFunctionCallBatchFloat64_1000` **1,28 ms** (18.472 B/op, 8 allocs/op).
