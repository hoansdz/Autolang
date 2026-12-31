# Native Call Limits

## Mục đích

Mở rộng hệ thống giới hạn thực thi hiện có (`maxOpcodeCount`, `maxMemoryBytes`, `executionTimeoutMs`) để host kiểm soát tổng số lần và số lần theo từng hàm mà script được phép gọi vào native callback.

## Public API

- **C++**: `setNativeCallLimits(config)`, `getNativeCallLimits()`, `setMaxNativeCalls(optional<uint64_t>)`, `getMaxNativeCalls()`, `setNativeFunctionLimit(name, limit)`, `clearNativeCallLimits()`
- **C ABI**: `al_compiler_set_max_native_calls`, `al_compiler_clear_max_native_calls`, `al_compiler_has_max_native_calls`, `al_compiler_set_native_function_limit`, `al_compiler_clear_native_call_limits`, `al_compiler_set_native_call_limits_json`
- **Python**: `set_max_native_calls(limit)`, `get_max_native_calls()`, `set_native_function_limit(name, limit)`, `clear_native_call_limits()`, `set_native_call_limits(dict)`
- **Go**: `SetMaxNativeCalls(limit)`, `ClearMaxNativeCalls()`, `GetMaxNativeCalls()`, `SetNativeFunctionLimit(name, limit)`, `ClearNativeCallLimits()`, `SetNativeCallLimits(cfg)`
- **WASM / JS**: `setMaxNativeCalls(limit)`, `clearMaxNativeCalls()`, `setNativeFunctionLimit(name, limit)`, `clearNativeCallLimits()`, `setNativeCallLimitsJson(json)`

Cũng có thể truyền trực tiếp trong JSON config khi khởi tạo wrapper:

```json
{
  "limits": {
    "maxOpcodeCount": 500000,
    "maxMemoryBytes": 16777216,
    "executionTimeoutMs": 3000,
    "maxNativeCalls": 100,
    "nativeFunctionLimits": {
      "Order.create": 5
    }
  }
}
```

## Quy tắc thực thi

- Mặc định không giới hạn (`maxNativeCalls` unset) để giữ tương thích ngược. Giá trị `0` sẽ từ chối ngay lần gọi đầu tiên.
- Kiểm tra quota **trước** khi gọi native callback; callback bị từ chối không gây side effect.
- Lỗi vượt quota được phát dưới dạng fatal exception với `terminationReason = "native_call_limit_exceeded"` và `errorCode = "AL_LIMIT_NATIVE_CALL"`, không thể bị `try/catch` trong script nuốt.
- Các hàm nội bộ của thư viện chuẩn (`stdlib`) không tính vào `maxNativeCalls` theo mặc định, trừ khi được chỉ định rõ trong `nativeFunctionLimits` hoặc bật `countStandardLibraryNativeCalls`.
- Các overload cùng `Class.method` và các alias trỏ tới cùng một `ANativeFunctionData` chia sẻ chung một quota bucket.
- Callback được phép chạy nhưng tự ném exception vẫn được tính là 1 lần gọi đã thực thi.
- Tên hàm cấu hình sai trong `nativeFunctionLimits` sẽ bị từ chối với mã `AL_NATIVE_NOT_FOUND`, không âm thầm bỏ qua.
- Bộ đếm được reset ở đầu mỗi execution mới và không bị reset bởi nested call.

## Hiệu năng

- Mỗi hàm được gắn chỉ số `nativeLimitId` trước khi chạy VM; hot path không tra cứu chuỗi tên hàm.
