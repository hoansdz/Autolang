# HOST_INTEGRATION_REPORT — AutoLangC

Ngày cập nhật: 2026-12-31

## 1. Tổng quan tích hợp đa nền tảng

Tất cả các binding đã được đồng bộ hóa xung quanh một nguồn sự thật duy nhất (`ProgramHandle`, `ProgramFunctionHandle`, `RuntimeValue`, `ProgramJson`):

| Binding | Program | Input | Output | Call | Function Handle | DryRun | Introspect | Disposal |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| C++ Core | `compileProgram` | `ProgramInputDecl` + `RuntimeValue` | `RuntimeValue` (host-owned) | `call` / `callNamed` / `callById` | `getFunction` / `getFunctionById` | `dryRun` | `introspect` | `dispose` / RAII |
| C ABI | `AutolangProgram*` | JSON (lossless tagged) | JSON (lossless tagged) | `al_program_call*` | `AutolangProgramFunction*` | `al_program_dry_run` | `al_program_introspect` | `al_program_dispose` |
| Go | `CompileProgram` | `map[string]any` | `ProgramResult` (`Value any`) | `Call` / `CallNamed` / `CallContext` | `GetFunction` | `DryRun` | `Introspect` | `Close` |
| Python | `compile_program` | Native Python dict (không qua JSON) | Native Python object (GIL-safe) | `call` | `get_function` | `dry_run` | `introspect` | `dispose` / context manager |
| WASM / TS | `compileProgram` | Typed JS values (`BigInt`, `Map`, `Set`, `Uint8Array`) | `AProgramResult<T>` (`valueKind`) | `call` / `callNamed` | `getFunction<T>` | `dryRun` | `introspect` | `dispose` + `FinalizationRegistry` |

## 2. HostCall & Resource Enforcement

Mọi lượt gọi `program.call()`, `program.callNamed()`, `program.callById()` và `FunctionHandle.call()` đều đi qua `ACompiler::executeActiveProgram()`, áp dụng đầy đủ:
- Opcode budget (`maxOpcodeCount`).
- Memory limit (`maxMemoryBytes`).
- Execution timeout (`executionTimeoutMs`).
- Native call quota (`maxNativeCalls`, `nativeFunctionLimits`).
- Capability enforcement (`CapabilityPolicy`, từ chối ngay khi bị thu hồi dù program đã compile trước đó).
- Cancellation (`CancellationToken`).
- Execution Trace (`TraceConfig`, kèm redaction).
- Strict Dry Run & scoped `NativeMockEntry`.
- Exception capture với stack trace và `ExecutionReport`.

## 3. Precedence quy tắc thực thi

- Giới hạn tài nguyên ở mức execution chỉ được **siết chặt**, không được âm thầm nới lỏng trần tài nguyên do host cấu hình trên compiler.
- `CapabilityPolicy` ở mức execution chỉ được **giao** với policy đang bật của compiler.
- Toàn bộ cấu hình tạm thời được khôi phục qua RAII guard kể cả khi gặp exception, timeout hoặc hủy thực thi.

## 4. Cô lập dữ liệu giữa Host và Script

- Không có `AObject*` nào thoát ra khỏi VM.
- Mọi giá trị đầu vào được validate nghiêm ngặt trước opcode đầu tiên; `Int64` được kiểm tra tràn số (Python dùng `PyLong_AsLongLongAndOverflow`, JS/TS giữ nguyên qua `BigInt` với tagged JSON khi vượt safe integer range).
- `Void` và `Null` được phân biệt rõ ràng qua `valueKind` (`"void"` so với `"null"`).
- C++ / Go / Python / TS examples đã kiểm chứng tại [compiled_program_examples.cpp](file:///D:/code/AutoLangC/examples/compiled_program_examples.cpp) và [compiled_program_usage.md](file:///D:/code/AutoLangC/examples/compiled_program_usage.md).
