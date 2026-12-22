# PERFORMANCE_REPORT

## Kiến trúc tái sử dụng kết quả phân tích

- Trước đây (`0.0.36`): Mỗi lần IDE gọi `checkScript()`, `getScriptSymbols()`, `typeOf()`, `scopeAt()`, compiler đều thực hiện `refresh() -> loadMainSource() -> generateBytecodes()` lại từ đầu.
- Hiện tại (`0.0.37` / `v0.0.4`):
  - `analyze(path, code)` (hoặc `analyzeProject`) chạy Lexer + Parser + Semantic Check **1 lần duy nhất** và lập chỉ mục vào `AnalysisSnapshot`.
  - Mọi truy vấn tiếp theo (`getTypeAtPosition`, `getDefinitionAtPosition`, `findReferences`, `prepareRename`, `getRenameEdits`, `getCompletions`, `getSignatureHelp`) chỉ đọc trên snapshot trong bộ nhớ mà không parse lại AST hay chạy bytecode.
  - `disposeAnalysis()` xóa sạch toàn bộ vector/map và giải phóng `std::shared_ptr<AnalysisSnapshot>`.

## Trạng thái Benchmark

- Benchmark định lượng (100/500/1.000/3.000 dòng, 10/50 module, WASM heap growth) chưa được chạy tự động trong phiên này vì đang hoàn tất biên dịch Core và chưa rebuild artifact WASM/Go DLL.
- Các con số benchmark thực tế cần được thu thập sau khi rebuild Release + WASM trên cùng máy benchmark.

## Khuyến nghị tích hợp cho IDE / Web Worker

1. Tạo một instance `ACompiler` duy nhất trong Web Worker.
2. Debounce `analyze(path, source)` (200-400 ms) khi người dùng nhập mã.
3. Thực hiện toàn bộ truy vấn hover, definition, references, completion, signature help trực tiếp trên snapshot vừa phân tích.
4. Gọi `disposeAnalysis()` trước khi đóng file lớn hoặc `dispose()` khi đóng workspace.
