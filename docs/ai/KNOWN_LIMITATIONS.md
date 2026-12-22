# Known Limitations (Đã phát hành: NPM `0.0.36`, Golang `v0.0.3`)

Danh sách giới hạn và lỗi thực sự đã được kiểm chứng bằng source code và bài chạy tối thiểu. Phân biệt rõ tính năng đã phát hành (`0.0.36` / `v0.0.3`) và các cải tiến đang phát triển cho `0.0.37` / `v0.0.4`.

## 1. Giới hạn ngôn ngữ (BY_DESIGN / NOT_SUPPORTED)

| Giới hạn | Triệu chứng / Bằng chứng | Workaround đã kiểm chứng |
|---|---|---|
| Không so sánh thứ tự `String` | `Cannot use '<' between String and String` (`audit_verify.atl`) | `a.compareTo(b) < 0` |
| Không khai báo `fun` lồng trong `fun` | `Function declarations are not allowed inside another function` | Đặt hàm phụ ở top-level hoặc trong class |
| `assert(x != null)` không smart-cast | `You can't use '.' with nullable value, you must use '?.'` | Dùng `if (x != null) { ... }` hoặc `x?.prop` |
| Không có `interface`, `abstract class`, `data class` | Không tồn tại keyword trong `Lexer.cpp` | Dùng `class` + `extends` + `@override` |
| Không có `Iterator` protocol tùy chỉnh | `ForNode.cpp:187-190` chỉ duyệt `Array`, `Set`, `Map`, `String`, `Range` | Dùng hàm trả về `Array<T>` hoặc phương thức duyệt riêng |
| `when` trả về giá trị yêu cầu `else` | `DebuggerWhen.cpp:193-200`, không kiểm tra exhaustiveness cho `enum` | Luôn thêm nhánh `else` |
| Không có module namespace riêng | `@import` gộp chung symbol table (`DebuggerAnnotations.cpp:245-248`) | Đặt tên class/hàm tránh trùng giữa các module |
| Chưa có `@mustUse` và cảnh báo unused | Không có annotation/warning trong `ParserContext.hpp` | Kiểm tra thủ công giá trị trả về `Bool` của hàm quan trọng |
| Chưa có `Duration`, `Async/Promise`, test runner | Không tồn tại trong `src/frontend/libs/` | Dùng `Int` milliseconds; chạy test bằng `assert` |
| `Date` chưa hỗ trợ timezone riêng | Dùng `localtime_s`/`localtime_r` | Xử lý timezone ở host nếu cần |

## 2. Lỗi / hạn chế trong `std/json` (`src/frontend/libs/json.cpp`)

| Vấn đề | Bằng chứng | Trạng thái / Workaround |
|---|---|---|
| `@json` chưa hỗ trợ generic class | Kiểm tra tĩnh tại compile-time | Chỉ gắn `@json` cho class cụ thể |
| `Json -> @json class` có thể ném ngoại lệ lúc chạy | Tự gọi `jsonToClass<T>` khi chuyển đổi ngầm | Trường bắt buộc (`T`) thiếu/sai kiểu sẽ ném ngoại lệ; dùng `T?` nếu có thể vắng mặt (tự đặt `null`) |
| `Json.decodeFromString<T>` chưa hỗ trợ đầy đủ `Map`, `Set`, `Enum` ở gốc | Chỉ đã mở rộng cho object, `Array<T>`, `Json`, primitive (`Int`, `Float`, `Bool`, `String`) | Dùng `Json.parse` hoặc bọc trong `@json class` |
| Không dùng default value của class khi thiếu field JSON | Không gọi constructor; lỗi thiếu trường non-nullable nay ghi rõ tên trường, tên class, kiểu mong đợi (`json_regression.atl`) | Khai báo trường có thể thiếu là nullable (`T?`) hoặc đảm bảo JSON có đủ key |
| Class generic tự định nghĩa không có `memberIdOffset` | `ACompiler.cpp:998-1007` | Dùng class cụ thể thay vì generic DTO khi decode JSON |

## 3. Hạn chế cầu nối Native & Runtime

- Cầu nối JS/WASM (`JSFunction.hpp`) và Python (`PYFunction.hpp`) chưa chuyển đổi được callback `Function` và `Enum`.
- `AVM::run()` chỉ in stack trace ra `stderr`, chưa trả về cấu trúc danh sách frame lỗi cho host.
- Chưa có VM snapshot, breakpoint/debugger callback hooks, hot reload, hoặc hủy thực thi bất đồng bộ từ luồng khác.
