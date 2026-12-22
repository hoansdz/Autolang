# Hệ thống kiểu dữ liệu

Autolang là ngôn ngữ kiểu tĩnh có suy luận kiểu và kiểm tra null lúc biên dịch (tham chiếu source `043d51c`).

## Suy luận kiểu và kiểu tường minh

- Compiler suy luận kiểu cho biến, closure, khối lệnh và generic.
- Chỉ bắt buộc ghi kiểu tường minh khi không đủ ngữ cảnh (ví dụ khởi tạo `null` hoặc mảng rỗng).

```kotlin
val x = 10
val s = "hello"
var err: String? = null
val items: Array<Item> = []
```

## Kiểu nguyên thủy

Các kiểu lõi gồm `Int`, `Float`, `Bool`, `Char`, `String`, `Bytes`, `Any`, `Void`, `Null`.

Các bí danh hấp thụ tên kiểu phổ biến đã được khai báo sẵn trong `stdlib` (ví dụ `Double`/`Number` -> `Float`, `Integer`/`Long`/`Byte`/`Short` -> `Int`, `Boolean` -> `Bool`, `Character` -> `Char`, `Str` -> `String`, `Object` -> `Any`, `Nothing` -> `Void`).

## Nullability, Safe call và Elvis

- Thêm `?` sau kiểu để cho phép `null`: `String?`, `Int?`.
- Safe call: `obj?.prop`, `obj?.method()`.
- Elvis: hỗ trợ cả hai ký hiệu `a ?: b` và `a ?? b`.
- Non-null assertion: `a!` (có thể ném lỗi runtime nếu `a` là `null`).

## Smart cast

Compiler tự động thu hẹp kiểu sau khi kiểm tra null hoặc kiểu trong `if`, `while`, `when`, biểu thức `&&`/`||` và guard clause.

```kotlin
val found = items.find { |m| m.name == "A" }
if (found != null) {
    println(found.name)
}
```

Lưu ý: `assert(found != null)` không thực hiện smart cast. Dùng `if (found != null)` hoặc `found?.name`.

## Kiểm tra và ép kiểu (`is`, `!is`, `as`, `as?`)

- `x is T` và `x !is T` kiểm tra kiểu lúc chạy.
- `as` ép kiểu (lỗi runtime nếu không hợp lệ), `as?` ép kiểu an toàn trả về `T?`.
- Chuyển đổi tường minh giữa các kiểu nguyên thủy dùng `toInt()`, `toFloat()`, `toString()`, `toChar()`.
- Không cho phép cast trực tiếp `Int` sang `Bool`.

## Nâng kiểu số học (Numeric promotion)

Trong biểu thức số học hỗn hợp, `Int` được nâng lên `Float` (ví dụ `Int + Float -> Float`).

## `typealias`

Khai báo ở top-level, hỗ trợ kiểu nguyên thủy, class, generic, nullable, function type và chuỗi alias.

```kotlin
typealias UserId = Int
typealias IntList = Array<Int>
typealias NullableInt = Int?
typealias IntToString = (Int) -> String
```
