# `std/regex`

Cần `@import("std/regex")` (tham chiếu source `043d51c`, `src/frontend/libs/regex.cpp`).

## Khởi tạo

- `Regex(pattern: String, options: Int = 0): Regex` (hoặc `Regex.compile`, `Regex.from`)
- Extension trên chuỗi: `String.toRegex(options: Int = 0): Regex`

Sử dụng cú pháp `std::regex` chuẩn ECMAScript. Tham số `options`: bit `1` bật cờ không phân biệt hoa thường (`icase`); chưa hỗ trợ các cờ regex khác.

## Phương thức trên `Regex`

- `pattern()` / `getPattern(): String`
- `isMatch(text)` / `test` / `matches` / `match` / `containsMatchIn`: kiểm tra khớp một phần (`std::regex_search`).
- `matchEntire(text): Bool`: kiểm tra khớp toàn bộ chuỗi (`std::regex_match`).
- `find(text, startIndex: Int = 0): String`
- `findAll(text, startIndex: Int = 0): Array<String>` (bí danh: `matchAll`, `search`, `findAllMatches`)
- `replace(text, replacement: String): String` (bí danh: `replaceAll`, `sub`)
- `replace(text, transform: (String) -> String): String`
- `split(text, limit: Int = 0): Array<String>`

## Phương thức tĩnh và extension trên `String`

- Tĩnh: `Regex.isMatch(pattern, text)`, `Regex.replace(pattern, text, replacement)`, `Regex.split(pattern, text, limit = 0)`.
- Extension: `String.matches(regex)`, `String.contains(regex)`, `String.replace(regex, replacement)`, `String.split(regex, limit = 0)`.
