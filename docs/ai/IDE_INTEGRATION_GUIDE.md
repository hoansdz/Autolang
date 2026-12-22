# Hướng dẫn tích hợp IDE / App Studio

Tài liệu mô tả cách tích hợp Autolang Compiler vào Monaco Editor, CodeMirror hoặc các trình soạn thảo mã khác.

Phiên bản đã phát hành: NPM `autolang-compiler@0.0.36`, Golang `github.com/hoansdz/autolang-compiler@v0.0.3`.

## Những khả năng đã phát hành (0.0.36 / v0.0.3)

1. **Editor diagnostics & Problems panel**:
   - Dùng `compiler.checkScript(path, source)` để nhận danh sách `ADiagnostic` có `file`, `line`, `col`, `endLine`, `endCol`, `code`, `severity`, `message`.
   - Không cần parse chuỗi lỗi từ `setOnError()` bằng regex.
   - Quy đổi tọa độ từ Unicode code point (1-based, `endCol` exclusive) sang UTF-16 code unit nếu dòng có chứa emoji ngoài BMP.
2. **Outline**:
   - Dùng `compiler.getScriptSymbols(path, source)` để hiển thị cây `classes`, `functions`, `globals`, `properties`, `enumEntries`.
3. **Hover**:
   - Kết hợp `compiler.typeOf(source, line, col)` để lấy kiểu tại vị trí con trỏ và tra `description` từ `getScriptSymbols` / `getClasses` / `getFunctions`.
4. **Autocomplete**:
   - Kết hợp `compiler.scopeAt(source, line, col)` (biến trong scope hiện tại) với `compiler.getClasses()` và `compiler.getFunctions()` (kiểu dữ liệu và thư viện chuẩn đã đăng ký).
5. **Runtime error navigation**:
   - Dùng `compiler.getException()` (TS) hoặc `compiler.GetExceptionInfo()` (Go) để đọc `file`, `line`, `stackTrace` và điều hướng trực tiếp tới dòng lỗi.
6. **Background compiler worker**:
   - Nên tạo 1 instance `ACompiler` trong Web Worker riêng, tái sử dụng cho nhiều lần `checkScript` / `getScriptSymbols`, và gọi `dispose()` khi đóng workspace.
   - Nên debounce `checkScript` (ví dụ 200-400 ms) khi người dùng đang gõ.

## Những phần IDE cần tự triển khai

- Go to Definition / Find All References / Rename Symbol (Core chưa trả declaration span trên từng symbol).
- Semantic Highlighting token stream.
- Quy đổi vị trí Unicode code point sang UTF-16 code unit đối với dòng chứa emoji ngoài BMP.
- Quản lý virtual filesystem và thứ tự đăng ký module bằng `registerBuiltInLibrary`.
