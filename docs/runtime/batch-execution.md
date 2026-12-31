# Batch Execution API

## Kiến trúc

Batch Execution thực thi vòng lặp chính trực tiếp trong **C++ Core**:
- Kích hoạt snapshot chương trình **1 lần**.
- Áp dụng `ExecOptionsGuard` (giới hạn host, capability, mock, trace) **1 lần**.
- Gắn `NativeBindingIndex` và kiểm tra giới hạn native **1 lần**.
- Phân giải `Function*` **1 lần**.
- Trên WASM, toàn bộ batch (hoặc chunk) chỉ vượt ranh giới JS/WASM **1 lần**.

## Cô lập trạng thái giữa các item

Mỗi item trong batch được thực thi với trạng thái độc lập: biến toàn cục người dùng, ngăn xếp, thanh ghi, trạng thái ngoại lệ, và bộ đệm output được đặt lại trước mỗi item.

Tuy nhiên, các giới hạn tổng của batch **không** được đặt lại giữa các item:
- `totalOpcodeBudget`
- `totalTimeoutMs`
- `totalNativeCallBudget`
- `maxResultBytes`
- `maxItems`

## Chính sách lỗi

- Mặc định `continueOnError = false`: dừng ngay khi gặp lỗi đầu tiên và đánh dấu các item còn lại là `skipped`.
- `continueOnError = true`: tiếp tục chạy các item sau đối với lỗi dữ liệu/runtime cục bộ của item.
- Các lỗi nghiêm trọng (`Cancelled`, `ExecutionTimeout`, `OpcodeLimitExceeded`, `MemoryLimitExceeded`, `CapabilityDenied`, `NativeCallLimitExceeded`, `InternalError`) **luôn dừng toàn bộ batch** ngay cả khi `continueOnError = true`.
- `validateAllBeforeRun = true`: kiểm tra trước toàn bộ input trước khi chạy item đầu tiên để tránh tác dụng phụ từng phần.

## Batch dạng cột số (`runBatchColumns` / `callBatchColumns`)

Cho phép truyền trực tiếp `Float64Array`, `Int32Array`, `BigInt64Array`, `Uint8Array` (TypeScript) hoặc con trỏ mảng liên tiếp (C++/C ABI/Go). Kết quả trả về luôn là mảng TypedArray do phía host sở hữu (đã sao chép ra khỏi bộ nhớ tuyến tính WASM, không bao giờ giữ view dễ bị detached).

## Phản hồi giao diện trình duyệt

Trong trình duyệt, các batch rất lớn chạy đồng bộ có thể chặn luồng chính. Sử dụng:
- `program.runBatchAsync(inputs, { chunkSize: 250, signal })` để nhường event loop giữa các chunk và hỗ trợ hủy bằng `AbortSignal`.
- Hoặc chạy `runBatch` / `callBatchColumns` bên trong Web Worker và dùng `worker.terminate()` để ngắt cứng vòng lặp đồng bộ.
