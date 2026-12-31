# AutoLangC — Compiled Program, Typed I/O & Host Integration Design

## 1. Goals

1. **Compile Once, Run Many** without re-tokenizing, re-parsing, re-analyzing, or regenerating bytecode.
2. **Multiple Coexisting Compiled Programs** on a single `ACompiler` while reusing the shared `CompilerBaseline` (no copying of the ~7.3 MB compiler per program).
3. **Typed Runtime Input** declared at compile time, resolved to global variable slots at compile time (`LOAD_GLOBAL`), and validated strictly before the first instruction executes.
4. **Typed Runtime Output** returned as host-owned `RuntimeValue` (survives VM reset, subsequent runs, program disposal, and compiler disposal).
5. **Direct Function Invocation & Resolved Function Handles** reusing `HostCall` and enforcing all VM limits, quotas, capabilities, cancellation, trace, and dry-run policies.
6. **Native Binding Index Optimization** reducing metadata/mock/limit binding from `O(totalFunctions)` (~3,020 functions) to `O(relevantFunctions + changedConfig)`.
7. **Full Execution State Isolation** between consecutive runs, dry runs, and interleaved Program A/B/A/B executions.

## 2. Core Data Flow

```
Source + CompileOptions (inputs, entryPoint)
        |
        v
  ACompiler::compileProgram()
   - Ensure baseline exists (StandardLibraryCatalog reused)
   - Rollback to baseline
   - Parse input type expressions using loadClassDeclaration()
   - Inject DeclarationNode slots into mainScope0 (isGlobal=true, isVal=true)
   - Compile normally (lex -> parse -> resolve -> emit bytecode)
   - Extract ProgramSnapshot (delta above baseline marks only)
   - Extract ProgramIntrospection (inputs, outputType, exportedFunctions, capabilities, sideEffects, deps)
   - Precompute per-program NativeBindingIndex
   - Stamp (compilerGeneration, libraryGeneration, baselineId)
        |
        v
   std::shared_ptr<ProgramHandle>
    ├── run(inputs, execOptions)      -> ProgramExecutionResult (resets all state, injects inputs, runs .main + optional entryPoint)
    ├── call(name, args, execOptions) -> ProgramExecutionResult (resets all state, runs baseline static init only, invokes target function)
    ├── getFunction(name, argCount?)  -> std::shared_ptr<ProgramFunctionHandle> (pre-resolved FunctionId + signature)
    ├── dryRun(inputs, dryRunOptions) -> ProgramDryRunResult (reuses compiled program, no recompile, scoped mocks)
    ├── introspect()                  -> ProgramIntrospection (no reparse)
    └── dispose()                     -> idempotent cleanup
```

## 3. Ownership & Lifetime Model

1. **Compiler Alive Flag**: `ACompiler` owns a `std::shared_ptr<CompilerAliveState>` containing `bool alive`, `uint64_t compilerGeneration`, `uint64_t libraryGeneration`, and `ACompiler *compiler`. On `~ACompiler()`, `alive` is set to `false` and `compiler` to `nullptr`.
2. **`ProgramHandle`** holds `std::shared_ptr<CompilerAliveState>` (never a bare dangling `ACompiler*`). Before every operation it checks:
   - `disposed` -> `AL_PROGRAM_DISPOSED`
   - `!compilerState->alive` -> `AL_COMPILER_DISPOSED`
   - `libraryGeneration != stampedLibraryGeneration` -> `AL_PROGRAM_BINDING_MISMATCH`
   - `compilerGeneration != stampedCompilerGeneration` -> `AL_PROGRAM_INVALIDATED`
3. **`ProgramSnapshot`** stores only user-program delta above baseline high-water marks:
   - Bytecode slice, opcode line slice, main opcode line slice, memberId/nullable slices, genericType/nullable slices.
   - Copied `Function` descriptors + owned `args[]` arrays + owned path/name strings.
   - Copied `AClass` descriptors + owned `vtable`, `memberMap`, `funcMap`, `enumEntries`, and strings.
   - Copied `constPool` entries (primitive values and owned string payloads).
   - Minimal `FunctionMetaSnapshot` (parameter names, ClassIds, nullability, defaults, return type) so `HostCall` validation works even after another program was compiled.
   - Baseline mutation delta (any `funcMap`, `vtable`, `functionFlags` changes applied to baseline classes/functions).
4. **Zero-Cost Hot Path**: `ACompiler` tracks `activeProgramId`. When `program->run()` or `program->call()` runs the same program back-to-back, snapshot restoration is skipped completely; only execution state reset + input injection + fast binding index apply run.
5. **Independent Outputs**: Every returned value is converted to `RuntimeValue` before `AVM::restart()`. No `AObject*` ever escapes execution.

## 4. Native Binding Index Optimization

- Cached inside `ACompiler` (keyed by `(activeProgramId, functions.size(), nativeMetadataRegistry.version, libraryGeneration)`).
- Precomputes:
  - `hostNativeFunctionIds`: all functions with `FUNC_IS_HOST_NATIVE`.
  - `nameToFunctionIds`: `string_view -> SmallVector/vector<FunctionId>` for qualified name, `@native` name, bare name, and library-qualified name.
  - `aliasGroups`: `ANativeFunctionData* -> vector<FunctionId>` only for pointers shared by 2+ functions.
  - `libMetaIdByPath` and `resolvedMetaEntries`: pre-merged metadata indexed once per `(program, metaVersion)`.
  - `boundMetaIds`, `boundMockIds`, `boundLimitIds`: exact dirty sets so resetting between executions touches only previously modified functions (usually 0–5 instead of 3,020).
- Fallback: whenever `vm.data.functions.size()` or `nativeMetadataRegistry.version` or `libraryGeneration` changes, the index rebuilds cleanly. Dynamic dispatch, aliases, constructors, overloads, and wrappers remain 100% covered.

## 5. Invalidations vs Dynamic Policy Checks

- **Invalidates program**:
  - `program.dispose()` -> `AL_PROGRAM_DISPOSED`
  - Compiler destroyed -> `AL_COMPILER_DISPOSED`
  - Registering/re-registering a native library or function callback (`libraryGeneration++`) -> `AL_PROGRAM_BINDING_MISMATCH`
  - Changing `kotlinCompat` or auto-import configuration (`compilerGeneration++`) -> `AL_PROGRAM_INVALIDATED`
- **Rebinds safely without invalidating program**:
  - Changing `CapabilityPolicy` (always enforced dynamically at runtime; revoked capabilities are denied immediately)
  - Changing `NativeCallLimitConfig`
  - Changing `TraceConfig`
  - Setting/clearing `NativeMock` overrides
  - Changing opcode / memory / timeout limits
- **Precedence for execution options**:
  - Host/compiler hard caps act as ceilings for limits (execution options may tighten limits, never silently relax a configured finite limit or bypass disabled capabilities).
  - Execution options are strictly scoped to one call via RAII guard and unconditionally restored even on exception, timeout, or cancellation.
