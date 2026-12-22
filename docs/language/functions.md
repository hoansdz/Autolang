# Hàm (Functions)

Tài liệu mô tả cách khai báo và gọi hàm trong Autolang (tham chiếu source `043d51c`).

## Khai báo cơ bản

Hỗ trợ thân khối `{ ... }` và thân biểu thức `=`.

```kotlin
fun add(a: Int, b: Int): Int {
    return a + b
}

fun double(x: Int): Int = x * 2
```

## Default parameter và Named argument

Tham số mặc định và truyền đối số theo tên hoạt động cho cả hàm và constructor (primary/secondary).

```kotlin
fun calculate(a: Int, b: Int = 5, c: Int = 10): Int = a + b * c

val r1 = calculate(2, c = 20)
val r2 = calculate(c = 3, a = 1, b = 2)
```

Quy tắc:
- Không được đặt positional argument sau named argument.
- Lưu ý với JSON: `Json.decodeFromString<T>` không gọi constructor nên không áp dụng default value của class khi thiếu trường JSON.

## Function overloading

Hỗ trợ nhiều hàm cùng tên khác danh sách/kiểu tham số.

## Extension function

Cho phép mở rộng hàm thường, hàm tĩnh (`static fun`) và hàm generic trên class có sẵn hoặc class tự định nghĩa, kể cả receiver nullable (`fun String?.isNullOrEmpty(): Bool`).

```kotlin
fun String.exclaim(): String = this + "!"
fun ExtPoint.sum(): Int = this.x + this.y
static fun ExtPoint.createDefault(): ExtPoint = ExtPoint(0, 0)
```

Trạng thái: `PARTIAL` (chưa đầy đủ hoàn toàn cho một số trường hợp trên generic class).

## Giới hạn

- Không cho phép khai báo `fun` lồng bên trong `fun`. Mọi hàm phụ phải đặt ở top-level hoặc trong class.
- Chưa có annotation `@mustUse` hoặc cảnh báo bỏ qua giá trị trả về. Cần kiểm tra thủ công giá trị `Bool` trả về từ các hàm quan trọng.
