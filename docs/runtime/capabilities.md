# Năng lực Runtime và Reflection

Tổng quan các cơ chế cách ly, quản lý bộ nhớ, giới hạn thực thi và Reflection API của `ACompiler` / `AVM` (tham chiếu source `043d51c`, `ACompiler.hpp`, `AVM.hpp`).

## Cách ly VM và reset

- Mỗi instance `ACompiler` sở hữu một `AVM` riêng.
- `ACompiler::reset()` (gọi `refresh()`) và `AVM::restart()` cho phép khởi tạo lại trạng thái.
- Lưu ý: `ParserContext::mode` hiện là biến `static` dùng chung trong quá trình compile.

## Quản lý bộ nhớ (refCount + GC)

- Quản lý mặc định bằng đếm tham chiếu (`refCount`).
- GC tùy chọn thông qua `ACompiler::setEnableGC(bool)` / `getEnableGC()` (mặc định `enableGC = false` trong `ACompilerConfig`) và kích hoạt thủ công bằng `collectGarbage()`.
- Giới hạn bộ nhớ quản lý: `setMaxManagedMemory(size_t)`, `getMaxManagedMemory()`, `getCurrentManagedMemory()`.

## Giới hạn thực thi

- **Timeout**: `setExecutionTimeoutMs(uint32_t)` / `getExecutionTimeoutMs()` (kiểm tra mỗi `TIMEOUT_CHECK_INTERVAL = 1024` opcode).
- **Giới hạn opcode**: khi biên dịch với macro `AUTOLANG_LIMIT_OPCODE`, hỗ trợ `setLimitOpcodeCount(uint32_t)` và `getLimitOpcodeCount()`.
- **Quyền file / HTTP** (khi không tắt bằng macro `NO_INCLUDE_LIBS_*`):
  - File: `setAllowFileRead`, `setAllowFileWrite`, `setAllowFileDelete`, `setAllowedFilePathsRules`, `setFileBasePath`.
  - HTTP: `setAllowedDomainsRules`, `maxDownloadSize`.

## Source mapping và chẩn đoán

- `AVM::searchLine` và `AVM::searchMainLine` ánh xạ `opcodeIndex -> (line, path)` qua `allOpcodeLines` và `allMainFunctionOpcodeLines`.
- `Diagnostic` (`ReflectionMeta.hpp`) gồm: `file`, `line`, `col`, `endLine`, `endCol`, `code`, `message`, `severity`.
- `classifyErrorCode` (`ParserContext.hpp`) phân loại 9 mã: `VAL_REASSIGNMENT`, `VISIBILITY`, `ABSTRACT_MEMBER_NOT_IMPLEMENTED`, `TYPE_MISMATCH`, `UNRESOLVED_NAME`, `CANNOT_INFER_TYPE_PARAM`, `NULLABLE_NOT_CHECKED`, `OVERLOAD_NOT_FOUND`, `SYNTAX`.

## Reflection API (phía compiler)

Khai báo trong `ACompiler.hpp`:

- Metadata đầy đủ: `getLibraries()`, `getClasses()`, `getClass(classId)`, `getFunctions()`, `getFunction(funcId)`, `getAliases()`, `getIntrinsicFunctions()`, `getScopeFunctions()`.
- Phân tích ngữ nghĩa script: `checkScript(code)`, `getScriptSymbols(code)`, `typeOf(code, line, col)`, `scopeAt(code, line, col)`.
- Tra cứu nhanh kiểu/thành viên/hàm/biến toàn cục: `isAvailableType`, `isAvailableFunction`, `isAvailableClass`, `isAvailableGlobalVariable`, `isAvailableMember`, `getMembersForType`, `getFunctionReturnType`, v.v.
- Có sẵn binding Python tương ứng (`getLibrariesPy`, `checkScriptPy`, `typeOfPy`, `scopeAtPy`, ...).

## Hạn chế hiện tại

- `outputJsonDiagnostics` mới chỉ in JSON đơn lẻ ra `stdout`, chưa xuất đầy đủ `col`, `endLine`, `endCol`, `code`, `severity`.
- `AVM::run()` chỉ in stack trace ra `stderr`, chưa trả về cấu trúc danh sách frame lỗi cho host.
- Chưa hỗ trợ VM snapshot / serialization trạng thái, breakpoint/debugger callback hooks, hot reload, incremental compilation hoặc hủy thực thi bất đồng bộ từ luồng khác.
