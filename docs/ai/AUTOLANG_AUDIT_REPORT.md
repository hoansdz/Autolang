# Báo cáo Audit Autolang Compiler, Runtime và Standard Library

- Ngày kiểm toán: 2026-12-22
- Nhánh/commit tham chiếu: `043d51c` (`D:\code\AutolangC`)
- Trạng thái kiểm thử nền: **166/166 test passed** (`.\build\autolang.exe`)
- Trạng thái kiểm chứng bổ sung: `test_at_json.atl` + `audit_verify.atl` (`.\build\autolang_cli.exe`) — đã bổ sung kiểm thử hồi quy chính thức `tests/correctness/stdlib/json_regression.atl` và `tests/correctness/basic/property_access_and_hof_regression.atl`.
- Lưu ý phiên bản: Package `autolang-compiler` 0.0.34 của WebOS không nằm trong repository này; kết luận áp dụng cho source code hiện tại (`package.json` ghi `1.0.0`). Các ứng dụng WebOS cần kiểm tra phiên bản thực tế trước khi bỏ workaround.

---

## 1. Tóm tắt điều hành

Phần lớn boilerplate mà AI Coding Agent tạo ra trong các ứng dụng WebOS đến từ **tài liệu hướng dẫn lỗi thời** và **thói quen giả định sai cú pháp từ Kotlin/TypeScript**, không phải do thiếu tính năng cốt lõi trong Autolang:

1. **JSON (`std/json`)** đã hỗ trợ trực tiếp `Json.decodeArrayFromString<T>(data)` và `Json.encodeToString(items)` mà không cần tái tạo object, không cần ép chuỗi bằng `+ ""`, và không cần gán vào biến trung gian `payload`.
2. **Truy cập thuộc tính (Property access)** đã hoạt động trực tiếp khi truyền vào hàm, named argument, constructor, phần tử mảng và giá trị trả về của hàm.
3. **Collection (`Array<Class>`, `Map<K, V>`, `Set<T>`)** đã hỗ trợ đầy đủ vòng lặp `for-in` và các hàm bậc cao (`filter`, `map`, `find`, `sumOf`, `joinToString`, `groupBy`, `associate`, ...). Cú pháp lambda của Autolang là `{ |x| expr }` (khác Kotlin `{ x -> expr }`).
4. **Giới hạn thực sự còn tồn tại** (đã kiểm chứng):
   - Không hỗ trợ toán tử thứ tự `<`, `<=`, `>`, `>=` trực tiếp trên `String` (dùng `compareTo`).
   - Không cho khai báo hàm lồng trong hàm (`fun` bên trong `fun`).
   - `Json.decodeFromString<T>` và `jsonToClass<T>` đã hỗ trợ object, `Array<T>`, `Json` và primitive (`Int`, `Float`, `Bool`, `String`) ở gốc; chưa hỗ trợ đầy đủ `Map`, `Set`, `Enum` ở gốc.
   - `Json.decodeFromString<T>` bỏ qua constructor và default value của field; field non-nullable bị thiếu sẽ ném lỗi (ghi rõ tên trường, tên class, kiểu mong đợi); trường nullable (`T?`) tự đặt `null`.
   - `@json` đã được bổ sung cho class cụ thể (chưa hỗ trợ generic class).
   - Chưa có `interface`, `abstract class`, từ khóa `data class`, `Duration`, `Async/Promise/Coroutine`, `@mustUse`, `@deprecated`, hay module namespace riêng.

---

## 2. Kết quả kiểm toán theo nhóm

### 2.1. JSON Serialization & Deserialization (`src/frontend/libs/json.cpp`)

Đã kiểm chứng bằng mã nguồn và thực thi:
- `Json.decodeArrayFromString<FocusSession>(rawArr)`: **SUPPORTED**. Trả về `Array<FocusSession>` đúng kiểu, giữ nguyên method, hỗ trợ sửa thuộc tính, hỗ trợ Unicode/tiếng Việt, epoch milliseconds (`1734865200000`), mảng rỗng `[]`, object lồng nhau, thuộc tính nullable, round-trip encode -> decode -> encode.
- `savePayload(Json.encodeToString(sessions))`: **SUPPORTED**. Không cần biến trung gian `payload: String`.
- Unknown fields trong JSON: bị bỏ qua im lặng (`jsonObjectToAObject`, `json.cpp:448-464`).

Các lỗi/hạn chế trong `std/json` (cập nhật sau bản sửa):
1. **ĐÃ SỬA**: `Json.decodeFromString<T>` và `jsonToClass<T>` đã hỗ trợ primitive (`Int`, `Float`, `Bool`, `String`), `Json`, `Array<T>` ở gốc.
2. **ĐÃ SỬA**: `Json.decodeFromString` và `Json.decodeArrayFromString` giữ chi tiết lỗi cú pháp từ parser (`JSON Parse Error: ...`).
3. **ĐÃ SỬA**: `Json.encodeToString` và `encodeToString` đã có tham số `indent: Int = -1`.
4. **ĐÃ SỬA**: Đã bọc `try/catch` quanh `j.dump(...)` để chuyển lỗi UTF-8/JSON sang ngoại lệ VM.
5. **ĐÃ SỬA**: Đã sửa lỗi Use-After-Free (`val->retain()`) trong `jsonObjectToAObject` và truyền `elemClassId` trong `jsonArrayToAObject`.
6. **ĐÃ SỬA**: Lỗi thiếu trường non-nullable nay ghi rõ tên trường, tên class và kiểu mong đợi; trường nullable (`T?`) tự đặt `null`.
7. **ĐÃ THÊM**: Annotation `@json` (từ khóa ngữ cảnh sau `@`, biến `json` vẫn dùng bình thường) kiểm tra tĩnh mọi thành viên kể cả kế thừa, tự động chuyển đổi hai chiều `@json class <-> Json` (qua `Json.fromObject` mới và `jsonToClass<T>`).
8. **CÒN LẠI (PARTIAL / NOT_SUPPORTED)**: Chưa hỗ trợ generic class cho `@json`/decode JSON (`ACompiler.cpp:998-1007`), chưa decode gốc đầy đủ cho `Map<K, V>`, `Set<T>`, `Enum`, và chưa gọi constructor để áp dụng default value khi thiếu trường JSON.
9. **CÒN LẠI (BUG)**: `get_field`, `get_index`, `to_json_array`, `clone` gán `args[0]->type` thay vì `DefaultClass::jsonClassId`.

### 2.2. Object và Property Access

Đã kiểm chứng thực tế bằng `testPropertyAccess()` trong `audit_verify.atl`:
- Truyền trực tiếp `m.name`, `m.url` vào hàm thường: **SUPPORTED**.
- Truyền trực tiếp vào named argument: **SUPPORTED**.
- Truyền trực tiếp vào constructor: **SUPPORTED**.
- Truy cập và sửa thuộc tính phần tử mảng (`arr[0].latency = 200`, reference semantics): **SUPPORTED**.
- Truy cập thuộc tính trên kết quả trả về của hàm (`getMonitor(m).name`): **SUPPORTED**.
- Chưa phát hiện trường hợp nào còn bắt buộc tạo biến trung gian cho property access thông thường.

### 2.3. Array, Collection và Duyệt phần tử

- `Array<T>`, `Array<Class>`, `Array<Array<T>>`, `Array<T?>`, `Map<K, V>`, `Set<T>`: **SUPPORTED**.
- Vòng lặp `while`, `for (init; cond; step)`, `for-in` (Array, Set, Map, String, Range với `until`/`step`), destructuring (`val (a, b) = ...`, `for ((k, v) in map)`): **SUPPORTED**.
- Protocol `Iterator` tùy chỉnh cho class người dùng: **NOT_SUPPORTED** (`ForNode.cpp:187-190`).
- Các hàm trên `Array<Class>` đã kiểm chứng thực tế: `filter`, `map`, `find`, `sumOf`, `joinToString`.
- Danh mục đầy đủ 34 hàm collection đối chiếu chi tiết tại [FEATURE_MATRIX.md](file:///D:/code/AutolangC/docs/ai/FEATURE_MATRIX.md).

### 2.4. Standard Library (`src/frontend/libs/`)

- Auto-import (`LibraryConfig(true)`): `stdlib`, `std/bytes`, `std/file`.
- Import thủ công (`@import("...")`): `std/json`, `std/math`, `std/date`, `std/time`, `std/regex`, `std/http`, `std/vm`.
- **Đã có nhưng AI thường viết lại**:
  - `String`: đầy đủ `trim*`, `split`, `replace*`, `substringBefore/After`, `padStart/End`, `toIntOrNull/toFloatOrNull`, `filter/map/fold/any/all/none`.
  - `Math`: `std/math` + hằng `PI`, `E`, `min/max/clamp/abs/sqrt/pow/floor/ceil/round`, lượng giác, log, `Math.random()`.
  - `Bytes`: Base64 (`toBase64`/`fromBase64`), Hex (`toHex`/`fromHex`), UTF-8 (`toUtf8String`/`encodeToByteArray`), đọc/ghi nhị phân LE/BE.
  - `Date` (`std/date`) và `Time` (`std/time`): timestamp ms, định dạng, cộng trừ ngày/giờ/phút/giây, `measureTimeMillis`, `sleep`.
  - `Regex` (`std/regex`): `isMatch/test/find/findAll/replace/split`, extension trên `String`.
  - Tiền điều kiện: `require`, `check`, `requireNotNull`, `checkNotNull`, `error`, `TODO`.
- **Chưa có trong repo**: `Duration`, class `Random` có seed tùy chỉnh, URL encoding, test runner (`assertEquals`/`assertThrows`/`describe`), `Async/Future/Promise/Coroutine`.

### 2.5. Compiler Diagnostics và Static Analysis

- `Diagnostic` (`ReflectionMeta.hpp:13-22`) hỗ trợ: `file`, `line`, `col`, `endLine`, `endCol`, `code`, `message`, `severity`.
- `classifyErrorCode` (`ParserContext.hpp:20-80`) phân loại thành 9 mã: `VAL_REASSIGNMENT`, `VISIBILITY`, `ABSTRACT_MEMBER_NOT_IMPLEMENTED`, `TYPE_MISMATCH`, `UNRESOLVED_NAME`, `CANNOT_INFER_TYPE_PARAM`, `NULLABLE_NOT_CHECKED`, `OVERLOAD_NOT_FOUND`, `SYNTAX`.
- `checkScript(code)` trả về danh sách `Diagnostic`. Cờ `outputJsonDiagnostics` in JSON đơn lẻ ra `stdout` (thiếu `col`, `endLine`, `endCol`, `code`, `severity`).
- `ParserContext::warning()` hiện không đẩy vào `diagnostics`, chỉ có 2 vị trí gọi (gán lại `val` khi tắt `strictMode`).
- Đã kiểm tra **missing return** (cơ bản, chưa CFG nhánh `if/when`), **catch sau catch-all**, **when thiếu `else` khi cần giá trị**.
- **Chưa có**: cảnh báo unused variable/parameter/import/function/return value, unreachable code sau `return/throw`, shadowing, redundant cast, empty catch, `@deprecated`, **`@mustUse`** (chưa thể tự cảnh báo lời gọi `removeMonitorTask(name)` bỏ qua giá trị trả về `Bool`).

### 2.6. Module System & Native Binding

- `@import`: hỗ trợ relative, nested, transitive và deduplication cơ bản. **Không** có namespace/export riêng; token được chèn chung vào bảng symbol toàn cục nên dễ xung đột tên. Chưa phát hiện trực tiếp circular import khi đang lex đệ quy.
- `@native`: ánh xạ theo tên chuỗi, không kiểm tra chữ ký C++/JS/Py ở compile-time. Hỗ trợ thay thế implementation trước khi compile qua `registerLibraryFunction` (`ACompiler.hpp:166-176`).
- Cầu nối JS/WASM (`JSFunction.hpp`) và Python (`PYFunction.hpp`) chưa hỗ trợ chuyển callback `Function` và `Enum`.

### 2.7. Runtime Capabilities

- Cô lập instance: mỗi `ACompiler` sở hữu một `AVM` riêng (`ParserContext::mode` còn là biến `static` dùng chung lúc compile).
- Bộ nhớ: đếm tham chiếu (`refCount`) kết hợp GC tùy chọn (`enableGC = false` mặc định), giới hạn bộ nhớ `setMaxManagedMemory`.
- Kiểm soát thực thi: `AUTOLANG_LIMIT_OPCODE`, `executionTimeoutMs` (kiểm tra mỗi 1024 opcode).
- Truy vết lỗi: ánh xạ `opcodeIndex -> (line, path)` qua `allOpcodeLines` / `allMainFunctionOpcodeLines`. (Đã sửa lỗi thiếu kiểm tra rỗng và thống nhất điều kiện `<=` trong `AVMLoader.cpp` ở lượt bảo trì trước).
- Reflection phía compiler đầy đủ: `getLibraries`, `getClasses`, `getFunctions`, `getAliases`, `checkScript`, `getScriptSymbols`, `typeOf`, `scopeAt`.
- Chưa có: VM snapshot/state serialization, breakpoint/debugger callback hooks, hot reload, incremental compilation, hủy thực thi bất đồng bộ từ luồng khác.

---

## 3. Đánh giá 9 workaround của WebOS

| Workaround | Còn cần thiết? | Phiên bản | Nguyên nhân | Cách viết khuyến nghị |
|---|---|---|---|---|
| 1. Tái tạo object sau `Json.decodeArrayFromString<T>` | **Không** | Source hiện tại | Đã hỗ trợ decode thẳng ra class giữ nguyên method và field | `return Json.decodeArrayFromString<FocusSession>(data)` |
| 2. Gán field của object vào biến `val` trước khi truyền hàm | **Không** | Source hiện tại | Property access hoạt động trực tiếp ở mọi vị trí gọi | `updateMonitor(monitor.name, monitor.url)` |
| 3. Duyệt `Array<Class>` bằng `while` theo index | **Không** | Source hiện tại | `for-in` và `.filter/.map/.find/.sumOf` đã hỗ trợ | `monitors.filter { \|m\| m.enabled }` hoặc `for (m in monitors)` |
| 4. Gán `Json.encodeToString` vào biến `val payload: String` | **Không** | Source hiện tại | Truyền trực tiếp biểu thức chuỗi hoạt động bình thường | `save(Json.encodeToString(items))` |
| 5. Không so sánh trực tiếp `String` bằng `<`, `<=`, `>`, `>=` | **Còn cần** | Source hiện tại | Compiler từ chối: `Cannot use '<' between String and String` | Dùng `a.compareTo(b) < 0` |
| 6. Giới hạn liên quan đến `when` và biểu thức điều kiện | **Một phần** | Source hiện tại | `when` biểu thức bắt buộc có `else` (không kiểm tra exhaustiveness cho enum) | Luôn thêm nhánh `else` cho `when` trả về giá trị |
| 7. Ép kiểu chuỗi bằng `value + ""` | **Không** | Source hiện tại | `value.toString()` và `Json.decodeArrayFromString` đều trả đúng kiểu | Dùng `value.toString()` hoặc bỏ ép kiểu thừa |
| 8. Khai báo type tường minh mọi nơi | **Một phần** | Source hiện tại | Type inference đã hoạt động tốt cho biến, closure, generic; chỉ bắt buộc khi khởi tạo `null` hoặc mảng rỗng không có ngữ cảnh | Bỏ kiểu thừa khi giá trị khởi tạo rõ ràng |
| 9. Khởi tạo object trung gian trước khi truyền vào constructor/native | **Không** | Source hiện tại | Truyền trực tiếp property/biểu thức đã được hỗ trợ | Truyền trực tiếp `m.name`, `m.url` |

---

## 4. Thay đổi đã thực hiện

1. Sửa an toàn tra cứu dòng trong [AVMLoader.cpp](file:///D:/code/AutolangC/src/backend/vm/AVMLoader.cpp): kiểm tra bảng rỗng trong `searchMainLine` và thống nhất điều kiện `<= opcodeIndex`.
2. Làm giàu thông báo lỗi phần lõi tại [AVM_run_switch.cpp](file:///D:/code/AutolangC/src/backend/vm/AVM_run_switch.cpp), [AVM_run_computed_goto.cpp](file:///D:/code/AutolangC/src/backend/vm/AVM_run_computed_goto.cpp), [array.cpp](file:///D:/code/AutolangC/src/backend/libs/array.cpp), [map.cpp](file:///D:/code/AutolangC/src/backend/libs/map.cpp), [set.cpp](file:///D:/code/AutolangC/src/backend/libs/set.cpp) (bổ sung kiểu thực nhận, kích thước/khoảng hợp lệ, tên kiểu không thể clone, sửa lỗi đánh máy `maximum capacity exceeded3`).
3. Thêm annotation `@json` (từ khóa ngữ cảnh sau `@`, kiểm tra tĩnh thành viên kể cả kế thừa, tự động chuyển đổi hai chiều `@json class <-> Json` với `Json.fromObject` và `jsonToClass<T>`).
4. Sửa các lỗi `std/json`: hỗ trợ decode gốc cho primitive/`Json`/`Array<T>`, giữ chi tiết lỗi cú pháp (`JSON Parse Error: ...`), thêm `indent: Int = -1` cho `encodeToString`, bọc `try/catch` quanh `j.dump(...)`, sửa Use-After-Free (`val->retain()`) trong `jsonObjectToAObject`, truyền `elemClassId` trong `jsonArrayToAObject`, và bổ sung tên trường/class/kiểu mong đợi khi thiếu trường non-nullable.
5. Thêm kiểm thử hồi quy chính thức: `tests/correctness/stdlib/json_regression.atl` và `tests/correctness/basic/property_access_and_hof_regression.atl`.
6. Xác thực lại toàn bộ bộ test **166/166 passed** và `test_at_json.atl`.

---

## 5. Lộ trình đề xuất tiếp theo

1. **Ưu tiên cao:** Bổ sung `expectedType`/`actualType` và xuất đầy đủ `col`, `endLine`, `endCol`, `code`, `severity` trong `outputJsonDiagnostics`.
2. **Ưu tiên trung bình:** Hỗ trợ `@mustUse` (warning không chặn compile) và warning unused variable/import/empty catch.
3. **Ưu tiên trung bình:** Sửa phát hiện circular import rõ ràng và xuất schema JSON tự động (`generated/*.json`) từ Reflection Engine có sẵn.
4. **Ưu tiên thấp:** Hỗ trợ chuyển `Function` (callback) và `Enum` qua cầu nối JS/Python; bổ sung API trả về stack trace có cấu trúc từ `AVM`.
