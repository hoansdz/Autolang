# Structured Compiler Diagnostics

Tài liệu mô tả cấu trúc chẩn đoán lỗi/cảnh báo trực tiếp từ Autolang Core trên cả Golang và WASM/TypeScript.

## Quy ước tọa độ nguồn (Source Range)

Định nghĩa thực tế tại `byteOffsetToCol` trong [Lexer.hpp](file:///D:/code/AutolangC/src/frontend/lexer/Lexer.hpp#L190-L199):

- **Line**: Bắt đầu từ **1** (1-based).
- **Column**: Bắt đầu từ **1** (1-based).
- **Đơn vị tính Column**: **Unicode code point** (đếm byte đầu của mỗi chuỗi UTF-8 `(c & 0xC0) != 0x80`).
  - Đối với ký tự tiếng Việt (BMP), 1 Unicode code point bằng 1 UTF-16 code unit trong Monaco Editor / CodeMirror.
  - Đối với emoji ngoài BMP (ví dụ U+1F600), 1 Unicode code point tương ứng **2** UTF-16 code units trong JavaScript. IDE cần quy đổi khi chuỗi chứa emoji trên cùng dòng trước vị trí lỗi.
- **End position (`endCol`)**: **Exclusive**. Ví dụ `println(unknownName)` có `unknownName` dài 11 ký tự bắt đầu ở cột 9 thì `col = 9`, `endCol = 20`.

## Schema JSON

```json
{
  "file": "main.atl",
  "line": 1,
  "col": 9,
  "endLine": 1,
  "endCol": 20,
  "code": "UNRESOLVED_NAME",
  "severity": "error",
  "message": "Cannot find variable or symbol 'unknownName'"
}
```

## Sử dụng trên TypeScript / WASM

```ts
const compiler = await ACompiler.create();
const result = await compiler.checkScript("main.atl", "println(unknownName)");

if (!result.ok) {
  for (const d of result.diagnostics) {
    console.log(d.file, d.line, d.col, d.endLine, d.endCol, d.code, d.severity, d.message);
  }
}

const errors = compiler.getErrors();
const warnings = compiler.getWarnings();
compiler.dispose();
```

## Sử dụng trên Golang

```go
res, err := compiler.CheckScriptWithPath("main.atl", "println(unknownName)")
diags, err := compiler.GetDiagnostics()
compiler.ClearDiagnostics()
```

## Các lưu ý quan trọng

- `checkScript` không thực thi mã người dùng và không gọi native callback.
- `checkScript` tự làm sạch state và diagnostics của lần kiểm tra trước đó.
- `setOnError` và `setOnWarning` vẫn được giữ nguyên để tương thích ngược.
- Lỗi validation `@json` đã được sửa để báo đúng file nguồn chứa class thay vì `stdlib`.
- Khi truyền `virtualPath` rỗng hoặc gọi `CheckScript(code)` cũ, hành vi tương thích ngược với `"input.al"` (`file: ""`) được giữ nguyên.
