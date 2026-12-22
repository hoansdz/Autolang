# Autolang Language Intelligence — Kiến trúc tổng quan (0.0.37 / v0.0.4)

Tài liệu mô tả nền tảng phân tích ngữ nghĩa tích hợp trực tiếp vào Autolang Compiler.

## Quy ước vị trí nguồn (Source Span)

- `line`: 1-based.
- `col`: 1-based, tính theo **Unicode code point**.
- `endLine`: 1-based.
- `endCol`: 1-based, **exclusive**.
- `range`: bao phủ toàn bộ declaration.
- `selectionRange`: chỉ bao phủ tên symbol.

## Định danh Symbol (Symbol Identity)

- Định danh chuỗi ổn định trong phạm vi một phiên phân tích (`AnalysisSnapshot`), **không** expose con trỏ bộ nhớ C++.
- Phân biệt:
  - Biến trùng tên khác scope (`local:<file>:<name>:<line>:<col>` / `global:<file>:<name>:<line>:<col>`).
  - Thuộc tính cùng tên khác class (`prop:<classSymbolId>:<name>:<line>:<col>`).
  - Hàm nạp chồng (`func:<file>:<ownerClass>:<name>:<funcId>`).
  - Symbol cùng tên ở khác module (nhờ `<file>` trong định danh).
  - Built-in/native symbol (`class:builtin:<name>`, `func:builtin:<name>:<funcId>`).

## API chính (C++ / C ABI / Go / WASM / TypeScript)

| Capability | C++ (`ACompiler`) | Go (`*Compiler`) | TypeScript (`ACompiler`) |
|---|---|---|---|
| Analysis session | `analyze(file, code)` | `Analyze(path, code)` | `analyze(path, code)` |
| Multi-file project | `analyzeProject(entry, files)` | `AnalyzeProject(entry, files)` | `analyzeProject({ entry, files })` |
| Dispose snapshot | `lastAnalysis->dispose()` | `DisposeAnalysis()` | `disposeAnalysis()` |
| Type at position | `getTypeAtPosition(file, line, col)` | `GetTypeAtPosition(file, line, col)` | `getTypeAtPosition(file, line, col)` |
| Go to Definition | `getDefinitionAtPosition(file, line, col)` | `GetDefinitionAtPosition(file, line, col)` | `getDefinitionAtPosition(file, line, col)` |
| Find References | `findReferences(file, line, col, includeDecl)` | `FindReferences(file, line, col, includeDecl)` | `findReferences(file, line, col, { includeDeclaration })` |
| Prepare Rename | `prepareRename(file, line, col)` | `PrepareRename(file, line, col)` | `prepareRename(file, line, col)` |
| Rename Edits | `getRenameEdits(file, line, col, newName)` | `GetRenameEdits(file, line, col, newName)` | `getRenameEdits(file, line, col, newName)` |
| Completion | `getCompletions(file, line, col)` | `GetCompletions(file, line, col)` | `getCompletions(file, line, col)` |
| Signature Help | `getSignatureHelp(file, line, col)` | `GetSignatureHelp(file, line, col)` | `getSignatureHelp(file, line, col)` |

## Bảo đảm an toàn

- Không thực thi mã người dùng khi phân tích.
- Không gọi native callback của ứng dụng khi phân tích.
- `disposeAnalysis()` giải phóng toàn bộ snapshot khỏi bộ nhớ.
- Dữ liệu trả về từ C ABI do caller giải phóng bằng `al_string_free`; Go và TypeScript tự động xử lý.
