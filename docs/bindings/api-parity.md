# Bảng đối chiếu khả năng giữa các binding (API Parity)

Tài liệu này tổng hợp trạng thái thực tế của toàn bộ public API trên các tầng: Autolang Core (C++), C ABI, Golang (đã phát hành `v0.0.3`), WASM và TypeScript/NPM (đã phát hành `0.0.36`). Các API Language Intelligence bổ sung cho `0.0.37` / `v0.0.4` được đánh dấu rõ là đang phát triển.

| Nhóm | Capability | Core C++ | C ABI | Go | WASM | TypeScript | Trạng thái / Ghi chú |
|---|---|---|---|---|---|---|---|
| Compiler | Compile | Có | `al_compiler_compile` | `Compile` | `compile` | `compile` | Đồng bộ |
| Compiler | Run / CompileAndRun | Có | `al_compiler_run` / `compile_and_run` | `Run` / `CompileAndRun` | `run` / `compileAndRun` | `run` / `compileAndRun` | Đồng bộ |
| Compiler | Reset / Refresh | `refresh()` / `reset()` | `al_compiler_refresh` | `Refresh` | `refresh` | `refresh` | Đồng bộ |
| Compiler | Configuration | `ACompilerConfig` | JSON config + setters | `NewCompilerWithConfig` + setters | JSON config + setters | `ACompilerConfig` + setters | Đồng bộ (`executionTimeoutMs` đã bổ sung vào `CompilerLimitsConfig` TS) |
| Diagnostics | Structured check | `checkScript(code, filePath)` | `al_compiler_check_script_with_path_json` | `CheckScript` / `CheckScriptWithPath` | `checkScriptJson` | `checkScript(path, code)` | Mới expose đầy đủ trên WASM/TS; bổ sung virtual filename |
| Diagnostics | Lấy diagnostics hiện tại | `parserContext.diagnostics` | `al_compiler_get_diagnostics_json` | `GetDiagnostics` | `getDiagnosticsJson` | `getDiagnostics()` / `getErrors()` / `getWarnings()` | Mới expose |
| Diagnostics | Xóa diagnostics | `diagnostics.clear()` | `al_compiler_clear_diagnostics` | `ClearDiagnostics` | `clearDiagnostics` | `clearDiagnostics()` | Mới expose |
| Diagnostics | Callback lỗi / cảnh báo | `setOnError` / `setOnWarning` | `al_compiler_set_on_error` / `warning` | `SetOnError` / `SetOnWarning` | `setOnError` / `setOnWarning` | `setOnError` / `setOnWarning` | Giữ nguyên tương thích ngược |
| Diagnostics | Structured warnings | `ParserContext::warning` | Qua `get_diagnostics_json` | Qua `GetDiagnostics` | Qua `getDiagnosticsJson` | `getWarnings()` | Đã ghi nhận vào `diagnostics` với `severity: "warning"` |
| Symbols | Script symbols | `getScriptSymbols(code, filePath)` | `al_compiler_get_script_symbols_with_path_json` | `GetScriptSymbols` / `GetScriptSymbolsWithPath` | `getScriptSymbolsJson` | `getScriptSymbols(path, code)` | Mới expose trên WASM/TS; bổ sung virtual filename |
| Symbols | Type at position | `typeOf(code, line, col)` | `al_compiler_type_of_json` | `TypeOf` | `typeOfJson` | `typeOf(code, line, col)` | Mới expose trên WASM/TS |
| Symbols | Scope at position | `scopeAt(code, line, col)` | `al_compiler_scope_at_json` | `ScopeAt` | `scopeAtJson` | `scopeAt(code, line, col)` | Mới expose trên WASM/TS |
| Runtime | Exception message | `getExceptionMessage()` | `al_compiler_get_exception_message` | `GetException` | `getException().message` | `getException().message` | Giữ nguyên tương thích ngược |
| Runtime | Structured exception & stack trace | `getExceptionInfo()` | `al_compiler_get_exception_json` | `GetExceptionInfo` | `getException()` | `getException()` | Mới expose đầy đủ `type`, `file`, `line`, `stackTrace` từ VM |
| Runtime | Throw exception từ host | `notifier->throwException` | `al_compiler_throw_exception` | `ThrowException` | `throwException` | `throwException` | Đồng bộ |
| Module | Import cục bộ | Có | Có (qua filesystem) | Có | Hạn chế (không có OS FS mặc định) | Hạn chế | Trên WASM cần virtual module hoặc `registerBuiltInLibrary` |
| Native | Đăng ký thư viện & hàm native | `registerBuiltInLibrary` | `al_compiler_register_builtin_library` | `RegisterBuiltInLibrary` | `registerBuiltInLibrary` | `registerBuiltInLibrary` | Đồng bộ |
| Type System | Availability checks | `isAvailableType/Function/Class/GlobalVariable` | Có | Có | Có | `isAvailableType/Function/Class/GlobalVariable` | Mới expose trên TS |
| Memory | Memory usage, limit, GC | Có | Có | Có | Có | Có | Đồng bộ |
| Execution | Opcode limit & timeout | Có | Có | Có | Có | Có | Đồng bộ |
| Standard Library | `std/json`, `std/math`, `std/regex`, `std/bytes`, `std/date`, `std/file`, `std/http` | Có | Có | Có | `file`/`http` phụ thuộc cấu hình biên dịch WASM | Cấu hình qua `ACompilerConfig.libraries` | Đồng bộ |
| Security | Domain rules & file path rules | Có | Có | Có | Có | Có | Đồng bộ |
| Introspection | Libraries, classes, functions | `getLibraries/Classes/Functions` | `al_compiler_get_*_json` | `GetLibraries/Classes/Functions` | `get*_Json` | `getLibraries/Classes/Functions` | Mới expose trên WASM/TS |

## Khác biệt hợp lệ theo môi trường

- **WASM / Browser**: Không truy cập filesystem hệ điều hành trực tiếp; các thao tác đa file nên đăng ký dưới dạng module nội bộ qua `registerBuiltInLibrary` hoặc truyền mã nguồn trực tiếp.
- **Golang**: Dùng `cgo` liên kết thư viện C ABI biên dịch sẵn theo từng nền tảng (`linux_amd64`, `windows_amd64`, `darwin_amd64`, `darwin_arm64`).
- **Node.js / Browser / Web Worker**: Mỗi instance `ACompiler` tạo một `WebAssembly.Instance` độc lập (dùng chung bytecode `WebAssembly.Module` đã biên dịch, không dùng chung memory).
