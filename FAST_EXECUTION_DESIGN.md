# FAST_EXECUTION_DESIGN

## 1. Kiến trúc tổng thể

Tái sử dụng hoàn toàn `CompilerBaseline`, `ProgramHandle`, `ProgramFunctionHandle`, `NativeBindingIndex`, `RuntimeValue`, `AVM` và `ANotifier`. Không tạo compiler, VM hay hệ kiểu dữ liệu thứ hai.

## 2. Chế độ kết quả (`ExecutionResultMode`)

- `Full` (mặc định cho API cũ): giữ nguyên toàn bộ `ExecutionReport`, `StructuredDiagnostics`, `ExecutionTrace`, `output`.
- `ValueOnly`: bỏ qua dựng/tuần tự hóa report/diagnostics/trace/output khi không có lỗi; giữ nguyên toàn bộ kiểm tra kiểu, nullable, giới hạn opcode/bộ nhớ/timeout/native calls, capability policy, cancellation, strict dry run và cô lập trạng thái.
- Sau lời gọi `ValueOnly`, `lastExecutionReport` được cập nhật trạng thái tối thiểu và đánh dấu `lastReportStale = true` để tuyệt đối không trả về báo cáo cũ.

## 3. Đường truyền nhị phân WASM (Protocol v1)

So sánh các phương án:
| Phương án | Độ trễ | Cấp phát | Độ phức tạp | Quyết định |
| --- | --- | --- | --- | --- |
| JSON đầy đủ hiện tại | Cao (~38–119 µs) | Nhiều | Thấp | Giữ cho API Full |
| JSON rút gọn | Trung bình (~15–25 µs) | Trung bình | Thấp | Không chọn cho hot path |
| Header scalar 16 byte + bộ đệm nhị phân tái sử dụng | Rất thấp (~8–18 µs) | Rất thấp / 0 cho scalar | Trung bình-thấp | **Đã chọn** |
| Complex fallback sang compact JSON trong buffer nhị phân | Phù hợp cho Array/Map/Object | Thấp | Thấp | **Đã chọn** |

Quy ước header 16 byte (little-endian):
- Byte `0`: tag (`0=Void, 1=Null, 2=Int64, 3=Float64, 4=Bool, 5=Char, 6=String, 7=ComplexJson, 8=Error, 9=Batch, 10=NumericBatch`).
- Byte `1`: version `1`.
- Bytes `4..7`: `uint32_t payloadLen`.
- Bytes `8..15`: scalar payload (`int64_t` / `double` / `uint8_t` / `uint32_t`).

An toàn bộ nhớ:
- Bộ đệm tái sử dụng (`fastArgBuf`, `fastResBuf`) giới hạn dung lượng giữ lại tối đa 4 MB (`trimFastBuffers()`).
- Phía JS luôn kiểm tra `wasmModule.HEAPU8.buffer !== cachedHeapBuf` trước khi đọc/ghi để tránh stale view khi linear memory mở rộng.
- `callBatchColumns` / `runBatchColumns` luôn sao chép kết quả ra `Float64Array` / `BigInt64Array` / `Uint8Array` mới thuộc quyền sở hữu JS.

## 4. Kiến trúc Batch Execution gốc trong C++

- Kích hoạt `ProgramHandle` snapshot **1 lần**.
- Áp dụng `ExecOptionsGuard` (tighten-only cho giới hạn host) **1 lần**.
- Gắn `NativeBindingIndex` và kiểm tra giới hạn native **1 lần**.
- Phân giải `Function*` **1 lần**.
- Cô lập hoàn toàn từng item (`resetExecutionStateForProgram` + `discardProgram`).
- Cộng dồn ngân sách tổng (`totalOpcodeBudget`, `totalTimeoutMs`, `totalNativeCallBudget`, `maxResultBytes`) qua các item.
- Các lỗi nghiêm trọng (`Cancelled`, `ExecutionTimeout`, `OpcodeLimitExceeded`, `MemoryLimitExceeded`, `CapabilityDenied`, `NativeCallLimitExceeded`, `InternalError`) luôn dừng batch kể cả khi `continueOnError = true`.
