# Host Call & Resolved Function Handles

AutoLangC supports invoking compiled functions directly from the host while preserving all VM safety and resource guards.

## Existing HostCall vs Program Function Call

- **Existing `ACompiler::callFunction` / `callFunctionById` / `callHeldFunction`**: retained unchanged for `keepAliveAfterRun` workflows and nested native callbacks.
- **`ProgramHandle::call` / `callNamed` / `callById`**: runs on a compiled program handle with clean execution isolation (running only baseline static initializers rather than re-running user top-level side effects).
- **`ProgramFunctionHandle` (`getFunction`)**: resolves function identity and signature metadata once. Repeated `call()` invocations bypass name lookup and overload resolution completely.

## Overload & Named Argument Resolution

- `call(name, args)` resolves by arity first, then by exact runtime type compatibility when multiple overloads share the same arity.
- Ambiguous overloads return `AL_OVERLOAD_NOT_FOUND`.
- `callNamed(name, namedArgs)` binds arguments by declared parameter name and reports unknown or missing arguments with structured error codes.

## Enforcement

Every invocation runs through the unified execution engine and enforces:

- Opcode budget, managed memory cap, and execution timeout.
- Global and per-function native call quotas.
- Dynamic capability policy checks (even when capabilities are revoked after compilation).
- Cooperative cancellation tokens.
- Execution tracing and strict dry run mocks.
