# Class, kế thừa và Enum

Autolang hỗ trợ hướng đối tượng dựa trên `class` với đơn kế thừa (tham chiếu source `043d51c`).

## Khai báo class và constructor

Hỗ trợ cả primary constructor và secondary constructor (`constructor(...)`).

```kotlin
class Person(val name: String, val age: Int = 18) {
    fun greet(): String = "Hi, I'm ${name}"
}

class LegacyPerson {
    var name: String = ""
    constructor(name: String) {
        this.name = name
    }
}
```

- Modifier truy cập: `public`, `protected`, `private`.
- Thành viên lớp: `static val`, `static fun`.
- Chú thích giới hạn lớp: `@no_constructor`, `@no_extends`.
- Truyền thuộc tính trực tiếp (`obj.a`, `obj.arr[0].prop`, `getObj().prop`) được hỗ trợ ở mọi vị trí gọi hàm, constructor và named argument.

## Kế thừa và ghi đè

Chỉ hỗ trợ đơn kế thừa qua từ khóa `extends`. Gọi constructor lớp cha bằng `super(...)`.

```kotlin
class Animal() {
    fun sound(): String = "None"
}

class Dog extends Animal {
    constructor() {
        super()
    }
    @override
    fun sound(): String = "Go"
}
```

- `@override`: đánh dấu hàm ghi đè phương thức lớp cha.
- `@no_override`: cấm lớp con ghi đè.

Giới hạn: Không có từ khóa `interface`, `abstract class` hoặc `data class`.

## Enum

Hỗ trợ khai báo phương thức trong thân enum (ngăn cách danh sách hằng với phương thức bằng `;`).

```kotlin
enum State {
    INITIAL, RUNNING, LOADED;
    fun getName(): String = when (this) {
        INITIAL -> "INITIAL"
        RUNNING -> "RUNNING"
        LOADED -> "LOADED"
        else -> "NOTHING"
    }
}
```

Giới hạn: `enum` không hỗ trợ generic hoặc kế thừa (`extends`).

## Annotation `@json`

Khi đã `@import("std/json")`, có thể gắn `@json` lên class cụ thể để kiểm tra tĩnh tính hợp lệ JSON và bật chuyển đổi hai chiều `@json class <-> Json`:

- Từ khóa `json` chỉ có ngữ cảnh sau `@`, biến tên `json` vẫn dùng bình thường.
- Không áp dụng cho generic class.
- Mọi trường (kể cả kế thừa) phải là `Int`, `Float`, `Bool`, `String`, `Json`, class khác có `@json`, hoặc nullable / `Array<T>` / `Map<String, T>` / `Set<T>` chứa kiểu hợp lệ đệ quy.
- Chiều `@json class -> Json` tự gọi `Json.fromObject`; chiều `Json -> @json class` tự gọi `jsonToClass<T>` (có thể ném lỗi runtime nếu thiếu trường non-nullable hoặc sai kiểu; trường `T?` tự đặt `null`).
