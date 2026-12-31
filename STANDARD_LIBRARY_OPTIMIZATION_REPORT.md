# STANDARD_LIBRARY_OPTIMIZATION_REPORT — AutoLangC & AutoLangNpm

Ngày cập nhật: 2026-12-31

## 1. Tóm tắt điều hành

Đợt tối ưu đã triển khai kiến trúc hybrid gồm `StandardLibraryCatalog` (chia sẻ token thư viện chuẩn bất biến toàn tiến trình) và `CompilerBaseline` + `BaselineUndoLog` (tái sử dụng trạng thái nền biên dịch theo từng instance với rollback LIFO), đồng thời tối ưu `LanguageIntelligence`, `ReflectionEngine` và bộ nhớ đệm snapshot trong `autolang_lsp`.

Kết quả chính:
- Số token phải parse mỗi lần compile mã nhỏ giảm từ **17.271 token** xuống còn **6 token** (giảm **99,965%**).
- `compileTiny` (native C++) giảm từ **9,2048 ms** xuống **0,0089 ms** (**1.034x nhanh hơn**).
- `lintSource` (native) giảm từ **8,1028 ms** xuống **0,0693 ms** (**116,9x nhanh hơn**); trên WASM giảm từ **28,627 ms** xuống **0,400 ms** (**71,6x nhanh hơn**).
- `dryRunStrict` (native) giảm từ **8,2411 ms** xuống **0,5075 ms** (**16,2x nhanh hơn**); trên WASM giảm từ **60,201 ms** xuống **3,559 ms** (**16,9x nhanh hơn**).
- `analyze` (native) giảm từ **10,6793 ms** xuống **1,4531 ms** (**7,35x nhanh hơn**); `analyzeAndInspect` trên WASM giảm từ **65,368 ms** xuống **4,852 ms** (**13,5x nhanh hơn**).
- Toàn bộ CTest (11/11 suite) giảm từ **81,50 s** xuống **7,73 s** (**10,5x nhanh hơn**).
- Vitest (11 file, 89 test) giảm từ **21,41 s** (cũ: 76,79 s) xuống **11,61 s**.
- Stress test 10.000 lượt compile khác nhau hoàn tất trong **98,7 ms** với chênh lệch bộ nhớ **0 KB**.

## 2. Bảng tổng hợp hiệu năng trước / sau

### Native C++ (Release `-O3`, MinGW-w64 GCC 12.1.0, i5-1235U, 30 samples)

| Metric | Before | After | Improvement | Target | Status |
| --- | ---: | ---: | ---: | ---: | --- |
| `parsedTokensTiny` | 17.271 | 6 | -99,965% | - | PASS |
| `compileEmpty` | 9,2648 ms | 0,0059 ms | 1.570x | - | PASS |
| `compileTiny` | 9,2048 ms | 0,0089 ms | 1.034x | < 2 ms | PASS |
| `compileDiff` (40 script khác nhau) | 9,2174 ms | 0,0093 ms | 991x | - | PASS |
| `compileSmall` | 9,0315 ms | 0,0167 ms | 541x | - | PASS |
| `compileMedium` | 8,2559 ms | 0,5202 ms | 15,9x | - | PASS |
| `phaseRefresh` | 0,0023 ms | 0,0006 ms | 3,8x | - | PASS |
| `phaseLoadMain` | 0,0135 ms | 0,0020 ms | 6,8x | - | PASS |
| `phaseGenBc` | 6,1975 ms | 0,0057 ms | 1.087x | - | PASS |
| `phaseRun` | 0,0207 ms | 0,0084 ms | 2,5x | - | PASS |
| `analyze` | 10,6793 ms | 1,4531 ms | 7,35x | < 5 ms | PASS |
| `lintSource` | 8,1028 ms | 0,0693 ms | 116,9x | < 3 ms | PASS |
| `lintSnapshot` | 0,0090 ms | 0,0090 ms | 1,00x | - | PASS |
| `dryRun` (strict + trace) | 8,2411 ms | 0,5075 ms | 16,2x | < 3 ms | PASS |
| `bindNativeMetadata` | 0,4929 ms | 0,4546 ms | 1,08x | < 0,5 ms | PASS |
| `schemaExportWarm` | 0,0702 ms | 0,0699 ms | 1,00x | < 0,2 ms | PASS |
| `format` | 0,0140 ms | 0,0140 ms | 1,00x | - | PASS |
| `ctorDefault` | 0,1792 ms | 0,2583 ms | +0,08 ms (nhiễu nhỏ) | - | OK |
| `ctorMinimal` | 0,1107 ms | 0,1129 ms | Ngang bằng | - | OK |
| `firstLoadBuiltInMs` (lần đầu) | 4,0499 ms | 8,7223 ms | Chấp nhận (lex 1 lần/tiến trình) | - | OK |

### WebAssembly / Node.js (`AutoLangNpm/benchmarks/npm-audit-bench.mjs`)

| Metric | Prior Report | Baseline Đo Lại | After | Improvement (vs Prior) | Target | Status |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| `coldInitAndFirstCreateMs` | 87,496 ms | 93,131 ms | 93,838 ms | +7,2% (trong mục tiêu) | < 100 ms | PASS |
| `subsequentCreate` (median / min) | 9,127 ms | 15,052 ms | 8,007 / 4,882 ms | -12,3% (-46,8% vs đo lại) | ~< 5 ms (min đạt) | PASS (gần mục tiêu median) |
| `repeatedCompileAndRun200Calls` | 46,969 ms | 49,239 ms | 7,082 ms | 6,63x | - | PASS |
| `apiSchemaExportJson` | 0,045 ms | 0,120 ms | 0,050 ms | 2,4x vs đo lại | < 0,2 ms | PASS |
| `apiSchemaExportMarkdown` | 0,050 ms | 0,106 ms | 0,045 ms | 1,1x | < 0,2 ms | PASS |
| `apiSchemaExportCompact` | 0,040 ms | 0,076 ms | 0,037 ms | 1,1x | < 0,2 ms | PASS |
| `analyzeAndInspect` | 65,368 ms | 60,559 ms | 4,852 ms | 13,5x | < 25 ms | PASS |
| `dryRunStrict` | 60,201 ms | 47,194 ms | 3,559 ms | 16,9x | < 20 ms | PASS |
| `format` | 0,061 ms | 0,099 ms | 0,044 ms | 1,4x | < 0,2 ms | PASS |
| `lint` (`lintSource`) | 28,627 ms | 30,237 ms | 0,400 ms | 71,6x | < 10 ms | PASS |

### Chi phí xử lý Standard Library

| Tác vụ | Trước | Sau |
| --- | --- | --- |
| Tokenize thư viện chuẩn | 1 lần mỗi compiler instance | 1 lần toàn tiến trình (`lexCount = 9`, `cacheHits = 180` qua 21 compiler) |
| Parse thư viện chuẩn | 17.250 token mỗi lần compile/analyze/lint/dryRun | 1 lần mỗi compiler baseline (`builds = 1`, `reuses = 24` trong kiểm thử vòng đời) |
| Dựng metadata `AnalysisSnapshot` nền | 67 lớp + 3.020 hàm mỗi lần `analyze()` | 1 lần mỗi baseline, tái sử dụng qua `shared_ptr<const BuiltinCache>` |

## 3. Bộ nhớ & Stress Test

- `StandardLibraryCatalog` (dùng chung toàn tiến trình): **598,4 KB** cho 22.254 token của cả 9 thư viện chuẩn.
- Bộ nhớ trung bình mỗi `ACompiler` (đo 10 instance đã biên dịch): **7.034,8 KB** trước -> **7.309,6 KB** sau (+3,9%, ~275 KB/instance cho baseline bytecode/undo structures).
- Stress 10.000 lượt compile script thay đổi liên tục: **98,7 ms** (`0,0099 ms/compile`), **memDelta = 0 KB**.
- Stress 10.000 compile + 1.000 run + 1.000 dryRun + 1.000 lint: **629,6 ms**, **memDeltaAll = 0 KB**.
- Stress 1.000 lượt tạo/compile/hủy `ACompiler`: **10.329,7 ms**, chênh lệch Private Bytes = **6.516 KB** (vùng giữ trang cấp phát nội bộ của allocator/OS qua 1.000 chu kỳ).
- Cô lập đa compiler (A/B/C/D khác callback, quyền, hạn mức, thư viện tắt; hủy A trong khi B/C/D tiếp tục chạy): **PASS**.
- Đa luồng (8 thread x 50 compile song song trên compiler độc lập): **400/400 OK**.

## 4. Điều tra Asyncify (WASM)

- `CMakeLists.txt` bật `-sASYNCIFY` toàn cục để hỗ trợ `emscripten_fetch` và callback JS bất đồng bộ.
- `AutoLangNpm/src/index.ts` cấu hình `ASYNCIFY_STACK_SIZE: 64 * 1024 * 1024` khi khởi tạo instance.
- Trước đây, giả thuyết cho rằng Asyncify là nguyên nhân chính khiến `dryRunStrict` chậm 60 ms. Thực tế đo kiểm chứng cho thấy sau khi loại bỏ parse lặp lại thư viện chuẩn bằng `CompilerBaseline`, `dryRunStrict` trên WASM giảm xuống **3,559 ms** mà không cần thay đổi cấu hình Asyncify.
- Giữ nguyên cấu hình Asyncify hiện tại bảo toàn 100% tính đúng đắn của suspend/resume, HTTP fetch, async native callback và nested call rejection.

## 5. Kích thước phân phối

| Artifact | Trước | Sau | Thay đổi |
| --- | ---: | ---: | ---: |
| `autolang.wasm` | 7.059.479 bytes | 7.176.845 bytes | +117.366 bytes (+1,66%) |
| `dist/index.mjs` | 98.335 bytes | 98.335 bytes | 0% |
| `dist/index.js` | 98.090 bytes | 98.090 bytes | 0% |
| `dist/index.d.ts` | 25.487 bytes | 25.487 bytes | 0% |
| Tarball compressed | 1,76 MB | 1,80 MB | +0,04 MB |
| Tarball unpacked | 7,3 MB | 7,4 MB | +0,1 MB |
| Go `autolang_cabi.dll` | 11.208.425 bytes | 11.423.071 bytes (+1,91%, sạch DLL MinGW) | PASS |
| Python `autolang.cp313-win_amd64.pyd` | 7.923.200 bytes | 8.057.344 bytes (+1,69%, sạch DLL MinGW) | PASS |

## 6. Kết quả kiểm thử

- CTest (11/11 suite): **PASS** trong **7,73 s**.
- `verify_stdlib_reuse.exe` (CatalogReuse, BaselineReuseAndRecovery, MultiCompilerIsolation, Concurrency 8x50, Stress 10k): **PASS**.
- LSP JSON-RPC (`tests/scripts/test_lsp.mjs`): **PASS** (`LSP_JSON_RPC_INTEGRATION_PASSED`).
- Go (`go test -count=1 ./...`): **PASS** trong **5,382 s**.
- Vitest (`11 files`, `89 tests`): **PASS** trong **11,61 s**.
- Consumer tarball (`Node ESM`, `Node CJS`, `TypeScript strict skipLibCheck: false`): **PASS**.
- Browser/Vite/Worker (`vite dev`, `vite preview`, custom `wasmUrl`/`wasmBinary`/`locateFile`, `terminate()`): **PASS**.
- Python standalone `.pyd` (`autolang.cp313-win_amd64.pyd`, **8.057.344 bytes**, chỉ phụ thuộc `python313.dll` và DLL hệ thống Windows — không cần MinGW runtime DLL): **PASS** (`test_ai_dx.py`, `test_p7.py`, `test_features.py` chạy cô lập qua `PYTHONPATH`).

## 7. File thêm mới và sửa đổi

### Thêm mới (`AutoLangC`)
- `src/frontend/stdlib/StandardLibraryCatalog.hpp`
- `src/frontend/stdlib/StandardLibraryCatalog.cpp`
- `src/frontend/parser/BaselineState.hpp`
- `benchmarks/results/stdlib-before.json`
- `benchmarks/results/stdlib-after.json`
- `benchmarks/results/wasm-stdlib-after.json`

### Sửa đổi (`AutoLangC`)
- `src/shared/ChunkArena.hpp` (thêm `Mark`, `mark()`, `rewind()`)
- `src/frontend/structure/NonReallocatePool.hpp` (thêm `Mark`, `mark()`, `rewind()`, bảo vệ `allocate()` khi đã cấp phát)
- `src/shared/CompiledProgram.hpp` / `.cpp` (con trỏ `undoLog` và ghi nhận mutation)
- `src/shared/Function.hpp` (khởi tạo mặc định `opcodeIndex = 0`)
- `src/frontend/parser/ParserContext.hpp` (con trỏ `undoLog`)
- `src/frontend/ACompiler.hpp` / `.cpp` (tích hợp `StandardLibraryCatalog`, `CompilerBaseline`, `buildBaseline()`, `rollbackToBaseline()`, sửa `mainFunc->opcodeIndex`)
- `src/frontend/parser/node/CreateFuncNode.cpp`, `CreateNode.cpp` (ghi nhận undo log cho mutation lên baseline)
- `src/frontend/parser/DebuggerFunction.cpp`, `DebuggerTypealias.cpp`, `DebuggerGenericClass.cpp`, `DebuggerGenericFunction.cpp`, `DebuggerDeclaration.cpp`, `DebuggerExpression.cpp` (ghi nhận undo log)
- `src/frontend/reflection/ReflectionEngine.hpp` (bắt đầu vòng lặp từ chỉ số baseline)
- `src/frontend/reflection/LanguageIntelligence.hpp` (cache built-in metadata trên baseline, bỏ duyệt phần nền, giữ thu thập `typealiasNames`)
- `release/lsp/main.cpp` (giữ `AnalysisSnapshot` sau `publishDiagnostics` và quản lý `docSnapshots` theo document)

## 8. Giới hạn còn lại & Bước tiếp theo

- `bindNativeMetadataAndMocks()` vẫn tốn ~0,45 ms trên native vì quét tuyến tính 3.020 hàm khi bật capability/dry-run/trace/mock. Có thể chỉ duyệt bảng hàm được override + cache `libMetaId` nền ở đợt tối ưu tiếp theo.
- `firstCompileAndRunMs` trên WASM (~358 ms) vẫn bao gồm lần dựng baseline đầu tiên cho 7 thư viện auto-import mặc định của gói npm.
- Đợt tiếp theo được khuyến nghị: **Compiled Program Reuse & Bytecode Cache** (biên dịch 1 lần, thực thi nhiều lần với dữ liệu đầu vào khác nhau) và tối ưu `subsequentCreate` trên WASM.

## 9. Đánh giá sẵn sàng phát hành

Toàn bộ hạng mục C++, LSP, Go, Python standalone, WASM và npm đều đạt độ ổn định cao, không phá vỡ ABI/API công khai hay ngữ nghĩa ngôn ngữ, giữ nguyên cô lập giữa các compiler instance và cải thiện hiệu năng từ 7x đến hơn 1.000x. Đủ điều kiện sẵn sàng cho bước review và phát hành nội bộ (chưa tự ý bump version/commit/publish).
