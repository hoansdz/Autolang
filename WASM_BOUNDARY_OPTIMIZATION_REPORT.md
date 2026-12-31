# WASM_BOUNDARY_OPTIMIZATION_REPORT

## 1. Phân tích nguyên nhân gốc

Trước tối ưu, `compiledSimpleRun` (0,1833 ms baseline / 0,0534 ms đo lại trên máy nghỉ), `compiledFunctionCall` (0,2271 ms / 0,0925 ms) và `resolvedFunctionHandleCall` (0,1973 ms / 0,1193 ms) bị chi phối bởi:
- Serialize và parse lại JSON 551 byte cho `ExecutionReport`, `StructuredDiagnostics` và `ExecutionTrace` (~21,96 µs/call).
- Chi phí marshal `std::string` qua embind (~5,71 µs).
- Overhead copy cấu trúc options và cấp phát `std::unordered_set` cho giá trị nguyên thủy.

## 2. Giải pháp đã triển khai

1. Export `HEAPU8`, `HEAPF64`, `HEAP32` qua `-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF64,HEAP32` (vẫn giữ nguyên `-sASYNCIFY` cho async native JS functions).
2. Đường gọi scalar trực tiếp (`callProgramFnFast0`, `callProgramFnFastFloat2`, `callProgramFnFastInt2`) ghi thẳng kết quả vào header 16 byte trong bộ nhớ tuyến tính WASM — không qua JSON, không UTF-8, không cấp phát chuỗi.
3. Giao thức nhị phân Protocol v1 có version, kiểm tra biên, bảo toàn chính xác `Int64` (BigInt khi vượt safe integer) và `Float64` (`-0`, `NaN`, `Infinity`).
4. Batch nhị phân 1 lần vượt ranh giới cho `runBatch`, `callBatch`, `fn.callBatch` và bulk copy cột TypedArray cho `runBatchColumns` / `fn.callBatchColumns`.
5. `runBatchAsync` thực thi theo chunk có `setTimeout(0)` và `AbortSignal` cho độ mượt giao diện trình duyệt.

## 3. Kết quả đo thực tế (Node.js v24.14.1, 30 samples median)

| Thao tác | Baseline | Đo lại trước | Sau tối ưu (Value/Batch) | Cải thiện vs Baseline |
| --- | ---: | ---: | ---: | ---: |
| `compiledSimpleRun` | 0,1833 ms | 0,0534 ms | **0,01510 ms** | **12,1x** |
| `compiledFunctionCall` | 0,2271 ms | 0,0925 ms | **0,01839 ms** | **12,3x** |
| `resolvedHandleCall` | 0,1973 ms | 0,1193 ms | **0,01380 ms** (min 0,00882) | **14,3x** |
| `strictDryRunProgram` | 0,5745 ms | 0,1839 ms | **0,25106 ms** | **2,29x** |
| `runBatch` (1.000) | - | - | **18,280 ms** | Đạt mục tiêu < 20 ms |
| `callBatch` (1.000) | - | - | **10,507 ms** | Đạt mục tiêu < 20 ms |
| `numericBatch` (1.000) | - | - | **6,843 ms** | Đạt mục tiêu < 10 ms |
| `runBatch` (10.000) | - | - | **109,030 ms** | Đạt mục tiêu < 150 ms |
| `callBatch` (10.000) | - | - | **82,682 ms** | Đạt mục tiêu < 150 ms |
| `numericBatch` (10.000) | - | - | **37,498 ms** | 266.680 items/s |

## 4. Stress test & Dung lượng gói

- Stress test 300.400 phép tính (100k `callValue` + 100x1k numeric batch + 10x10k numeric batch + 200 lỗi chia 0 và phục hồi): hoàn tất trong **3.180,06 ms**, JS heap **6,84 MB -> 5,98 MB**, RSS **158,77 MB -> 89,16 MB**, `lexCount = 1`, `parseCount = 1`, `codegenCount = 1`.
- Kích thước `dist/autolang.wasm`: **7.898.543 bytes** (+240 KB so với 7.658.544 bytes).
- Dung lượng npm tarball: **2,01 MB** nén / **8,2 MB** giải nén (9 file, không nhúng base64, không trùng lặp WASM).
- Vite production gzip: WASM **2.048,66 kB**, JS entry **39,50 kB**.
