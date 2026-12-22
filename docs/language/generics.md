# Generics

Autolang hỗ trợ class generic, hàm generic, ràng buộc kiểu và generic lồng nhau (tham chiếu source `043d51c`).

## Generic class và Generic function

```kotlin
class Box<T>(val item: T) {
    fun getItem(): T = item
}

fun <T> identity(x: T): T = x

fun <A, B> makePair(a: A, b: B): Pair<A, B> = Pair(a, b)
```

Suy luận kiểu generic hoạt động khi đối số đã đủ thông tin kiểu.

## Ràng buộc kiểu (Constraint)

Hỗ trợ cả hai cú pháp `<T extends Base>` và `<T: Base>`.

```kotlin
class Container<T: Animal>() {
    val value: T = T()
    fun sound(): String = value.sound()
}

fun <T: Animal> playSound(item: T): String = item.sound()
```

## Generic lồng nhau

Hỗ trợ lồng các kiểu generic như `Array<Array<T>>`, `Map<K, Array<V>>` (giới hạn độ sâu lồng nhau là 16).

## Giới hạn

- `@json` chưa hỗ trợ generic class.
- Class generic tự định nghĩa không có `memberIdOffset`, không dùng làm DTO trực tiếp khi decode JSON (`Json.decodeFromString<T>`).
- Chưa hỗ trợ generic function bên trong class generic như ghi chú trong `tests/correctness/basic/generics.atl`.
- `enum` không hỗ trợ generic.
- Extension function trên generic class tự định nghĩa còn ở mức hỗ trợ một phần (`PARTIAL`).
