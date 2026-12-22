# Module và `@import`

Autolang nạp module thông qua chỉ thị `@import` (tham chiếu source `043d51c`).

## Cú pháp

```kotlin
@import("std/json")
@import("std/math")
@import("./local.atl")
```

## Đặc tính đã kiểm chứng

- Hỗ trợ đường dẫn tương đối (`relative`), import lồng nhau (`nested`) và import bắc cầu (`transitive`).
- Tự động loại bỏ trùng lặp (`deduplication`) cơ bản khi một module được import nhiều lần.
- Các thư viện chuẩn auto-import (`stdlib`, `std/bytes`, `std/file`) không cần khai báo `@import`.

## Giới hạn

- **Không có namespace hoặc `export` riêng**: token từ file được import được chèn chung vào bảng symbol toàn cục (`DebuggerAnnotations.cpp:245-248`). Cần đặt tên class/hàm tránh trùng lặp giữa các module.
- Chưa phát hiện trực tiếp circular import khi đang tách từ (lex) đệ quy.
