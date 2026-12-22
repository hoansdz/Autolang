# WebOS Migration Notes

Tài liệu bàn giao cho agent phụ trách WebOS (App Studio, AI Agent Docs Generator, autocomplete và refactor các ứng dụng Calculator, Focus Clock, Uptime Monitor).

> **Lưu ý phiên bản:** Kiểm toán được thực hiện trên source hiện tại (`043d51c` tại `D:\code\AutolangC`). Nếu WebOS còn ghim `autolang-compiler@0.0.34`, cần kiểm tra và nâng phiên bản compiler trước khi gỡ bỏ các workaround bên dưới.

---

## 1. Quy tắc cần XÓA khỏi `AUTOLANG_AGENT_GUIDE.md` của WebOS

1. **XÓA quy tắc "Tái tạo object sau `Json.decodeArrayFromString<T>`":**
   - Before:
     ```kotlin
     val raw = Json.decodeArrayFromString<FocusSession>(data)
     var out: Array<FocusSession> = []
     var i: Int = 0
     while (i < raw.size()) {
         val r = raw[i]
         out.add(FocusSession(r.task + "", r.mode + "", r.at + ""))
         i = i + 1
     }
     return out
     ```
   - After:
     ```kotlin
     return Json.decodeArrayFromString<FocusSession>(data)
     ```
   - Đã kiểm chứng trên `audit_verify.atl` (giữ nguyên method, Unicode/tiếng Việt, epoch ms, nullable, sửa thuộc tính, round-trip).

2. **XÓA quy tắc "Gán field của object vào biến `val` trước khi truyền hàm/constructor":**
   - Before:
     ```kotlin
     val name = monitor.name
     val url = monitor.url
     updateMonitor(name, url)
     ```
   - After:
     ```kotlin
     updateMonitor(monitor.name, monitor.url)
     ```

3. **XÓA quy tắc "Duyệt `Array<Class>` bằng `while` theo index":**
   - Before:
     ```kotlin
     var i: Int = 0
     while (i < monitors.size()) {
         val monitor = monitors[i]
         if (monitor.enabled) { active.add(monitor) }
         i = i + 1
     }
     ```
   - After:
     ```kotlin
     val active = monitors.filter { |m| m.enabled }
     ```
   - (Hoặc dùng `for (monitor in monitors)` khi có xử lý nhiều bước.)

4. **XÓA quy tắc "Gán `Json.encodeToString` vào biến `val payload: String`":**
   - Before:
     ```kotlin
     val payload: String = Json.encodeToString(items)
     save(payload)
     ```
   - After:
     ```kotlin
     save(Json.encodeToString(items))
     ```

5. **XÓA quy tắc "Ép kiểu chuỗi bằng `value + ""`":** dùng `value.toString()` khi thực sự cần chuỗi; bỏ hẳn với các trường `String` sau decode JSON.

6. **NỚI LỎNG quy tắc "Khai báo kiểu tường minh ở mọi biến":** chỉ cần khai báo khi giá trị khởi tạo là `null` hoặc mảng rỗng không có ngữ cảnh kiểu (`val out: Array<FocusSession> = []`).

---

## 2. Quy tắc CẦN GIỮ trong WebOS

1. **Không so sánh trực tiếp `String` bằng `<`, `<=`, `>`, `>=`:** vẫn bắt buộc dùng `a.compareTo(b) < 0`.
2. **Luôn thêm nhánh `else` cho `when` trả về giá trị.**
3. **Không dùng `fun` lồng trong `fun`.**
4. **Cú pháp lambda của Autolang là `{ |x| ... }`:** nhấn mạnh rõ trong hướng dẫn để AI không nhầm với Kotlin `{ x -> ... }`.
5. **Không dùng `assert(x != null)` để kỳ vọng smart-cast:** dùng `if (x != null) { ... }` hoặc `x?.prop`.
6. **Chưa hỗ trợ default value và decode `Map`/`Set`/`Enum` trực tiếp qua `Json.decodeFromString<T>`:** trường có thể thiếu cần khai báo nullable (`T?`). Riêng primitive (`Int`, `Float`, `Bool`, `String`), `Json` và `Array<T>` ở gốc đã được hỗ trợ ở bản source hiện tại sau khi sửa `std/json`.
7. **Luôn kiểm tra giá trị trả về `Bool` của hàm quan trọng** (như `removeMonitorTask(name)`), vì compiler chưa có `@mustUse`.

---

## 3. Tính năng và API mới/sẵn có mà WebOS có thể tận dụng

- **Annotation `@json` (mới ở source hiện tại):** gắn `@json` cho class cụ thể (khi đã `@import("std/json")`) để kiểm tra tĩnh mọi thành viên hợp lệ JSON và tự động chuyển đổi hai chiều `@json class <-> Json` (qua `Json.fromObject` mới và `jsonToClass<T>`). Từ khóa `json` chỉ có ngữ cảnh sau `@`, biến tên `json` vẫn dùng bình thường.
- **Cải tiến `std/json` (mới ở source hiện tại):**
  - `Json.decodeFromString<T>` và `jsonToClass<T>` hỗ trợ cả primitive, `Json` và `Array<T>` ở gốc.
  - `Json.encodeToString` và `encodeToString` hỗ trợ tham số mặc định `indent: Int = -1`.
  - Lỗi cú pháp JSON giữ lại chi tiết (`JSON Parse Error: ...`); lỗi thiếu/null trường bắt buộc nêu rõ tên trường, tên class và kiểu mong đợi.
  - Đã sửa lỗi giải phóng sớm (`val->retain()` trong `jsonObjectToAObject`) và truyền đúng kiểu phần tử trong `jsonArrayToAObject`.
- **`Array<T>`:** `filter`, `map`, `find`, `sumOf`, `sortedBy`, `groupBy`, `associate`, `joinToString`, `any`, `all`, `none`, `count`, `distinct`, `take`/`drop`, `forEachIndexed`.
- **`std/bytes` (auto-import):** Base64, Hex, UTF-8 — tránh tự viết bộ mã hóa.
- **`std/date` & `std/time`:** timestamp ms, format ngày giờ, `measureTimeMillis`.
- **`std/regex`:** tìm kiếm, thay thế, tách chuỗi bằng regex.
- **`String`:** `trim*`, `split`, `replace*`, `substringBefore/After`, `toIntOrNull`, `toFloatOrNull`.

---

## 4. Thay đổi đề xuất cho App Studio, Autocomplete và Docs Generator

- **App Studio Docs:** đồng bộ theo `docs/ai/AUTOLANG_AGENT_GUIDE.md`, `FEATURE_MATRIX.md` và `KNOWN_LIMITATIONS.md` của repo AutolangC.
- **Autocomplete:** bổ sung gợi ý annotation `@json`, `Json.fromObject`, `Json.encodeToString(value, indent = -1)`, cùng đầy đủ các hàm bậc cao của `Array<T>`, `Map<K, V>`, `Set<T>`, `String`, và `std/bytes`/`std/date`/`std/regex` (lấy nguồn từ `ACompiler` Reflection API: `getLibraries()`, `getClasses()`, `getFunctions()`, `getAliases()`).
- **AI Agent Docs Generator:** không hard-code ví dụ Kotlin lambda `{ x -> ... }`; dùng `{ |x| ... }` và cập nhật quy tắc JSON mới (giữ rõ giới hạn default value và `Map`/`Set`/`Enum`).
- **Kiểm tra phiên bản trước khi refactor:** chạy lại bài test tương đương `tests/correctness/stdlib/json_regression.atl` và `tests/correctness/basic/property_access_and_hof_regression.atl` trên phiên bản `autolang-compiler` đang cài trong WebOS; chỉ gỡ workaround hoặc dùng `@json` sau khi nâng phiên bản và xác nhận pass.
