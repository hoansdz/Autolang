# Báo cáo Cải tiến Ngôn ngữ & Hardening — AutoLangC

Ngày hoàn thành: 2026-12-30  
Repository: `D:\code\AutoLangC`

## 1. Executive Summary

Đợt này đã kiểm toán trực tiếp toàn bộ parser, semantic analyzer, runtime VM và binding cho 5 nhóm tính năng ngôn ngữ (`Named Arguments`, `Nullable Operators`, `Type Alias`, `Enum`, `Destructuring`) và các hạn chế đã báo cáo trước đó. Cả 5 nhóm cú pháp đều đã tồn tại đầy đủ hoặc gần đầy đủ trong mã nguồn hiện tại nên không tạo implementation song song mà tập trung sửa các lỗi correctness thực tế, bổ sung an toàn kiểu, mở rộng hỗ trợ Enum trên binding/mock, và bổ sung kiểm thử hồi quy chéo giữa các ngôn ngữ.

## 2. Kết quả kiểm kê tính năng hiện có (Tái sử dụng)

| Tính năng | Trạng thái trước đợt | File hiện có tái sử dụng | Hành động trong đợt |
| --- | --- | --- | --- |
| Named Arguments | Fully Implemented | `src/frontend/parser/node/CallNode.cpp`, `tests/correctness/basic/named_arguments.atl` | Không viết lại; bổ sung kiểm thử native instance method (`@py_object` `self` và `@js_object` `this`) khi đảo thứ tự tham số |
| Nullable Operators (`T?`, `?.`, `?:`, `??`, `!`) | Fully Implemented | `src/frontend/parser/node/OptionalAccessNode.cpp`, `NullCoalescingNode.cpp`, `tests/correctness/basic/elvis_control_flow.atl` | Giữ nguyên cả `?:` và `??` để bảo toàn backward compatibility |
| Type Alias | Fully Implemented | `src/frontend/parser/DebuggerTypealias.cpp`, `tests/correctness/basic/typealias.atl` | Giữ nguyên; kiểm thử tương thích với formatter và toàn bộ bộ test cũ |
| Enum | Partially Implemented (có lỗi bitflag + thiếu binding/mock) | `src/frontend/parser/DebuggerEnum.cpp`, `src/shared/CompiledProgram.cpp`, `src/shared/AClass.hpp` | Sửa lỗi bitflag hằng pool; lưu bảng ánh xạ `enumEntries` trên `AClass`; hỗ trợ chuyển đổi Enum sang/từ chuỗi tên member trong JS, Python và `NativeMockJson` |
| Destructuring | Partially Implemented (thiếu kiểm tra nullable) | `src/frontend/parser/node/DestructureNode.cpp` | Bổ sung kiểm tra từ chối destructuring trực tiếp trên biểu thức kiểu nullable `T?` |

## 3. Lỗi đã phát hiện và khắc phục

1. **Sai toán tử bit khi đăng ký Enum constant pool (`src/shared/CompiledProgram.cpp:137`)**:
   - Trước: `obj->flags = AObject::Flags::OBJ_IS_CONST & AObject::Flags::OBJ_IS_NO_DATA;` (kết quả bằng `0`).
   - Sau: `obj->flags = AObject::Flags::OBJ_IS_CONST | AObject::Flags::OBJ_IS_NO_DATA;`.
   - Kiểm chứng: `testEnumConstPoolFlagsAndMock` kiểm tra trực tiếp cả 2 cờ trên từng member của `OrderStatus`.
2. **Thiếu chặn nullable trong `DestructureNode::optimize` (`src/frontend/parser/node/DestructureNode.cpp`)**:
   - Trước: Chỉ chặn `Null` và `Void`, không chặn biểu thức có `sourceExpr->isNullable() == true`.
   - Sau: Báo lỗi compile-time kèm hướng dẫn dùng kiểm tra null, `?:`, hoặc `!`.
   - Kiểm chứng: `testDestructureNullableRejected`.
3. **Thứ tự kiểm tra strict dry run và quota per-function (`src/backend/vm/AVM.cpp`)**:
   - Trước: `++bucket.count` chạy trước kiểm tra `dryRunMode && dryRunStrict && !hasMock`, khiến lời gọi bị từ chối trong dry run vẫn trừ lượt quota của lần chạy thật sau đó.
   - Sau: Đưa kiểm tra strict dry run lên trước bước kiểm tra/tăng bộ đếm quota.
   - Kiểm chứng: `testDryRunDoesNotConsumePerFunctionQuotaOnReject`.
4. **Mất độ chính xác âm thầm `Int64` tại biên JavaScript (`src/shared/JSFunction.hpp`)**:
   - Trước: Ép trực tiếp `int64_t` sang `double` và đọc ngược mà không kiểm tra `±9007199254740991`.
   - Sau: Tự động xuất `BigInt` khi vượt phạm vi số nguyên an toàn của JavaScript, nhận `BigInt` có kiểm tra tràn `int64_t`, và từ chối `double` không an toàn kèm thông báo rõ ràng.
   - Kiểm chứng: Test Vitest `preserves Int64 precision across JS boundary via BigInt` với giá trị `9007199254740993n`.
5. **Chuẩn hóa serializer trùng lặp trong WASM (`release/wasm/main.cpp`)**:
   - Trước: Bản sao `diagnosticToJson` bỏ sót `errorCode` (`AL_*`), `category`, `phase`.
   - Sau: Ủy quyền toàn bộ sang `Autolang::LIJson`.

## 4. Hỗ trợ Enum Mock & Binding Conversion

- Bổ sung `AClass::enumEntries` (`std::vector<std::pair<std::string_view, Offset>>`), `findEnumEntry()` và `findEnumEntryName()` trong `src/shared/AClass.hpp`.
- `DebuggerEnum.cpp` ghi nhận tên member vào `AClass::enumEntries` ngay khi parse enum.
- `NativeMockJson.hpp` hỗ trợ mock Enum bằng chuỗi tên member hợp lệ (hỗ trợ cả `"Completed"` và `"OrderStatus.Cancelled"`). Giá trị số nguyên tùy ý hoặc tên member không tồn tại bị từ chối với `AL_DRY_RUN_INVALID_MOCK`.
- `JSFunction.hpp` và `PYFunction.hpp` hỗ trợ chuyển đổi hai chiều `Enum <-> string/str` theo đúng danh sách member đã đăng ký.

## 5. Khả năng tương thích ngược

- Không thay đổi bytecode format, không tạo grammar song song cho `?:`/`??` hay `Named Arguments`.
- Không thay đổi hành vi các chương trình hợp lệ hiện có.
- Không thêm runtime overhead cho `Named Arguments` và `Type Alias` (giải quyết hoàn toàn ở compile time).

## 6. Giới hạn còn lại

- `Enum` chưa hỗ trợ algebraic data type / associated payload (ngoài phạm vi đợt này).
- `@js_object` / `@py_object` tiếp tục không hỗ trợ khai báo `constructor` trực tiếp (theo quy ước `@no_constructor` có sẵn); dùng `static fun create(...): T` trả về instance bản địa.
- `Python Windows .pyd` đã liên kết tĩnh `libgcc_s_seh-1.dll` và `libstdc++-6.dll`, nhưng vẫn còn phụ thuộc `libwinpthread-1.dll` của MinGW pthreads.
