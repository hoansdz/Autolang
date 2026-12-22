# WebOS Migration Notes

## Phiên bản dự kiến

| Package | Phiên bản | Trạng thái |
|---|---|---|
| NPM `autolang-compiler` | `0.0.36` | Đã nâng cấp mã nguồn local, chờ xác nhận publish |
| Golang `github.com/hoansdz/autolang-compiler` | `v0.0.4` (hoặc gắn tag `v0.0.3` cho commit cũ `a773096396cb`) | Đã nâng cấp mã nguồn C ABI/Go local, chờ xác nhận release |

## API mới trên WASM / TypeScript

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

- `ScriptSymbols` chưa có span vị trí khai báo (`line`/`col`/`endLine`/`endCol`) trên từng node.
- Stack frame runtime chưa có thông tin số cột (`col`).
- Không cần thay đổi các API cũ (`setOnError`, `setOnWarning`, `GetException`, `CheckScript`, `GetScriptSymbols`) vì toàn bộ giữ tương thích ngược.
