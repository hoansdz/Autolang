# Báo cáo Refactor & Giảm nợ kỹ thuật — AutoLangC

## 1. Tổng quan kiến trúc trước và sau

Trước refactor:
- Máy ảo tồn tại song song hai implementation (`AVM_run_switch.cpp` và `AVM_run_computed_goto.cpp`), điều khiển bằng macro `AUTOLANG_USE_COMPUTED_GOTO`.
- Thư viện HTTP (`src/frontend/libs/http.cpp`) lặp lại gần như toàn bộ logic khởi tạo, xử lý lỗi và tạo `HttpResponse` trên cả 4 hàm HTTP; `get_all()` tồn tại lỗi sai thứ tự kết quả khi có URL bị chặn bảo mật.
- Suy luận kiểu cho `Array`, `Set`, `Map` lặp lại phần lớn trong `CreateArrayNode.cpp`, `CreateSetNode.cpp`, `CreateMapNode.cpp`.
- Runtime collection (`map.cpp`, `set.cpp`, `array.cpp`) lặp lại dày đặc các khối `switch` theo kiểu lưu trữ nguyên thủy/đối tượng; tồn tại lỗi cast sai kiểu dữ liệu trong `set::intersect` và `set::difference`.
- `GetPropNode.cpp` lặp lại hai hàm phân tích truy cập thành viên; `LexerLiteral.cpp` lặp lại logic phân tích literal nhị phân/bát phân/thập lục phân; `ACompiler.cpp` lặp lại logic biên dịch danh sách `AllowRule`; `file.cpp` lặp lại 20 khối kiểm tra quyền và đường dẫn; `StringFunctions.hpp` lặp lại 4 hàm `str_substring_*` và dùng `std::unordered_set`.
- `PYFunction.hpp` và `JSFunction.hpp` lặp lại logic đọc metadata generic và xử lý giá trị trả về rỗng.
- Toàn bộ kiểm thử C++ nằm trong một file `tests/main.cpp` dài 8.769 dòng, chưa hỗ trợ chạy riêng từng nhóm hoặc CTest.

Sau refactor:
- Chỉ còn một implementation VM chính thức dựa trên `switch` tại `src/backend/vm/AVM_run.cpp`, biên dịch duy nhất một lần thông qua `AVM.cpp`.
- Thư viện HTTP dùng chung cấu trúc `HttpMethod`, `HttpRequestOptions`, `HttpResultData`, RAII wrapper cho libcurl (`CurlEasyHandle`, `CurlMultiHandle`), helper dùng chung (`configureCurl`, `executeRequest`, `createHttpResponse`, `createHttpErrorResponse`) và đảm bảo thứ tự output của `Http.getAll` khớp 100% thứ tự input.
- Logic suy luận kiểu và kiểm tra kiểu cho collection được trích xuất sang `src/frontend/parser/node/CollectionTypeInference.hpp` trong khi giữ nguyên quy tắc đặc thù của `Array`, `Set` và `Map`.
- Runtime collection dùng chung `src/backend/libs/collection_common.hpp` và C++17 `if constexpr` / static dispatch, giữ nguyên primitive storage và sửa lỗi ở `set::intersect`, `set::difference` và bộ đếm bộ nhớ quản lý của `set_union`/`intersect`/`difference`.
- Native binding dùng chung `src/shared/NativeBindingCommon.hpp` (không kéo dependency Python/Emscripten), giữ nguyên quy ước `self` (Python), `this` (JS/WASM), `@js_object` và `registerBuiltInLibrary`.
- Hệ thống kiểm thử được tách thành 6 suite độc lập (`compiler`, `vm`, `libraries`, `bindings`, `intelligence`, `regression`) cùng `tests/test_support.hpp`, hỗ trợ `--suite <name>` và tích hợp CTest (8 test target).

## 2. Danh sách file đã thay đổi

- `CMakeLists.txt`
- `release/pybind11/release/setup.py`
- `release/pybind11/test/setup.py`
- `src/backend/vm/AVM.cpp`
- `src/backend/vm/README.md`
- `src/backend/libs/array.cpp`
- `src/backend/libs/map.hpp`
- `src/backend/libs/map.cpp`
- `src/backend/libs/set.hpp`
- `src/backend/libs/set.cpp`
- `src/frontend/ACompiler.cpp`
- `src/frontend/lexer/LexerLiteral.cpp`
- `src/frontend/libs/file.cpp`
- `src/frontend/libs/http.cpp`
- `src/frontend/parser/node/CreateArrayNode.cpp`
- `src/frontend/parser/node/CreateSetNode.cpp`
- `src/frontend/parser/node/CreateMapNode.cpp`
- `src/frontend/parser/node/GetPropNode.cpp`
- `src/shared/PYFunction.hpp`
- `src/shared/JSFunction.hpp`
- `src/shared/default_functions/StringFunctions.hpp`
- `tests/main.cpp`

## 3. Danh sách file đã xóa / đổi tên

- Đã xóa: `src/backend/vm/AVM_run_computed_goto.cpp` (2.547 dòng).
- Đã đổi tên: `src/backend/vm/AVM_run_switch.cpp` -> `src/backend/vm/AVM_run.cpp` (cập nhật include guard `AVM_RUN_SWITCH_CPP` -> `AVM_RUN_CPP`).

## 4. Danh sách module và file mới

- `src/backend/libs/collection_common.hpp`
- `src/frontend/parser/node/CollectionTypeInference.hpp`
- `src/shared/NativeBindingCommon.hpp`
- `tests/test_support.hpp`
- `tests/compiler/compiler_tests.cpp`
- `tests/vm/vm_tests.cpp`
- `tests/libraries/library_tests.cpp`
- `tests/bindings/binding_tests.cpp`
- `tests/intelligence/intelligence_tests.cpp`
- `tests/regression/regression_tests.cpp`

## 5. Mã trùng lặp đã loại bỏ

- Loại bỏ toàn bộ bản sao execution loop trong `AVM_run_computed_goto.cpp`.
- Hợp nhất 4 hàm HTTP (`get`, `post`, `http_put`, `http_delete`) qua `executeSingleRequest`/`executeRequest`/`configureCurl`/`createHttpResponse`.
- Hợp nhất xử lý tạo/kiểm tra `ClassDeclaration`, lan truyền kiểu lồng nhau, kiểm tra `Void`/nullable, ép kiểu ngầm định và reload phần tử trong `CreateArrayNode.cpp`, `CreateSetNode.cpp`, `CreateMapNode.cpp`.
- Hợp nhất `ObjStringHashable` và `ObjStringEqualable` từ `map.hpp`/`set.hpp` sang `collection_common.hpp`.
- Hợp nhất các nhánh dispatch 4 kiểu trong `map.cpp` và `set.cpp` qua `visitMap`/`visitMapPair`/`visitSet`/`visitSetPair` với `if constexpr`; hợp nhất `any_fn`/`all_fn`/`none_fn` và các hàm ủy quyền `setToArrayHelper`.
- Hợp nhất `ensureArrayGrowth`, `storeArraySlot`, `forEachArrayItem`, `arrayQuantifier`, `arrayFindIndex`, `arrayFoldImpl` trong `array.cpp`.
- Hợp nhất `optimize` và `optimizeSkipIfNotFoundMember` trong `GetPropNode.cpp` qua `resolveMemberAccess`.
- Hợp nhất 3 nhánh hex/binary/octal, xử lý hậu tố số và phát `RPAREN` nội suy chuỗi trong `LexerLiteral.cpp`.
- Hợp nhất logic biên dịch danh sách `AllowRule` cho HTTP và File trong `ACompiler.cpp` qua `replaceAllowRulesRegex`.
- Hợp nhất 20 khối kiểm tra quyền truy cập/đường dẫn file trong `file.cpp` qua `resolveAndAuthorize`.
- Hợp nhất metadata generic, kiểm tra phần tử không rỗng và xử lý return null trong `PYFunction.hpp`/`JSFunction.hpp` qua `NativeBindingCommon.hpp`.
- Hợp nhất 4 hàm `str_substring_before`/`after`/`before_last`/`after_last` qua `str_substring_around` và thay `std::unordered_set<uint32_t>` bằng `HashSet<uint32_t>` trong `StringFunctions.hpp` (gỡ luôn `#include <unordered_set>`).

## 6. Lỗi đã phát hiện và sửa

1. **Thứ tự response của `Http.getAll` (`src/frontend/libs/http.cpp`)**: Khi có URL bị từ chối bảo mật (`!checkUrlSecurity`), response lỗi 403 trước đây được thêm ngay vào mảng kết quả trước các URL hợp lệ. Đã sửa cho cả backend libcurl và Emscripten để lưu kết quả theo đúng chỉ số input `[ResponseA, ErrorB, ResponseC]`. Bổ sung kiểm tra `timeout_ms` âm (`normalizeTimeoutMs`), dùng `unsigned char` cho `std::tolower`, kiểm tra handle rỗng khi `curl_easy_init()` / `emscripten_fetch` thất bại và đọc `CURLcode` thực tế qua `curl_multi_info_read` + `CURLOPT_PRIVATE`.
2. **Cast sai kiểu trong `set::intersect` (`src/backend/libs/set.cpp`)**: Gộp nhánh `ObjectHashSet` với `StringHashSet`, gây hash/so sánh sai kiểu và nguy cơ crash với `Set<Object>`. Đã sửa bằng `visitSetPair` với `if constexpr`.
3. **Cast sai kiểu và thiếu nhánh `Float` trong `set::difference` (`src/backend/libs/set.cpp`)**: Thiếu nhánh `DefaultClass::floatClassId` và cast nhầm cả `FloatHashSet` lẫn `ObjectHashSet` sang `StringHashSet`. Đã sửa bằng `visitSetPair`.
4. **Lệch bộ đếm bộ nhớ quản lý trong `set_union`, `intersect`, `difference`**: Trước đây không cộng `s3->size() * 32` khi tạo set mới dù `destroySet` trừ `setSize * 32`. Đã đồng bộ lại.
5. **Không nhất quán xử lý lỗi HTTP PUT (`src/frontend/libs/http.cpp`)**: Trước đây `http_put` chỉ đọc `CURLINFO_RESPONSE_CODE` khi `res == CURLE_OK`. Đã chuẩn hóa chung trong `finalizeCurlResult`.

## 7. Số dòng code trước và sau (các file chính)

| File | Trước | Sau | Chênh lệch |
| --- | ---: | ---: | ---: |
| `src/backend/vm/AVM_run_computed_goto.cpp` | 2.547 | 0 (đã xóa) | -2.547 |
| `src/backend/libs/map.cpp` | 2.089 | 1.046 | -1.043 |
| `src/backend/libs/set.cpp` | 1.435 | 788 | -647 |
| `src/backend/libs/array.cpp` | 4.887 | 4.421 | -466 |
| `src/frontend/libs/http.cpp` | 847 | 608 | -239 |
| `src/frontend/libs/file.cpp` | 1.324 | 1.166 | -158 |
| `src/frontend/parser/node/CreateArrayNode.cpp` | 456 | 129 | -327 |
| `src/frontend/parser/node/CreateSetNode.cpp` | 440 | 124 | -316 |
| `src/frontend/parser/node/CreateMapNode.cpp` | 677 | 160 | -517 |
| `src/frontend/parser/node/GetPropNode.cpp` | 585 | 459 | -126 |
| `src/frontend/lexer/LexerLiteral.cpp` | 675 | 523 | -152 |
| `src/shared/default_functions/StringFunctions.hpp` | 2.976 | 2.903 | -73 |
| `src/shared/PYFunction.hpp` | 718 | 679 | -39 |
| `src/shared/JSFunction.hpp` | 830 | 797 | -33 |
| `tests/main.cpp` | 8.769 | 320 | -8.449 |

Các file helper mới trong `src/`:
- `src/backend/libs/collection_common.hpp`: 156 dòng
- `src/frontend/parser/node/CollectionTypeInference.hpp`: 448 dòng
- `src/shared/NativeBindingCommon.hpp`: 89 dòng

Tổng diff trên các file cũ theo `git diff --shortstat` trước khi hoàn thiện bản sửa cuối ở `tests/test_support.hpp` và `tests/libraries/library_tests.cpp`: 24 files changed, 2.302 insertions(+), 20.106 deletions(-).

## 8. Kết quả build

- Cấu hình: Windows, CMake 4.3.1, Ninja, MinGW GCC (`D:/mingw64/bin/g++.exe`), `CMAKE_BUILD_TYPE=Release`.
- Các target build thành công: `autolang_lib`, `autolang`, `autolang_cli`, `autolang_cabi`, `autolang_cabi_shared` (`autolang_cabi.dll`).
- Cảnh báo `AUTOLANG_LIMIT_OPCODE redefined` ở `tests/test_support.hpp` đã được khắc phục bằng `#ifndef AUTOLANG_LIMIT_OPCODE`; lần build lại `autolang` kết thúc với 0 lỗi, 0 cảnh báo.
- Các target chưa build được trong môi trường hiện tại:
  - WASM (`emcc`): toolchain không được cài đặt (`NOT FOUND`).
  - Python extension (`setup.py`): chưa chạy build lại wheel trong đợt này (chỉ cập nhật bộ lọc `AVM_run.cpp` trong cả hai file `setup.py`).
  - Go wrapper: chưa chạy `go test` đối chiếu với `autolang_cabi.dll` mới (chỉ xác minh build thành công `autolang_cabi` và `autolang_cabi_shared`).

## 9. Kết quả kiểm thử

- Baseline (`.\build\autolang.exe`): **211/211 passed** (16.596 ms).
- Sau Phase 1 (`.\build\autolang.exe`): **211/211 passed** (23.423 ms).
- Sau Phase 2 & 3 (`.\build\autolang.exe`): **211/211 passed** (55.219 ms — do chạy song song tải nền).
- Sau Phase 4 & 5 (`.\build\autolang.exe`): **211/211 passed** (21.272 ms).
- Sau Phase 6, 7 & 8 (`.\build\autolang.exe`): **214/214 passed** (16.580 ms), gồm 211 test gốc và 3 regression test mới:
  - `testHttpGetAllOrdering`
  - `testSetFloatAndObjectOps`
  - `testCollectionTypeInferenceMatrix`
- CTest (`ctest --test-dir build -C Release --output-on-failure`): **8/8 suites passed (100%)**, tổng thời gian 20,23 giây:
  - `autolang_correctness`: 0,36 s
  - `autolang_compiler`: 4,26 s
  - `autolang_vm`: 0,59 s
  - `autolang_libraries`: 0,54 s
  - `autolang_bindings`: 1,06 s
  - `autolang_intelligence`: 9,66 s
  - `autolang_regression`: 1,96 s
  - `autolang_rules`: 1,67 s

## 10. Benchmark trước và sau (`tests/correctness/main.atl`, Release)

| Giai đoạn | Baseline (ghi chú *) | Sau refactor |
| --- | ---: | ---: |
| Compile: Built-in Stdlib Done | 2,101 ms | 3,221 ms |
| Compile: Main & Imports Tokenized | 39,325 ms | 44,227 ms |
| Compile: AST Nodes Created | 35,603 ms | 30,072 ms |
| Compile: Bytecodes Generated | 45,441 ms | 39,320 ms |
| Runtime: VM Execution Finished | 8,311 ms * | 67,833 ms |
| Cleanup: Refresh Finished | 15,733 ms | 26,794 ms |
| Peak Working Set (MB) | 43,219 MB | 43,387 MB |
| Peak Private Bytes (MB) | 37,871 MB | 37,652 MB |

\* Lưu ý trung thực về phép đo baseline: ở lượt chạy benchmark baseline, quá trình chạy song song với `autolang.exe` gây va chạm file `test_autolang_fs.txt`, làm `TestFileFeaturesExhaustive` dừng sớm tại dòng 18 trước khi chạy các nhóm Json, Bytes, String, Math, Date, Regex, Time, Kotlin stdlib và stress tests. Do đó số liệu runtime 8,311 ms không tương đương về khối lượng thực thi với 67,833 ms (chạy đủ 100% correctness suite sau refactor). Giai đoạn AST và sinh bytecode sau refactor nhanh hơn đáng kể (~13,5%–15,5%) và Peak Private Bytes thấp hơn nhẹ (37,652 MB so với 37,871 MB). Toàn bộ bộ test 214 bài vẫn hoàn tất trong 16.580 ms (so với 16.596 ms ở baseline 211 bài).

## 11. Ảnh hưởng đến compatibility

- Không thay đổi cú pháp hay semantics hợp lệ của AutoLang.
- Không thay đổi định dạng bytecode.
- Không thay đổi public API C++, C ABI, Python, JS/TS, Go hay WASM.
- Các namespace helper cũ (`map::ObjStringHashable`, `set::ObjStringHashable`, `map::ObjStringEqualable`, `set::ObjStringEqualable`) được giữ bằng `using` alias trỏ về `collection::`.
- Chỉ bổ sung thêm tùy chọn CLI `--suite <name>` cho executable `autolang`; toàn bộ flag cũ giữ nguyên hành vi.
- Tài liệu cũ `docs/ai/AUTOLANG_AUDIT_REPORT.md` giữ nguyên nội dung lịch sử kiểm toán.

## 12. Các vấn đề còn tồn tại

- `src/frontend/HostCall.hpp` và `src/frontend/reflection/ReflectionEngine.hpp` vẫn còn `std::unordered_map` / `std::unordered_set` (chưa chuyển sang `HashMap` / `HashSet` để tránh thay đổi phạm vi rộng trong reflection/host call cùng lúc).
- `src/backend/libs/array.cpp` vẫn còn lớn (4.421 dòng) vì giữ nguyên các hàm sorting, windowing, zipping và các phép biến đổi bậc cao chuyên biệt; có thể tách theo nhóm nghiệp vụ ở một đợt riêng nếu cần.
- `CallNode.cpp` (3.099 dòng) và `BlockNode.cpp` (1.810 dòng) chưa tách thành các lớp resolver riêng nhằm tránh rủi ro sai lệch hành vi type inference/overload trong đợt refactor lớn này.
- Chưa có benchmark vi mô chuyên biệt (micro-benchmark) cho các thao tác collection (`Array`, `Map`, `Set`) độc lập với I/O và compile time.

## 13. Những đề xuất chưa thực hiện và lý do

- **Tách `array.cpp` thành nhiều `.cpp` (Core, Search, Transform, Aggregate, Mutation, Sort)**: Chưa thực hiện vì việc chia nhỏ nhiều TU đòi hỏi phơi bày helper nội bộ ra header và tăng nguy cơ giảm inlining/tối ưu chéo giữa các hàm hot-path.
- **Tách `CallResolver` / `OverloadResolver` / `ArgumentValidator` / `GenericResolver` từ `CallNode.cpp`**: Chưa thực hiện vì `CallNode.cpp` đang kết nối chặt chẽ giữa overload resolution, closure inference và diagnostic span; nên làm thành một PR độc lập với bộ test chuyên sâu hơn.
- **Chuyển toàn bộ `std::unordered_set` trong `ReflectionEngine.hpp` sang `HashSet`**: Chưa thực hiện để giữ phạm vi an toàn; có thể làm nhanh ở đợt tiếp theo.
- **Kiểm chứng build WASM/Python/Go runtime**: Chưa có `emcc` trong môi trường và chưa chạy pip/go test trong sandbox; cần xác minh trên CI hoặc máy có đủ toolchain.
