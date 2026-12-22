# LANGUAGE_INTELLIGENCE_REPORT

## 1. Kiến trúc phân tích hiện tại

AutolangC sử dụng pipeline `Lexer -> Parser -> AST -> Semantic/Type Check -> Bytecode`. Các node AST (`ExprNode`, `HasClassIdNode`, `DeclarationNode`, `VarNode`, `GetPropNode`, `CallNode`, `CreateFuncNode`, `CreateClassNode`) đã lưu sẵn `mode` (virtual file), `line`, `col`, `endLine`, `endCol`, `classId`, `classDeclaration`, `declaration*` và `funcId`.

## 2. Những gì đã tận dụng lại

- `Lexer::Token` và `Lexer::byteOffsetToCol` (đếm cột theo Unicode code point, 1-based).
- `ReflectionMeta.hpp` và `ReflectionEngine.hpp` (dựng `TypeMeta`, `VarMeta`, `FunctionMeta`, `ClassMeta`, `Diagnostic`).
- `classifyErrorCode` trong `ParserContext.hpp`.
- `registerBuiltInLibrary` để hỗ trợ multi-file virtual modules trong `analyzeProject`.
- `StreamSilencer` và `suppressErrorOutput` để không rò rỉ stdout/stderr khi phân tích.

## 3. Những gì đã triển khai mới

1. **Unicode & Lexical Diagnostics (`src/frontend/lexer/Lexer.cpp`, `LexerLiteral.cpp`)**:
   - Đọc trọn vẹn code point UTF-8 multi-byte, không cắt giữa code point và không âm thầm bỏ qua byte >= 0x80.
   - Phát `LexerError` rõ ràng với đúng `line`, `col`, `endLine`, `endCol` (Unicode code point).
   - Cho phép tiếp tục thu thập nhiều lỗi trên cùng một dòng.
   - Ép kiểu `static_cast<unsigned char>` cho `std::isblank`, `std::isdigit`, `std::isalpha`.
   - Sửa lỗi đọc quá cuối dòng trong raw string (`LexerLiteral.cpp`).
2. **Source Span & Symbol Identity (`ReflectionMeta.hpp`, `LanguageIntelligence.hpp`)**:
   - Bổ sung `SourcePosition`, `SourceRange` (1-based, exclusive `endCol`).
   - Bổ sung `id`/`symbolId`, `kind`, `module`, `parentId`, `range`, `selectionRange` cho `VarMeta`, `FunctionMeta`, `ClassMeta`.
   - Định danh chuỗi ổn định trong 1 phiên phân tích, không lộ con trỏ bộ nhớ C++.
3. **Improved Type Resolution (`ReflectionEngine.hpp`, `LanguageIntelligence.hpp`)**:
   - Hỗ trợ khớp **innermost span** (`start <= pos < endExclusive`) trước khi fallback về `endCol == col - 1` / `endCol == col`.
   - `typeOf()` và `getTypeAtPosition()` hoạt động tại vị trí sử dụng bên trong identifier, biểu thức, property access, call.
4. **Language Intelligence Engine (`LanguageIntelligence.hpp`, `LanguageIntelligenceJson.hpp`)**:
   - `AnalysisSnapshot`: phân tích 1 lần duy nhất, tái sử dụng cho nhiều truy vấn metadata.
   - `analyzeProject`: phân tích dự án nhiều file trong memory qua virtual modules.
   - `getDefinitionAtPosition`: giải quyết declaration cho biến local, global, param, property, method, function, class, enum và built-in (`isBuiltin: true`, không tạo source giả).
   - `findReferences`: tra cứu theo `symbolId`, phân biệt scope và class khác nhau, gắn loại `declaration | read | write | call`.
   - `prepareRename` & `getRenameEdits`: kiểm tra hợp lệ tên mới, từ khóa bảo lưu, built-in/native, trùng tên top-level trước khi sinh `TextEdit[]`.
   - `getCompletions`: hỗ trợ member completion (sau `.` / `?.`) và scope completion.
   - `getSignatureHelp`: nhận diện lời gọi và đếm `activeParameter` theo dấu phẩy.
5. **Đồng bộ Release & Audit Fixes**:
   - Đồng bộ `AutoLangNpm/package-lock.json` từ `0.0.35` lên `0.0.36`.
   - Cập nhật trạng thái phát hành `0.0.36` / `v0.0.3` trong 5 tài liệu cốt lõi.
   - Sửa `AutolangNativeFunc` theo semantics thực tế của `JSFunction.hpp` (bổ sung `AutolangNativeFunction` và `AutolangNativeMethod`).
   - Chuẩn hóa `ADiagnosticSeverity` (`"error" | "warning" | "info" | "hint"`).
   - Xử lý `Symbol.dispose` an toàn cho consumer `target: "ES2022", strict: true, skipLibCheck: false` và runtime chưa hỗ trợ `Symbol.dispose`.
   - Bổ sung `TakeOutput()` (Go) và `takeOutput()` (TS), giữ nguyên hành vi tích lũy của `GetOutput()` / `getOutput()`.

## 4. Giới hạn hiện tại

- Chưa triển khai incremental compilation toàn diện (chỉ tái sử dụng kết quả qua `AnalysisSnapshot`).
- Chưa có error recovery đầy đủ cho mọi cú pháp dở dang phức tạp ngoài cơ chế auto-close ngoặc và catch theo dòng/khối.
- Native artifact WASM (`autolang.wasm`) và Go DLL (`autolang_cabi.dll`) chưa được rebuild trong phiên này nếu không có toolchain Emscripten/CGO đầy đủ trên môi trường chạy.
- `getRenameEdits` hiện kiểm tra trùng tên top-level (global/class/enum), chưa phân tích toàn bộ kịch bản shadowing lồng nhau phức tạp giữa các block.
