# `std/math`

Các hằng số và hàm toán học cơ bản có sẵn trong `stdlib` (auto-import). Các hàm mở rộng (lượng giác, logarit, `random`, v.v.) cần `@import("std/math")` (tham chiếu source `043d51c`, `src/frontend/libs/math.cpp`).

## Hằng số và hàm cơ bản (auto-import)

- Hằng số toàn cục và trong `Math`: `PI` (`3.141592653589793`), `E` (`2.718281828459045`).
- Hàm có sẵn ở top-level và `Math.*`: `min`, `max`, `abs`, `sqrt`, `pow`, `floor`, `ceil`, `round`.
- Hàm toàn cục khác trong `stdlib`: `minOf`, `maxOf`, `clamp`.

## Hàm mở rộng (`@import("std/math")`)

Hầu hết có cả dạng `Math.<fn>` và hàm top-level:

- Làm tròn và lũy thừa: `roundToInt`, `roundToLong`, `trunc`, `truncate`, `cbrt`, `fmod`, `IEEErem`, `hypot`.
- Mũ và logarit: `exp`, `expm1`, `log`, `log(value, base)` (trên `Math`), `ln`, `ln1p`, `log2`, `log10`.
- Lượng giác và lượng giác ngược: `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2(y, x)`.
- Hyperbolic: `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`.
- Số thực IEEE: `withSign`, `nextUp`, `nextDown`, `nextAfter`, `ulp`.
- Số ngẫu nhiên (`Math.random`):
  - `Math.random(): Float` (trong khoảng `[0.0, 1.0)`)
  - `Math.random(minValue: Int, maxValue: Int): Int`
  - `Math.random(minValue: Float, maxValue: Float): Float`

Khi bật `kotlinCompatEnabled`, compiler tự khai báo `typealias kotlin.math = Math`.

Giới hạn: Không có class `Random` với seed tùy chỉnh.
