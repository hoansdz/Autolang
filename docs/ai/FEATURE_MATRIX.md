# Ma trận tính năng Autolang (Feature Matrix)

Phiên bản đã phát hành: NPM `autolang-compiler@0.0.36`, Golang `github.com/hoansdz/autolang-compiler@v0.0.3`.
Phiên bản kiểm tra nguồn: `D:\code\AutolangC`, **166/166 test passed** + `test_at_json.atl` + `audit_verify.atl`.

## 1. Hệ thống kiểu & Tính năng ngôn ngữ

| Feature | Status | Syntax/API | Test | Documentation | Action |
|---|---|---|---|---|---|
| Type inference | SUPPORTED | `val x = 1`, `val s = "hi"` | `block_inference.atl`, `closure_inference.atl` | Cần cập nhật | Giảm khai báo kiểu thừa |
| Explicit type | SUPPORTED | `val x: Int = 1` | Toàn bộ test suite | Đầy đủ | Giữ nguyên |
| Generic class | SUPPORTED | `class Box<T>(val v: T)` | `generics.atl` | Cần cập nhật | Bổ sung ví dụ |
| Generic function | SUPPORTED | `fun <T> id(x: T): T` | `generic_member_function.atl` | Cần cập nhật | Bổ sung ví dụ |
| Generic constraint | SUPPORTED | `<T: Base>` / `<T extends Base>` | `generic_bound_*.atl` | Cần cập nhật | Ghi rõ cú pháp |
| Nested generic | SUPPORTED | `Array<Array<T>>`, `Map<K, Array<V>>` | `generics.atl` | Cần cập nhật | Ghi giới hạn depth 16 |
| Nullable type | SUPPORTED | `T?`, `String?`, `Int?` | `null_access.atl` | Đầy đủ | Giữ nguyên |
| Null safety | SUPPORTED | Kiểm tra compile-time, toán tử `!` | `null_access.atl`, `runtime_null_assertion.atl` | Đầy đủ | Ghi lưu ý `assert` không smart-cast |
| Safe call | SUPPORTED | `obj?.prop`, `obj?.method()` | `optional_access.atl` | Đầy đủ | Giữ nguyên |
| Elvis operator | SUPPORTED | `a ?: b`, `a ?? b` | `elvis_control_flow.atl` | Đầy đủ | Ghi nhận hỗ trợ cả 2 ký hiệu |
| Smart cast | SUPPORTED | `if (x != null)`, `while`, `when`, `&&`/`\|\|` | `IfNode.cpp` | Thiếu tài liệu | Tài liệu hóa |
| Type checking | SUPPORTED | `x is T`, `x !is T` | `not_is_not_in.atl` | Đầy đủ | Giữ nguyên |
| Type conversion | SUPPORTED | `as`, `as?`, `toInt()`, `toFloat()`, `toString()` | `runtime_cast_invalid.atl` | Cần cập nhật | Ghi rõ cấm cast trực tiếp `Int -> Bool` |
| Numeric promotion | SUPPORTED | `Int + Float -> Float` | `BinaryNode.cpp` | Thiếu tài liệu | Tài liệu hóa |
| Type alias | SUPPORTED | `typealias Name<T> = ...` (top-level) | `typealias.atl`, `class_alias.atl` | Thiếu tài liệu | Tài liệu hóa |
| Function type | SUPPORTED | `(T) -> R`, `(Int, T) -> R` | `functional.atl` | Cần cập nhật | Bổ sung ví dụ |
| Higher-order function | SUPPORTED | Trailing closure | `functional.atl` | Cần cập nhật | Bổ sung ví dụ |
| Lambda | SUPPORTED | `{ \|x\| expr }`, `(x: Int) -> expr` | `closures.atl`, `audit_verify.atl` | SUPPORTED_AI_MISUSED | Nhấn mạnh cú pháp `\|x\|` khác Kotlin |
| Closure / captured var | SUPPORTED | Tự động boxing biến captured | `closures.atl`, `closure_mutate.atl` | Cần cập nhật | Bổ sung ví dụ |
| Enum | SUPPORTED | `enum Status { OK, FAIL }` | `enum.atl` | Cần cập nhật | Ghi giới hạn không generic/extends |
| Interface | NOT_SUPPORTED | Không có keyword | - | `llms.txt` đã ghi | Không dùng trong hướng dẫn |
| Abstract class | NOT_SUPPORTED | Không có keyword | - | - | Chỉ có error code dự phòng |
| Inheritance | SUPPORTED | `class Sub extends Base` | `override.atl` | Đầy đủ | Ghi rõ đơn kế thừa |
| Override | SUPPORTED | `@override`, `@no_override` | `override.atl` | Đầy đủ | Giữ nguyên |
| Data class keyword | NOT_SUPPORTED | Dùng `class Name(val ...)` | - | - | Không dùng keyword `data` |
| Default parameter | SUPPORTED | `fun f(x: Int = 1)` | `named_arguments.atl` | Cần cập nhật | Ghi lưu ý JSON decode chưa dùng default |
| Named argument | SUPPORTED | `f(url = m.url, name = m.name)` | `named_arguments.atl`, `audit_verify.atl` | Cần cập nhật | Cấm positional sau named |
| Function overloading | SUPPORTED | Cùng tên khác tham số | `stdlib_array.hpp` | Đầy đủ | Giữ nguyên |
| Extension function | PARTIAL | `fun Type.fn()`, `fun Type?.fn()` | `extension.atl` | Cần cập nhật | Chưa đầy đủ trên generic class |
| Nested function (`fun` in `fun`) | NOT_SUPPORTED | Bị từ chối compile-time | `audit_verify.atl` | Thiếu tài liệu | Đã ghi vào Known Limitations |
| String ordering (`<`, `>`, `<=`, `>=`) | NOT_SUPPORTED | Dùng `a.compareTo(b) < 0` | `audit_verify.atl` | Đã biết ở WebOS | Đã ghi vào Known Limitations |

## 2. Collection API (`Array<T>`, `Map<K, V>`, `Set<T>`)

| Method | `Array<T>` | `Map<K, V>` | `Set<T>` | Status |
|---|---|---|---|---|
| `map` | Có | Có | Có | SUPPORTED |
| `filter` | Có | Có | Có | SUPPORTED |
| `reduce` | Có | Không | Không | SUPPORTED (Array) |
| `fold` | Có | Không | Không | SUPPORTED (Array) |
| `find` | Có (`T?`) | Không | Không | SUPPORTED (Array) |
| `findIndex` | Có | Không | Không | SUPPORTED (Array) |
| `indexOf` | Có | Không | Không | SUPPORTED (Array) |
| `contains` | Có | Có (key) | Có | SUPPORTED |
| `any` | Có | Có | Có | SUPPORTED |
| `all` | Có | Có | Có | SUPPORTED |
| `none` | Có | Có | Có | SUPPORTED |
| `count` | Có | Có | Có | SUPPORTED |
| `first` / `firstOrNull` | Có | Không | Có | SUPPORTED (Array/Set) |
| `last` / `lastOrNull` | Có | Không | Không | SUPPORTED (Array) |
| `take` / `takeLast` | Có | Không | Không | SUPPORTED (Array) |
| `drop` / `dropLast` | Có | Không | Không | SUPPORTED (Array) |
| `slice` | Có | Không | Không | SUPPORTED (Array) |
| `sorted` | Có | Không | Có | SUPPORTED (Array/Set) |
| `sortedBy` | Có | Không | Không | SUPPORTED (Array) |
| `reversed` | Có | Không | Không | SUPPORTED (Array) |
| `distinct` | Có | Không | Có | SUPPORTED (Array/Set) |
| `groupBy` | Có | Không | Có | SUPPORTED (Array/Set) |
| `associate` | Có | Không | `associateBy` | SUPPORTED (Array) |
| `sum` / `sumOf` | Có | Không | Có | SUPPORTED (Array/Set) |
| `min` / `max` | Có | Không | Có | SUPPORTED (Array/Set) |
| `joinToString` | Có (5 overload) | Không | Có (5 overload) | SUPPORTED (Array/Set) |
| `forEach` | Có | Có | Có | SUPPORTED |
| `forEachIndexed` | Có | Không | Không | SUPPORTED (Array) |

## 3. JSON, Stdlib, Diagnostics, Module & Runtime

| Feature | Status | Syntax/API | Test | Documentation | Action |
|---|---|---|---|---|---|
| `@json` annotation | SUPPORTED | `@json class User(...)` (từ khóa ngữ cảnh sau `@`, biến `json` vẫn hợp lệ) | `test_at_json.atl` | Đã cập nhật | Kiểm tra tĩnh thành viên (kể cả kế thừa), không hỗ trợ generic class; tự động chuyển đổi hai chiều với `Json` |
| `Json.decodeArrayFromString<Class>` | SUPPORTED | `Json.decodeArrayFromString<T>(s)` | `audit_verify.atl`, `json_regression.atl` | Đã cập nhật | Giữ chi tiết lỗi cú pháp (`JSON Parse Error: ...`), truyền `elemClassId` |
| `Json.decodeFromString<Class>` | SUPPORTED | `Json.decodeFromString<T>(s)` | `audit_verify.atl`, `json_regression.atl` | Đã cập nhật | Lỗi thiếu trường non-nullable ghi rõ tên trường, tên class, kiểu mong đợi; trường nullable (`T?`) tự đặt `null` |
| `Json.decodeFromString<Primitive/Array/Json>` | SUPPORTED | `Json.decodeFromString<Int/Float/Bool/String/Json/Array<T>>(s)` | `json_regression.atl` | Đã cập nhật | `Json.decodeFromString<T>` và `jsonToClass<T>` đã hỗ trợ gốc primitive, `Json`, `Array<T>` |
| `Json.decodeFromString<Map/Set/Enum>` | NOT_SUPPORTED / PARTIAL | Chưa có nhánh decode gốc đầy đủ cho `Map`, `Set`, `Enum` | `audit_verify.atl` | Đã cập nhật | Dùng `Json.parse` hoặc chuyển đổi qua `@json class` |
| `Json.fromObject` | SUPPORTED | `Json.fromObject(obj)` (tự gọi khi `@json class -> Json`) | `test_at_json.atl` | Đã cập nhật | Chuyển trực tiếp sang `Json` không qua chuỗi trung gian |
| `Json.decodeFromString` default value | NOT_SUPPORTED / PARTIAL | Không gọi constructor | `audit_verify.atl`, `json_regression.atl` | Đã cập nhật | Khai báo nullable (`T?`) nếu trường có thể vắng mặt |
| `Json.encodeToString` direct pass | SUPPORTED | `save(Json.encodeToString(x))` | `audit_verify.atl`, `json_regression.atl` | Đã cập nhật | Bọc `try/catch` quanh `j.dump(...)` |
| `Json.encodeToString(x, indent)` | SUPPORTED | `Json.encodeToString(x, indent: Int = -1)` / `encodeToString(x, indent: Int = -1)` | `json_regression.atl` | Đã cập nhật | Đã bổ sung tham số `indent: Int = -1` |
| `std/bytes` (Base64/Hex/UTF-8) | SUPPORTED_UNDOCUMENTED | Auto-import (`toBase64`, `fromHex`, ...) | `bytes.atl` | Thiếu tài liệu | Bổ sung vào AI Guide |
| `std/date` & `std/time` | SUPPORTED_UNDOCUMENTED | `Date`, `Time`, `measureTimeMillis` | `date.atl`, `time.atl` | Thiếu tài liệu | Không hỗ trợ timezone riêng |
| `Duration` type | NOT_SUPPORTED | Dùng milliseconds (`Int`) | - | Thiếu tài liệu | Đề xuất roadmap |
| `std/regex` | SUPPORTED_UNDOCUMENTED | `Regex`, `String.matches/replace/split` | `regex.atl` | Thiếu tài liệu | Chỉ flag icase |
| `Math.random` | SUPPORTED_UNDOCUMENTED | `Math.random()`, `Math.random(min, max)` | `math.cpp` | Thiếu tài liệu | Không có seed tùy chỉnh |
| `Async / Future / Promise` | NOT_SUPPORTED | Không có trong stdlib | - | Thiếu tài liệu | Ghi rõ đồng bộ |
| `@mustUse` / unused warnings | NOT_SUPPORTED | Chưa có annotation/warning | - | Thiếu tài liệu | Đề xuất roadmap |
| `@import` relative/nested/transitive | SUPPORTED | `@import("./file.atl")` | Toàn bộ test suite | Thiếu chi tiết | Không có namespace riêng |
| Reflection API (compiler-side) | SUPPORTED_UNDOCUMENTED | `checkScript`, `typeOf`, `scopeAt` | `tests/main.cpp` | Mâu thuẫn với `llms.txt` | Cập nhật tài liệu |
| VM timeout / opcode / memory limit | SUPPORTED | `setExecutionTimeoutMs`, `setMaxManagedMemory` | `AVM.hpp` | Đầy đủ | Giữ nguyên |
| VM snapshot / debugger hooks / hot reload | NOT_SUPPORTED | Chỉ có `AVM::restart()` và CLI log | - | Thiếu tài liệu | Roadmap |
