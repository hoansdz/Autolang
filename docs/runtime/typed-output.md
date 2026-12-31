# Typed Runtime Output

Every execution of a compiled program returns a structured result containing a host-owned `RuntimeValue` independent of VM, GC, program, and compiler lifetimes.

## Result Shape

- `success`: `true` when execution completed without error.
- `valueKind`: `"void"`, `"null"`, `"int"`, `"float"`, `"bool"`, `"char"`, `"string"`, `"bytes"`, `"enum"`, `"array"`, `"set"`, `"map"`, `"object"`, or `"json"`.
- `value`: converted host value (`undefined` in TS for `void`, `null` for `null`).
- `output`: isolated stdout/stderr capture for this execution only.
- `report`: standard `ExecutionReport`.
- `diagnostics`: structured diagnostics array.
- `executionTrace`: trace snapshot when tracing is enabled.
- `errorCode` / `errorMessage` / `exception`: populated on failure.

## Distinctions

- **Void return** (`valueKind: "void"`): function has no return value.
- **Null return** (`valueKind: "null"`): function returned explicit `null`.
- **Runtime error / cancellation / input failure**: `success: false` with standardized `errorCode`.

## Safety

- No raw `AObject*` escapes execution.
- Circular references and excessive nesting depth are rejected cleanly.
- Values exceeding JS safe integer bounds (`±9007199254740991`) are serialized losslessly and restored as `BigInt` in TypeScript.
