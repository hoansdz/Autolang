# AutoLang Go SDK (`github.com/hoansdz/autolang-compiler`)

Gói Go kết nối trực tiếp với lõi C++17 của AutoLang thông qua lớp giao tiếp C (`cgo`), hỗ trợ đầy đủ `@go_object`, truyền `this` bằng Method Expression, chuyển đổi kiểu hai chiều và API phản chiếu.

## Cài đặt

```bash
go get github.com/hoansdz/autolang-compiler
```

Yêu cầu: `CGO_ENABLED=1` và trình biên dịch C/C++ tương ứng nền tảng (MinGW-w64 trên Windows, GCC trên Linux, Xcode Command Line Tools trên macOS).

## Yêu cầu tương thích thư viện tĩnh (Prebuilt Static Libraries)

### Linux AMD64
- Thư viện `libautolang_cabi.a`, `libautolang_lib.a` và `libcurl.a` được biên dịch trong môi trường Ubuntu 22.04 (glibc 2.35) để đảm bảo tương thích ngược với Debian Bookworm (glibc 2.36) và các bản phân phối mới hơn.
- Quy trình phát hành tự động kiểm tra không còn tham chiếu `__isoc23_*` và chạy kiểm thử liên kết Go trên cả Ubuntu 22.04 lẫn Debian Bookworm.
- Kiểm tra thủ công:
  ```bash
  nm -u libs/linux_amd64/*.a | grep __isoc23
  ```
- Script build lại:
  ```bash
  bash release/golang/scripts/build_linux_amd64.sh
  ```

### Windows AMD64
- Phần lõi C++17 trên Windows được đóng gói thành `libs/windows_amd64/autolang_cabi.dll` (đã gắn sẵn thư viện C++ runtime, `libgcc`, `libwinpthread` và `libcurl`) và nhúng trực tiếp vào gói Go qua `go:embed`.
- Khi chạy ứng dụng, gói Go tự giải nén và nạp DLL vào bộ nhớ bằng cơ chế nạp động chuẩn của Windows nên **không còn phụ thuộc vào việc máy người dùng dùng MSVCRT hay UCRT, phiên bản GCC/libstdc++ hay mô hình TLS (`emutls` / native TLS)**. Người dùng cũng không cần sao chép file `.dll` thủ công cạnh file `.exe`.
- Script build lại DLL (khi cần cập nhật phần lõi C++ trên Windows):
  ```powershell
  pwsh -File release/golang/scripts/build_windows_amd64.ps1
  ```

## Ví dụ sử dụng `@go_object` và truyền `this`

```go
package main

import (
    "fmt"
    autolang "github.com/hoansdz/autolang-compiler"
)

type Counter struct {
    Val int64
}

func (c *Counter) Add(delta int64) int64 {
    c.Val += delta
    return c.Val
}

func (c *Counter) Get() int64 {
    return c.Val
}

func main() {
    compiler, err := autolang.NewCompiler()
    if err != nil {
        panic(err)
    }
    defer compiler.Close()

    header := `
@go_object
class Counter {
    @native("newCounter")
    static fun create(init: Int): Counter

    @native("counterAdd")
    fun add(delta: Int): Int

    @native("counterGet")
    fun get(): Int
}
`
    funcs := map[string]any{
        "newCounter": func(init int64) *Counter { return &Counter{Val: init} },
        "counterAdd": (*Counter).Add,
        "counterGet": (*Counter).Get,
    }

    _ = compiler.RegisterBuiltInLibrary("counter", header, autolang.LibraryConfig{AutoImport: true}, funcs)
    compiler.CompileAndRun("main.al", `
val c = Counter.create(10)
println(c.add(5))
println(c.get())
`)
    fmt.Print(compiler.GetOutput())
}
```

Bạn cũng có thể dùng `autolang.BindMethods("counter_", (*Counter)(nil))` để tự động đăng ký toàn bộ phương thức công khai của một struct Go.

## Gọi hàm sau khi chương trình đã chạy xong

Mặc định, dữ liệu của chương trình được dọn ngay khi chạy xong. `SetKeepAliveAfterRun(true)` giữ lại biến toàn cục, đối tượng và closure để Go gọi tiếp:

```go
compiler.SetKeepAliveAfterRun(true)
if !compiler.CompileAndRun("counter.al", source) {
    panic(compiler.GetOutput())
}
total, err := compiler.CallFunction("add", 5)

made, err := compiler.CallFunction("makeAdder", 10)
addTen := made.(*autolang.Function)
sum, err := addTen.Call(5)
addTen.Release()

compiler.CollectGarbage() // gọi được giữa các lần gọi hàm
compiler.ReleaseProgram() // dọn chương trình khi không cần nữa
```

- `Compile`, `Run`, `CompileAndRun` và `Refresh` tự dọn chương trình cũ trước. Closure cũ sau đó trả về `*autolang.CallError`.
- Ngoại lệ trong kịch bản trả về `*autolang.ProgramException` (có tệp, dòng, ngăn xếp gọi) và chương trình vẫn sống. Vượt giới hạn opcode, thời gian hoặc bộ nhớ thì chương trình bị dọn ngay.
- Giới hạn opcode và thời gian tính riêng cho mỗi lần gọi; giới hạn bộ nhớ tính chung cho cả chương trình.

## Phát triển cục bộ trong kho `Autolang`

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target autolang_cabi
cd release/golang/autolang
go test -v ./...
```
