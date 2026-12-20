# AutoLang Go SDK (`github.com/hoansdz/autolang-compiler`)

Gói Go kết nối trực tiếp với lõi C++17 của AutoLang thông qua lớp giao tiếp C (`cgo`), hỗ trợ đầy đủ `@go_object`, truyền `this` bằng Method Expression, chuyển đổi kiểu hai chiều và API phản chiếu.

## Cài đặt

```bash
go get github.com/hoansdz/autolang-compiler
```

Yêu cầu: `CGO_ENABLED=1` và trình biên dịch C/C++ tương ứng nền tảng (MinGW-w64 trên Windows, GCC trên Linux, Xcode Command Line Tools trên macOS).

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

## Phát triển cục bộ trong kho `Autolang`

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target autolang_cabi
cd release/golang/autolang
go test -v ./...
```
