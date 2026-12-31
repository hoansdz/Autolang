# Dry Run

## Mục đích

Chạy thử workflow AutoLang ngay trên `AVM` hiện có với các native call có tác động ngoài được thay thế bằng mock, không tạo interpreter thứ hai.

## Public API

- **C++**: `dryRun(path, code, options)`, `dryRunJson(path, code, optionsJson)`
- **C ABI**: `al_compiler_dry_run_json`
- **Go**: `DryRun(path, code, opts)`
- **Python**: `dry_run(path, code, options=None)`
- **WASM / TypeScript**: `dryRun(source, options, path)`

## Strict Dry Run (mặc định)

- Không gọi native callback thật có tác động ngoài hoặc chưa rõ side effect.
- Thiếu mock hợp lệ sẽ dừng với `AL_DRY_RUN_MOCK_MISSING`, không tự suy ra giá trị `0`, `false` hay `null`.
- Mock sai kiểu dừng với `AL_DRY_RUN_INVALID_MOCK`.
- Hàm không hỗ trợ mock (ví dụ `host_object`, `Enum`) dừng với `AL_DRY_RUN_UNSUPPORTED_OPERATION`.
- Khôi phục toàn bộ cờ dry run, trace config và mocks sau khi kết thúc (kể cả khi xảy ra exception, timeout hoặc cancel).

## Báo cáo trả về

Tái sử dụng `ExecutionReport`, `ExecutionTrace` và `StructuredDiagnostics`, kèm `mode: "dry_run"`, `simulated: true` và danh sách `calls` (`function`, `mocked`, `durationUs`).
