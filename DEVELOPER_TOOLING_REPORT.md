# Báo cáo Bộ công cụ Phát triển (Developer Tooling) — AutoLangC

Ngày hoàn thành: 2026-12-30  
Repository: `D:\code\AutoLangC`

## 1. Executive Summary

Đã triển khai đồng bộ 5 công cụ phát triển cốt lõi trực tiếp trên nền lexer, parser, `LanguageIntelligenceEngine` và `ScriptAnalysis` hiện có (không tạo compiler thứ hai, không đưa phụ thuộc editor vào `autolang_lib` hay gói npm):

1. **Code Formatter** (`src/tooling/Formatter.hpp`)
2. **Static Linter** (`src/tooling/Linter.hpp`)
3. **Code Actions & Quick Fix** (`src/tooling/CodeActions.hpp`)
4. **Language Server Protocol (LSP) qua stdio** (`release/lsp/main.cpp` -> target `autolang_lsp`)
5. **CLI Subcommands & REPL** (`release/cli/main.cpp` -> `format`, `lint`, `repl`)

## 2. Chi tiết từng công cụ

### 2.1. Code Formatter (`src/tooling/Formatter.hpp`)
- Token hóa bảo toàn nguyên vẹn chú thích dòng/khối (kể cả lồng nhau), chuỗi thường, chuỗi nội suy `${...}`, chuỗi nhiều dòng `"""..."""`, ký tự escape và số.
- Hỗ trợ tùy chọn `indentSize`, `useTabs`, `lineWidth`, `newline` (`lf`, `crlf`, `preserve`), `finalNewline`.
- API: `formatSource(source, options)` và `formatRange(source, startLine, endLine, options)`.
- Bảo đảm tính idempotent (`format(format(x)) == format(x)`) và đã sửa lỗi khoảng trắng trước dấu trừ đơn ngôi (`val y = -5`).

### 2.2. Static Linter (`src/tooling/Linter.hpp`)
- Tái sử dụng `AnalysisSnapshot`, `scopeVars`, `refsBySymbolId` và `ScriptAnalysis::computeDependencies`.
- Mã quy tắc ổn định (`AL_LINT_*`):
  - `AL_LINT_UNUSED_IMPORT` (kèm text edit xóa an toàn)
  - `AL_LINT_UNUSED_VARIABLE` (bỏ qua `_`, `this`, `it`, biến tạm nội bộ `__destruct_*`)
  - `AL_LINT_UNUSED_PARAMETER` (bỏ qua `_`, `@override`, `@native`)
  - `AL_LINT_VARIABLE_SHADOWING`
  - `AL_LINT_UNREACHABLE_CODE`
  - `AL_LINT_CONSTANT_CONDITION` (`if (true)`, `if (false)`, `while (false)`)
  - `AL_LINT_EMPTY_BLOCK` (bỏ qua thân `class`, `enum`, `constructor`, map literal và khối có chú thích)
- Hỗ trợ bật/tắt quy tắc, ghi đè severity và xuất JSON có cấu trúc.

### 2.3. Code Actions & Quick Fix (`src/tooling/CodeActions.hpp`)
- Trả về danh sách `CodeAction` kèm `edits` có kiểm tra chống chồng lấp (`hasOverlappingEdits`).
- Phân biệt rõ `safe: true` (xóa import không dùng, định dạng vùng chọn) và `safe: false` (gợi ý đổi tên định danh sai chính tả cần người dùng xem xét).
- Không tự động áp dụng sửa đổi vào tệp nguồn.

### 2.4. Language Server Protocol (`release/lsp/main.cpp`)
- Binary độc lập `autolang_lsp.exe` (7.670.534 bytes), giao tiếp JSON-RPC 2.0 với framing `Content-Length` trên `stdin`/`stdout` (không ghi log phụ ra `stdout`).
- Chuyển đổi vị trí UTF-16 code unit <-> Unicode code point.
- Hỗ trợ: `initialize`, `initialized`, `shutdown`, `exit`, `textDocument/didOpen`, `didChange`, `didClose`, `publishDiagnostics`, `completion`, `hover`, `signatureHelp`, `definition`, `references`, `prepareRename`, `rename`, `documentSymbol`, `formatting`, `rangeFormatting`, `codeAction`.
- Đã kiểm thử tích hợp thực tế bằng client JSON-RPC Node.js (`tests/scripts/test_lsp.mjs`): `LSP_JSON_RPC_INTEGRATION_PASSED`.

### 2.5. CLI & REPL (`release/cli/main.cpp`)
- Giữ nguyên hành vi chạy tệp mặc định (`autolang_cli script.atl`).
- Thêm `format [--check|--write] [--indent N] [--tabs] [--line-width N] <file.atl>`.
- Thêm `lint [--json] <file.atl>`.
- Thêm `repl` hỗ trợ nhập nhiều dòng theo cặp `{}` và các lệnh `:help`, `:reset`, `:type <expr>`, `:symbols`, `:exit`.
- Ghi rõ giới hạn REPL: mỗi đoạn lệnh được thực thi một lần mà không phát lại tác động phụ của các đoạn lệnh cũ.

## 3. Đồng bộ qua các binding

- **C++**: `src/tooling/{Formatter,Linter,CodeActions}.hpp`
- **C ABI**: `al_format_source`, `al_format_range`, `al_compiler_lint_json`, `al_compiler_get_code_actions_json`
- **Go**: `Format`, `FormatRange`, `(*Compiler).LintJSON`, `(*Compiler).GetCodeActionsJSON`
- **Python**: `format`, `format_range`, `lint`, `get_code_actions`
- **WASM**: `formatCode`, `formatCodeRange`, `lintJson`, `getCodeActionsJson`
- **TypeScript (`autolang-compiler`)**: `format`, `formatRange`, `lint`, `getCodeActions`

## 4. Kết quả kiểm thử

- C++ `autolang.exe --suite tooling`: **6/6 passed** (3.368 ms).
- Go `TestToolingFormatLintAndCodeActions`: **PASS** (trên `autolang_cabi.dll` mới).
- Python `release/pybind11/test/test_ai_dx.py`: **PASS** (`PY_EXIT=0`).
- LSP `node tests/scripts/test_lsp.mjs build/autolang_lsp.exe`: **PASS** (`LSP_JSON_RPC_INTEGRATION_PASSED`).
- CLI `format --check` và `repl`: **PASS**.
- TypeScript/Vitest `tests/ai-dx-and-tooling.test.ts`: **6/6 passed** (nằm trong 88/88 tests).

## 5. Tài liệu đã thêm

- [lsp.md](file:///D:/code/AutoLangC/docs/tooling/lsp.md)
- [cli-formatter-linter.md](file:///D:/code/AutoLangC/docs/tooling/cli-formatter-linter.md)
