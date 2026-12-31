# MEMORY_STABILITY_REPORT — AutoLangC & AutoLangNpm

Ngày kiểm tra: 2026-12-30

## 1. Điều tra mức tăng heap +5,9 MB trong benchmark 10 vòng WASM

- Trong `benchmarks/npm-audit-bench.mjs`, sau 10 vòng `ACompiler.create()` -> `compileAndRun("val z = 1 + 2")` -> `dispose()`, chênh lệch JS heap là `~5,9 MB` khi gọi `global.gc()` đồng bộ ngay trong cùng microtask.
- Nguyên nhân thực tế: `ACompiler` sử dụng `new WeakRef(this)` để tránh vòng tham chiếu với `setFunctionFactory`. Theo chuẩn ECMAScript, đối tượng bị `WeakRef` giữ lại tối thiểu tới hết lượt microtask hiện tại, nên `global.gc()` đồng bộ chưa thu hồi ngay `WebAssembly.Memory` (10 MB/instance).
- Kiểm chứng qua 20 chu kỳ có nhường event loop (`setTimeout`) giữa các lượt GC: 19/20 instance (190 MB) đã được thu hồi hoàn toàn (`external` chỉ còn `11,6 MB`, `dHeapMB = +1,2 MB`, `dExtMB = +10,21 MB` — tương đương 1 instance chưa qua lượt thu hồi cuối).
- Khi `destroy()`, đã bổ sung `this.instance.setFunctionFactory(undefined)` trước khi `delete()` để giải phóng sớm callback JS.

## 2. Kết quả stress test & cô lập Native C++

| Kịch bản | Kết quả | Thời gian | Ghi chú bộ nhớ |
| --- | --- | ---: | --- |
| `testCompilerStateIsolation` (3 compiler A/B/C) | PASS | — | Schema, capability, callback, quota, mock, cancellation, snapshot cô lập hoàn toàn |
| `testInputRobustness` (13 đầu vào biên/lỗi) | PASS | — | Không crash, không treo; phát hiện và sửa lỗi idempotence của Formatter trên chuỗi chưa đóng |
| 200x `ACompiler` create/dispose | PASS | 71,59 ms | ~0,36 ms/instance |
| 200x `compileAndRun` | PASS | 2.437,18 ms | ~12,2 ms/lần |
| 10.000x lời gọi native | PASS | 10,98 ms | ~1,10 µs/lần |
| 200x `analyze` + `lintSnapshot` + `dispose` | PASS | 3.025,72 ms | ~15,1 ms/vòng |
| 200x `dryRun` strict mock | PASS | 2.345,36 ms | 0 lời gọi callback thật |
| 200x compile error & recovery | PASS | 2.264,01 ms | Khôi phục sạch |
| `managedMem` trước / sau stress test | PASS | — | `0 / 0 bytes` |

## 3. Hạn chế môi trường

- AddressSanitizer / LeakSanitizer không chạy trực tiếp trên bản build MinGW-W64 12.1.0 Windows mặc định; đã thay thế bằng bộ kiểm tra đối chứng `managedMemory`, stress lặp 200–10.000 vòng, kiểm tra `WeakRef`/GC trên Node.js v24.14.1 và cô lập đa instance.

## 4. Kiểm chứng bộ nhớ & stress sau triển khai StandardLibraryCatalog & CompilerBaseline (2026-12-31)

- `StandardLibraryCatalog` (bất biến, dùng chung toàn tiến trình): **598,4 KB** cho 22.254 token của 9 thư viện chuẩn.
- Bộ nhớ trung bình mỗi `ACompiler` (đo 10 instance đã biên dịch): **7.034,8 KB** trước -> **7.309,6 KB** sau (+3,9%, ~275 KB/instance cho baseline bytecode và undo log).
- Stress 10.000 lượt compile script thay đổi liên tục: **98,7 ms** (`0,0099 ms/compile`), **chênh lệch bộ nhớ = 0 KB**.
- Stress 10.000 compile + 1.000 run + 1.000 dryRun + 1.000 lint: **629,6 ms**, **chênh lệch bộ nhớ = 0 KB**.
- Stress 1.000 lượt tạo/compile/hủy `ACompiler`: **10.329,7 ms**, chênh lệch Private Bytes = **6.516 KB** (vùng trang giữ nội bộ của allocator/OS qua 1.000 chu kỳ).
- Kiểm tra đa luồng (8 thread x 50 compile song song trên các compiler độc lập): **400/400 OK**.
- Kiểm tra cô lập 4 compiler A/B/C/D (khác callback, quyền, hạn mức, thư viện bị tắt; hủy A trong khi B/C/D tiếp tục hoạt động): **PASS**.
- WASM 10 chu kỳ (`npm-audit-bench.mjs`): chênh lệch JS heap đồng bộ **9.564,5 KB** do cơ chế giữ sống tối thiểu của `WeakRef` trong cùng microtask đã nêu ở mục 1.
