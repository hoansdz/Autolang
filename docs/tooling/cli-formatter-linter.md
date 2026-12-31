# AutoLang CLI, Formatter, Linter & REPL

## CLI

```bash
# Chạy tệp kịch bản (giữ nguyên tương thích cũ)
autolang_cli script.atl

# Định dạng mã nguồn
autolang_cli format file.atl
autolang_cli format --check file.atl
autolang_cli format --write --indent 4 file.atl
autolang_cli format --tabs file.atl

# Kiểm tra tĩnh (linter)
autolang_cli lint file.atl
autolang_cli lint --json file.atl

# Chế độ tương tác REPL
autolang_cli repl
```

## Quy tắc Linter (`AL_LINT_*`)

- `AL_LINT_UNUSED_IMPORT`: Phát hiện `@import("...")` không được sử dụng (tái sử dụng phân tích phụ thuộc).
- `AL_LINT_UNUSED_VARIABLE`: Biến cục bộ khai báo nhưng không được đọc/ghi ngoài vị trí khai báo (bỏ qua `_`).
- `AL_LINT_UNUSED_PARAMETER`: Tham số hàm không được sử dụng (bỏ qua `_`, `@override`, `@native`).
- `AL_LINT_VARIABLE_SHADOWING`: Biến cục bộ hoặc tham số che khuất biến ở phạm vi bao ngoài.
- `AL_LINT_UNREACHABLE_CODE`: Câu lệnh sau `return`/`throw`/`break`/`continue` cùng khối.
- `AL_LINT_CONSTANT_CONDITION`: Điều kiện hằng như `if (true)`, `if (false)`, `while (false)`.
- `AL_LINT_EMPTY_BLOCK`: Khối rỗng `{}` không kèm chú thích (bỏ qua thân class/enum/constructor).

## Giới hạn REPL

REPL phân tích và chạy từng đoạn lệnh độc lập (hỗ trợ nhập nhiều dòng theo cặp ngoặc `{}` cùng các lệnh `:help`, `:reset`, `:type <expr>`, `:symbols`, `:exit`) và không chạy lại các tác động phụ của những đoạn lệnh trước đó.
