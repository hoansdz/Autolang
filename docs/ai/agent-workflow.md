# AI Agent Workflow với AutoLangC

Luồng tích hợp end-to-end chuẩn cho ứng dụng nhúng AI Agent:

1. Đăng ký thư viện nghiệp vụ (`registerBuiltInLibrary`) và metadata thống nhất (`registerNativeMetadata`: capabilities, effects, sensitiveArgs).
2. Xuất API schema cho mô hình (`exportCompactSchema` hoặc `exportApiSchema`) — đã lọc theo quyền hạn và private member.
3. Tiếp nhận mã do mô hình sinh ra và gọi `analyze(path, source)`.
4. Truy vấn trên cùng snapshot (không biên dịch lại):
   - `getDependencies(analysis.id)`
   - `getRequiredCapabilities(analysis.id)`
   - `getSideEffects(analysis.id)`
5. Áp dụng chính sách host (`CapabilityPolicy`, `NativeCallLimitConfig`, `executionTimeoutMs`, `maxManagedMemory`).
6. Chạy thử bằng `dryRun(source, { mocks })` để xác minh luồng điều khiển mà không kích hoạt tác động ngoài thật.
7. Khi được phê duyệt, gọi `compileAndRun` (hoặc `CompileAndRunContext` trong Go) và thu thập `getExecutionTrace()` cùng `getExecutionReport()`.

## Lưu ý

- Static analysis chỉ phản ánh các đường đi và lời gọi tĩnh; runtime enforcement luôn là lớp bảo vệ cuối cùng.
- Dry run chỉ mô phỏng đường đi ứng với dữ liệu mock được cung cấp.
