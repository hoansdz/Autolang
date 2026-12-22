# Cú pháp cơ bản

Tài liệu tham chiếu cú pháp nền tảng của Autolang (tham chiếu source `043d51c`).

## Biến và hằng

- `val` (hỗ trợ cả `let`, `const` làm bí danh trong lexer): biến chỉ gán một lần.
- `var`: biến có thể gán lại.
- `lateinit`: trì hoãn khởi tạo cho biến không rỗng.
- Dấu chấm phẩy `;` là tùy chọn.

```kotlin
val name = "Autolang"
var count = 0
count = count + 1
```

## Điều khiển luồng

- `if` / `else if` / `else` (dùng được như câu lệnh hoặc biểu thức).
- `while (condition) { ... }`.
- `for (init; cond; step) { ... }` và `for (item in iterable) { ... }`.
- `break`, `continue`, `return`.
- Range hỗ trợ `a..b`, `a until b` và `step`.

```kotlin
for (i in 0 until 5) {
    if (i == 2) { continue }
    println(i)
}
```

## Biểu thức `when`

Hỗ trợ dạng có đối tượng (`when (x)`) và không đối tượng (`when { ... }`), kiểm tra `in`, `!in`, `is`, `!is` và điều kiện boolean. Dạng không ngoặc đơn cũng được hỗ trợ.

```kotlin
val label = when (score) {
    in 90..100 -> "A"
    in 80..89 -> "B"
    else -> "C"
}
```

Lưu ý: Khi `when` trả về giá trị, bắt buộc có nhánh `else` (compiler không kiểm tra exhaustiveness cho `enum`).

## Toán tử

- Số học: `+`, `-`, `*`, `/`, `%`.
- So sánh: `==`, `!=`, `<`, `<=`, `>`, `>=`.
- Logic: `&&` (`and`/`AND`), `||` (`or`/`OR`), `!` (`not`/`NOT`).
- Kiểm tra kiểu và tập hợp: `is`, `!is`, `in`, `!in`.
- Null safety: `?.` (safe call), `?:` hoặc `??` (elvis), `!` (non-null assert).
- Hỗ trợ nạp chồng toán tử qua `@operator` / `operator fun`.

Giới hạn: Không hỗ trợ `<`, `<=`, `>`, `>=` trực tiếp trên `String`. Dùng `a.compareTo(b) < 0`.

## Chuỗi thô (Raw string) và nội suy

Chuỗi thô dùng ba dấu ngoặc kép `"""..."""`. Ký tự `\` không được xử lý thành escape sequence, dấu `"` không cần escape, hỗ trợ nhiều dòng và nội suy bằng `$name` hoặc `${expr}`. Dấu `$` đứng cuối không đi kèm định danh hợp lệ được giữ nguyên.

```kotlin
val dir = "home"
val path = """C:\$dir\file.txt"""
val msg = """Sum: ${1 + 2}"""
```

## Chú thích (Comment)

- Chú thích một dòng: `// ...`
- Chú thích nhiều dòng: `/* ... */`
