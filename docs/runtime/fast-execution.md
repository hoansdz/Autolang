# Fast Execution API

## Mục tiêu

API thực thi nhanh (`runValue`, `callValue`, `callNamedValue`, `functionHandle.callValue`) cho phép host chỉ nhận giá trị trả về thay vì dựng và tuần tự hóa toàn bộ `ExecutionReport`, `ExecutionTrace`, `StructuredDiagnostics`, và bộ đệm `output`.

Toàn bộ kiểm tra an toàn đều được giữ nguyên:
- Kiểm tra kiểu đầu vào và nullable.
- Giới hạn opcode, bộ nhớ quản lý, timeout, native call limits.
- Chính sách capability và strict dry run.
- Cơ chế cancellation hợp tác.
- Cô lập trạng thái giữa các lần thực thi.

## Khi nào sử dụng

| Tình huống | API khuyến nghị |
| --- | --- |
| Thực thi một lần từ mã nguồn thô | `compileAndRun()` |
| Tái sử dụng nhiều lần, cần report/trace/output đầy đủ | `program.run()`, `program.call()`, `fn.call()` |
| Tái sử dụng nhiều lần, chỉ cần giá trị trả về | `program.runValue()`, `program.callValue()`, `fn.callValue()` |
| Gọi lặp cùng một hàm với dữ liệu khác nhau | `fn = program.getFunction(...)`, sau đó `fn.callValue(...)` hoặc `fn.callBatch(...)` |
| Xử lý hàng trăm đến hàng trăm nghìn bộ dữ liệu | `program.runBatch()`, `fn.callBatch()`, `fn.callBatchColumns()` |

## Ngữ nghĩa lỗi và phân biệt `null` / `void`

- API value-only **không bao giờ** trả về `0`, `false` hoặc `null` để che giấu lỗi.
- **TypeScript / JS**: Giá trị `null` hợp lệ trả về `null`, `void` trả về `undefined`, mọi lỗi ném `AutolangExecutionError` với `code`, `message`.
- **C++**: `ProgramValueResult` tách rõ `success`, `value` (`RuntimeValueKind::Void` / `Null`), `errorCode`, `errorMessage`.
- **Go**: Trả `(any, error)` với `*ValueError`; `null` hợp lệ trả `(nil, nil)`.
- **Python**: `None` cho `null`/`void`, lỗi ném `RuntimeError` kèm mã lỗi.

## Truyền tải nhị phân WASM (Protocol v1)

Trên môi trường WASM/Node.js/Browser:
- Các lời gọi scalar 0 tham số hoặc 2 tham số (`Int`/`Float`) đi trực tiếp qua thanh ghi hàm embind, ghi kết quả vào tiêu đề 16 byte trong bộ nhớ tuyến tính WASM (không qua JSON, không cấp phát chuỗi).
- Các lời gọi khác sử dụng bộ đệm nhị phân tái sử dụng có giới hạn (tự thu gọn khi vượt 4 MB).
- Số nguyên 64-bit (`Int64`) giữ nguyên độ chính xác; trả về `number` khi nằm trong khoảng an toàn của JS và `bigint` khi vượt khoảng an toàn.
- `Float64` bảo toàn `-0`, `NaN`, `Infinity`, `-Infinity`.
