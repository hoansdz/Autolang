# Lambda và Closure

Autolang hỗ trợ hàm ẩn danh, closure bắt biến và function type (tham chiếu source `043d51c`).

## Cú pháp lambda

Lambda trong Autolang dùng dấu `|param|`, **không** dùng cú pháp `{ param -> ... }` kiểu Kotlin.

```kotlin
val add = { |a: Int, b: Int| a + b }
val empty = { || 42 }
val explicit = { |x: Int| -> { x + 10 } }
```

## Closure và biến captured

Biến bên ngoài được tự động boxing khi bị bắt (capture) bởi closure. Khi biến `var` ở phạm vi ngoài thay đổi, closure đọc giá trị mới nhất.

```kotlin
var x = 500
val snapshot = { || x }
x = 999
assert(snapshot() == 999)
```

Closure bên trong method có thể truy cập `this`, thuộc tính, biến cục bộ và biến `static`.

## Function type

Khai báo kiểu hàm theo dạng `(ParamTypes) -> ReturnType`:

```kotlin
fun makeAdder(x: Int): (Int) -> Int {
    return { |y| x + y }
}

val outer: (Int) -> ((Int) -> Int) = { |b| { |c| b + c } }
```

Hỗ trợ `typealias` cho function type: `typealias IntToString = (Int) -> String`.

## Trailing closure

Khi tham số cuối cùng là function type, có thể đặt lambda ra ngoài ngoặc đơn hoặc bỏ ngoặc đơn nếu là tham số duy nhất.

```kotlin
fun apply(a: Int, b: Int, op: (Int, Int) -> Int): Int = op(a, b)

val res = apply(1, 2) { |a, b| a + b }
val active = monitors.filter { |m| m.enabled }
```
