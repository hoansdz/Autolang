# `String`, `Char` và `StringBuilder`

Các kiểu chuỗi và ký tự đều nằm trong `stdlib` (auto-import) (tham chiếu source `043d51c`, `stdlib_string.hpp`, `stdlib_primitives.hpp`, `stdlib_functions.hpp`).

## So sánh thứ tự `String`

Autolang **không** hỗ trợ `<`, `<=`, `>`, `>=` trực tiếp trên `String`. Luôn dùng `compareTo`:

```kotlin
if (a.compareTo(b) < 0) {
    println("${a} < ${b}")
}
```

Chữ ký: `fun compareTo(other: String, ignoreCase: Bool = false): Int`.

## `String`

- Kích thước và truy cập: `size`/`length`, `byteSize`/`byteLength`, `isEmpty`/`isNotEmpty`, `isBlank`/`isNotBlank`, `String?.isNullOrEmpty`, `String?.isNullOrBlank`, `get`/`at`/`elementAt`/`charAt`, `first`/`last`, `firstOrNull`/`lastOrNull`, `indices`, `lastIndex`.
- Cắt và tách: `substr`/`substring`/`slice`, `substringBefore`/`After`/`BeforeLast`/`AfterLast`, `take`/`takeLast`, `drop`/`dropLast`, `removePrefix`/`removeSuffix`/`removeSurrounding`/`removeRange`, `split`, `lines`, `chunked`, `windowed`, `reversed`, `repeat`.
- Tìm kiếm và thay thế: `contains`/`includes`, `indexOf`/`find`, `lastIndexOf`/`rfind`, `startsWith`, `endsWith`, `replace`/`replaceAll`/`replaceFirst`/`replaceFirstChar`/`replaceRange`, `regionMatches`, `commonPrefixWith`, `commonSuffixWith`, `contentEquals`.
- Định dạng và chuyển đổi: `trim`/`strip`/`trimStart`/`trimEnd`/`trimIndent`/`trimMargin`, `padStart`/`padEnd`, `toLowerCase`/`toLower`/`lowercase`, `toUpperCase`/`toUpper`/`uppercase`, `capitalize`, `decapitalize`, `toInt`/`toIntOrNull`, `toFloat`/`toFloatOrNull`, `toBool`/`toBoolOrNull`, `toChar`/`toCharOrNull`, `toList`/`toCharArray`, `toByteArray`, `toBinaryString`, `toString`.
- Kiểm tra ký tự: `isDigit`, `isLetter`, `isLetterOrDigit`, `isWhitespace`, `isUpperCase`, `isLowerCase`.
- Hàm bậc cao: `filter`, `filterNot`, `filterIndexed`, `takeWhile`, `dropWhile`, `takeLastWhile`, `dropLastWhile`, `map`, `mapIndexed`, `fold`, `runningFold`/`scan`, `reduce`, `runningReduce`, `any`, `all`, `none`, `count`, `indexOfFirst`, `indexOfLast`, `forEach`, `forEachIndexed`, `onEach`, `onEachIndexed`, `partition`, `zip`, `zipWithNext`, `associate`, `associateBy`, `associateWith`, `groupBy`, `distinct`, `maxOrNull`, `minOrNull`, `join`.

## `Char`

- Chuyển đổi: `Char.parse(s)`, `Char.parseOrNull(s)`, `toString`, `code`/`toInt`, `toChar`, `digitToInt`, `digitToIntOrNull`, `uppercaseChar`, `lowercaseChar`, `uppercase`, `lowercase`.
- Kiểm tra và so sánh: `isDigit`, `isLetter`, `isLetterOrDigit`, `isWhitespace`, `isUpperCase`, `isLowerCase`, `compareTo(other: Char): Int`, `equals(other: Char): Bool`.

## `StringBuilder`

Khởi tạo trực tiếp `StringBuilder(content: String = "")` hoặc dùng builder `buildString { |sb| ... }`.

- Thêm/sửa: `append` (hỗ trợ toán tử `+`), `appendLine`, `appendRange`, `insert`, `delete`, `deleteAt`/`deleteCharAt`, `replace`, `set`/`setCharAt`, `reverse`, `clear`, `setLength`.
- Đọc/tìm kiếm: `length`, `lastIndex`, `isEmpty`, `isNotEmpty`, `get`, `substring`, `indexOf`, `lastIndexOf`, `contains`, `startsWith`, `endsWith`, `toString`.
