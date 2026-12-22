# Script Symbols & Language Intelligence

Cả Golang và WASM/TypeScript đều dùng chung schema phản chiếu từ Core (`ReflectionEngine` / `ReflectionMeta.hpp`).

## Schema

```ts
interface AScriptSymbols {
  classes: AClassMeta[];
  functions: AFunctionMeta[];
  globals: AVarMeta[];
}
```

Mỗi `AClassMeta` bao gồm: `classId`, `name`, `library`, `generics`, `properties`, `functions` (theo tên và overload), `enumEntries`, `description` (từ `@description`).

Mỗi `AFunctionMeta` bao gồm: `id`, `name`, `library`, `ownerClassId`, `isStatic`, `hasTrailingClosure`, `isInfix`, `infixPrecedence`, `params`, `returnType`, `description`, `generics`.

Mỗi `AVarMeta` bao gồm: `name`, `type`, `isStatic`, `isVal`, `isLateinit`, `hasDefault`.

## Sử dụng trên TypeScript / WASM

```ts
const symbols = await compiler.getScriptSymbols("main.atl", source);
const typeAt = await compiler.typeOf(source, 2, 10);
const scope = await compiler.scopeAt(source, 2, 10);
const libs = compiler.getLibraries();
const classes = compiler.getClasses();
const funcs = compiler.getFunctions();
```

## Sử dụng trên Golang

```go
symbols, err := compiler.GetScriptSymbolsWithPath("main.atl", source)
typeAt, err := compiler.TypeOf(source, 2, 10)
scope, err := compiler.ScopeAt(source, 2, 10)
```

## Dữ liệu đã có và phần còn thiếu trong Roadmap

- **Đã có**: Class, property, method, enum entries, global variable, parameter, return type, generic parameter, `@description` documentation, type at cursor (`typeOf`), visible scope at cursor (`scopeAt`).
- **Chưa có trong Core**: Vị trí khai báo chi tiết (`line`/`col`/`endLine`/`endCol`) trên từng symbol trong `ScriptSymbols`, danh sách Find All References, Rename Symbol index, Semantic Highlighting token stream.
