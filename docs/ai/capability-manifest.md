# Capability Manifest & Enforcement

## Mục đích

Cho phép host khai báo quyền hạn (`capabilities`) cho hàm/thư viện native trên một registry metadata thống nhất, trích xuất danh sách quyền cần thiết từ kết quả phân tích tĩnh và cưỡng chế kiểm tra quyền ngay tại runtime trước khi gọi callback.

## Public API

- **C++**: `registerNativeMetadata`, `registerNativeMetadataJson`, `registerLibraryMetadata`, `clearNativeMetadata`, `setCapabilityPolicy`, `setCapabilityPolicyJson`, `allowCapability`, `clearCapabilityPolicy`, `getRequiredCapabilities(analysisId = 0)`, `getRequiredCapabilitiesJson(analysisId = 0)`
- **C ABI**: `al_compiler_register_native_metadata_json`, `al_compiler_clear_native_metadata`, `al_compiler_set_capability_policy_json`, `al_compiler_allow_capability`, `al_compiler_clear_capability_policy`, `al_compiler_get_required_capabilities_json`
- **Go**: `RegisterNativeMetadata`, `ClearNativeMetadata`, `SetCapabilityPolicy`, `AllowCapability`, `ClearCapabilityPolicy`, `GetRequiredCapabilities`
- **Python**: `register_native_metadata`, `clear_native_metadata`, `set_capability_policy`, `allow_capability`, `clear_capability_policy`, `get_required_capabilities`
- **WASM / TypeScript**: `registerNativeMetadata`, `clearNativeMetadata`, `setCapabilityPolicy`, `allowCapability`, `clearCapabilityPolicy`, `getRequiredCapabilities`

## Mã lỗi

- `AL_CAPABILITY_DENIED`: Hàm native yêu cầu quyền không có trong allowlist của `CapabilityPolicy`.
- `AL_CAPABILITY_UNKNOWN`: Ở chế độ `strict = true`, hàm native chưa khai báo metadata quyền bị từ chối theo nguyên tắc fail closed.

## Tích hợp

- Kiểm tra thực thi trước khi trừ quota, trước khi chạy callback và trước khi dùng mock.
- Alias dùng chung `ANativeFunctionData*` kế thừa chung metadata quyền nên không thể né kiểm tra.
- Khi bật `CapabilityPolicy`, `exportApiSchema` tự động ẩn các API vượt quyền và vô hiệu hóa cache khi chính sách thay đổi.
