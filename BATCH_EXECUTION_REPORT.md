# BATCH_EXECUTION_REPORT

## 1. Kiến trúc Batch gốc trong C++

- `runBatch`, `callBatch`, `callNamedBatch`, `callByIdBatch`, `fn.callBatch`, `fn.callNamedBatch`, `runBatchColumns`, `fn.callBatchColumns`.
- Vòng lặp chính chạy hoàn toàn trong C++ Core: 1 lần kích hoạt snapshot, 1 lần áp dụng `ExecOptionsGuard`, 1 lần bind `NativeBindingIndex`, 1 lần phân giải `Function*`.
- Cô lập trạng thái đầy đủ theo từng item (globals, stack, registers, exception, output).
- Cộng dồn giới hạn tổng (`totalOpcodeBudget`, `totalTimeoutMs`, `totalNativeCallBudget`, `maxResultBytes`, `maxItems`).
- Mọi lỗi nghiêm trọng (`Cancelled`, `ExecutionTimeout`, `OpcodeLimitExceeded`, `MemoryLimitExceeded`, `CapabilityDenied`, `NativeCallLimitExceeded`, `InternalError`) dừng ngay toàn bộ batch ngay cả khi `continueOnError = true`.

## 2. Ma trận Benchmark Native C++ (ms)

| Operation | 1 | 10 | 100 | 1.000 | 10.000 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `compileAndRun` | 0,0744 | 0,1693 | 1,3192 | 13,3780 | - |
| `runFull` | 0,0243 | 0,0483 | 0,4291 | 4,2771 | 43,4993 |
| `runValue` | 0,0055 | 0,0353 | 0,3283 | 3,3979 | 36,0314 |
| `handleFull` | 0,0103 | 0,0384 | 0,4048 | 3,6742 | 36,8747 |
| `handleValue` | 0,0102 | 0,0286 | 0,2904 | 2,8440 | 28,7681 |
| `handleFastFloat2` | 0,0036 | 0,0161 | 0,1565 | 1,5190 | 15,2662 |
| `runBatch` | 0,0408 | 0,0296 | 0,2571 | **2,6775** | **27,7542** |
| `callBatch` | 0,0108 | 0,0229 | 0,2251 | **2,2292** | **23,0000** |
| `numericBatch` | 0,0155 | 0,0119 | 0,0970 | **0,9393** | **13,8440** |

## 3. Ma trận Benchmark WASM (Node.js v24.14.1, ms)

| Operation | 1 | 10 | 100 | 1.000 | 10.000 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `compileAndRun` | 0,485 | 1,081 | 6,930 | - | - |
| `runFull` | 0,666 | 0,927 | 10,569 | 106,188 | - |
| `callFull` | 0,283 | 0,688 | 9,515 | 90,205 | - |
| `handleFull` | 0,192 | 0,634 | 9,106 | 69,788 | - |
| `runValue` | 0,227 | 0,271 | 2,565 | 36,115 | 215,990 |
| `handleValue` | 0,097 | 0,124 | 1,031 | 14,620 | 100,942 |
| `runBatch` | 6,467 | 0,404 | 2,485 | **18,280** | **109,030** |
| `callBatch` | 1,157 | 0,273 | 1,336 | **10,507** | **82,682** |
| `numericBatch` | 4,524 | 0,250 | 0,956 | **6,843** | **37,498** |

## 4. Throughput & Số lần vượt ranh giới WASM

| Batch Size | Mode | Tổng thời gian | Throughput | WASM Boundary Calls |
| ---: | --- | ---: | ---: | ---: |
| 1.000 | `callBatch` | 10,507 ms | 95.175 items/s | 1 |
| 1.000 | `numericBatch` | 6,843 ms | 146.134 items/s | 1 |
| 10.000 | `callBatch` | 82,682 ms | 120.945 items/s | 1 |
| 10.000 | `numericBatch` | 37,498 ms | 266.680 items/s | 1 |

## 5. Counters kiểm chứng không biên dịch lại

- Native: `lexCount = 1`, `parseCount = 1`, `codegenCount = 1`, `batchExecutionCount = 10`, `batchItemCount = 22.222`.
- WASM: `lexCount = 1`, `parseCount = 1`, `codegenCount = 1`, `batchExecutionCount = 10`, `batchItemCount = 22.222`, `snapshotSkipCount = 38.752`.
- Checksum WASM/Native khớp tuyệt đối.
