# Autolang Agent Guide

Hướng dẫn chuẩn cho AI Coding Agent viết mã Autolang đúng, ngắn gọn và tận dụng đầy đủ tính năng của compiler/runtime hiện tại.

> Phiên bản tham chiếu: source `043d51c` (`D:\code\AutolangC`), **166/166 test passed** + `test_at_json.atl`.

---

## 1. Quy tắc cốt lõi (Đọc trước khi viết code)

1. **Lambda dùng dấu `|param|`**, KHÔNG dùng `{ param -> ... }` kiểu Kotlin:
   - Đúng: `items.filter { |m| m.enabled }`
   - Sai: `items.filter { m -> m.enabled }`
2. **Không khai báo hàm lồng bên trong hàm khác**: mọi `fun` phụ phải đặt ở top-level hoặc trong class.
3. **Không so sánh thứ tự `String` bằng `<`, `<=`, `>`, `>=`**: dùng `a.compareTo(b) < 0`.
4. **Không có `interface`, `abstract class`, `data class`, `Async/Promise`, `Duration`**: chỉ dùng `class`, `extends`, `enum`, `@override`, `@no_override`.
5. **Tận dụng hàm bậc cao và `for-in`**: tránh viết vòng lặp `while (i < arr.size())` thủ công.
6. **Dùng trực tiếp `Json.decodeArrayFromString<T>` và `Json.encodeToString`**: không tái tạo object, không cộng `+ ""`, không tạo biến trung gian không cần thiết.

---

## 2. Mẫu viết chuẩn (Problem / Recommended / Avoid / Explanation / Verified)

### 2.1. Truyền thuộc tính object vào hàm / constructor / named argument

- **Problem:** Gọi hàm hoặc khởi tạo đối tượng từ các trường của một object.
- **Recommended:** `updateMonitor(monitor.name, monitor.url)` hoặc `updateMonitor(url = monitor.url, name = monitor.name)` hoặc `FocusSession(monitor.name, monitor.url, "now")`.
- **Avoid:** Tạo biến tạm `val name = monitor.name; val url = monitor.url; updateMonitor(name, url)`.
- **Explanation:** Property access được hỗ trợ trực tiếp trong đối số hàm, named argument, constructor, phần tử mảng và giá trị trả về của hàm.
- **Verified:** `audit_verify.atl` (`testPropertyAccess`), `tests/correctness/basic/property_access_and_hof_regression.atl`.

### 2.2. Lọc và biến đổi `Array<Class>`

- **Problem:** Lọc danh sách đối tượng theo điều kiện và lấy tên hoặc tính tổng.
- **Recommended:**
  ```kotlin
  val active = monitors.filter { |m| m.enabled }
  val names = active.map { |m| m.name }.joinToString(",")
  val totalLatency = active.sumOf { |m| m.latency }
  ```
- **Avoid:** Khởi tạo `var i = 0; while (i < monitors.size()) { ... i = i + 1 }`.
- **Explanation:** `Array<T>` hỗ trợ đầy đủ `filter`, `map`, `find`, `sumOf`, `joinToString`, `any`, `all`, `none`, `count`, `groupBy`, `sortedBy`, `for-in`.
- **Verified:** `audit_verify.atl` (`testArrayClassAndLambda`), `tests/correctness/basic/property_access_and_hof_regression.atl`.

### 2.3. Deserialize JSON sang `Array<Class>` hoặc `Class`

- **Problem:** Chuyển chuỗi JSON thành danh sách object nghiệp vụ.
- **Recommended:** `return Json.decodeArrayFromString<FocusSession>(data)`
- **Avoid:** Tái tạo từng phần tử bằng vòng lặp `while` và ép kiểu `r.task + ""`.
- **Explanation:** `Json.decodeArrayFromString<T>` và `Json.decodeFromString<T>` cấp phát đúng `ClassId`, hỗ trợ object, `Array<T>`, `Json`, và các kiểu primitive (`Int`, `Float`, `Bool`, `String`) ở gốc. Lỗi cú pháp giữ nguyên chi tiết từ parser (`JSON Parse Error: ...`), lỗi thiếu trường non-nullable ghi rõ tên trường, tên class và kiểu mong đợi; trường nullable (`T?`) tự đặt `null`.
- **Verified:** `audit_verify.atl` (`testJsonDirectDecodeEncode`), `tests/correctness/stdlib/json_regression.atl`.
- **Lưu ý giới hạn:** Trường non-nullable bị thiếu vẫn ném lỗi ngay cả khi class có default value (chưa gọi constructor khi decode).

### 2.4. Serialize JSON truyền thẳng vào hàm

- **Problem:** Mã hóa object/array thành JSON rồi lưu hoặc gửi đi.
- **Recommended:** `save(Json.encodeToString(items))` hoặc `Json.encodeToString(items, 2)` khi cần thụt đầu dòng.
- **Avoid:** `val payload: String = Json.encodeToString(items); save(payload)`
- **Explanation:** `Json.encodeToString` và `encodeToString` hỗ trợ tham số `indent: Int = -1`, đã bọc `try/catch` quanh `j.dump(...)` để chuyển lỗi UTF-8/JSON sang ngoại lệ VM.
- **Verified:** `audit_verify.atl` (`testJsonDirectDecodeEncode`), `tests/correctness/stdlib/json_regression.atl`.

### 2.5. Annotation `@json` và chuyển đổi hai chiều `@json class <-> Json`

- **Problem:** Khai báo class dữ liệu trao đổi trực tiếp với `Json` và kiểm tra tính hợp lệ ngay lúc biên dịch.
- **Recommended:** Gắn `@json` cho class cụ thể (khi đã `@import("std/json")`). Từ khóa `json` chỉ có ngữ cảnh sau `@`, tên biến `json` vẫn dùng bình thường.
- **Quy tắc tĩnh (compile-time):**
  - Chỉ áp dụng cho class cụ thể (chưa hỗ trợ generic class).
  - Mọi thành viên kể cả trường kế thừa phải là `Int`, `Float`, `Bool`, `String`, `Json`, class khác có `@json`, hoặc nullable / `Array<T>` / `Map<String, T>` / `Set<T>` chứa kiểu hợp lệ đệ quy.
- **Chuyển đổi hai chiều:**
  - Class vẫn là class thường trong VM (giữ nguyên hiệu năng, đếm tham chiếu và method).
  - `@json class -> Json` tự dùng `Json.fromObject` (không qua chuỗi trung gian).
  - `Json -> @json class` tự gọi `jsonToClass<T>`; có thể ném ngoại lệ lúc chạy nếu thiếu trường bắt buộc (`T`) hoặc sai kiểu, còn trường nullable (`T?`) tự đặt `null`.
- **Verified:** `test_at_json.atl`.

### 2.6. Kiểm tra null an toàn sau `find`

- **Problem:** Truy cập thuộc tính của phần tử trả về từ `find` (`T?`).
- **Recommended:**
  ```kotlin
  val found = monitors.find { |m| m.name == "C" }
  if (found != null) {
      println(found.latency)
  }
  ```
- **Avoid:** `assert(found != null); println(found.latency)` (compiler không smart-cast qua lệnh gọi hàm `assert`).
- **Explanation:** Smart cast hoạt động trong `if`, `while`, `when`, `&&`/`||` và guard clause; hoặc dùng safe call `found?.latency`.
- **Verified:** `audit_verify.atl` (`testArrayClassAndLambda`), `tests/correctness/basic/property_access_and_hof_regression.atl`.

### 2.7. So sánh thứ tự chuỗi

- **Problem:** Sắp xếp hoặc so sánh 2 chuỗi theo thứ tự từ điển.
- **Recommended:** `if (a.compareTo(b) < 0) { ... }`
- **Avoid:** `if (a < b) { ... }`
- **Explanation:** Compiler hiện cấm toán tử `<`, `<=`, `>`, `>=` trên `String`.
- **Verified:** `audit_verify.atl` (`testStringComparisonAndWhen`).

---

## 3. Standard Library có sẵn (Tránh tự viết lại)

- **Auto-import:**
  - `stdlib`: `String` (`trim*`, `split`, `replace*`, `substringBefore/After`, `padStart/End`, `toIntOrNull`), `Array<T>`, `Map<K, V>`, `Set<T>`, `Pair`, `Triple`, `StringBuilder`, `buildList/Map/Set`, `require`, `check`, `requireNotNull`, `error`, `TODO`, `assert`.
  - `std/bytes`: `toBase64` / `Bytes.fromBase64`, `toHex` / `Bytes.fromHex`, `toUtf8String`, `encodeToByteArray`, đọc/ghi nhị phân LE/BE.
  - `std/file`: `File`, `readFile`, `readLines`, `readBytes`, `writeFile`, `appendFile`.
- **Cần `@import`:**
  - `@import("std/json")`: `Json.parse`, `Json.fromObject`, `Json.decodeFromString<T>`, `Json.decodeArrayFromString<T>`, `Json.encodeToString(v, indent: Int = -1)`, `encodeToString`, `Json.stringify(indent)`, annotation `@json`.
  - `@import("std/math")`: `Math.PI`, `Math.E`, `sin/cos/tan/log/exp/sqrt/pow/cbrt/hypot`, `Math.random()`, `Math.random(min, max)`.
  - `@import("std/date")`: `Date.now()`, `Date.fromTimestamp(ms)`, `format`, `addDays/Hours/Minutes/Seconds`, `diff`.
  - `@import("std/time")`: `Time.nowMs()`, `Time.sleep(ms)`, `Time.measureTimeMillis { ... }`.
  - `@import("std/regex")`: `Regex(pattern)`, `isMatch/find/findAll/replace/split`, extension trên `String`.
  - `@import("std/http")`: `Http.get/post/put/delete/getAll`.
