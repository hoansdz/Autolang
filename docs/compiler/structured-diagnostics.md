# Structured Diagnostics

## Mục đích

Chuẩn hóa lỗi lexer, parser, compiler và runtime sang cấu trúc JSON thống nhất để AI tự sửa mã, IDE hiển thị vị trí lỗi chính xác và host xử lý tự động theo mã lỗi ổn định `AL_*`.

## Public API

- **C++**: `getStructuredDiagnostics()`, `getStructuredDiagnosticsJson()`
- **C ABI**: `al_compiler_get_structured_diagnostics_json`
- **Python**: `get_structured_diagnostics()`, `get_structured_diagnostics_json()`
- **Go**: `GetStructuredDiagnostics()`, `GetStructuredDiagnosticsJSON()`
- **WASM / JS**: `getStructuredDiagnosticsJson()`

Các API cũ (`checkScript`, `getDiagnosticsJson`, `Diagnostic::code`) được giữ nguyên hoàn toàn để đảm bảo tương thích ngược.

## Quy ước vị trí nguồn

- `line`: 1-based.
- `column`: 1-based, đếm theo **Unicode code point** (UTF-8).
- `end.column`: 1-based, exclusive.

## Định dạng JSON

```json
{
  "code": "AL_TYPE_MISMATCH",
  "legacyCode": "TYPE_MISMATCH",
  "severity": "error",
  "category": "type",
  "phase": "compile",
  "message": "Type mismatch: expected 'Int' but found 'String'",
  "file": "main.atl",
  "range": {
    "start": { "line": 1, "column": 14 },
    "end": { "line": 1, "column": 21 }
  },
  "expected": "Int",
  "actual": "String",
  "suggestions": [],
  "relatedInformation": []
}
```

## Nhóm mã lỗi chuẩn

Khai báo tập trung tại `src/shared/ErrorCodes.hpp`: `AL_LEX_*`, `AL_PARSE_*`, `AL_TYPE_*`, `AL_GENERIC_*`, `AL_NULLABLE_*`, `AL_SYMBOL_*`, `AL_IMPORT_*`, `AL_RUNTIME_*`, `AL_MEMORY_LIMIT_EXCEEDED`, `AL_LIMIT_OPCODE`, `AL_LIMIT_TIMEOUT`, `AL_LIMIT_NATIVE_CALL`, `AL_NATIVE_*`, `AL_CANCELLED`, `AL_INTERNAL_ERROR`.

## Tích hợp

- Lỗi biên dịch và cảnh báo từ `ParserContext`.
- Lỗi runtime (`AL_RUNTIME_DIVISION_BY_ZERO`, `AL_RUNTIME_STACK_OVERFLOW`, `AL_RUNTIME_INDEX_OUT_OF_BOUNDS`, ...), giới hạn tài nguyên và cancellation, kèm `relatedInformation` từ stack trace.
- Gợi ý tự động tái sử dụng `NameSuggestions` (rapidfuzz), chỉ cung cấp `edit` (`range` + `newText`) khi xác định chính xác vị trí và chuỗi thay thế.
