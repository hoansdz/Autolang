# COMPILER_MEMORY_OWNERSHIP — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. Phân tầng sở hữu bộ nhớ

```
Process Lifetime (Bất biến, Thread-safe)
  └── StandardLibraryCatalog (~598,4 KB)
        └── std::shared_ptr<const StandardLibraryTokenEntry> (tokens + strings + estimate)

ACompiler Instance Lifetime (Cô lập hoàn toàn theo từng compiler)
  ├── builtInLibraries (giữ rawData thư viện người dùng và ANativeMap callback riêng)
  ├── CompilerBaseline (high-water marks + mainBytecodes + analysisBuiltinCache)
  │     └── BaselineUndoLog (chỉ ghi delta từ user code lên cấu trúc nền)
  ├── CompiledProgram (arena/vector của class, function, constPool, bytecode, string)
  └── ParserContext (arena AST, bảng symbol, lexerString, stringArena)

AnalysisSnapshot Lifetime (Quản lý bằng std::shared_ptr)
  ├── builtinCache (std::shared_ptr<const AnalysisSnapshot::BuiltinCache>)
  └── User symbols, diagnostics, occurrences, scopeVars, indexes

Execution Lifetime (Quản lý bởi AVM & ObjectManager / ANotifier)
  └── AObject*, GC tracking, call frames, nativeMetaEntries, nativeMockEntries, dryRunCalls
```

## 2. Quy tắc bất biến bảo đảm an toàn bộ nhớ

1. **Không con trỏ động hoặc handle host trong `StandardLibraryCatalog`**: catalog chỉ lưu chuỗi `std::string`, struct giá trị `Lexer::Token` và `Lexer::Estimate`. Mọi compiler tự ánh xạ `LexerStringId` và giữ bảng `ANativeFunctionData` riêng.
2. **Thứ tự rollback LIFO nghiêm ngặt**: `BaselineUndoLog` luôn được hoàn tác theo thứ tự ngược **trước** khi gọi `StringArena::rewind()`, bảo đảm mọi `std::string_view` trỏ vào vùng nhớ user string đều bị xóa khỏi `classAliasMap` / `AClass::funcMap` trước khi trang nhớ được tái sử dụng.
3. **Sở hữu `AString` trong `constPool`**: `CompiledProgram::registerConstPool` đặt `FLAG_IS_REF` sau khi chuyển buffer sang `stringArena`. Khi rollback, `delete s` chỉ giải phóng wrapper `AString` của user const string và không chạm tới `stringArena`.
4. **Sở hữu `ChunkArena::rewind()` và `NonReallocatePool::rewind()`**:
   - `ChunkArena` tổ chức danh sách liên kết các chunk cố định kích thước; mọi chunk dưới head luôn chứa đầy đủ `size` phần tử đã khởi tạo. `rewind()` gọi destructor đúng khoảng `[m.index, index)` và giải phóng chunk mới phát sinh.
   - `NonReallocatePool` giữ nguyên mảng `objects` nền để tránh vô hiệu hóa con trỏ nền; các phần tử vượt dung lượng nằm trong `vecs` và được `delete` khi `rewind()`.
5. **Thứ tự hủy `ACompiler::~ACompiler()`**: vô hiệu hóa `baseline->undo.active = false` và xóa con trỏ `vm.data.undoLog` / `parserContext.undoLog` trước khi giải phóng `vm.data` và `parserContext`.
6. **Không rò rỉ tham chiếu chéo compiler**: `buildBaseline()` dùng `LibraryData` cục bộ cho `__autolang_baseline__` và đặt `mainSource = nullptr`, `mainLexerContext = nullptr` sau khi xong. Khi `buildBaseline()` thất bại, phải thực hiện **trước** khi thêm `mainSource` vào `generatedLibraries` để tránh use-after-free.
7. **Không dùng `memcpy` cho đối tượng non-trivially copyable**: toàn bộ state reuse dựa trên arena mark/rewind và copy rõ ràng cho từng `HashMap` nhỏ (`mainScope0`).
8. **An toàn `AnalysisSnapshot`**: `builtinCache` giữ bởi `std::shared_ptr<const BuiltinCache>`, nên snapshot vẫn hợp lệ ngay cả khi compiler biên dịch script khác, invalidate baseline hoặc bị hủy.

## 3. Số liệu kiểm chứng bộ nhớ

- `StandardLibraryCatalog`: **598,4 KB** (dùng chung cho mọi compiler trong tiến trình).
- Chênh lệch bộ nhớ sau 10.000 lượt compile script khác nhau: **0 KB**.
- Chênh lệch bộ nhớ sau 10.000 compile + 1.000 run + 1.000 dryRun + 1.000 lint: **0 KB**.
- Bộ nhớ trung bình mỗi `ACompiler` (mẫu 10 instance đã compile): **7.309,6 KB** (trước tối ưu: **7.034,8 KB**, chênh +3,9%).
- Đa luồng: 8 thread x 50 compile song song trên 8 compiler độc lập đều an toàn tuyệt đối (400/400 OK).

## 4. Tầng sở hữu `ProgramHandle`, `ProgramFunctionHandle` và `RuntimeValue` (2026-12-31)

- `ACompiler` sở hữu `std::shared_ptr<CompilerAliveState>` (`alive`, `compilerGeneration`, `libraryGeneration`, `compiler`).
- `ProgramHandle` sở hữu `std::shared_ptr<CompilerAliveState>` và `ProgramSnapshot` (chỉ chứa phần delta trên nền `CompilerBaseline`: bytecode slice, opcode lines, constant pool, delta classes/functions, `FunctionMetaSnapshot`, và baseline mutation patches).
- `ProgramFunctionHandle` giữ `std::weak_ptr<ProgramHandle>` (tự mất hiệu lực an toàn khi program hoặc compiler bị hủy).
- `RuntimeValue` thuộc sở hữu hoàn toàn của host (không mang `AObject*` ra khỏi vòng đời VM).
- Bộ nhớ trung bình mỗi chương trình (mẫu 100 program đồng tồn tại): `avgSnapshotEstimatedBytes` = **1.232,9 B** (~1,2 KB), `avgPrivateDeltaBytes` = **33.218,6 B** (~32,4 KB, so với **7.309,6 KB** mỗi `ACompiler`).
