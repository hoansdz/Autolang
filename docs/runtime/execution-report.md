# Execution Report

## Mục đích

`ExecutionReport` cung cấp số liệu chi tiết có cấu trúc cho từng lần biên dịch và thực thi script AutoLang nhằm phục vụ giám sát, tính phí tài nguyên, chẩn đoán lỗi và tích hợp AI Agent.

## Public API

- **C++**: `compiler.getExecutionReport()`, `compiler.getExecutionReportJson()`, `compiler.setCollectDetailedMetrics(bool)`, `compiler.getCollectDetailedMetrics()`
- **C ABI**: `al_compiler_get_execution_report_json`, `al_compiler_set_collect_detailed_metrics`, `al_compiler_get_collect_detailed_metrics`
- **Python**: `compiler.get_execution_report()`, `compiler.get_execution_report_json()`, `compiler.set_collect_detailed_metrics(enable)`, `compiler.get_collect_detailed_metrics()`
- **Go**: `compiler.GetExecutionReport()`, `compiler.GetExecutionReportJSON()`, `compiler.SetCollectDetailedMetrics(enable)`, `compiler.GetCollectDetailedMetrics()`
- **WASM / JS**: `compiler.getExecutionReportJson()`, `compiler.setCollectDetailedMetrics(enable)`, `compiler.getCollectDetailedMetrics()`

## Các trường dữ liệu

- `success` (`bool`): Trạng thái hoàn tất không lỗi.
- `terminationReason`: Một trong `not_started`, `completed`, `compile_error`, `runtime_error`, `opcode_limit_exceeded`, `memory_limit_exceeded`, `execution_timeout`, `native_call_limit_exceeded`, `cancelled`, `internal_error`.
- `compilationTimeMs` (`number | null`): Thời gian biên dịch khi lần chạy có biên dịch (đo bằng `std::chrono::steady_clock`).
- `executionTimeMs`, `totalTimeMs` (`number`): Thời gian thực thi và tổng thời gian.
- `executedOpcodes` (`uint64`): Số lượng opcode đã thực thi.
- `peakMemoryBytes`, `currentMemoryBytes` (`size_t`): **Chỉ tính bộ nhớ do VM quản lý**, không phải tổng RAM/RSS của toàn process.
- `allocatedBytes`, `freedBytes` (`uint64 | null`): Tổng byte cấp phát và giải phóng trong bộ nhớ quản lý của VM.
- `gcCount` (`uint64`): Số lần chạy GC.
- `gcTimeMs` (`number | null`): Chỉ đo khi bật `collectDetailedMetrics`.
- `nativeCallCount`, `rejectedNativeCallCount` (`uint64`): Số native callback đã chạy và số lần bị từ chối do vượt quota.
- `nativeExecutionTimeMs` (`number | null`), `nativeCallsByFunction` (`object | null`): Chỉ thu thập khi bật `collectDetailedMetrics`.
- `maxCallDepth` (`uint32`): Độ sâu call stack tối đa.
- `remainingOpcodeBudget` (`uint64 | null`): Ngân sách opcode còn lại khi đặt giới hạn khác `UINT32_MAX`.
- `limit`, `function` (tùy chọn): Chỉ xuất khi vi phạm giới hạn tài nguyên.
- `errorCode`, `errorMessage` (`string | null`): Mã lỗi chuẩn `AL_*` và thông điệp lỗi nếu có.

## Hành vi mặc định và hiệu năng

- Mặc định `collectDetailedMetrics = false` để không gọi đồng hồ hệ thống hay ghi bảng đếm theo tên hàm trong hot path.
- Bộ đếm được reset tự động khi bắt đầu mỗi lần thực thi mới, không cộng dồn sai giữa nhiều lần chạy.
- JSON chỉ được tuần tự hóa khi host chủ động yêu cầu report.
- Compiler và VM vẫn tái sử dụng bình thường sau mọi loại lỗi.
