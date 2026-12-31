# Compiled Program Reuse (Compile Once, Run Many)

AutoLangC supports compiling a script once into a reusable `ProgramHandle` (exposed as `CompiledProgram` in TypeScript and Python, and `Program` in Go) and executing it many times with isolated state, typed runtime inputs, typed runtime outputs, direct function calls, and scoped dry runs.

## Key Properties

- **Zero recompilation on repeat runs**: `program.run()`, `program.call()`, `fn.call()`, and `program.dryRun()` never re-tokenize, re-parse, re-analyze, or re-emit bytecode.
- **Multiple coexisting programs**: One `ACompiler` instance can hold multiple compiled programs simultaneously. Only the delta above `CompilerBaseline` is stored per program rather than duplicating the ~7.3 MB compiler state.
- **Fast path**: Running the same active program consecutively skips snapshot restoration completely (`snapshotSkipCount` increments).
- **Execution isolation**: Every invocation resets globals, stack, call frames, exception state, quotas, cancellation state, mocks, metrics, trace, and output buffer before executing.

## Reuse Counters

Each program tracks internal counters (`getCounters()`):

- `lexCount`, `parseCount`, `codegenCount`: remain `1` across thousands of runs.
- `runCount`, `callCount`, `functionHandleCallCount`: track execution counts.
- `functionNameLookupCount`: remains `0` for calls executed through a pre-resolved `ProgramFunctionHandle`.
- `snapshotRestoreCount`, `snapshotSkipCount`: confirm zero-copy fast path reuse.

## API Summary

| Binding | Compile | Execute | Call Function | Function Handle | Dispose |
|---|---|---|---|---|---|
| C++ | `compiler.compileProgram(src, opts)` | `prog->run(inputs, opts)` | `prog->call(name, args)` | `prog->getFunction(name)` | `prog->dispose()` |
| C ABI | `al_compiler_compile_program(...)` | `al_program_run_json(...)` | `al_program_call_json(...)` | `al_program_get_function(...)` | `al_program_destroy(...)` |
| Go | `c.CompileProgram(src, opts)` | `p.Run(inputs, opts)` | `p.Call(name, args)` | `p.GetFunction(name)` | `p.Close()` |
| Python | `c.compile_program(src, inputs=...)` | `p.run(inputs, options)` | `p.call(name, *args)` | `p.get_function(name)` | `p.dispose()` / `with` |
| TypeScript | `c.compileProgram(src, opts)` | `p.run(inputs, opts)` | `p.call(name, ...args)` | `p.getFunction(name)` | `p.dispose()` |
