# Cancellation Token

## Mục đích

Cho phép host chủ động yêu cầu dừng thực thi script AutoLang theo cơ chế hợp tác (cooperative cancellation), an toàn bộ nhớ, an toàn vòng đời GC và cách ly giữa các lần chạy.

## Public API

- **C++**: `createCancellationToken()`, `requestCancel()`, `resetCancel()`, `isCancelled()`, `compileAndRun(path, data, token, ...)`, `run(token)`
- **C ABI**:
  - Compiler-scoped (lock-free): `al_compiler_request_cancel`, `al_compiler_reset_cancel`, `al_compiler_is_cancelled`
  - Execution-scoped (khuyến nghị cho đa luồng/tái sử dụng): `al_cancel_token_create`, `al_cancel_token_destroy`, `al_cancel_token_cancel`, `al_cancel_token_reset`, `al_cancel_token_is_cancelled`, `al_compiler_run_with_token`, `al_compiler_compile_and_run_with_token`
- **Python**: `create_cancellation_token()`, `compile_and_run_with_token(path, data, token)`, `request_cancel()`, `reset_cancel()`, `is_cancelled()`. VM nhả GIL trong `run()` và lấy lại GIL trong `callPyFunction()`.
- **Go**: `RequestCancel()`, `ResetCancel()`, `IsCancelled()`, `CompileAndRunContext(ctx, path, code)` (sử dụng token riêng theo từng execution, join goroutine theo dõi bằng `sync.WaitGroup` trước khi trả về và bảo vệ `c.ptr` với `enter()/leave()`).
- **WASM / JS**: `requestCancel()`, `resetCancel()`, `isCancelled()`.

## Thứ tự ưu tiên khi nhiều điều kiện dừng xảy ra đồng thời

1. `cancelled` (`AL_CANCELLED`)
2. `execution_timeout` (`AL_LIMIT_TIMEOUT`)
3. `opcode_limit_exceeded` (`AL_LIMIT_OPCODE`)
4. `memory_limit_exceeded` (`AL_MEMORY_LIMIT_EXCEEDED`)
5. `capability_denied` (`AL_CAPABILITY_DENIED` / `AL_CAPABILITY_UNKNOWN`)
6. `native_call_limit_exceeded` (`AL_LIMIT_NATIVE_CALL`)
7. `dry_run_violation` (`AL_DRY_RUN_*`)
8. `runtime_error`

## Bảo đảm vòng đời

- `stopWithReason()` tôn trọng độ ưu tiên để lỗi thấp hơn không ghi đè tín hiệu dừng ưu tiên cao hơn.
- `try/catch` của script không thể nuốt host cancellation.
- Token đã hủy trước khi gọi `compileAndRun(path, data, token)` dừng ngay mà không biên dịch hoặc chạy opcode/callback nào, đồng thời ghi `ExecutionReport` mới (`terminationReason: "cancelled"`, `errorCode: "AL_CANCELLED"`, `executedOpcodes: 0`).
- Yêu cầu cancel nội bộ (`defaultCancelToken`) được reset khi kết thúc execution (kể cả khi đua với completion, timeout hoặc runtime error) để tránh ảnh hưởng lần chạy kế tiếp.
- Explicit `CancellationToken` giữ nguyên trạng thái cho đến khi caller chủ động gọi `reset()`.

## Giới hạn

- **Native callback blocking**: Nếu một native callback bị chặn (I/O, sleep), cancellation chỉ có hiệu lực tại safe point kế tiếp sau khi callback trả về.
- **Single-threaded JS/WASM**: Trên event loop đơn luồng, `requestCancel()` chỉ có hiệu lực tại safe point bất đồng bộ (Asyncify/Promise) hoặc từ Web Worker có chia sẻ bộ nhớ.
