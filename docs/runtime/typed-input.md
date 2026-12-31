# Typed Runtime Input

Typed runtime inputs allow hosts to pass structured values directly into compiled AutoLang programs without string concatenation or recompilation.

## Compile-time Declaration

Inputs are declared in `ProgramCompileOptions::inputs` mapping identifier names to AutoLang type expressions (for example `Int`, `Float`, `Bool`, `String`, `Float?`, `Array<String>`, `Map<String, Int>`, `Set<String>`).

Type expressions are parsed by AutoLang's own lexer and `loadClassDeclaration` type parser (no regex grammar). Each input is injected as a read-only global slot in `mainScope0`, so accesses emit direct global slot reads with zero runtime map lookup.

## Validation Rules

Compile-time checks reject:

- Invalid identifiers and reserved keywords.
- Duplicate input names.
- Conflicts with existing globals, functions, or classes.
- Unknown or invalid type expressions.
- `Void` input types.

Pre-execution validation runs before the first instruction or native callback executes:

- Missing required input: `AL_INPUT_MISSING`.
- Wrong value type or null passed to non-nullable input: `AL_INPUT_TYPE_MISMATCH`.
- Unknown extra input (when `strictInputs = true`), invalid enum member, nesting depth overflow, or collection size overflow: `AL_INPUT_VALIDATION_ERROR`.
- No implicit coercion from `String` to `Int` or `Bool` to `Int`.
- Full 64-bit signed integer precision is preserved (`int64_t` in C++, `int64` in Go, overflow-checked `int` in Python, `BigInt` in TypeScript/WASM).
