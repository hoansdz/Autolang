# STANDARD_LIBRARY_REUSE_DESIGN — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. So sánh các phương án kiến trúc

| Phương án | Chi phí compile | Khởi tạo | Bộ nhớ | Kích thước binary | Độ phức tạp | Rủi ro sở hữu | Tương thích generic / permission / WASM |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1. Chỉ cache token (trạng thái cũ) | Cao (9,2 ms) | Trung bình | Thấp | Không đổi | Rất thấp | Thấp | Cao |
| 2. Pre-parsed Declarations | Trung bình | Trung bình | Trung bình | Thấp | Trung bình-Cao | Trung bình | Trung bình (khó với generic template) |
| 3. Precompiled Immutable Metadata (chỉ `StandardLibraryCatalog`) | Trung bình nếu vẫn re-parse | Nhanh | Thấp (~598 KB chung) | Thấp | Thấp | Rất thấp | Cao |
| 4. Generated C++ Metadata Tables | Thấp-Trung bình | Nhanh | Thấp | Tăng (nguy cơ lặp chuỗi/metadata) | Cao (build-time codegen) | Trung bình | Trung bình |
| 5. Compiler-local Reusable Baseline | Rất thấp (0,0089 ms tiny) | Bằng cũ | Tăng nhẹ (~+1,7% đến +3,9%) | Nhỏ | Trung bình | Trung bình (cần undo log) | Cao |
| **6. Hybrid (Option 3 + Option 5) — ĐÃ CHỌN** | **Rất thấp (0,0089 ms)** | **Nhanh (lex 1 lần/tiến trình)** | **Tối ưu (chỉ +598 KB chung)** | **Nhỏ (+1,66% WASM)** | **Trung bình, gọn** | **Đã kiểm soát bằng LIFO undo log** | **Đầy đủ 100%** |

## 2. Kiến trúc được lựa chọn (Hybrid: `StandardLibraryCatalog` + `CompilerBaseline`)

```mermaid
flowchart TD
    CAT["StandardLibraryCatalog (bất biến, theo tiến trình, thread-safe, 598 KB)"]
    CAT --> CA["ACompiler A"]
    CAT --> CB["ACompiler B"]
    CA --> BA["CompilerBaseline A (67 lớp, 3.020 hàm, 690 byte nền)"]
    CB --> BB["CompilerBaseline B (độc lập callback và quyền)"]
    BA --> UA["User code A + BaselineUndoLog"]
    BB --> UB["User code B + BaselineUndoLog"]
    UA --> RA["Rollback O(user delta) -> về đúng BA"]
    UB --> RB["Rollback O(user delta) -> về đúng BB"]
```

### Tầng 1: `StandardLibraryCatalog` (`src/frontend/stdlib/`)

- Singleton khởi tạo một lần, bảo vệ bằng `std::mutex`, chỉ chứa dữ liệu bất biến sau khi lex xong.
- Khóa tra cứu gồm `(path, sourceLength, wyhash(source))` để không bao giờ dùng token cũ nếu nguồn thư viện thay đổi (ví dụ `std/math` theo cấu hình `kotlinCompat`).
- Không chứa `ACompiler*`, `AVM*`, `ANotifier*`, `AObject*`, `PyObject*`, hay handle JavaScript.
- Remap `LexerStringId` từ bảng từ khóa cố định (`0..lexerIdUnit`) sang `parserContext` của từng compiler.
- Bộ đếm `lexCount` và `cacheHits` xác nhận mỗi thư viện chuẩn chỉ bị lex đúng 1 lần trên toàn tiến trình.

### Tầng 2: `CompilerBaseline` & `BaselineUndoLog` (`src/frontend/parser/BaselineState.hpp`)

- Được xây dựng 1 lần cho mỗi `ACompiler` trước lần biên dịch người dùng đầu tiên (giữ nguyên đúng thứ tự đăng ký thư viện để `"stdlib"` luôn nạp trước `"std/bytes"`, `"std/file"`, và thư viện auto-import của host).
- Lưu high-water mark cho toàn bộ container và arena:
  - `CompiledProgram`: `classes`, `functions`, `constPool`, `allBytecodes`, `allOpcodeLines`, `allMemberId`, `allMemberNullable`, `allGenericType`, `allGenericTypeNullable`, `stringArena`, `functionAllocator`, `classAllocator`, `constObjectAllocator`.
  - `ParserContext`: `classInfo`, `functionInfo`, `staticNode`, `allClassDeclarations`, `defaultValueParameter`, `mainScope0`, `mainDeclarationCount`, `tempVariableCount`, `lexerString`, `stringArena`, 3 `NonReallocatePool`, và 36 `ChunkArena`.
  - Bytecode tĩnh của `.main` (`mainBytecodes`, `mainOpcodeLines`) được tách khỏi đuôi `allBytecodes` và ghép lại trực tiếp khi phát bytecode người dùng.
- `BaselineUndoLog` chỉ ghi nhận thay đổi phát sinh từ mã người dùng chạm vào cấu trúc nền:
  - Các map toàn cục (`classMap`, `funcMap`, `defaultClassMap`, `typealiasMap`, `classAliasMap`, `globalFunction`, `genericFunctionMap`).
  - Các sửa đổi lên lớp/hàm nền khi người dùng viết extension method (`String.shoutTest()`), kế thừa (`class MyErr extends Exception`), hoặc generic specialization (`AClass::funcMap`, `ClassInfo::allFunction`, `func`, `staticFunc`, `genericFunctionMap`, `createFunctionNodes`, `childClasses`, `vtable`, cờ virtual).
  - Các thay đổi trên `GenericDeclarationNode` (`allClassDeclarations`, `allCallNodes`).
  - Các hằng mới thêm vào `constIntMap`, `constCharMap`, `constFloatMap`, `constStringMap` (giải phóng `AString*` wrapper khi rollback vì dữ liệu chuỗi nằm trong `stringArena`).
- Mọi thao tác rollback được thực hiện theo thứ tự ngược (LIFO) **trước** khi rewind `stringArena`, bảo đảm không có `std::string_view` treo.
- Sau khi rollback, `parserContext.vtablesBuilt` được đặt về `false` để `generateBytecodes()` luôn dựng vtable theo batch cho các lớp người dùng mới.

### Tầng 3: Tái sử dụng trong Analysis, Tooling và LSP

- `CompilerBaseline::analysisBuiltinCache` lưu `shared_ptr<const AnalysisSnapshot::BuiltinCache>` (67 `ClassMeta`, 3.020 `FunctionMeta`, bảng symbol nền và map ID).
- `typealiasNames` vẫn được thu thập lại mỗi lần (~73 mục) để không bỏ sót `typealias` do người dùng khai báo.
- `LanguageIntelligenceEngine` và `ReflectionEngine` (`collectAllExpressions`, `getScriptSymbols`, `typeOf`, `scopeAt`) bắt đầu vòng lặp từ `getBaselineNewClassesCount()`, `getBaselineNewFunctionsCount()`, `getBaselineAllClassDeclsCount()`.
- `release/lsp/main.cpp` giữ `AnalysisSnapshot` sống sau `publishDiagnostics` trong `docSnapshots[uri]` và chỉ giải phóng khi `didClose` hoặc `shutdown`.

## 3. Chiến lược invalidation & fallback

Baseline tự động vô hiệu hóa và quay về `refresh()` đầy đủ trong các trường hợp:

- Thay đổi `setKotlinCompat()`.
- Gọi `registerLibraryFunction()` (do `ankerl::unordered_dense::map` có thể rehash làm đổi địa chỉ `ANativeFunctionData*`).
- Tập khóa trong `autoImportMap` thay đổi so với `baseline->includedAutoImports`.
- Quá trình `buildBaseline()` gặp lỗi cú pháp/ngữ nghĩa trong thư viện auto-import do host đăng ký (giữ nguyên `shouldRefresh` để báo lỗi chính xác và không làm hỏng bộ nhớ).

## 4. Phương án bị loại bỏ

- **Code generation C++ cho bảng metadata stdlib**: làm tăng kích thước binary WASM, phải duy trì hạ tầng sinh mã song song, trong khi không giải quyết được nhu cầu `GenericData` / `ClassInfo` khi người dùng instantiate `Array<T>`, `Map<K, V>`, `Set<T>`.
- **Tắt/thu hẹp `-sASYNCIFY` toàn cục trong WASM**: sau khi áp dụng `CompilerBaseline`, `dryRunStrict` trên WASM đã giảm xuống `3,559 ms` (thấp hơn 5,6x so với mục tiêu `< 20 ms`), nên giữ nguyên cấu hình Asyncify đã xác minh để bảo đảm an toàn tuyệt đối cho HTTP fetch và callback bất đồng bộ.
