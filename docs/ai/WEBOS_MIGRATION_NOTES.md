# WebOS Migration Notes

## Phiên bản đã phát hành và dự kiến

| Package | Phiên bản | Trạng thái |
|---|---|---|
| NPM `autolang-compiler` | `0.0.36` | Đã phát hành trên NPM Registry |
| Golang `github.com/hoansdz/autolang-compiler` | `v0.0.3` | Đã phát hành |
| NPM `autolang-compiler` (tiếp theo) | `0.0.37` | Đang phát triển (Language Intelligence & Release Hardening) |
| Golang `github.com/hoansdz/autolang-compiler` (tiếp theo) | `v0.0.4` | Dự kiến nếu binding/native artifact thay đổi |

## API đã phát hành trên WASM / TypeScript (0.0.36)

- `compiler.checkScript(path, code): Promise<ACheckResult>`
- `compiler.getDiagnostics(): ADiagnostic[]`
- `compiler.getErrors(): ADiagnostic[]`
- `compiler.getWarnings(): ADiagnostic[]`
- `compiler.clearDiagnostics(): void`
- `compiler.getScriptSymbols(path, code): Promise<AScriptSymbols | null>`
- `compiler.typeOf(code, line, col): Promise<ATypeMeta | null>`
- `compiler.scopeAt(code, line, col): Promise<AVarMeta[]>`
- `compiler.getLibraries(): ALibraryMeta[]`
- `compiler.getClasses(): AClassMeta[]`
- `compiler.getFunctions(): AFunctionMeta[]`
- `compiler.isAvailableType/Function/Class/GlobalVariable(name): boolean`
- `compiler.getException()` nay trả thêm `type`, `file`, `line`, `stackTrace` (giữ nguyên `message`).

## API mới trên Golang

- `compiler.GetExceptionInfo() (*ExceptionInfo, bool)`
- `compiler.CheckScriptWithPath(path, code string) (CheckResult, error)`
- `compiler.GetScriptSymbolsWithPath(path, code string) (*ScriptSymbols, error)`
- `compiler.GetDiagnostics() ([]Diagnostic, error)`
- `compiler.ClearDiagnostics()`

## Lỗi đã sửa

- **File attribution cho `@json` validation**: Lỗi `@json is not supported on generic class` và `@json class ... field ...` trước đây báo `stdlib:` do `context.mode` chưa được đặt về `classInfo->mode`; nay đã sửa để báo đúng file nguồn.
- **Virtual filename trong `checkScript` / `getScriptSymbols`**: Bổ sung overload nhận `filePath` để không trả `file: ""` khi dùng tên file ảo.
- **Structured warning**: `ParserContext::warning()` nay ghi nhận `Diagnostic` với `severity: "warning"` vào danh sách `diagnostics`.
- **Chuẩn hóa tag release Go**: `.github/workflows/release-go.yml` tự động ép tiền tố `v` và từ chối ghi đè tag đã tồn tại.

## Workaround phía WebOS có thể loại bỏ sau khi nâng cấp

- Có thể loại bỏ logic parse chuỗi lỗi `setOnError()` bằng regex khi kiểm tra cú pháp/kiểu dữ liệu trên WASM, chuyển sang `compiler.checkScript(path, code)`.
- Có thể loại bỏ việc parse console output để lấy stack trace runtime trên Go/WASM, chuyển sang `compiler.getException().stackTrace` / `compiler.GetExceptionInfo()`.

## Giới hạn còn lại

- Trong `0.0.36` / `v0.0.3`: `ScriptSymbols` chưa có span vị trí khai báo; stack frame runtime chưa có `col`.
- Không cần thay đổi các API cũ (`setOnError`, `setOnWarning`, `GetException`, `CheckScript`, `GetScriptSymbols`) vì toàn bộ giữ tương thích ngược.

## Thay đổi đang phát triển cho `0.0.37` / `v0.0.4`

- **Analysis Session (`analyze` / `analyzeProject` / `disposeAnalysis`)**: Thay vì gọi lặp lại `checkScript`, `getScriptSymbols`, `typeOf`, `scopeAt` (mỗi lần parse lại toàn bộ source), App Studio có thể gọi `analyze(file, source)` 1 lần và truy vấn trên snapshot.
- **Source Span & Symbol Identity**: `AVarMeta`, `AFunctionMeta`, `AClassMeta` được bổ sung `id`/`symbolId`, `kind`, `module`, `parentId`, `range`, `selectionRange` (1-based, Unicode code point, `endCol` exclusive).
- **Hover / Type Resolution**: `typeOf()` và `getTypeAtPosition()` đã hỗ trợ khớp bên trong vị trí sử dụng (innermost span).
- **Go to Definition**: `getDefinitionAtPosition(file, line, col)` trả `ASymbolLocation` (`isBuiltin: true` cho built-in/native).
- **Find All References & Rename**: `findReferences(file, line, col, { includeDeclaration })`, `prepareRename(file, line, col)`, `getRenameEdits(file, line, col, newName)`.
- **Completion & Signature Help**: `getCompletions(file, line, col)` và `getSignatureHelp(file, line, col)`.
- **Output isolation**: Bổ sung `takeOutput()` (TS) và `TakeOutput()` (Go) để lấy output và xóa buffer; `getOutput()` / `GetOutput()` giữ nguyên hành vi tích lũy tương thích ngược.
- **TypeScript declaration fixes**: `Symbol.dispose` không còn gây lỗi TS2550 với `target: "ES2022", strict: true, skipLibCheck: false`; `AutolangNativeFunc` tách rõ `AutolangNativeFunction` và `AutolangNativeMethod`; `ADiagnostic.severity` chuyển thành union type `"error" | "warning" | "info" | "hint"`.
- **Web Worker**: Tất cả kết quả API Language Intelligence đều là plain JSON object, truyền trực tiếp qua `postMessage()`.
- **Fallback phía IDE cần giữ**:
  - Chuyển đổi cột từ Unicode code point sang UTF-16 code unit nếu dòng có emoji ngoài BMP.
  - Fallback gợi ý từ khóa/snippet khi mã nguồn đang gõ dở có lỗi cú pháp nghiêm trọng.
  - Rebuild WASM và Go native libraries trước khi phát hành `0.0.37` / `v0.0.4`.
