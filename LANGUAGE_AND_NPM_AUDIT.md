# LANGUAGE_AND_NPM_AUDIT — AutoLangC & AutoLangNpm

Ngày kiểm toán: 2026-12-30  
Repositories đã kiểm tra trực tiếp:
- `D:\code\AutoLangC` (C++17 Core, VM, Stdlib, CLI, C ABI, Go, Python, WebAssembly)
- `D:\code\AutoLangNpm` (`autolang-compiler` v0.0.40, published trên npm: v0.0.39)

## 1. Baseline đã xác minh trực tiếp trên source hiện tại

| Thành phần | Lệnh xác minh | Kết quả |
| --- | --- | --- |
| C++ Core & CTest | `ctest --test-dir build -C Release --output-on-failure` | **10/10 suites passed (100%)**, 24,54 s |
| Go (`autolang_cabi.dll`) | `go test -count=1 ./...` | **PASS**, 5,369 s |
| Python (`autolang.cp313-win_amd64.pyd`) | `python release/pybind11/test/test_ai_dx.py` (kèm `D:\mingw64\bin` trong `PATH`) | **PASS** (nhưng fail nếu thiếu MinGW runtime DLL trong `PATH`) |
| TypeScript / Vitest (`AutoLangNpm`) | `npm test` | **10/10 test files, 82/82 tests passed**, 17,05 s |
| npm registry (`autolang-compiler`) | `npm view autolang-compiler version dist-tags versions dist --json` | Published: **0.0.39** (`fileCount: 6`, `unpackedSize: 16.663.574 bytes`) |

## 2. Kiểm kê phân loại tính năng toàn hệ sinh thái

| Nhóm | Tính năng | Phân loại | Ghi chú thực tế từ source |
| --- | --- | --- | --- |
| Runtime Intelligence | Execution Report | Fully Implemented | Đã có trên 6 binding; **Implemented but Not Tested** trên Vitest `AutoLangNpm` |
| Runtime Intelligence | Native Call Limits | Fully Implemented | Đã có trên 6 binding; **Implemented but Not Tested** trên Vitest `AutoLangNpm` |
| Runtime Intelligence | Cancellation Token | Partially Implemented | Hoạt động đầy đủ trên C++, C ABI, Go, Python (GIL-safe); WASM/JS giới hạn single-thread safe points |
| Runtime Intelligence | API Schema Export | Fully Implemented | JSON/Markdown/Compact + cache invalidation; **Implemented but Not Tested** trên Vitest |
| Runtime Intelligence | Structured Diagnostics | Inconsistent | C++ Core/LIJson có `errorCode` (`AL_*`); `release/wasm/main.cpp` có **bản sao** `diagnosticToJson` thiếu `errorCode` |
| AI DX | Execution Trace | Fully Implemented | Bounded buffer + redaction; **Implemented but Not Tested** trên Vitest |
| AI DX | Dependency Analysis | Fully Implemented | Tích hợp `AnalysisSnapshot`; **Implemented but Not Tested** trên Vitest |
| AI DX | Capability Manifest & Enforcement | Fully Implemented | Thực thi tại `AVM::invokeNativeFunction()`; **Implemented but Not Tested** trên Vitest |
| AI DX | Side Effect Analysis | Fully Implemented | Fixed-point trên call graph; **Implemented but Not Tested** trên Vitest |
| AI DX | Native Mock Functions | Partially Implemented | Hỗ trợ JsonValue/Sequence/Null/Void/Error/Callback; **thiếu Enum mock** dù `classInfo->constValue` có đủ metadata |
| AI DX | Strict Dry Run | Fully Implemented | Chạy trên VM hiện có với `DryRunGuard`; `AutoLangNpm` expose sync `dryRun()` |
| Language | Named Arguments | Fully Implemented | `CallNode.cpp` hỗ trợ đầy đủ hàm, method, primary/secondary constructor, default param, kế thừa (`named_arguments.atl`). Cần kiểm thử thêm native callback Python `self` / JS `this` |
| Language | Nullable Operators (`T?`, `?.`, `?:`, `??`, `!`) | Fully Implemented | Đầy đủ short-circuit, smart cast, elvis control flow (`break`/`continue`/`return`/`throw`). Ghi chú: đã có cả `?:` và `??` trong parser hiện tại |
| Language | Type Alias | Fully Implemented | Top-level `typealias Name<T> = ...`, chaining, nullable, generic, class alias; có test circular/duplicate/collision |
| Language | Enum | Partially Implemented (bug runtime flag + thiếu binding/mock) | Grammar và `when(this)` hoạt động (`enum.atl`), **lỗi nghiêm trọng** tại `CompiledProgram.cpp:137` (`OBJ_IS_CONST & OBJ_IS_NO_DATA == 0`); chưa hỗ trợ convert/mock Enum trong JS/PY/NativeMock |
| Language | Destructuring | Partially Implemented (thiếu null check) | `DestructureNode.cpp` hỗ trợ array/object/for-loop/lambda/`_` wildcard; **thiếu kiểm tra `sourceExpr->isNullable()`** |
| Developer Tooling | Code Formatter | Missing | Chưa có API `format`/`formatRange` và lệnh CLI |
| Developer Tooling | Linter | Missing | Chưa có module phân tích tĩnh cảnh báo unused/unreachable/shadowing/constant condition |
| Developer Tooling | Code Actions / Quick Fix | Missing | Chưa có bộ tạo text edits có cấu trúc từ diagnostics/lint |
| Developer Tooling | Language Server Protocol (LSP) | Missing | Đã có `LanguageIntelligenceEngine` đầy đủ, chưa có adapter JSON-RPC stdio |
| Developer Tooling | REPL | Missing | `release/cli/main.cpp` chỉ chạy file `<file.atl>` |
| Packaging | Python Windows `.pyd` | Inconsistent | Phụ thuộc `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` từ MinGW (`setup.py` thiếu cờ static link runtime) |
| Packaging | `autolang-compiler` npm package | Inconsistent / Duplicated | `wasm-base64.ts` (9,18 MB) bị nhúng vào **cả** `dist/index.js` (9,27 MB) và `dist/index.mjs` (9,27 MB) = >18,5 MB unpacked; thiếu `LICENSE`, metadata `package.json`, consumer tests; `README.md` dùng arrow function sai quy tắc `@js_object` |

## 3. Lỗi nghiêm trọng phát hiện trực tiếp trong đợt kiểm toán

1. **`CompiledProgram.cpp:137` — Sai toán tử bit cho Enum constant pool**
   `obj->flags = AObject::Flags::OBJ_IS_CONST & AObject::Flags::OBJ_IS_NO_DATA;` cho kết quả `0` thay vì `OBJ_IS_CONST | OBJ_IS_NO_DATA`. Gây rủi ro enum hằng bị thay đổi `refCount` hoặc giải phóng sai.
2. **`release/pybind11/release/setup.py` — Thiếu liên kết tĩnh runtime MinGW**
   `autolang.cp313-win_amd64.pyd` phụ thuộc động vào `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` (trong khi `autolang_cabi.dll` của Go đã liên kết tĩnh sạch sẽ).
3. **`release/wasm/main.cpp` — Trùng lặp serializer & thiếu `errorCode` (`AL_*`)**
   Tự định nghĩa lại `typeMetaToJson`, `varMetaToJson`, `genericMetaToJson`, `functionMetaToJson`, `classMetaToJson`, `diagnosticToJson` thay vì tái sử dụng `Autolang::LIJson`. Bản duplicate `diagnosticToJson` bỏ sót `errorCode`.
4. **`src/frontend/parser/node/DestructureNode.cpp` — Không chặn destructuring trên biểu thức nullable**
   `DestructureNode::optimize` chỉ từ chối `Null`/`Void`, không báo lỗi compile-time khi `sourceExpr->isNullable()` là `true`.
5. **`src/shared/JSFunction.hpp` — Mất độ chính xác âm thầm cho `Int64` & thông báo lỗi sai ngữ cảnh**
   `aobjectToJs` ép trực tiếp `int64_t` về `double`; `jsValueToAObject` đọc `double` rồi ép về `int64_t` mà không kiểm tra `Number.MAX_SAFE_INTEGER`. Ngoài ra thông báo lỗi ghi cứng `"in array element"` cho mọi ngữ cảnh chuyển đổi.
6. **`src/shared/NativeMockJson.hpp` — Chưa hỗ trợ mock `Enum` an toàn**
   Trả `AL_DRY_RUN_UNSUPPORTED_OPERATION` dù `classInfo->constValue` chứa đầy đủ danh sách member hợp lệ.
7. **`CMakeLists.txt` & `build_wasm.ps1` — Hardcode đường dẫn máy phát triển**
   `CMakeLists.txt:96` hardcode `RUNTIME_OUTPUT_DIRECTORY "D:/code/AutoLangNpm/bin"`. `build_wasm.ps1` hardcode `D:\emsdk` và `D:\code\AutoLangNpm`.
8. **`D:\code\AutoLangNpm` — Dung lượng gói phình gấp đôi & thiếu kiểm thử/tài liệu/giấy phép**
   - `dist/index.js` = 9,27 MB + `dist/index.mjs` = 9,27 MB (nhúng trùng `wasm-base64.ts` 9,18 MB).
   - Thiếu `LICENSE`, thiếu `engines`, `sideEffects`, `license`, `repository`, `keywords`, `typecheck`, `pack:check`, `test:consumer`.
   - `README.md` chứa ví dụ native instance method dùng arrow function `(thisArg, name, value) => ...` trái với `AGENTS.md`.
   - Không có test Vitest cho Runtime Intelligence và AI DX APIs.
   - Không có kiểm thử tarball `.tgz` thực tế trên consumer độc lập.

## 4. Kế hoạch triển khai đồng bộ

1. **Part A — Release Hardening**: Sửa bug enum flag `|`, hoàn thiện mock Enum an toàn từ `classInfo->constValue`, kiểm tra nullability trong `DestructureNode`, sửa `Int64` precision handling trong `JSFunction.hpp`, hợp nhất serializer `LIJson` trong `release/wasm/main.cpp`, sửa lỗi static link MinGW cho Python `.pyd`, bỏ hardcode path trong `CMakeLists.txt` & `build_wasm.ps1`.
2. **Part B — NPM Package Audit & Optimization**: Tối ưu đóng gói WASM (tách/loại trùng base64 nếu tương thích ESM/CJS/Vite/Node, xác minh thực tế qua consumer fixtures), cải thiện strict typing trong `src/types.ts` và `src/index.ts`, bổ sung metadata `package.json`, `LICENSE`, scripts, sửa `README.md`, bổ sung bộ test Vitest cho Runtime Intelligence & AI DX, kiểm thử `.tgz` thực tế qua 4 consumer độc lập (`node-esm`, `node-cjs`, `typescript`, `vite-browser`).
3. **Part C — Language Enhancement**: Bổ sung regression tests cho Named Arguments (kể cả Python `self` và JS `this`), Nullable Operators, Type Alias, Enum (gồm mock Enum & runtime flag), Destructuring (gồm null safety check).
4. **Part D — Developer Tooling**: Triển khai trực tiếp trên nền lexer/parser/LanguageIntelligence hiện có:
   - `src/tooling/Formatter.hpp` (token/AST-aware formatter, idempotent, `format` & `formatRange`)
   - `src/tooling/Linter.hpp` (unused variable/parameter/import, unreachable code, shadowing, constant condition, empty block, rule codes `AL_LINT_*`)
   - `src/tooling/CodeActions.hpp` (quick fixes không chồng lấp text edits)
   - `release/lsp/` (LSP server stdio JSON-RPC độc lập, không đưa dependency editor vào runtime core)
   - `release/cli/main.cpp` (subcommands `format`, `lint`, `repl`, chạy file mặc định giữ nguyên tương thích)
5. **Part E & F — Binding Parity, Rebuild, Tarball Verification, Benchmarks & Reports**: Đồng bộ API tooling mới qua C++, C ABI, Go, Python, WASM, TypeScript; rebuild sạch tất cả artifact; test tarball `.tgz`; đo hiệu năng Release; hoàn thiện toàn bộ tài liệu và 6 báo cáo theo yêu cầu.
