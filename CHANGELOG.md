# Changelog — AutoLang Core

All notable changes to `AutoLangC` (C++ Core, C ABI, Go, Python, CLI, LSP, and WASM).

## [Unreleased] — Release Candidate (2026-12-31)

### Added
- **Compiled Program Reuse & Typed I/O**: `ACompiler::compileProgram`, `ProgramHandle`, `ProgramFunctionHandle`, `RuntimeValue`, `call`, `callNamed`, `getFunction`, `dryRun`, `introspect`, `getCounters`, and explicit `dispose()`.
- **Fast Execution API**: `ExecutionResultMode::ValueOnly`, `ProgramValueResult`, `runValue`, `callValue`, `fn.callValue`, plus scalar fast paths (`callFast0`, `callFastFloat2`, `callFastInt2`) in C++, C ABI, Go (`CallFloat64`), and WASM (Binary Protocol v1).
- **Batch & Columnar Execution**: `runBatch`, `callBatch`, `callNamedBatch`, `callByIdBatch`, `runBatchColumns`, `fn.callBatchColumns`, Go `CallBatchFloat64` / `RunBatchContext`, and WASM `runBatchAsync` / `runBatchColumns`.
- **AI Developer Experience**: `ApiSchemaExporter` (JSON `schemaVersion: 1`, Markdown, Compact), centralized `ErrorCodes.hpp` (`AL_*`, 53 codes), dependency analysis, capability manifest/policy enforcement, side-effect analysis, native mocks, and strict dry runs.
- **Developer Tooling**: Formatter, Linter (7 `AL_LINT_*` rules), Code Actions, Language Intelligence snapshots, CLI (`format`, `lint`, `repl`), and stdio LSP server (`autolang-lsp` v`0.1.0`).

### Improved
- **StandardLibraryCatalog & CompilerBaseline**: Process-wide immutable token catalog and undo-log baseline significantly reduce warm compile and dry-run overhead.
- **NativeBindingIndex**: O(1) lookup for native metadata, capability enforcement, and mock dispatch.
- **Memory & Stability**: 13/13 CTest pass, multi-thread stress verified, and `globalVariablesCapacity` fixed in fast execution.

### Known Limitations
- `CancellationToken` on native/Go/Python is cooperative; blocking native I/O completes before cancellation takes effect.
- Single-threaded JS/WASM `requestCancel()` only triggers at async safe points; use `worker.terminate()` for synchronous infinite loops.
- Python scalar fast paths and numeric columnar batch are pending.
- Go enum-to-host conversion is not yet implemented.
- No git tags or public PyPI wheels have been published yet.
