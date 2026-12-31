# Execution Trace

## Mục đích

Ghi nhận chuỗi sự kiện theo thứ tự thời gian trong quá trình thực thi AutoLang (`execution_started`, `execution_completed`, `function_enter`, `function_exit`, `native_call_started`, `native_call_completed`, `native_call_rejected`, `runtime_exception`, `resource_limit_exceeded`, `execution_cancelled`).

## Public API

- **C++**: `setTraceConfig(config)`, `setTraceConfigJson(json)`, `getTraceConfig()`, `getExecutionTrace()`, `getExecutionTraceJson()`, `clearExecutionTrace()`
- **C ABI**: `al_compiler_set_trace_config_json`, `al_compiler_get_execution_trace_json`, `al_compiler_clear_execution_trace`
- **Go**: `SetTraceConfig(cfg)`, `GetExecutionTrace()`, `GetExecutionTraceJSON()`, `ClearExecutionTrace()`
- **Python**: `set_trace_config(cfg)`, `get_execution_trace()`, `get_execution_trace_json()`, `clear_execution_trace()`
- **WASM / TypeScript**: `setTraceConfig(cfg)`, `getExecutionTrace()`, `getExecutionTraceJson()`, `clearExecutionTrace()`

## Cấu hình mặc định

- `enabled`: `false` (không phát sinh allocation trong hot path khi tắt).
- `maxEvents`: `1000`, `maxBytes`: `1048576` (1 MiB).
- `includeArguments`: `false`, `includeReturnValues`: `false`.
- `includeInternalCalls`: `false`, `includeSourceLocation`: `true`, `nativeCallsOnly`: `false`.
- `maxValueDepth`: `3`, `maxStringLength`: `256`, `maxCollectionItems`: `16`.

## An toàn và bảo mật

- Không lưu con trỏ `AObject*`, không thay đổi `refCount`, không gọi hàm người dùng khi chụp giá trị.
- Phát hiện vòng tham chiếu (`<circular>`) và cắt ngắn chuỗi/collection dài.
- Tham số/giá trị trả về được đánh dấu nhạy cảm (`sensitiveArgs`, `sensitiveReturn`, `sensitive`) trong metadata sẽ được thay bằng `<redacted>`.
- Khi vượt `maxEvents` hoặc `maxBytes`, hệ thống ngừng ghi, đặt `truncated = true` và tăng `droppedEventCount` mà không làm sập script.

## Binding Support

- Core C++, C ABI, Go, Python, WASM, TypeScript đều đã có mã nguồn đồng bộ.
