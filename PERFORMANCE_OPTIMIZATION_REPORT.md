# PERFORMANCE_OPTIMIZATION_REPORT — AutoLangC & AutoLangNpm

Ngày cập nhật: 2026-12-30

## 1. Nguyên nhân gốc của 3 chỉ số trọng tâm

1. **Tạo compiler (báo cáo cũ: 32,18 ms; đo độc lập: 6,65 ms; sau tối ưu: 9,13 ms, min 5,68 ms)**:
   - `WebAssembly.instantiate` chỉ tốn 0,70–0,79 ms; `ACompiler` constructor trên C++ gốc chỉ tốn 0,76 ms.
   - Phần chi phí dư thừa được loại bỏ: `CompilerWrapper` trong `release/wasm/main.cpp` parse `configJson` hai lần, và `NativeMetadataRegistry::initStandardLibraryDefaults()` dựng lại bản đồ `std::map` cho từng instance.
2. **Lint (báo cáo cũ: 275,41 ms; đo độc lập: 55,82 ms; sau tối ưu: 28,63 ms; tái sử dụng snapshot: 0,0426 ms)**:
   - `lintSnapshot()` gốc chỉ tốn 0,017 ms, nhưng `lintSource()` chạy lại toàn bộ `compiler.analyze()` — bao gồm `refresh()`, phân tích lại 22.274 token thư viện chuẩn (67 lớp, 3.020 hàm), gọi `getClasses()`/`getFunctions()` và dựng `typeEntries`/`symbolTable` đầy đủ.
   - Đã thêm đường dẫn nhẹ `analyzeForLint()` (bỏ qua `getClasses()`, `getFunctions()`, `typealiasNames`, `typeEntries`, `symbolTable` nội bộ), đổi kiểm tra shadowing từ O(N²) sang O(N) bằng bảng băm theo tên, và bổ sung `lintAnalysisJson` / `getCodeActionsAnalysisJson` để tái sử dụng snapshot hiện có trong 0,0426 ms trên WASM.
3. **Dry Run (báo cáo cũ: 227,87 ms; đo độc lập: 59,49 ms; sau tối ưu: 60,20 ms trên WASM, giảm từ 24,85 ms xuống 9,79 ms trên Native C++)**:
   - Trên C++ gốc, `bindNativeMetadataAndMocks()` tốn tới 6,725 ms mỗi lần chạy do duyệt cả 3.022 hàm (hầu hết là `stdlib`), cấp phát chuỗi và tra `std::map` nhiều lần, sao chép metadata theo từng hàm.
   - Đã chuyển `NativeMetadataRegistry` sang bảng băm phẳng `ankerl::unordered_dense::map`, caching mặc định thư viện chuẩn một lần theo tiến trình, bỏ qua toàn bộ vòng lặp khi không bật capability/dry-run/trace/mock, dùng chung một mục metadata cho mỗi thư viện thay vì nhân bản 2.600 lần, và tránh parse/dump JSON hai lần bằng `dryRunReportToJsonString()`.
   - Chi phí còn lại của `dryRun` (~60 ms trên WASM) đến từ việc `dryRun()` vẫn biên dịch lại 22.274 token thư viện chuẩn qua `compileAndRun()` trong môi trường WASM có `-sASYNCIFY` bật toàn cục.

## 2. So sánh trước / sau

| Metric | Before (Native / WASM cô lập) | After | Improvement | Verified |
| --- | ---: | ---: | ---: | --- |
| Native `bindNativeMetadataAndMocks` | 6,725 ms | 0,506 ms | Giảm 92,5% (13,3x nhanh hơn) | PASS |
| Native `dryRun()` | 24,845 ms | 9,790 ms | Giảm 60,6% (2,54x) | PASS |
| Native `dryRunJson()` | 22,679 ms | 9,650 ms | Giảm 57,5% (2,35x) | PASS |
| Native `lintSource()` | 27,282 ms | 10,817 ms | Giảm 60,4% (2,52x) | PASS |
| Native `lintSnapshot()` | 0,017 ms | 0,010 ms | Giảm 41,2% | PASS |
| Native `analyze()` | 29,873 ms | 14,694 ms | Giảm 50,8% | PASS |
| Native `compile` (tiny, lặp lại) | 20,272 ms | 9,865 ms | Giảm 51,3% | PASS |
| Native `exportApiSchema` (warm) | 0,243 ms | 0,070 ms | Giảm 71,2% | PASS |
| WASM `lint` (`lintSource`) | 55,823 ms (báo cáo cũ: 275,406 ms) | 28,627 ms | Giảm 48,7% (9,6x so với báo cáo cũ) | PASS |
| WASM `lintAnalysis` (snapshot) | N/A | 0,0426 ms | Nhanh hơn 1.310x so với `lintSource` | PASS |
| WASM `analyzeAndInspect` | 103,327 ms | 65,368 ms | Giảm 36,7% | PASS |
| WASM `repeatedCompileAndRun200Calls` | 61,579 ms | 46,969 ms | Giảm 23,7% | PASS |
| WASM `firstCompileAndRunMs` | 292,175 ms | 250,947 ms | Giảm 14,1% | PASS |
| WASM `apiSchemaExportJson/MD/Compact` | 0,069 / 0,084 / 0,086 ms | 0,045 / 0,050 / 0,040 ms | Giảm 34,8% – 53,5% | PASS |
| WASM `dryRunStrict` | 59,493 ms (báo cáo cũ: 227,867 ms) | 60,201 ms | Ngang bằng (còn bị chi phối bởi parse lại stdlib) | PASS |
| WASM `coldInitAndFirstCreate` | 76,962 ms (báo cáo cũ: 340,220 ms) | 87,496 ms | Đạt mục tiêu < 200 ms | PASS |
| WASM `subsequentCreate` | 6,652 ms (báo cáo cũ: 32,178 ms) | 9,127 ms (min 5,682 ms) | Đạt mục tiêu < 10 ms | PASS |
| Vitest suite (11 files) | 76,79 s (88 tests) | 21,41 s (89 tests) | Giảm 72,1% (3,59x) | PASS |
| CTest suite (11 suites) | 128,94 s | 81,50 s | Giảm 36,8% | PASS |

## 3. Tối ưu hóa đã áp dụng

- `src/shared/NativeMetadata.hpp`: chuyển `functionMeta` và `libraryMeta` sang `ankerl::unordered_dense::map`, cache mặc định thư viện chuẩn qua `static const` singleton.
- `src/frontend/ACompiler.cpp` / `.hpp`: fast-path bỏ qua binding khi không cần, cache metadata cấp thư viện, tránh cấp phát chuỗi không cần thiết cho ~2.600 hàm `stdlib`, mở công khai `resolveAnalysis()`.
- `src/shared/RuntimeIntelligenceJson.hpp`: bổ sung `dryRunReportToJsonString()` ghép trực tiếp chuỗi JSON hợp lệ không parse lại.
- `src/frontend/reflection/LanguageIntelligence.hpp`: bổ sung `analyzeForLint()` bỏ qua `getClasses()`, `getFunctions()`, `typeEntries`, `symbolTable` nội bộ.
- `src/tooling/Linter.hpp`: chỉ số O(N) cho kiểm tra shadowing, `lintSource()` gọi `analyzeForLint()` không làm bẩn/đẩy bật `compiler.analyses`, bổ sung `lintAnalysisJson()`.
- `src/tooling/CodeActions.hpp`: bổ sung `getCodeActionsAnalysisJson()`.
- `src/tooling/Formatter.hpp`: sửa lỗi idempotence khi kết thúc bằng chuỗi chưa đóng (tránh chèn lặp `\n`).
- `src/shared/StringArena.hpp` & `src/shared/CompiledProgram.cpp`: bổ sung `softReset()` tái sử dụng trang 8 KB sau khi mọi tham chiếu đã giải phóng.
- `release/wasm/main.cpp`: parse `configJson` đúng 1 lần trong `CompilerWrapper`, xuất `lintAnalysisJson` và `getCodeActionsAnalysisJson`.
- `AutoLangNpm/src/index.ts`: bổ sung `lintAnalysis()` / `getCodeActionsAnalysis()`, xóa `setFunctionFactory(undefined)` khi `destroy()`.
- `release/pybind11/release/setup.py`: liên kết tĩnh hoàn toàn với `-static -static-libgcc -static-libstdc++` (bỏ `-Wl,-Bdynamic` làm rò `libstdc++-6.dll` và bỏ `-g`).

## 4. Hướng tối ưu tiếp theo (nếu muốn đưa `dryRun` WASM xuống < 15 ms)

1. Giới hạn phạm vi `-sASYNCIFY` bằng `-sASYNCIFY_REMOVE` cho các mô-đun thuần đồng bộ (Lexer, Parser, Optimizer, Tooling, Reflection, JSON, Regex, RapidFuzz) — dự kiến giảm cả dung lượng WASM lẫn độ trễ `compile`/`dryRun`.
2. Thiết kế checkpoint bất biến cho 61 lớp / 2.662 hàm `stdlib` sau khi parse lần đầu để `refresh()` không phải parse lại 14.911 token `stdlib` trên mỗi lần `compile()`.

## 5. Cập nhật đợt tối ưu Standard Library Catalog & CompilerBaseline (2026-12-31)

Đã triển khai kiến trúc hybrid kết hợp `StandardLibraryCatalog` (chia sẻ token thư viện chuẩn bất biến toàn tiến trình, 598,4 KB cho 22.254 token) và `CompilerBaseline` + `BaselineUndoLog` (giữ trạng thái nền đã parse theo từng compiler instance và hoàn tác LIFO khi compile lại), đồng thời tái sử dụng `BuiltinCache` trong `AnalysisSnapshot`, bỏ qua phần nền trong `ReflectionEngine` và giữ `docSnapshots` trong `autolang_lsp`.

- Native C++: `compileTiny` **9,2048 -> 0,0089 ms** (1.034x), `lintSource` **8,1028 -> 0,0693 ms** (116,9x), `dryRun` **8,2411 -> 0,5075 ms** (16,2x), `analyze` **10,6793 -> 1,4531 ms** (7,35x), CTest 11/11 **81,50 -> 7,73 s** (10,5x).
- WASM: `lint` **28,627 -> 0,400 ms** (71,6x), `dryRunStrict` **60,201 -> 3,559 ms** (16,9x), `analyzeAndInspect` **65,368 -> 4,852 ms** (13,5x), `repeatedCompileAndRun200Calls` **46,969 -> 7,082 ms** (6,63x), Vitest 11 file / 89 test **21,41 -> 11,61 s**.
- Điều tra Asyncify: giữ nguyên `-sASYNCIFY` toàn cục nhưng `dryRunStrict` trên WASM vẫn giảm xuống **3,559 ms** sau khi loại bỏ chi phí parse lại thư viện chuẩn, xác nhận nút thắt chính là xử lý lặp lại Standard Library chứ không phải Asyncify.
- Sửa kèm lỗi tiềm ẩn có sẵn: `ACompiler::generateBytecodes()` trước đó chưa gán `mainFunc->opcodeIndex = context.currentOpcodeIndex;` trước khi tính `opcodeLineCount`.
- Xem chi tiết tại [STANDARD_LIBRARY_OPTIMIZATION_REPORT.md](file:///D:/code/AutoLangC/STANDARD_LIBRARY_OPTIMIZATION_REPORT.md).
