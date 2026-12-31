# PERFORMANCE_BASELINE — AutoLangC & AutoLangNpm

Ngày đo: 2026-12-30  
Môi trường phần cứng: 12th Gen Intel(R) Core(TM) i5-1235U (12 luồng), Windows  
Công cụ: Node.js v24.14.1, npm 11.12.0, Python 3.13.7, Go go1.27.3 windows/amd64, CMake 4.3.1, MinGW-W64 GCC 12.1.0 (`-O3 -DNDEBUG`)

Tệp số liệu máy đọc được: [benchmarks/results/baseline.json](file:///D:/code/AutoLangC/benchmarks/results/baseline.json)

## 1. Baseline Native C++ (Release, trước tối ưu)

| Giai đoạn | Median (ms) | Tỷ trọng / Ghi chú |
| --- | ---: | --- |
| `ACompiler` constructor (mặc định) | 0,764 | Rất nhỏ |
| `ACompiler` constructor (tối thiểu) | 0,452 | Không gồm 7 thư viện mở rộng |
| Tokenize toàn bộ thư viện chuẩn (22.274 tokens) | 5,122 | Chỉ chạy 1 lần đầu |
| `compile` lần đầu (script nhỏ, gồm tokenize) | 23,028 | |
| `compile` lặp lại (script nhỏ) | 20,272 | 67 lớp, 3.020 hàm |
| `compile` lặp lại (chỉ `stdlib`, tắt 7 lib phụ) | 13,755 | 61 lớp, 2.662 hàm (chiếm ~89,8%) |
| `refresh()` | 4,282 | `parserContext.refresh` 2,870 ms + `vm.data.destroy` 1,175 ms |
| `loadMainSource()` | 0,044 | Chỉ 0,2% |
| `generateBytecodes()` | 15,649 | 78,3% (phân tích lại 22.274 token thư viện chuẩn) |
| `analyze()` | 29,873 | Gồm `getClasses` 2,451 ms + `getFunctions` 0,244 ms |
| `lintSource()` | 27,282 | 99,94% thời gian nằm ở `analyze()` |
| `lintSnapshot()` (đã có snapshot) | 0,017 | Nhanh hơn 1.600x so với `lintSource()` |
| `dryRun()` | 24,845 | Gồm `bindNativeMetadataAndMocks` 6,725 ms |
| `bindNativeMetadataAndMocks()` | 6,725 | Duyệt lại 3.022 hàm, tạo chuỗi và tra `std::map` |
| `formatSource()` | 0,028 | |
| `exportApiSchema()` (cold / warm) | 26,678 / 0,243 | |

## 2. Baseline WASM (Node.js v24.14.1, trước tối ưu)

Ghi chú: số liệu được báo cáo trước đó (340,22 ms / 32,18 ms / 275,41 ms / 227,87 ms) bị ảnh hưởng bởi tải CPU song song trong phiên build trước. Cột "Đo độc lập" là phép đo không tải song song trên cùng bản WASM cũ (7.019.426 byte).

| Thao tác | Báo cáo cũ (ms) | Đo độc lập (ms) |
| --- | ---: | ---: |
| Cold WASM init + first `ACompiler.create()` | 340,220 | 76,962 |
| Subsequent `ACompiler.create()` + `dispose()` | 32,178 | 6,652 |
| First `compileAndRun` | 1572,837 | 292,175 |
| Repeated `compileAndRun` (200 lời gọi native JS) | 264,297 | 61,579 |
| `exportApiSchema` (JSON / MD / Compact) | 0,153 / 0,234 / 0,165 | 0,069 / 0,084 / 0,086 |
| `analyzeAndInspect` | 613,734 | 103,327 |
| `dryRunStrict` | 227,867 | 59,493 |
| `format` | 0,135 | 0,056 |
| `lint` | 275,406 | 55,823 |

## 3. Phân rã chi phí khởi tạo WASM

| Bước | Thời gian (ms) |
| --- | ---: |
| Đọc `dist/autolang.wasm` | 5,33 |
| `WebAssembly.compile` (1 lần duy nhất) | 11,33 – 12,90 |
| `WebAssembly.instantiate` (mỗi compiler) | 0,70 – 0,79 |
| Emscripten module init (lần đầu / lần sau) | 31,10 / 5,43 |
| `new wasmModule.ACompiler("{}")` (lần đầu / lần sau) | 19,23 / 1,76 |
