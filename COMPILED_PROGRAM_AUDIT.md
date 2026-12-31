# AutoLangC — Compiled Program & Host Integration Audit

## 1. Existing Implementation Classification

| Feature / Area | Status | Location | Notes |
|---|---|---|---|
| `CompiledProgram` container | Partially Implemented | `src/shared/CompiledProgram.hpp/.cpp` | Exists as a single embedded struct inside `AVM::data`, mixing immutable compile artifacts (bytecodes, classes, functions, constPool, generic/member tables, opcode lines, string arena) with mutable runtime state (`ObjectManager`, `allHandlers`, `allFinallyStates`). |
| `ACompiler::compile()` / `run()` | Partially Implemented | `src/frontend/ACompiler.cpp` | Compiles one program at a time. Compiling source B calls `refresh()` / `rollbackToBaseline()` and overwrites source A. `run()` discards VM state unless `keepAliveAfterRun` is enabled, in which case state is retained rather than cleanly reset per run. |
| Standalone Compiled Program Handle | Missing | — | No handle allowing multiple compiled programs to coexist on one compiler or execute independently without recompiling. |
| Multiple Compiled Programs | Missing | — | Only one active `AVM::data` exists per compiler instance. |
| Typed Runtime Input | Missing | — | Host cannot declare typed input descriptors or inject runtime values into compile-time resolved global slots without source string concatenation. |
| Typed Runtime Output | Missing | — | `run()` returns `bool`; hosts must read stdout/stderr buffer (`getOutput()`) unless calling functions via `HostCall` with `keepAliveAfterRun`. |
| `HostCall` (`callFunction`, `callFunctionById`, `callHeldFunction`) | Partially Implemented | `src/frontend/HostCall.hpp/.cpp` | Solid re-entrancy, exception isolation, and closure handle tracking (`holdFunction`/`dropFunction`), but requires `keepAliveAfterRun == true` and prior top-level `run()`. Does not reset metrics or rebind native metadata/mocks/limits consistently per call, and has no compiled-program-scoped function handle. |
| Native Metadata & Mock Binding | Partially Implemented (Slow) | `src/frontend/ACompiler.cpp` (`bindNativeMetadataAndMocks`, `bindAndValidateNativeLimits`) | Both functions scan all ~3,020 functions twice (Pass 1 + Pass 2) on every execution when capabilities, dry run, trace, mocks, or per-function limits are enabled. Accounts for ~0.4546 ms out of 0.5075 ms native dry run. |
| `StandardLibraryCatalog` + `CompilerBaseline` + `BaselineUndoLog` | Fully Implemented | `src/frontend/stdlib/`, `src/frontend/parser/BaselineState.hpp` | Parses stdlib once; subsequent baseline rollbacks take ~0.0006 ms. Must be preserved untouched. |
| `ExecutionReport`, `CancellationToken`, `ExecutionTrace`, `CapabilityPolicy`, `NativeMock`, `DryRun`, `StructuredDiagnostics` | Fully Implemented | `src/shared/`, `src/frontend/reflection/` | Mature and tested across C++, Go, Python, and WASM/TS. |
| `NativeMockJson::jsonToAObject` | Fully Implemented | `src/shared/NativeMockJson.hpp` | Existing strict JSON-to-`AObject*` converter supporting primitives, Enum, Array, Set, Map, and concrete class objects. |
| `JSFunction` / `PYFunction` converters | Fully Implemented | `src/shared/JSFunction.hpp`, `src/shared/PYFunction.hpp` | Handle `@js_object`, Python `self` binding, BigInt precision (JS), Enum conversion, and collection conversion. |
| `AUTOLANG` C ABI | Partially Implemented | `release/golang/cabi/autolang_cabi.h/.cpp` | Exposes `call_function`, `call_function_by_id`, `call_held_function`, but lacks opaque `AutolangProgram*` / `AutolangProgramFunction*` handles, typed input/output execution, and program dry run. |
| Go Binding | Partially Implemented | `release/golang/autolang/compiler.go` | Mirrors C ABI; needs `Program` and `ProgramFunction` types with `Close()`, `Run()`, `RunContext()`, `Call()`, `DryRun()`, and `Introspect()`. |
| Python Binding | Partially Implemented | `release/pybind11/main.cpp` | Mirrors compiler API; needs `Program` / `ProgramFunction` with context manager (`__enter__`/`__exit__`), typed dict input/output, and GIL-safe cancellation. |
| WASM / TypeScript (`AutoLangNpm`) | Partially Implemented | `release/wasm/main.cpp`, `D:\code\AutoLangNpm\src/` | Exposes `callFunction` and `AutolangFunction`; needs `CompiledProgram`, `ProgramFunction`, typed inputs/outputs, `dryRun`, `introspect`, and clean disposal. |

## 2. Specific Lifecycle Answers (Phase A1)

- **What does `compile()` return?** `bool` indicating compile success. It mutates `ACompiler::vm.data` in place.
- **Is there a compiled program object?** Yes, `Autolang::CompiledProgram` exists as `AVM::data`, but it is not a standalone reusable handle.
- **Can `run()` be called multiple times?** Only for the single currently active `AVM::data`; there is no input binding, no typed return value, and `run()` with `keepAliveAfterRun=false` calls `discardProgram()` (which resets VM objects/globals, keeping bytecodes intact until next `compile()`/`refresh()`).
- **Does `run()` reset global variables?** Yes, `AVM::start()` calls `initGlobalVariables()` and `AVM::restart()` clears slots and refreshes `ObjectManager`.
- **Can multiple programs be compiled on the same compiler?** No. Calling `compile()` for source B rolls back and overwrites source A.
- **Does compiling B invalidate A?** Yes in the current architecture.
- **Does `CompiledProgram` own bytecode?** Yes (`std::vector<uint8_t> allBytecodes`).
- **Does it hold raw pointers to compiler?** No direct `ACompiler*`, though `Function::path`, `AClass::funcMap`, and `Function::args` reference `StringArena` and heap arrays managed by `CompiledProgram` itself; `BaselineUndoLog*` points to `ACompiler::baseline->undo`.
- **Does it hold raw pointers to runtime objects?** Only `constPool` (immutable constant `AObject*`). Runtime `AObject*` live in `ObjectManager` and `globalVariables`.
- **Does it depend on AST lifetime?** During execution, no (bytecodes are self-contained). However, `HostCall` and reflection read `ParserContext::functionInfo` / `classInfo` for parameter names, nullability, and return types.
- **Does it depend on `CompilerBaseline`?** Baseline functions/classes (`< baseCount`) remain resident inside `ACompiler::vm.data` and `ParserContext`; user deltas sit above the baseline marks.

## 3. Ownership and Lifetime Audit (Phase A2)

| Structure | Owner | Lifetime | Mutable | Shareable | Risk |
|---|---|---|---|---|---|
| `StandardLibraryCatalog` tokens | Process singleton | Process lifetime | No | Yes | Low (immutable) |
| `CompilerBaseline` high-water marks | `ACompiler` | Until `invalidateBaseline()` / compiler destroy | Only via undo log | Within one compiler | Medium if mutated without undo record |
| `BaselineUndoLog` | `ACompiler::baseline` | Same as baseline | Yes (per compile) | No | Medium (must replay LIFO before arena rewind) |
| `allBytecodes` / `allOpcodeLines` | `CompiledProgram` / `ProgramSnapshot` | Compile to dispose | No after compile | Immutable snapshot | Low |
| `constPool` | `CompiledProgram` / `ProgramSnapshot` | Compile to dispose | No after compile | Immutable snapshot | Medium (string `AString*` must not dangle after rewind) |
| `Function` records & `args[]` | `CompiledProgram` / `ProgramSnapshot` | Compile to dispose | Only runtime bind IDs (`nativeLimitId`, `nativeMetaId`, `nativeMockId`) | Within active VM | Medium if execution-local IDs leak across runs |
| `AClass` records, `vtable`, `funcMap`, `memberMap`, `enumEntries` | `CompiledProgram` / `ProgramSnapshot` | Compile to dispose | Baseline entries mutated on override (tracked by undo log) | Within active VM | High if baseline overrides are not saved/restored per program |
| `Function::native` (`ANativeFunctionData*`) | `LibraryData` | Compiler / library lifetime | Re-registerable | No (raw ptr) | High if library re-registered without invalidating program |
| `globalVariables` | `AVM` | Single execution (or until `releaseProgram`) | Yes | No | High if leaked across executions |
| `stack`, `stackAllocator`, `callFrames`, `allHandlers`, `allFinallyStates` | `AVM` | Single execution | Yes | No | Low (reset by `AVM::restart()`) |
| `AObject*` instances | `ObjectManager` (`AreaAllocator`) | Single execution (unless `keepAliveAfterRun`) | Yes | No | Critical (never return raw `AObject*` to host) |
| `RuntimeValue` | Host | Independent of VM/compiler/program | Host-owned | Yes | None |
| `NativeLimitBucket` / `nativeMetaEntries` / `nativeMockEntries` | `AVM` | Single execution | Yes (cursors/counts) | No | Medium if not reset per execution |
| `CancellationToken` | Host + `AVM` (`shared_ptr<atomic<bool>>`) | Shared until both release | Atomic bool | Yes | Low (lock-free) |
| `ExecutionReport` / `ExecutionTrace` | `AVM` / `ProgramExecutionResult` | Copied per execution | Returned copy immutable | Yes | Low |
| `JS` `emscripten::val*` / `Python` `py::object*` | `LibraryData` / `AObject` | Bound to `LibraryData` or `AObject` lifetime | Host-owned | Binding-specific | High (Python requires GIL on delete; JS must not leak handles) |
| Go callback handles (`cgo.Handle`) | Go runtime / `LibraryData` release callback | Until compiler/library destroyed | No | No | High (must obey cgo pointer rules) |

## 4. Reuse Decisions

1. **Reuse `Autolang::CompiledProgram`** as the active VM bytecode container inside `AVM::data`. Do NOT create a second `CompiledProgram` struct.
2. **Add `ProgramHandle` + `ProgramSnapshot`** storing only the **delta above `CompilerBaseline`** (bytecodes, functions, classes, constants, baseline undo mutations, input descriptors, exported function descriptors, introspection metadata, and per-program native binding index). When the same program runs repeatedly (`activeProgramId == program.id`), zero snapshot restore occurs.
3. **Reuse `HostCall` invocation machinery** (`invokeFromHost`, `ExecutionScope`, exception capture, limit reset) rather than creating a parallel VM call path.
4. **Reuse AutoLang's own type parser** (`lexerData` + `loadClassDeclaration`) for typed input schema parsing instead of regex parsing.
5. **Reuse `ExecutionReport`, `ExecutionTrace`, `NativeCallLimitConfig`, `CapabilityPolicy`, `NativeMockEntry`, `DryRunOptions`, `DryRunReport`, and `StructuredDiagnostics`** end-to-end.
6. **Introduce one canonical `RuntimeValue`** in `src/shared/RuntimeValue.hpp` for host-owned typed input/output across C++, C ABI, Go, Python, and WASM/TS (avoiding duplicate conversion systems).
