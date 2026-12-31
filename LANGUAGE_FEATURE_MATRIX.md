# LANGUAGE_FEATURE_MATRIX — AutoLangC

Ngày xác minh: 2026-12-30

| Feature | Syntax | Core | Python | JS/WASM | Go | Tooling | Tests |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Named Arguments | `f(b = 2, a = 1)` | Supported | Supported (`self` đúng) | Supported (`this` đúng) | Supported (kế thừa Core) | Formatter/Linter hỗ trợ | PASS (C++, PY, WASM, TS) |
| Nullable Types & Operators | `T?`, `?.`, `?:`, `??` | Supported | Supported | Supported | Supported | Diagnostics/Formatter hỗ trợ | PASS (C++, WASM, TS) |
| Type Alias | `typealias A = B`, `typealias L<T> = Array<T>` | Supported (top-level, generic, nullable RHS, dotted alias) | Kế thừa Core | Kế thừa Core | Kế thừa Core | Formatter giữ nguyên; Reflection trả `getAliases()` | PARTIALLY VERIFIED (`DebuggerTypealias.cpp` có sẵn; cần bổ sung test hồi quy riêng cho vòng lặp alias chéo) |
| Enum | `enum Status { Pending, Completed }` | Supported (`OBJ_IS_CONST \| OBJ_IS_NO_DATA`) | Supported (str conversion) | Supported (string conversion, strict mock) | N/A (host handle) | Reflection/Schema/Formatter/Linter hỗ trợ | PASS (C++, PY, WASM, TS) |
| Destructuring | `val (a, b) = arr`, `for ((k, v) in map)` | Supported (từ chối nullable) | Kế thừa Core | Supported | Kế thừa Core | Language Intelligence hỗ trợ | PASS (C++, WASM/TS) |
| `@js_object` / `@py_object` | `@js_object class Box` | Supported | Supported (`self`) | Supported (`this`, ES6 method shorthand) | N/A | Schema/Reflection hỗ trợ | PASS (PY, WASM, TS, Browser) |
| Int64 <-> BigInt | `9007199254740993` | Supported | Supported (`int`) | Supported (`BigInt`) | Supported (`int64`) | Schema hỗ trợ | PASS (WASM, TS) |
| Formatter | `format`, `formatRange` | Supported | Supported | Supported | Supported | CLI, LSP, WASM, PY, Go | PASS (bao gồm unary minus `= -5`, `-(x + -3)`, chuỗi chưa đóng) |
| Linter | `lint`, `lintAnalysis` | Supported | Supported | Supported | Supported | CLI, LSP, WASM, PY, Go | PASS (bao gồm input lỗi & snapshot reuse) |
| Code Actions | `getCodeActions`, `getCodeActionsAnalysis` | Supported | Supported | Supported | Supported | LSP, WASM, PY, Go | PASS (không chồng lấn edit, recovery sau lỗi) |
