# FAST_EXECUTION_AUDIT

## 1. Phạm vi rà soát

Đã rà soát đường thực thi của `compileAndRun()`, `compileProgram()`, `program.run()`, `program.call()`, `program.callNamed()`, `program.getFunction()`, `functionHandle.call()`, `program.dryRun()` trên:
- `src/frontend/ProgramHandle.hpp` / `ProgramHandle.cpp`
- `src/shared/RuntimeValue.hpp` / `ProgramJson.hpp` / `RuntimeIntelligenceJson.hpp`
- `release/wasm/main.cpp`
- `release/golang/cabi/autolang_cabi.h` / `autolang_cabi.cpp` / `release/golang/autolang/program.go`
- `release/pybind11/main.cpp`
- `AutoLangNpm/src/index.ts` / `types.ts`

## 2. Kết quả Profiling ranh giới WASM thực tế (Trước tối ưu)

Môi trường: Node.js v24.14.1, Windows, `dist/index.mjs` + `dist/autolang.wasm` (baseline 7.658.544 bytes).

| Stage / Operation | Time (µs/call) | Phân loại |
| --- | ---: | --- |
| `JS JSON.stringify([150, 3])` | 0,19 | Rất nhỏ |
| `JS JSON.parse(fullResult)` (551 bytes) | 3,11 | Có thể loại bỏ khi value-only |
| `WASM isCancelled()` (embind bool) | 0,51 | Chi phí nền embind thuần |
| `WASM isProgramValid()` (embind bool) | 0,85 | Chi phí nền embind thuần |
| `WASM format("")` (embind str -> str) | 5,71 | Chi phí marshal chuỗi embind |
| `WASM getExecutionReportJson()` (raw str) | **21,96** | **Điểm nghẽn chính (~60–75% tổng thời gian)** |
| `raw callProgramFunctionJson` (no JS decode) | 24,00 | JSON parse + report + diagnostics + trace + dump |
| `WASM fnFormula.call(150.0, 3)` | 38,06 | Full result JSON |
| `WASM progVoid.run()` | 60,24 | Full result JSON |
| `WASM fnFormula.call()` (trace ON) | 67,37 | Overhead ghi sự kiện trace |
| `WASM fnArr.call([1..16])` | 65,58 | Conversion mảng + JSON |

Kết luận gốc rễ: Phần lớn độ trễ WASM **không** nằm ở `JSON.stringify` phía JS (0,19 µs), mà nằm ở:
1. Xây dựng, parse lại và tuần tự hóa JSON 551 byte cho `ExecutionReport`, `StructuredDiagnostics` và `ExecutionTrace` trên mọi lời gọi (~22 µs).
2. Marshal chuỗi `std::string` qua embind (~5,7 µs mỗi chiều).
3. Copy map/set trong `ExecOptionsGuard` ngay cả khi không truyền override.
4. Tạo `std::unordered_set<const AObject *>` trong `aobjectToRuntimeValue()` ngay cả cho giá trị nguyên thủy (`Int`, `Float`, `Bool`, `String`, `Null`, `Void`).
5. Redirection `std::cerr.rdbuf()` sang `std::stringstream` ngay cả khi không cần capture output.
6. Gọi `std::chrono::steady_clock::now()` (trên Emscripten đi qua JS `performance.now()`) cho từng lời gọi nhỏ.

## 3. Các lỗi tiềm ẩn đã phát hiện và khắc phục trong quá trình kiểm toán

1. **Rò rỉ `lastCompiledInputs` giữa các chương trình**: Khi `compileProgram()` được gọi không kèm `inputs`, `injectPendingInputs()` không chạy khiến chương trình mới kế thừa `inputs` cũ (ví dụ `'x'`). Đã sửa bằng cách xóa `lastCompiledInputs` trước mỗi `compileProgram()` và thêm guard `!skipUserTopLevel`.
2. **Heap buffer overflow tại `AVM::restart()`**: Khi `activateProgram()` chuyển từ chương trình nhỏ (`maxDeclaration` nhỏ hơn) sang chương trình có thêm input (`maxDeclaration` lớn hơn), `vm.data.main->maxDeclaration` tăng trước khi `AVM::restart()` xóa mảng `globalVariables` cũ, dẫn đến ghi vượt cuối block (48 byte -> offset +88). Đã sửa bằng cách theo dõi `globalVariablesCapacity` thực tế trong `AVM`.
