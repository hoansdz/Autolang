# Side Effect Analysis

## Mục đích

Xác định trước các tác động có thể xảy ra khi thực thi script dựa trên metadata của native function/library và call graph của `AnalysisSnapshot`, không gọi callback thật.

## Các loại hiệu ứng hỗ trợ

`pure`, `read_data`, `write_data`, `delete_data`, `read_file`, `write_file`, `network_request`, `send_message`, `external_call`, `time_dependent`, `random`, `unknown`.

## Public API

- **C++**: `getSideEffects(analysisId = 0)`, `getSideEffectsJson(analysisId = 0)`
- **C ABI**: `al_compiler_get_side_effects_json`
- **Go**: `GetSideEffects(analysisID)`
- **Python**: `get_side_effects(analysis_id=0)`
- **WASM / TypeScript**: `getSideEffects(analysisId)`

## Quy tắc phân tích

- Lan truyền fixed-point qua hàm script để xử lý an toàn cả đệ quy trực tiếp và đệ quy tương hỗ.
- Không mặc định hàm native thiếu metadata hoặc lời gọi động/chưa giải quyết là `pure`; luôn đánh dấu `unknown` và `complete = false`.
- Metadata mặc định cho thư viện chuẩn: `std/math`, `std/json`, `std/regex`, `std/bytes`, `stdlib` là `pure` (trừ `Math.random`/`Math.randomInt` là `random`); `std/file` phân tách đọc/ghi/xóa; `std/http` là `network_request` + `external_call`; `std/date`/`std/time` là `time_dependent`.
