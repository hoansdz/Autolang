# Native Mocks

## Mục đích

Cho phép host giả lập kết quả trả về cho native function theo từng execution hoặc từng compiler instance mà không chỉnh sửa bảng đăng ký native gốc (`LibraryData::nativeFuncMap`).

## Các chế độ hỗ trợ

- **Constant JSON value** (`setNativeMockJson` / `SetNativeMock` / `setNativeMock`).
- **Sequence** (`setNativeMockSequenceJson` hoặc object `{ "__mock": "sequence", "values": [...] }`).
- **Null / Void** (`setNativeMockNull`, `setNativeMockVoid`, `{ "__mock": "null" | "void" }`).
- **Simulated error** (`setNativeMockError` hoặc `{ "__mock": "error", "message": "..." }`).
- **Host callback** (`setNativeMockCallback`, C++ API).

## An toàn kiểu và cô lập

- Mọi đối tượng mock được tạo qua `ANotifier` và kiểm tra khớp với kiểu trả về thực tế (`Int`, `Float`, `Bool`, `String`, `Char`, `Json`, `Array`, `Set`, `Map`, `Class`, nullable, `Void`).
- Sai kiểu trả lỗi `AL_DRY_RUN_INVALID_MOCK`; hết phần tử sequence trả `AL_DRY_RUN_MOCK_MISSING`.
- Không lưu `AObject*` giữa các lần chạy và không gọi constructor native thật để dựng object mock.
- Mocks vẫn chịu kiểm soát của `CapabilityPolicy`, `NativeCallLimitConfig` và được đánh dấu `mocked: true` trong Execution Trace.
