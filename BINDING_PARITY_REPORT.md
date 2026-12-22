# BINDING_PARITY_REPORT

Bảng đối chiếu trạng thái thực tế của các API sau đợt Language Intelligence & Release Hardening (`0.0.37` / `v0.0.4`).

| Feature | Core C++ | C ABI | Go | WASM | TypeScript | Tested |
|---|---|---|---|---|---|---|
| Compile / Run / CompileAndRun | Có | Có | Có | Có | Có | Core (0.0.36 verified) |
| CheckScript & Diagnostics | Có | Có | Có | Có | Có | Core (0.0.36 verified) |
| GetOutput / ClearOutput | Có | Có | Có | Có | Có | Core |
| TakeOutput (isolated per run) | N/A (buffer ở wrapper) | Dùng Get+Clear | Có (`TakeOutput`) | Dùng get+clear | Có (`takeOutput`) | Source updated |
| ScriptSymbols + SourceSpan + SymbolID | Có | Có | Có | Có | Có | Build pending |
| TypeOf (innermost usage position) | Có | Có | Có | Có | Có | Build pending |
| Analyze (AnalysisSnapshot reuse) | Có | `al_compiler_analyze_json` | `Analyze` | `analyzeJson` | `analyze` | Build pending |
| AnalyzeProject (multi-file in memory) | Có | `al_compiler_analyze_project_json` | `AnalyzeProject` | `analyzeProjectJson` | `analyzeProject` | Build pending |
| DisposeAnalysis | Có | `al_compiler_dispose_analysis` | `DisposeAnalysis` | `disposeAnalysis` | `disposeAnalysis` | Build pending |
| GetTypeAtPosition | Có | `al_compiler_get_type_at_position_json` | `GetTypeAtPosition` | `getTypeAtPositionJson` | `getTypeAtPosition` | Build pending |
| GetDefinitionAtPosition | Có | `al_compiler_get_definition_at_position_json` | `GetDefinitionAtPosition` | `getDefinitionAtPositionJson` | `getDefinitionAtPosition` | Build pending |
| FindReferences | Có | `al_compiler_find_references_json` | `FindReferences` | `findReferencesJson` | `findReferences` | Build pending |
| PrepareRename / GetRenameEdits | Có | `al_compiler_prepare_rename_json` / `al_compiler_get_rename_edits_json` | `PrepareRename` / `GetRenameEdits` | `prepareRenameJson` / `getRenameEditsJson` | `prepareRename` / `getRenameEdits` | Build pending |
| GetCompletions | Có | `al_compiler_get_completions_json` | `GetCompletions` | `getCompletionsJson` | `getCompletions` | Build pending |
| GetSignatureHelp | Có | `al_compiler_get_signature_help_json` | `GetSignatureHelp` | `getSignatureHelpJson` | `getSignatureHelp` | Build pending |
| Unicode Lexer Diagnostics | Có | Kế thừa Core | Kế thừa Core | Kế thừa Core | Kế thừa Core | Build pending |
| TS `Symbol.dispose` compatibility | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |
| TS `AutolangNativeFunc` semantics | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |
| `ADiagnostic.severity` union type | N/A | N/A | N/A | N/A | Đã sửa | Verify via tsc |

Lưu ý: Không có artifact nào được publish hay gắn tag trong đợt này. Cần rebuild WASM (`build_wasm.ps1`) và Go shared libraries trước khi phát hành `0.0.37` / `v0.0.4`.
