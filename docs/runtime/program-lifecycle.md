# Program Lifecycle & Invalidation

## Ownership

- Each `ProgramHandle` holds a `std::shared_ptr<CompilerAliveState>` linked to its owning `ACompiler`.
- When `ACompiler` is destroyed, `alive` becomes `false` and `compiler` is cleared; subsequent operations on surviving program or function handles return `AL_COMPILER_DISPOSED` instead of dereferencing dangling memory.
- `ProgramFunctionHandle` holds a `std::weak_ptr<ProgramHandle>` so it never keeps a disposed program alive.

## Invalidation Rules

| Event | Effect on Existing Program | Error Code |
|---|---|---|
| `program.dispose()` | Invalidated immediately (idempotent) | `AL_PROGRAM_DISPOSED` |
| `compiler.dispose()` / destructor | Invalidated immediately | `AL_COMPILER_DISPOSED` |
| Register / re-register native library or callback | Invalidated (`libraryGeneration++`) | `AL_PROGRAM_BINDING_MISMATCH` |
| Change `kotlinCompat` / baseline configuration | Invalidated (`compilerGeneration++`) | `AL_PROGRAM_INVALIDATED` |
| Change capability policy | Safe (enforced dynamically next call) | `AL_CAPABILITY_DENIED` if revoked |
| Change native limits / mocks / trace / timeouts | Safe (rebound via Native Binding Index) | — |
| Compile another program B | Safe (program A reactivates from delta snapshot) | — |

## Precedence of Execution Options

Execution-level limits (`maxOpcodeCount`, `maxMemoryBytes`, `executionTimeoutMs`, `maxNativeCalls`, `nativeFunctionLimits`) may only tighten ceilings configured on the compiler. Execution-level capability policies may only intersect (never expand) an enabled compiler capability policy. All execution-scoped overrides are restored unconditionally via RAII when execution finishes.
