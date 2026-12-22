# Native Bindings

Cơ chế liên kết hàm và đối tượng giữa Autolang và host (C++, JavaScript/WASM, Python, Go) (tham chiếu source `043d51c`).

## Annotation `@native`

Ánh xạ hàm khai báo trong Autolang tới implementation gốc theo **tên chuỗi**. Không kiểm tra chữ ký C++/JS/Python tại compile-time.

Trên C++, có thể đăng ký thư viện qua `ACompiler::registerBuiltInLibrary` và thay thế hàm trước khi compile qua `ACompiler::registerLibraryFunction(libraryPath, functionName, func)`.

## Wrapper đối tượng host

Các annotation lớp được hỗ trợ trong `Lexer.cpp` và `DebuggerAnnotations.cpp`:

- `@js_object`: ánh xạ đối tượng JavaScript/WASM (`__EMSCRIPTEN__`). Khi tích hợp với `autolang-compiler` (TS/JS), phương thức phải dùng cú pháp method shorthand ES6 hoặc `function` (không dùng arrow function `() => {}`) để VM bind đúng `this`.
- `@py_object`: ánh xạ đối tượng Python (`__PYBIND11__`). Phương thức không tĩnh hoặc callback tác động lên đối tượng phải nhận `self` làm tham số đầu tiên.
- `@go_object` và `@host_object`: đánh dấu lớp do host Go/host ngoài quản lý bộ nhớ tự động (không áp dụng thao tác giải phóng thủ công của VM).
- `@native_data`: lớp mang con trỏ dữ liệu gốc C++.

## Quy ước truyền tham số

- Đối số được truyền tuần tự theo thứ tự khai báo trong Autolang.
- Khi gọi phương thức không tĩnh, instance gọi được truyền ở vị trí đầu tiên (`this` trong JS, `self` trong Python, `args[0]` trong C++).

## Hạn chế hiện tại

- Cầu nối JS/WASM (`src/shared/JSFunction.hpp`) và Python (`src/shared/PYFunction.hpp`) **chưa hỗ trợ** chuyển đổi callback kiểu `Function` và kiểu `Enum`.
- Không kiểm tra khớp chữ ký giữa khai báo `@native` và hàm phía host lúc biên dịch.
