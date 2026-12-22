# Xử lý lỗi (Error Handling)

Autolang hỗ trợ cơ chế ngoại lệ `try` / `catch` / `finally`, `throw`, lớp `Exception` và các hàm kiểm tra tiền điều kiện trong `stdlib` (tham chiếu source `043d51c`).

## `try`, `catch`, `finally` và `throw`

- Có thể dùng `try` như câu lệnh hoặc biểu thức trả về giá trị.
- `finally` luôn chạy sau `try`/`catch` (ngay cả khi có `return` hoặc `throw`; `return` trong `finally` sẽ ghi đè giá trị trả về trước đó).
- Compiler kiểm tra lỗi đặt `catch` sau nhánh catch-all.

```kotlin
class CustomException extends Exception {
    constructor(msg: String) {
        super(msg)
    }
}

try {
    throw CustomException("Failure")
} catch (e) {
    assert(e is CustomException)
    println(e.message)
} finally {
    println("Cleanup")
}
```

## Lớp `Exception`

Khai báo trong `stdlib_core_types.hpp`:

```kotlin
class Exception(val message: String)
```

Có thể kế thừa `Exception` để định nghĩa ngoại lệ tùy chỉnh với thuộc tính bổ sung.

## Các hàm tiền điều kiện (auto-import)

Khai báo trong `stdlib_functions.hpp`:

- `require(condition: Bool, message: String = "Requirement failed.")`
- `check(condition: Bool, message: String = "Check failed.")`
- `requireNotNull<T>(value: T?, message: String = "Required value was null."): T`
- `checkNotNull<T>(value: T?, message: String = "Required value was null."): T`
- `assert(condition: Bool, message: String = "Assertion failed")`
- `error(message: String)`
- `TODO(reason: String = "An operation is not implemented.")`

Lưu ý: `assert(x != null)` không thực hiện smart cast. Dùng `if (x != null)` hoặc safe call `x?.prop`.
