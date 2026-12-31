# COMPILER_ARCHITECTURE_AUDIT — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. Phạm vi kiểm toán

Báo cáo kiểm toán vòng đời biên dịch, chi phí xử lý lặp lại của Standard Library, quyền sở hữu trạng thái và kết quả profiling trên mã nguồn thực tế của `AutoLangC` (`ACompiler`, `ParserContext`, `CompiledProgram`, `AVM`, `Lexer`, `Debugger*`, `ReflectionEngine`, `LanguageIntelligence`, `Linter`, `Formatter`, `CodeActions`, `LSP`, `WASM`) và `AutoLangNpm` (`src/index.ts`).

## 2. Vòng đời biên dịch trước tối ưu

```mermaid
flowchart TD
    A["Khởi tạo ACompiler"] --> B["Đăng ký builtInLibraries (stdlib, std/bytes, std/file, thư viện tùy chọn)"]
    B --> C["loadBuiltInFunctions() lần đầu (tokenize 22.254 token)"]
    C --> D["compile() / analyze() / lintSource() / dryRun()"]
    D --> E["refresh(): xóa toàn bộ classes, functions, AST pools, maps, stringArena"]
    E --> F["loadMainSource(): chèn @import cho toàn bộ autoImportMap"]
    F --> G["loadAnnotations(): splice 17.250 token auto-import vào context.tokens"]
    G --> H["generateBytecodes(): parse + tạo AST + optimize + vtable + emit 690 bytes nền"]
    H --> I["run(): bindNativeMetadataAndMocks() + bindAndValidateNativeLimits() + VM"]
    I --> J["Kết thúc / lần biên dịch tiếp theo quay lại bước E"]
```

### Phát hiện cốt lõi

1. `ACompiler::loadBuiltInFunctions()` đã giữ token thư viện chuẩn trong từng instance sau lần gọi đầu tiên.
2. Tuy nhiên, mỗi lần gọi `refresh()` lại xóa sạch toàn bộ `vm.data` (`classes`, `functions`, `classMap`, `funcMap`, `allMemberId`, `allMemberNullable`, `allGenericType`, `allGenericTypeNullable`, `allBytecodes`, `allOpcodeLines`, `constPool`, `stringArena`) và toàn bộ `parserContext` (`classInfo`, `functionInfo`, `globalFunction`, `genericFunctionMap`, `defaultClassMap`, `typealiasMap`, `classAliasMap`, `newClasses`, `newFunctions`, `allClassDeclarations`, `defaultValueParameter`, `staticNode`, toàn bộ AST pools và `lexerString` sau `stdLexerStringMark`).
3. Do đó, mọi đường `compile()`, `analyze()`, `lintSource()`, `dryRun()`, `checkScript()` đều phải chèn lại 17.250 token auto-import (`stdlib`: 14.911, `std/file`: 1.201, `std/bytes`: 1.138), dựng lại toàn bộ 67 lớp, 3.020 hàm (2.971 hàm native + 49 hàm non-native), 73 `typealias`, 35 `classAlias`, 2.354 `DeclarationNode`, 1.341 `ClassDeclaration`, 131 `defaultValueParameter` và 690 byte bytecode nền.
4. Trên mã nhỏ (`val x = 1 + 2`, chỉ 21 token người dùng), tổng token đi qua parser là 17.271 token (99,88% là thư viện chuẩn).

## 3. Phân rã thư viện chuẩn đo được

| Thư viện | Số token | Auto-import | Số binding native |
| --- | ---: | :---: | ---: |
| `stdlib` | 14.911 | Có | 486 |
| `std/file` | 1.201 | Có | 38 |
| `std/bytes` | 1.138 | Có | 53 |
| `std/json` | 1.913 | Không (native) / Có (npm mặc định) | 44 |
| `std/math` | 1.247 | Không (native) / Có (npm mặc định) | 44 |
| `std/regex` | 640 | Không (native) / Có (npm mặc định) | 16 |
| `std/date` | 583 | Không (native) / Có (npm mặc định) | 23 |
| `std/http` | 461 | Không (native) / Có (npm mặc định) | 5 |
| `std/time` | 160 | Không | 6 |
| **Tổng** | **22.254** | **17.250 (native)** | **715** |

Lưu ý: Trong `AutoLangNpm/src/index.ts`, mặc định hiện tại đặt `autoImport: true` cho cả `json`, `math`, `regex`, `date`, `http` nhằm bảo toàn tương thích ngược cho người dùng JS/TS.

## 4. Điểm nghẽn phụ được xác định

1. **Khởi tạo lặp lại ở từng `ACompiler`**: mỗi instance tự tokenize lại toàn bộ thư viện chuẩn (~4,05 ms).
2. **`LanguageIntelligenceEngine::analyzeSource()`**: dù sau khi tối ưu biên dịch, vẫn dựng lại 67 `ClassMeta` và 3.020 `FunctionMeta` cùng bảng symbol nền ở mỗi lần gọi `analyze()`, đồng thời duyệt `newClasses`, `newFunctions`, `allClassDeclarations` từ chỉ số `0`.
3. **`ReflectionEngine::collectAllExpressions()` / `getScriptSymbols()` / `typeOf()` / `scopeAt()`**: duyệt từ chỉ số `0` qua cả 2.979 hàm nền và 67 lớp nền.
4. **LSP (`release/lsp/main.cpp`)**: `publishDiagnostics()` gọi `snap->dispose()` ngay sau khi gửi chẩn đoán, khiến truy vấn đầu tiên sau mỗi `didOpen`/`didChange` bị cache miss và phân tích lại.
5. **Lỗi khởi tạo chưa gán (`mainFunc->opcodeIndex`)**: trong `ACompiler::generateBytecodes()`, `mainFunc->opcodeIndex` chưa được gán trước khi tính `opcodeLineCount`. Đã sửa và khởi tạo mặc định `opcodeIndex = 0` trong `Function.hpp`.

## 5. Profiling baseline trước tối ưu (Release `-O3`, 30 samples)

| Hạng mục | Median (ms) | Ghi chú |
| --- | ---: | --- |
| `firstLoadBuiltInMs` | 4,0499 | Tokenize thư viện chuẩn lần đầu trên 1 compiler |
| `compileEmpty` | 9,2648 | 0 token người dùng |
| `compileTiny` | 9,2048 | 21 token người dùng, 17.271 token qua parser |
| `compileDiff` (40 script khác nhau) | 9,2174 | Tương đương `compileTiny` |
| `compileSmall` | 9,0315 | Hàm nhỏ + gọi hàm |
| `compileMedium` | 8,2559 | Lớp + mảng + vòng lặp |
| `phaseLoadMain` | 0,0135 | Chỉ lex mã người dùng và dựng chuỗi auto-import |
| `phaseGenBc` | 6,1975 | Chiếm phần lớn chi phí parse/optimize/emit thư viện chuẩn |
| `phaseRun` | 0,0207 | Thực thi VM |
| `analyze` | 10,6793 | Compile + dựng snapshot đầy đủ |
| `lintSource` | 8,1028 | `analyzeForLint` + `lintSnapshot` (0,0090 ms) |
| `dryRun` | 8,2411 | Compile + bind metadata + chạy VM |
| `bindNativeMetadata` | 0,4929 | Duyệt 3.020 hàm |
| `schemaExportWarm` | 0,0702 | Trúng cache schema |
| `format` | 0,0140 | Không đụng compiler |

## 6. Ma trận quyền sở hữu trạng thái

| Cấu trúc | Chủ sở hữu | Có thể thay đổi | Vòng đời | Chia sẻ được | Chi phí | Rủi ro |
| --- | --- | :---: | --- | :---: | --- | --- |
| `StandardLibraryTokenEntry` | `StandardLibraryCatalog` | Không | Tiến trình | Có (bất biến) | ~598 KB | Thấp |
| `ACompiler::builtInLibraries` | `ACompiler` | Không sau `loadedBuiltIn` | Instance | Không (giữ `nativeFuncMap`) | Trung bình | Thấp |
| `CompilerBaseline` marks & `mainBytecodes` | `ACompiler` | Chỉ khi invalidate | Instance | Không | Thấp (~0,2 MB) | Trung bình (cần undo log đầy đủ) |
| `BaselineUndoLog` | `ACompiler` | Có | Một compilation | Không | Rất thấp | Trung bình |
| `AClass` / `Function` / `ClassInfo` / `FunctionInfo` nền | `ACompiler` | Có (qua undo log khi user mở rộng/kế thừa) | Baseline instance | Không | Cao | Cao nếu thiếu rollback |
| `AnalysisSnapshot::BuiltinCache` | `CompilerBaseline` (`shared_ptr<const>`) | Không | Baseline instance | Chia sẻ với snapshot của cùng baseline | Trung bình | Thấp |
| `ANativeFunctionData*` (callback) | `LibraryData::nativeFuncMap` | Không sau nạp | Instance | Không | Thấp | Cao nếu chia sẻ chéo compiler |
| `NativeMetadataRegistry` / `configuredMocks` / `nativeCallLimitConfig` | `ACompiler` / `AVM` | Có | Instance / Execution | Chỉ defaults tĩnh | Thấp | Thấp |
| `AObject*` / GC / `ObjectManager` | `AVM` | Có | Execution | Không | Biến thiên | Cao |
| `CancellationToken` | Caller / `ACompiler` | Có (atomic) | Execution | Theo token | Rất thấp | Thấp |
