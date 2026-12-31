#ifndef AUTOLANG_TOOLING_CODE_ACTIONS_HPP
#define AUTOLANG_TOOLING_CODE_ACTIONS_HPP

#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"
#include <algorithm>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {
namespace Tooling {

struct CodeActionEdit {
	std::string file;
	SourceRange range;
	std::string newText;
};

struct CodeAction {
	std::string title;
	std::string kind = "quickfix"; // "quickfix" | "refactor" | "source.format"
	bool safe = true;
	std::string ruleCode;
	std::vector<CodeActionEdit> edits;
};

namespace CodeActionDetail {

inline bool rangesOverlap(const SourceRange &a, const SourceRange &b) noexcept {
	if (a.line == 0 || b.line == 0) return false;
	auto aEndLine = a.endLine > 0 ? a.endLine : a.line;
	auto aEndCol = a.endCol > 0 ? a.endCol : a.col;
	auto bEndLine = b.endLine > 0 ? b.endLine : b.line;
	auto bEndCol = b.endCol > 0 ? b.endCol : b.col;

	if (aEndLine < b.line || (aEndLine == b.line && aEndCol <= b.col)) return false;
	if (bEndLine < a.line || (bEndLine == a.line && bEndCol <= a.col)) return false;
	return true;
}

inline bool hasOverlappingEdits(const std::vector<CodeActionEdit> &edits) noexcept {
	for (size_t i = 0; i < edits.size(); ++i) {
		for (size_t j = i + 1; j < edits.size(); ++j) {
			if (edits[i].file == edits[j].file &&
			    rangesOverlap(edits[i].range, edits[j].range)) {
				return true;
			}
		}
	}
	return false;
}

inline bool isWithinFilter(const SourceRange &r, uint32_t filterStartLine, uint32_t filterEndLine) noexcept {
	if (filterStartLine == 0 && filterEndLine == 0) return true;
	uint32_t rEnd = r.endLine > 0 ? r.endLine : r.line;
	return !(rEnd < filterStartLine || r.line > filterEndLine);
}

} // namespace CodeActionDetail

inline std::vector<CodeAction> getCodeActionsForSnapshot(const AnalysisSnapshot &snap,
                                                         uint32_t startLine = 0,
                                                         uint32_t endLine = 0,
                                                         const LintOptions &lintOpts = {}) {
	using namespace CodeActionDetail;
	std::vector<CodeAction> actions;
	if (snap.disposed) return actions;

	// 1. Safe quick fixes from lint diagnostics (e.g., remove unused import).
	auto lintItems = lintSnapshot(snap, lintOpts);
	for (const auto &ld : lintItems) {
		if (!ld.suggestedEdit.has_value()) continue;
		if (!isWithinFilter(ld.range, startLine, endLine)) continue;
		CodeAction act;
		act.title = ld.suggestedFixDescription.empty() ? ("Fix " + ld.ruleCode) : ld.suggestedFixDescription;
		act.kind = "quickfix";
		act.safe = ld.safeFixAvailable;
		act.ruleCode = ld.ruleCode;
		act.edits.push_back({snap.filePath, ld.suggestedEdit->range, ld.suggestedEdit->newText});
		if (!hasOverlappingEdits(act.edits)) {
			actions.push_back(std::move(act));
		}
	}

	// 2. Quick fixes from compiler diagnostics with name suggestions (non-auto-applied).
	for (const auto &d : snap.diagnostics) {
		if (d.suggestions.empty() || d.line == 0 || d.col == 0) continue;
		SourceRange r{d.file.empty() ? snap.filePath : d.file,
		              d.line, d.col,
		              d.endLine > 0 ? d.endLine : d.line,
		              d.endCol > d.col ? d.endCol : d.col + 1};
		if (!isWithinFilter(r, startLine, endLine)) continue;
		for (const auto &suggestion : d.suggestions) {
			if (suggestion.empty()) continue;
			CodeAction act;
			act.title = "Replace with '" + suggestion + "'";
			act.kind = "quickfix";
			act.safe = false; // requires user review
			act.ruleCode = d.errorCode.empty() ? d.code : d.errorCode;
			act.edits.push_back({r.file, r, suggestion});
			actions.push_back(std::move(act));
		}
	}

	// 3. Source formatting action when a valid range is selected.
	if (startLine > 0 && endLine >= startLine) {
		auto fmt = formatRange(snap.source, startLine, endLine);
		if (fmt.changed) {
			CodeAction act;
			act.title = "Format selection";
			act.kind = "source.format";
			act.safe = true;
			act.ruleCode = "AL_FORMAT";
			// Full line replacement across original document for deterministic non-overlapping edit.
			uint32_t totalLines = 1;
			for (char c : snap.source) {
				if (c == '\n') ++totalLines;
			}
			act.edits.push_back({
				snap.filePath,
				{snap.filePath, 1, 1, totalLines + 1, 1},
				fmt.formatted
			});
			actions.push_back(std::move(act));
		}
	}

	return actions;
}

inline nlohmann::json codeActionToJson(const CodeAction &a) {
	nlohmann::json edits = nlohmann::json::array();
	for (const auto &e : a.edits) {
		edits.push_back({
			{"file", e.file},
			{"range", {
				{"file", e.range.file},
				{"line", e.range.line},
				{"col", e.range.col},
				{"endLine", e.range.endLine},
				{"endCol", e.range.endCol}
			}},
			{"newText", e.newText}
		});
	}
	return {
		{"title", a.title},
		{"kind", a.kind},
		{"safe", a.safe},
		{"ruleCode", a.ruleCode},
		{"edits", std::move(edits)}
	};
}

inline std::string getCodeActionsAnalysisJson(const ACompiler &compiler,
                                              uint64_t analysisId,
                                              uint32_t startLine = 0,
                                              uint32_t endLine = 0,
                                              const LintOptions &lintOpts = {}) {
	auto snap = compiler.resolveAnalysis(analysisId);
	if (!snap) return "[]";
	auto actions = getCodeActionsForSnapshot(*snap, startLine, endLine, lintOpts);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &a : actions) arr.push_back(codeActionToJson(a));
	return arr.dump();
}

inline std::string getCodeActionsJson(ACompiler &compiler, const std::string &path,
                                      const std::string &source,
                                      uint32_t startLine = 0, uint32_t endLine = 0,
                                      const LintOptions &lintOpts = {}) {
	auto snap = LanguageIntelligenceEngine::analyzeForLint(compiler, path, source);
	if (!snap) return "[]";
	auto actions = getCodeActionsForSnapshot(*snap, startLine, endLine, lintOpts);
	snap->dispose();
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &a : actions) arr.push_back(codeActionToJson(a));
	return arr.dump();
}

} // namespace Tooling
} // namespace Autolang

#endif
