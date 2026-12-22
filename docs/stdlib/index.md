# Thư viện chuẩn (Standard Library)

Tổng quan các module thư viện chuẩn đã được kiểm chứng từ mã nguồn `src/frontend/libs/` (tham chiếu source `043d51c`).

## Tự động nạp (Auto-import)

Các module được đăng ký với `LibraryConfig(true)`, không cần `@import`:

| Module | Nội dung chính | Tài liệu |
|---|---|---|
| `stdlib` | `Int`, `Float`, `Bool`, `Char`, `String`, `StringBuilder`, `Array<T>`, `Map<K, V>`, `Set<T>`, `Pair`, `Triple`, `Bytes`, `Exception`, `Math` cơ bản (`PI`, `E`, `min`, `max`, `abs`, `sqrt`, `pow`, `floor`, `ceil`, `round`), `buildList`/`buildMap`/`buildSet`/`buildString`, `require`, `check`, `requireNotNull`, `checkNotNull`, `assert`, `error`, `TODO` | [string.md](./string.md), [collections.md](../language/collections.md) |
| `std/bytes` | `Bytes`, Base64, Hex, UTF-8, đọc/ghi nhị phân LE/BE | [bytes.md](./bytes.md) |
| `std/file` | `File`, `readFile`, `readLines`, `readBytes`, `writeFile`, `appendFile` | - |

## Nạp thủ công (Manual import)

Cần khai báo `@import("...")` ở đầu tệp:

| Module | Nội dung chính | Tài liệu |
|---|---|---|
| `std/json` | `@json`, `Json.parse`, `Json.fromObject`, `decodeFromString`, `decodeArrayFromString`, `encodeToString`, `stringify` | [json.md](./json.md) |
| `std/math` | Hàm lượng giác, logarit, hyperbolic, `cbrt`, `hypot`, `IEEErem`, `Math.random` | [math.md](./math.md) |
| `std/date` | `Date`, timestamp ms, định dạng, cộng trừ ngày/giờ/phút/giây, `diff` | [date-time.md](./date-time.md) |
| `std/time` | `Time.nowMs`, `nowSeconds`, `nowNanos`, `sleep`, `format`, `measureTimeMillis` | [date-time.md](./date-time.md) |
| `std/regex` | `Regex`, `isMatch`, `matchEntire`, `find`, `findAll`, `replace`, `split`, extension trên `String` | [regex.md](./regex.md) |
| `std/http` | `Http.get`, `post`, `put`, `delete`, `getAll` | - |
| `std/vm` | Điều khiển runtime VM | - |

Các tính năng chưa có trong thư viện chuẩn: `Duration`, class `Random` có seed tùy chỉnh, URL encoding, test runner (`describe`/`assertEquals`/`assertThrows`), `Async/Future/Promise/Coroutine`.
