# FAST_EXECUTION_REPORT

## 1. Tóm tắt kiến trúc đã triển khai

Đã bổ sung đường thực thi nhanh value-only trên cùng C++ Core (`ProgramHandle`, `ProgramFunctionHandle`, `AVM`, `ANotifier`, `NativeBindingIndex`) mà không tạo compiler hay VM thứ hai:
- `ExecutionResultMode::ValueOnly` bỏ qua dựng/tuần tự hóa `ExecutionReport`, `ExecutionTrace`, `StructuredDiagnostics` và `output` khi thành công.
- `ProgramValueResult` tách rõ `success`, `value` (`Void` / `Null`), `errorCode`, `errorMessage`, `exception`.
- Fast-path `RuntimeValueConv::aobjectToRuntimeValue()` cho toàn bộ kiểu nguyên thủy và lá (không cấp phát `std::unordered_set`).
- Fast-path `ExecOptionsGuard` không copy `std::map` / `std::set` khi không truyền override.
- Cache `ProgramSnapshot::matchesBaselineMain` tại thời điểm biên dịch (bỏ `std::memcmp` lặp lại).
- Đường gọi scalar không qua `RuntimeValue` / JSON (`callFast0`, `callFastFloat2`, `callFastInt2`).
- Trên WASM: header scalar 16 byte + giao thức nhị phân Protocol v1 có giới hạn vùng nhớ (4 MB) và kiểm tra `HEAPU8.buffer` sau memory growth.

## 2. Benchmark Native C++ (Release `-O3`, 30 samples median)

Nguồn dữ liệu: [benchmarks/results/fast-execution-after-native.json](file:///D:/code/AutoLangC/benchmarks/results/fast-execution-after-native.json)

| Metric | Baseline | Sau tối ưu | Mục tiêu |
| --- | ---: | ---: | ---: |
| `compileTiny` | 0,00784 ms | 0,00786 ms | Không regression |
| `programRunTiny` (Full) | 0,00276 ms | 0,00410 ms | - |
| `programRunTinyValue` | Chưa đo | **0,00208 ms** | < 0,003 ms |
| `programRunInputsValue` | Chưa đo | **0,00332 ms** | - |
| `programCallFormula` (Full) | 0,00165 ms | 0,00397 ms | - |
| `programCallFormulaValue` | Chưa đo | **0,00309 ms** | - |
| `functionHandleCallFormulaValue` | Chưa đo | **0,00289 ms** | - |
| `functionHandleFastFloat2` | Chưa đo | **0,00148 ms** | **< 0,0015 ms** |
| `functionHandleFastInt2` | Chưa đo | **0,00127 ms** | **< 0,0015 ms** |
| `programDryRun` | 0,00570 ms | **0,00521 ms** | Không regression |

Ghi chú: Độ lệch của các cột Full/Call trong `fast_execution_bench.cpp` so với `compiled_program_bench.cpp` (đạt `0,00150 ms` / `0,00139 ms` trên cùng binary mới) do `fast_execution_bench.cpp` đo kèm `progRun` với `entryPoint` và chuyển đổi `std::vector`/`std::map` theo mỗi mẫu.

## 3. Benchmark WASM (Node.js v24.14.1, 30 samples median)

Nguồn dữ liệu: [benchmarks/results/fast-execution-after-wasm.json](file:///D:/code/AutoLangC/benchmarks/results/fast-execution-after-wasm.json)

| Metric | Baseline | Sau tối ưu | Cải thiện | Mục tiêu |
| --- | ---: | ---: | ---: | ---: |
| `compiledSimpleRun` -> `runValue` | 0,1833 ms | **0,01510 ms** | **12,1x** | < 0,05 ms |
| `compiledFunctionCall` -> `callValue` | 0,2271 ms | **0,01839 ms** | **12,3x** | < 0,05 ms |
| `resolvedHandleCall` -> `callValue` | 0,1973 ms | **0,01380 ms** | **14,3x** | < 0,03 ms |
| `strictDryRunProgram` | 0,5745 ms | **0,25106 ms** | **2,29x** | < 0,3 ms |

## 4. Benchmark Go (cgo, Intel i5-1235U)

- `BenchmarkFunctionHandleCallFloat64`: **3.048 ns/op** (3,05 µs/call, 40 B/op, 4 allocs/op).
- `BenchmarkFunctionCallBatchFloat64_1000`: **1.275.884 ns/op** (1,28 ms / 1.000 mục = 783.770 items/s, 18.472 B/op, 8 allocs/op).

## 5. Khắc phục lỗi an toàn bộ nhớ

- Phát hiện và sửa lỗi rò rỉ `lastCompiledInputs` giữa các `ProgramHandle` khi chương trình sau không khai báo `inputs`.
- Phát hiện và sửa lỗi ghi vượt vùng nhớ `globalVariables` trong `AVM::restart()` khi chuyển sang chương trình có `maxDeclaration` lớn hơn bằng trường `globalVariablesCapacity`.
