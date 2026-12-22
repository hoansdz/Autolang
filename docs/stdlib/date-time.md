# `std/date` và `std/time`

Cả hai module đều cần `@import` thủ công (tham chiếu source `043d51c`, `src/frontend/libs/date.cpp`, `src/frontend/libs/time.cpp`).

## `std/date`

Cần `@import("std/date")`.

- Khởi tạo/tĩnh: `Date.currentTimeMillis()` / `nowMillis()` / `nowMs()`, `Date.parse(dateStr: String, pattern: String = "%Y-%m-%d %H:%M:%S"): Date`.
- Thành phần ngày giờ: `getYear`, `getMonth`, `getDay`, `getHours`/`hours`/`hour`, `getMinutes`/`minutes`/`minute`, `getSeconds`/`seconds`/`second`, `getDayOfWeek`/`dayOfWeek`, `getDayOfYear`/`dayOfYear`.
- Timestamp: `getTime()` / `timestamp()` / `time()` / `toEpochMilli(): Int`.
- Định dạng: `format(pattern: String = "%Y-%m-%d %H:%M:%S"): String`, `toString()`, `toISOString()`, `toDateString()`, `toTimeString()`.
- Phép toán: `addDays(days)`, `addHours(hours)`, `addMinutes(minutes)`, `addSeconds(seconds)`, `diff(other: Date): Int`, `isBefore(other: Date): Bool`, `isAfter(other: Date): Bool`, `isLeapYear()`/`leapYear(): Bool`, `copy()`/`clone(): Date`.

Giới hạn: `Date` dùng `localtime_s`/`localtime_r`, chưa hỗ trợ timezone riêng.

## `std/time`

Cần `@import("std/time")`.

- Thời gian hiện tại: `Time.now()` / `Time.nowMs()` / `Time.currentTimeMillis(): Int`, `Time.nowSeconds(): Int`, `Time.nowNanos()` / `Time.nanoTime(): Int`.
- Tạm dừng: `Time.sleep(ms: Int)` (hoặc top-level `sleep(ms: Int)`).
- Định dạng: `Time.format(timestamp: Int, pattern: String = "%Y-%m-%d %H:%M:%S"): String`.
- Đo thời gian thực thi: `Time.measureTimeMillis(block: () -> Void): Int` (hoặc top-level `measureTimeMillis { ... }`).

Giới hạn: Chưa có kiểu `Duration`; thời lượng được biểu diễn bằng số nguyên milliseconds (`Int`).
