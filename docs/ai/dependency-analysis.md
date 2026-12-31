# Script Dependency Analysis

## Mục đích

Phân tích tĩnh các thư viện, lớp, hàm, lời gọi trực tiếp/bắc cầu, hàm không thể tới (`unreachableFunctions`), phụ thuộc chưa giải quyết (`unresolvedDependencies`) và lời gọi động (`dynamicCalls`) mà không cần thực thi script hoặc gọi native callback.

## Public API

- **C++**: `analyze(path, code)` (trả `AnalysisSnapshot` có `id`), `getDependencies(analysisId = 0)`, `getDependenciesJson(analysisId = 0)`, `analyzeDependenciesJson(path, code)`, `disposeAnalysis(analysisId = 0)`
- **C ABI**: `al_compiler_get_dependencies_json`, `al_compiler_analyze_dependencies_json`, `al_compiler_dispose_analysis_by_id`
- **Go**: `GetDependencies(analysisID)`
- **Python**: `analyze(path, code)`, `get_dependencies(analysis_id=0)`, `dispose_analysis(analysis_id=0)`
- **WASM / TypeScript**: `getDependencies(analysisId)`, `analyzeDependencies(path, code)`, `disposeAnalysis(analysisId)`

## Nguyên tắc hoạt động

- Tận dụng trực tiếp AST và call graph được xây dựng trong một lần `analyze()` / `analyzeProject()`.
- Dùng duyệt BFS và tập đã thăm để tránh lặp vô hạn khi có đệ quy hoặc đệ quy tương hỗ.
- Phân biệt rõ `importedLibraries` với `libraries` thực sự sử dụng và `unusedImports`.
- Nếu có lỗi biên dịch, lời gọi chưa giải quyết hoặc lời gọi động, đặt `complete = false`.

## Giới hạn

- Phân tích dựa trên lời gọi tĩnh trong AST; không suy đoán mục tiêu runtime của lời gọi gián tiếp qua function object.
