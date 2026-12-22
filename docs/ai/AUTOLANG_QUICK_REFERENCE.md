# Autolang Quick Reference

Tài liệu rút gọn tối đa cho AI Coding Agent (source `043d51c`).

## Cú pháp dễ nhầm
- Lambda: `{ |x| expr }` (KHÔNG dùng `{ x -> expr }`)
- Elvis: `a ?: b` hoặc `a ?? b`
- Safe call: `a?.b`, non-null assert: `a!`
- Kế thừa / ghi đè: `class B extends A`, `@override`
- Import: `@import("std/json")`, `@import("./local.atl")`
- Không có: `interface`, `abstract`, `data class`, `fun` trong `fun`, `String < String`, `Duration`, `Async/Promise`

## Idioms ngắn gọn
- Biến & suy luận kiểu: `val x = 10`, `var y = 0` (khai báo kiểu chỉ khi cần: `var s: String? = null`, `val arr: Array<Item> = []`)
- Vòng lặp: `for (item in items)`, `for (k, v in map)`, `for (i in 0 until arr.size())`
- Collection: `.filter { |x| ... }`, `.map { |x| ... }`, `.find { |x| ... }`, `.sumOf { |x| ... }`, `.joinToString(",")`, `.sortedBy { |x| ... }`, `.groupBy { |x| ... }`
- Property access: truyền trực tiếp `fn(obj.a, obj.b)`, `obj.arr[0].prop = v`, `getObj().prop`
- JSON (`@import("std/json")`):
  - Annotation `@json` (từ khóa ngữ cảnh sau `@`, biến `json` vẫn dùng bình thường): chỉ cho class cụ thể, kiểm tra tĩnh mọi trường (kể cả kế thừa), tự chuyển đổi hai chiều `@json class <-> Json` (`Json.fromObject` / `jsonToClass<T>`).
  - Decode gốc hỗ trợ object, `Array<T>`, `Json`, primitive (`Int`, `Float`, `Bool`, `String`): `Json.decodeFromString<T>(text)`, `Json.decodeArrayFromString<MyClass>(text)`.
  - Encode trực tiếp (có `indent: Int = -1`): `save(Json.encodeToString(data))`, `Json.encodeToString(data, 2)`.
  - Lỗi cú pháp giữ chi tiết (`JSON Parse Error: ...`); lỗi thiếu trường non-nullable ghi rõ tên trường, tên class và kiểu mong đợi; trường nullable (`T?`) tự đặt `null`.
- Chuỗi: `a.compareTo(b) < 0` (không dùng `a < b`), `x.toString()` (không dùng `x + ""`)
- Smart cast: dùng `if (x != null) { ... }` hoặc `x?.prop` (`assert(x != null)` không smart-cast)
- `when` trả về giá trị: luôn có nhánh `else -> ...`

## Module chuẩn
- Auto-import: `stdlib`, `std/bytes` (Base64/Hex/UTF-8), `std/file`
- Manual import: `std/json`, `std/math` (có `Math.random`), `std/date`, `std/time`, `std/regex`, `std/http`, `std/vm`
