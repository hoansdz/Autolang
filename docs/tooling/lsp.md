# AutoLang Language Server (LSP)

`autolang_lsp` là máy chủ Language Server Protocol (JSON-RPC 2.0 qua stdio) độc lập, tái sử dụng trực tiếp `ACompiler`, `LanguageIntelligenceEngine`, `Formatter`, `Linter` và `CodeActions`. Không có phụ thuộc editor nào được đưa vào `autolang_lib` hay gói npm `autolang-compiler`.

## Build

```bash
cmake -B build -S .
cmake --build build --config Release --target autolang_lsp
```

## Khả năng hỗ trợ

- `initialize`, `initialized`, `shutdown`, `exit`
- `textDocument/didOpen`, `textDocument/didChange`, `textDocument/didClose`
- `textDocument/publishDiagnostics` (kết hợp chẩn đoán trình biên dịch chuẩn `AL_*` và `AL_LINT_*`)
- `textDocument/completion`
- `textDocument/hover`
- `textDocument/signatureHelp`
- `textDocument/definition`
- `textDocument/references`
- `textDocument/prepareRename`, `textDocument/rename`
- `textDocument/documentSymbol`
- `textDocument/formatting`, `textDocument/rangeFormatting`
- `textDocument/codeAction`

## Quy ước giao thức

- Dùng framing `Content-Length` trên `stdin`/`stdout` (không ghi log phụ vào `stdout`).
- Chuyển đổi vị trí UTF-16 <-> Unicode code point.
- Không thực thi mã người dùng và không gọi hàm bản địa trong quá trình phân tích editor.

## Tích hợp với editor hỗ trợ LSP stdio (VS Code / Cursor / Neovim)

Cấu hình ngôn ngữ chạy binary `autolang_lsp` qua transport `stdio` cho các tệp `.atl` và `.al`.
