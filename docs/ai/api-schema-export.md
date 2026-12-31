# API Schema Export

## Mục đích

Xuất toàn bộ API mà script được phép sử dụng từ `ReflectionEngine` sẵn có sang định dạng có cấu trúc cho LLM và công cụ phát triển, không tạo hệ thống reflection thứ hai và không parse regex source header.

## Public API

- **C++**: `exportApiSchema(options)`, `exportApiMarkdown(options)`, `exportCompactSchema(options)`
- **C ABI**: `al_compiler_export_api_schema_json`, `al_compiler_export_api_markdown`, `al_compiler_export_compact_schema`
- **Python**: `export_api_schema(options=None)`, `export_api_markdown(options=None)`, `export_compact_schema(options=None)`
- **Go**: `ExportApiSchema(opts)`, `ExportApiMarkdown(opts)`, `ExportCompactSchema(opts)`
- **WASM / JS**: `exportApiSchemaJson(optionsJson)`, `exportApiMarkdown(optionsJson)`, `exportCompactSchema(optionsJson)`

## Định dạng hỗ trợ

1. **JSON** (`schemaVersion: 1`): Đầy đủ `libraries`, `classes`, `generics`, `constructors`, `methods`, `properties`, `functions`, `enumEntries`, `documentation`, `hasDefault`, `nullable`, `typeDetail` lồng nhau.
2. **Markdown**: Phù hợp đưa vào tài liệu và prompt đọc hiểu.
3. **Compact Text**: Tối ưu số lượng token mà vẫn giữ nguyên tên tham số, overload, generic lồng nhau và nullable.

## Tùy chọn lọc

- `includeBuiltins` (mặc định `true`)
- `includeStandardLibrary` (mặc định `true`)
- `includeNativeLibraries` (mặc định `true`)
- `includeDocumentation` (mặc định `true`)
- `includePrivate` (mặc định `false`)
- `libraries`: Danh sách thư viện được phép xuất
- `classes`: Danh sách lớp được phép xuất

## Bảo mật và tính xác định

- Thành viên `private`/`protected`, tên nội bộ bắt đầu bằng `.` và thư viện bị vô hiệu hóa không được xuất mặc định.
- Không thực thi script hay native callback khi xuất schema.
- Kết quả được sắp xếp tất định (deterministic), không phụ thuộc thứ tự iteration của bảng băm.
