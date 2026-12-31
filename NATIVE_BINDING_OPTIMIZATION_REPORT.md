# NATIVE_BINDING_OPTIMIZATION_REPORT — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. Vấn đề trước tối ưu

Trước đợt này, `bindNativeMetadataAndMocks()` và `bindAndValidateNativeLimits()` duyệt toàn bộ bảng hàm (~3.020 hàm, gồm 2.971 hàm native của Standard Library) mỗi lần thực thi có metadata, capability, limit, trace hoặc mock. Số đo baseline tại [stdlib-after.json](file:///D:/code/AutoLangC/benchmarks/results/stdlib-after.json):
- `bindNativeMetadata`: **0,4546 ms**
- `dryRun`: **0,5075 ms**

## 2. Giải pháp: `NativeBindingIndex` + Dirty Reset Lists

Được lưu trong `ACompiler`, gắn khóa phiên bản `(activeProgramId, functions.size(), nativeMetadataRegistry.version, libraryGeneration)`:
- `hostNativeFunctionIds`: chỉ duyệt các hàm có cờ `FUNC_IS_HOST_NATIVE`.
- `nameToFunctionIds`: ánh xạ `string_view -> vector<FunctionId>` cho qualified name, `@native` name, bare name và library-qualified name.
- `aliasGroups`: nhóm các `ANativeFunctionData*` dùng chung bởi từ 2 hàm trở lên để lan truyền metadata/limit/mock đầy đủ.
- `libMetaIdByPath` và `resolvedMetaEntries`: gộp sẵn metadata theo `(program, metaVersion)`.
- `boundMetaIds`, `boundMockIds`, `boundLimitIds`: chỉ hoàn tác đúng các hàm đã bị ghi đè ở lượt chạy trước (thường 0–5 hàm thay vì 3.020 hàm).

## 3. Tính đúng đắn & Invalidation

- Tự động rebuild khi `vm.data.functions.size()`, `nativeMetadataRegistry.version` hoặc `libraryGeneration` thay đổi.
- Bảo toàn 100% kiểm tra quyền (`AL_CAPABILITY_DENIED`, `AL_CAPABILITY_UNKNOWN`), native quota, strict dry run, alias, overload, constructor, static/instance method và dynamic dispatch.
- Thay đổi cấu hình ở mức execution không sửa đổi metadata dùng chung bất biến của program khác.

## 4. Kết quả đo thực tế (Release, không có build nền)

| Metric | Before | After | Speedup | Target |
| --- | ---: | ---: | ---: | --- |
| `bindNativeMetadataWarm` | 0,45460 ms | **0,0000439 ms** | **~10.355x** | < 0,05 ms |
| `programDryRun` | 0,50750 ms | **0,00570 ms** | **89,0x** | < 0,15 ms |
| `nativeBindingRebuilds` (trong benchmark) | N/A | **1** | — | — |
| `nativeBindingFastHits` (trong benchmark) | N/A | **30.010** | — | — |

Dữ liệu gốc: [program-after.json](file:///D:/code/AutoLangC/benchmarks/results/program-after.json).
