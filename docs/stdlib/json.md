# `std/json`

Cần khai báo `@import("std/json")` trước khi sử dụng (tham chiếu source `043d51c`, `src/frontend/libs/json.cpp`).

## Annotation `@json`

Gắn `@json` cho class cụ thể để kiểm tra tĩnh tính hợp lệ JSON và bật chuyển đổi hai chiều `@json class <-> Json`:

- Từ khóa `json` chỉ có ngữ cảnh sau `@`; tên biến `json` vẫn hợp lệ.
- Mọi trường (kể cả trường kế thừa) phải thuộc `Int`, `Float`, `Bool`, `String`, `Json`, class khác có `@json`, hoặc nullable / `Array<T>` / `Map<String, T>` / `Set<T>` chứa kiểu hợp lệ đệ quy.
- Chưa hỗ trợ generic class.
- `@json class -> Json` tự gọi `Json.fromObject` (không qua chuỗi trung gian).
- `Json -> @json class` tự gọi `jsonToClass<T>` (có thể ném lỗi runtime nếu thiếu trường non-nullable hoặc sai kiểu; trường `T?` tự đặt `null`).

## API chính

- `Json.parse(text: String): Json` (extension: `String.parseJson(): Json`)
- `Json.fromObject(value: Any): Json`
- `Json.decodeFromString<T>(text: String): T` (cũng có `decodeFromString<T>(text)` và `String.decodeJson<T>()`)
- `Json.decodeArrayFromString<T>(text: String): Array<T>` (cũng có `decodeArrayFromString<T>(text)` và `String.decodeJsonArray<T>()`)
- `jsonToClass<T>(json: Json): T`, `jsonToArrayClass<T>(json: Json): Array<T>`
- `Json.decodeTo<T>(json: Json): T`, `Json.decodeArrayTo<T>(json: Json): Array<T>`
- `Json.encodeToString(value, indent: Int = -1): String` (overload cho `Array<T>`, `Map<K, V>`, `Set<T>`, `String`, `Int`, `Float`, `Bool`, `Json`, `Any`; cũng có hàm top-level `encodeToString`)
- `Json.stringify(indent: Int): String` và `Json.toString(): String`
- Truy cập trường: `has`, `get`, `keys`, `remove`/`delete`/`erase`/`removeField`, `removeAt`, `clear`/`reset`, `clone`/`copy`, `nullValue`
- Kiểm tra kiểu: `isObject`, `isArray`, `isString`, `isNumber`, `isInt`, `isFloat`, `isBool`, `isNull`
- Đọc giá trị: `asString`, `asInt`, `asFloat`, `asBool`, `toIntArray`, `toFloatArray`, `toBoolArray`, `toStringArray`, `toJsonArray`, `getString`/`getInt`/`getFloat`/`getBool`/`getArray`/`getObject`, `optString`/`optInt`/`optFloat`/`optBool`

```kotlin
@import("std/json")

@json
class FocusSession(val task: String, val mode: String, val note: String?)

val items = Json.decodeArrayFromString<FocusSession>(raw)
val pretty = Json.encodeToString(items, 2)
```

## Hành vi lỗi và giới hạn

- Lỗi cú pháp giữ nguyên chi tiết từ parser (`JSON Parse Error: ...`).
- `encodeToString` và `stringify` đã bọc `try/catch` quanh `j.dump(...)` để chuyển lỗi UTF-8/JSON sang ngoại lệ VM.
- Trường lạ trong JSON bị bỏ qua im lặng.
- Lỗi thiếu trường non-nullable nêu rõ tên trường, tên class và kiểu mong đợi; trường nullable (`T?`) tự đặt `null`.
- `Json.decodeFromString<T>` hỗ trợ gốc object, `Array<T>`, `Json` và primitive (`Int`, `Float`, `Bool`, `String`). Chưa hỗ trợ đầy đủ `Map`, `Set`, `Enum` ở gốc.
- Không gọi constructor khi decode nên **không** áp dụng default value của class cho trường bị thiếu.
- Class generic tự định nghĩa chưa hỗ trợ decode JSON / `@json`.
- Lỗi còn tồn tại: `get_field`, `get_index`, `to_json_array`, `clone` gán `args[0]->type` thay vì `DefaultClass::jsonClassId`.
