# Native Binding Index Optimization

## Problem

Previously, `bindNativeMetadataAndMocks()` and `bindAndValidateNativeLimits()` scanned all ~3,020 registered functions (including ~2,971 standard library functions) twice per execution whenever capabilities, tracing, dry run, mocks, or per-function limits were active. In native benchmarks, metadata binding consumed ~0.4546 ms out of a 0.5075 ms dry run.

## Solution

`ACompiler::NativeBindingIndex` caches precomputed binding structures keyed by `(programKey, functionsSize, metadataVersion, libraryGeneration)`:

- `hostNativeIds`: host-registered native functions.
- `nameToFunctionIds`: lookup map for qualified names, `@native` names, bare names, and library-qualified names.
- `aliasGroups`: only pointers shared by 2+ functions (aliases and wrappers).
- `cachedMetaEntries` and `cachedMetaBindings`: pre-merged metadata applied once per `(program, metadataVersion)`.
- Dirty tracking vectors (`boundMetaIds`, `boundMockIds`, `boundLimitIds`): resets touch only previously modified functions instead of scanning the full function table.

## Correctness

- Aliases and wrappers sharing an `ANativeFunctionData*` still inherit metadata, capabilities, mocks, and quotas.
- Any change to `activeProgramId`, `functions.size()`, `nativeMetadataRegistry.version`, or `libraryGeneration` triggers a clean index rebuild.
- Capability revocations and mock changes take effect immediately on the next execution.
