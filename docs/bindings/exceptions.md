# Structured Runtime Exceptions & Stack Trace

Tài liệu mô tả cấu trúc ngoại lệ thời gian chạy (runtime exception) được trích xuất trực tiếp từ `AVM::getExceptionInfo()` của Core, không parse console output.

## Schema

### TypeScript

```ts
interface AStackFrame {
  functionName: string;
  file?: string;
  line?: number;
  col?: number;
  native?: boolean;
}

interface AException {
  message: string;
  code?: string;
  type?: string;
  file?: string;
  line?: number;
  col?: number;
  stackTrace?: AStackFrame[];
}
```

### Golang

```go
type StackFrame struct {
    FunctionName string `json:"functionName"`
    File         string `json:"file,omitempty"`
    Line         uint32 `json:"line,omitempty"`
    Col          uint32 `json:"col,omitempty"`
    Native       bool   `json:"native"`
}

type ExceptionInfo struct {
    Message    string       `json:"message"`
    Type       string       `json:"type,omitempty"`
    File       string       `json:"file,omitempty"`
    Line       uint32       `json:"line,omitempty"`
    Col        uint32       `json:"col,omitempty"`
    StackTrace []StackFrame `json:"stackTrace,omitempty"`
}
```

## Ví dụ kết quả

```json
{
  "message": "Array.get: index out of range: 5 (size: 2)",
  "type": "Exception",
  "file": "bounds.atl",
  "line": 2,
  "stackTrace": [
    {
      "functionName": "Array<Int>.get",
      "native": true
    },
    {
      "functionName": ".main",
      "file": "bounds.atl",
      "line": 2,
      "native": false
    }
  ]
}
```

## Sử dụng

### TypeScript / WASM

```ts
const ok = await compiler.compileAndRun("bounds.atl", "val a = [1, 2]\nprintln(a[5])");
if (!ok && compiler.hasException()) {
  const ex = compiler.getException();
  console.log(ex?.message, ex?.type, ex?.file, ex?.line, ex?.stackTrace);
}
```

### Golang

```go
ok := compiler.CompileAndRun("bounds.atl", "val a = [1, 2]\nprintln(a[5])")
if !ok && compiler.HasException() {
    if ex, has := compiler.GetExceptionInfo(); has {
        fmt.Println(ex.Message, ex.Type, ex.File, ex.Line, ex.StackTrace)
    }
}
```

## Giới hạn hiện tại

- VM chưa lưu thông tin số cột (`col`) cho bytecode instruction, nên `col` trong stack frame hiện được bỏ qua khi không có dữ liệu.
- Các stack frame có độ sâu lớn hơn 64 sẽ giữ 32 frame đầu (đỉnh call stack) và 32 frame gốc.
- Hành vi `try/catch` và `getException().message` cũ được giữ nguyên hoàn toàn.
