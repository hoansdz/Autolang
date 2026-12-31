#ifndef AUTOLANG_TOOLING_LINTER_HPP
#define AUTOLANG_TOOLING_LINTER_HPP

#include "frontend/ACompiler.hpp"
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "frontend/reflection/ScriptAnalysis.hpp"
#include "tooling/Formatter.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {
namespace Tooling {

struct LintOptions {
	std::set<std::string> enabledRules;
	std::set<std::string> disabledRules;
	std::map<std::string, std::string> severities; // ruleCode -> "error" | "warning" | "info" | "hint"
	bool checkUnusedImports = true;
	bool checkUnusedVariables = true;
	bool checkUnusedParameters = true;
	bool checkUnreachableCode = true;
	bool checkShadowing = true;
	bool checkConstantCondition = true;
	bool checkEmptyBlock = true;
};

struct LintDiagnostic {
	std::string ruleCode;
	std::string severity = "warning"; // "error" | "warning" | "info" | "hint"
	std::string message;
	std::string file;
	SourceRange range;
	bool safeFixAvailable = false;
	std::string suggestedFixDescription;
	std::optional<TextEdit> suggestedEdit;
};

namespace LinterDetail {

inline bool isRuleEnabled(const std::string &code, bool baseEnabled, const LintOptions &opts) {
	if (!baseEnabled) return false;
	if (opts.disabledRules.count(code) > 0) return false;
	if (!opts.enabledRules.empty() && opts.enabledRules.count(code) == 0) return false;
	return true;
}

inline std::string resolveSeverity(const std::string &code, const std::string &defaultSev,
                                   const LintOptions &opts) {
	auto it = opts.severities.find(code);
	if (it != opts.severities.end() && !it->second.empty()) return it->second;
	return defaultSev;
}

inline std::vector<std::string> splitSourceLines(std::string_view text) {
	std::vector<std::string> res;
	size_t start = 0;
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '\n') {
			size_t len = (i > start && text[i - 1] == '\r') ? (i - start - 1) : (i - start);
			res.emplace_back(text.substr(start, len));
			start = i + 1;
		}
	}
	if (start < text.size()) {
		res.emplace_back(text.substr(start));
	}
	return res;
}

inline bool isInternalTempName(const std::string &name) noexcept {
	return name.empty() || name == "_" || name == "this" || name == "it" ||
	       name.rfind("__destruct_", 0) == 0 || name[0] == '.';
}

inline bool isStdLibAuto(const std::string &path) noexcept {
	return path == "stdlib" || path == "std/math" || path == "std/json" ||
	       path == "std/regex" || path == "std/bytes" || path == "std/file" ||
	       path == "std/http" || path == "std/date" || path == "std/time";
}

} // namespace LinterDetail

inline std::vector<LintDiagnostic> lintSnapshot(const AnalysisSnapshot &snap,
                                                const LintOptions &options = {}) {
	using namespace LinterDetail;
	std::vector<LintDiagnostic> results;
	if (snap.disposed) return results;

	auto lines = splitSourceLines(snap.source);

	// 1. Unused imports (reuses ScriptAnalysis::computeDependencies)
	if (isRuleEnabled("AL_LINT_UNUSED_IMPORT", options.checkUnusedImports, options)) {
		auto deps = ScriptAnalysis::computeDependencies(snap);
		std::set<std::string> unusedSet(deps.unusedImports.begin(), deps.unusedImports.end());
		for (uint32_t ln = 0; ln < lines.size(); ++ln) {
			const std::string &lineText = lines[ln];
			auto pos = lineText.find("@import(");
			if (pos == std::string::npos) continue;
			auto q1 = lineText.find('"', pos);
			if (q1 == std::string::npos) continue;
			auto q2 = lineText.find('"', q1 + 1);
			if (q2 == std::string::npos) continue;
			std::string libPath = lineText.substr(q1 + 1, q2 - q1 - 1);
			if (unusedSet.count(libPath) == 0 || isStdLibAuto(libPath)) continue;

			LintDiagnostic d;
			d.ruleCode = "AL_LINT_UNUSED_IMPORT";
			d.severity = resolveSeverity(d.ruleCode, "warning", options);
			d.message = "Unused import '" + libPath + "'";
			d.file = snap.filePath;
			d.range = {snap.filePath, ln + 1, static_cast<uint32_t>(pos + 1),
			           ln + 1, static_cast<uint32_t>(lineText.size() + 1)};
			d.safeFixAvailable = true;
			d.suggestedFixDescription = "Remove unused import '" + libPath + "'";
			// Remove the full line including trailing newline when safe.
			if (ln + 1 < lines.size()) {
				d.suggestedEdit = TextEdit{{snap.filePath, ln + 1, 1, ln + 2, 1}, ""};
			} else {
				d.suggestedEdit = TextEdit{{snap.filePath, ln + 1, 1, ln + 1, static_cast<uint32_t>(lineText.size() + 1)}, ""};
			}
			results.push_back(std::move(d));
		}
	}

	// 2. Unused local variables and parameters (from snapshot scopeVars + refsBySymbolId)
	const bool checkVars = isRuleEnabled("AL_LINT_UNUSED_VARIABLE", options.checkUnusedVariables, options);
	const bool checkParams = isRuleEnabled("AL_LINT_UNUSED_PARAMETER", options.checkUnusedParameters, options);
	const bool checkShadow = isRuleEnabled("AL_LINT_VARIABLE_SHADOWING", options.checkShadowing, options);

	if (checkVars || checkParams || checkShadow) {
		// Pre-index outer scope variable candidates by name so shadowing check is O(N).
		HashMap<std::string_view, std::vector<size_t>> outerByName;
		if (checkShadow) {
			outerByName.reserve(snap.scopeVars.size());
			for (size_t j = 0; j < snap.scopeVars.size(); ++j) {
				const auto &sv = snap.scopeVars[j];
				if (sv.kind == "local" || sv.kind == "parameter" || sv.kind == "global") {
					outerByName[sv.name].push_back(j);
				}
			}
		}

		for (size_t i = 0; i < snap.scopeVars.size(); ++i) {
			const auto &sv = snap.scopeVars[i];
			if (isInternalTempName(sv.name)) continue;
			if (!sv.declRange.file.empty() && !AnalysisSnapshot::fileMatches(sv.declRange.file, snap.filePath)) {
				continue;
			}
			if (sv.declRange.line == 0) continue;

			// Count non-declaration references.
			bool used = false;
			auto refIt = snap.refsBySymbolId.find(sv.symbolId);
			if (refIt != snap.refsBySymbolId.end()) {
				for (size_t occIdx : refIt->second) {
					if (occIdx < snap.occurrences.size() &&
					    snap.occurrences[occIdx].refKind != RefKind::Declaration) {
						used = true;
						break;
					}
				}
			}

			if (!used && sv.kind == "local" && checkVars) {
				LintDiagnostic d;
				d.ruleCode = "AL_LINT_UNUSED_VARIABLE";
				d.severity = resolveSeverity(d.ruleCode, "warning", options);
				d.message = "Variable '" + sv.name + "' is declared but never used";
				d.file = snap.filePath;
				d.range = sv.declRange;
				results.push_back(std::move(d));
			} else if (!used && sv.kind == "parameter" && checkParams) {
				// Avoid false positives on override/empty/native declarations.
				bool isDeclaredLineNative = false;
				if (sv.declRange.line >= 1 && sv.declRange.line <= lines.size()) {
					const auto &lnStr = lines[sv.declRange.line - 1];
					if (lnStr.find("@override") != std::string::npos ||
					    lnStr.find("@native") != std::string::npos) {
						isDeclaredLineNative = true;
					}
					if (sv.declRange.line >= 2 &&
					    lines[sv.declRange.line - 2].find("@override") != std::string::npos) {
						isDeclaredLineNative = true;
					}
				}
				if (!isDeclaredLineNative) {
					LintDiagnostic d;
					d.ruleCode = "AL_LINT_UNUSED_PARAMETER";
					d.severity = resolveSeverity(d.ruleCode, "info", options);
					d.message = "Parameter '" + sv.name + "' is never used";
					d.file = snap.filePath;
					d.range = sv.declRange;
					results.push_back(std::move(d));
				}
			}

			// Variable shadowing (local/parameter shadows outer scope variable with same name).
			if (checkShadow && (sv.kind == "local" || sv.kind == "parameter")) {
				auto oit = outerByName.find(sv.name);
				if (oit != outerByName.end()) {
					for (size_t j : oit->second) {
						if (i == j) continue;
						const auto &outer = snap.scopeVars[j];
						if (!sv.symbolId.empty() && outer.symbolId == sv.symbolId) continue;
						if (outer.declRange.line == sv.declRange.line &&
						    outer.declRange.col == sv.declRange.col &&
						    AnalysisSnapshot::fileMatches(outer.declRange.file, sv.declRange.file)) {
							continue;
						}
						if (outer.depth < sv.depth &&
						    AnalysisSnapshot::isRangeWithin(sv.declRange, outer.scopeRange)) {
							LintDiagnostic d;
							d.ruleCode = "AL_LINT_VARIABLE_SHADOWING";
							d.severity = resolveSeverity(d.ruleCode, "warning", options);
							d.message = "Variable '" + sv.name + "' shadows an outer declaration";
							d.file = snap.filePath;
							d.range = sv.declRange;
							results.push_back(std::move(d));
							break;
						}
					}
				}
			}
		}
	}

	// 3. Structural lint checks over tokenized source (unreachable code, constant conditions, empty blocks)
	const bool checkUnreach = isRuleEnabled("AL_LINT_UNREACHABLE_CODE", options.checkUnreachableCode, options);
	const bool checkConstCond = isRuleEnabled("AL_LINT_CONSTANT_CONDITION", options.checkConstantCondition, options);
	const bool checkEmpty = isRuleEnabled("AL_LINT_EMPTY_BLOCK", options.checkEmptyBlock, options);

	if (checkUnreach || checkConstCond || checkEmpty) {
		auto toks = FormatterDetail::tokenize(snap.source);
		// Build non-whitespace/non-newline index for structural patterns.
		std::vector<size_t> sig;
		sig.reserve(toks.size());
		for (size_t k = 0; k < toks.size(); ++k) {
			if (toks[k].kind != FormatterDetail::TokKind::Newline &&
			    toks[k].kind != FormatterDetail::TokKind::LineComment &&
			    toks[k].kind != FormatterDetail::TokKind::BlockComment) {
				sig.push_back(k);
			}
		}

		// Constant conditions: if (true), if (false), while (false)
		if (checkConstCond) {
			for (size_t idx = 0; idx + 3 < sig.size(); ++idx) {
				const auto &t0 = toks[sig[idx]];
				const auto &t1 = toks[sig[idx + 1]];
				const auto &t2 = toks[sig[idx + 2]];
				const auto &t3 = toks[sig[idx + 3]];
				if (t0.kind == FormatterDetail::TokKind::Word &&
				    (t0.text == "if" || t0.text == "while") &&
				    t1.text == "(" && t3.text == ")" &&
				    t2.kind == FormatterDetail::TokKind::Word &&
				    ((t0.text == "if" && (t2.text == "true" || t2.text == "false")) ||
				     (t0.text == "while" && t2.text == "false"))) {
					LintDiagnostic d;
					d.ruleCode = "AL_LINT_CONSTANT_CONDITION";
					d.severity = resolveSeverity(d.ruleCode, "warning", options);
					d.message = "Condition '" + t2.text + "' is always " + t2.text;
					d.file = snap.filePath;
					d.range = {snap.filePath, t2.line, 1, t2.line, 1};
					results.push_back(std::move(d));
				}
			}
		}

		// Empty blocks: `{}` without comments inside (skip class/enum/constructor declarations)
		if (checkEmpty) {
			for (size_t idx = 0; idx + 1 < sig.size(); ++idx) {
				size_t openRaw = sig[idx];
				size_t closeRaw = sig[idx + 1];
				if (toks[openRaw].text != "{" || toks[closeRaw].text != "}") continue;
				bool hasCommentBetween = false;
				for (size_t r = openRaw + 1; r < closeRaw; ++r) {
					if (toks[r].kind == FormatterDetail::TokKind::LineComment ||
					    toks[r].kind == FormatterDetail::TokKind::BlockComment) {
						hasCommentBetween = true;
						break;
					}
				}
				if (hasCommentBetween) continue;
				// Skip class/enum/constructor/map literal `{}`
				bool skip = false;
				if (idx > 0) {
					const auto &prev = toks[sig[idx - 1]];
					if (prev.text == "=" || prev.text == ":" || prev.text == "," ||
					    prev.text == "(" || prev.text == "return" || prev.text == "->") {
						skip = true;
					}
					// Look back up to 6 tokens on same line for `class`, `enum`, `constructor`
					for (size_t back = 1; back <= 6 && back <= idx; ++back) {
						const auto &bt = toks[sig[idx - back]];
						if (bt.line != toks[openRaw].line) break;
						if (bt.text == "class" || bt.text == "enum" || bt.text == "constructor") {
							skip = true;
							break;
						}
					}
				}
				if (!skip) {
					LintDiagnostic d;
					d.ruleCode = "AL_LINT_EMPTY_BLOCK";
					d.severity = resolveSeverity(d.ruleCode, "info", options);
					d.message = "Empty block; add code or a comment explaining why it is empty";
					d.file = snap.filePath;
					d.range = {snap.filePath, toks[openRaw].line, 1, toks[closeRaw].line, 1};
					results.push_back(std::move(d));
				}
			}
		}

		// Unreachable code after unconditional return/break/continue/throw in the same block line level.
		if (checkUnreach) {
			for (size_t ln = 0; ln < lines.size(); ++ln) {
				std::string trimmed = lines[ln];
				auto first = trimmed.find_first_not_of(" \t");
				if (first == std::string::npos) continue;
				trimmed = trimmed.substr(first);
				bool isTerminator =
				    (trimmed == "break" || trimmed == "continue" ||
				     trimmed.rfind("break ", 0) == 0 || trimmed.rfind("continue ", 0) == 0 ||
				     trimmed == "return" || trimmed.rfind("return ", 0) == 0 ||
				     trimmed.rfind("throw ", 0) == 0);
				if (!isTerminator) continue;
				// Check whether the statement ends cleanly without trailing `{` or `,`
				if (trimmed.back() == '{' || trimmed.back() == '(' || trimmed.back() == ',') continue;
				// Look at next non-empty, non-comment line at same indentation
				for (size_t nxt = ln + 1; nxt < lines.size(); ++nxt) {
					const auto &nextRaw = lines[nxt];
					auto nf = nextRaw.find_first_not_of(" \t");
					if (nf == std::string::npos) continue;
					std::string nt = nextRaw.substr(nf);
					if (nt.rfind("//", 0) == 0 || nt.rfind("/*", 0) == 0) continue;
					if (nt[0] == '}' || nt.rfind("else", 0) == 0 || nt.rfind("catch", 0) == 0 ||
					    nt.rfind("finally", 0) == 0) {
						break;
					}
					if (nf == first) {
						LintDiagnostic d;
						d.ruleCode = "AL_LINT_UNREACHABLE_CODE";
						d.severity = resolveSeverity(d.ruleCode, "warning", options);
						d.message = "Unreachable code after '" +
						            trimmed.substr(0, trimmed.find(' ')) + "'";
						d.file = snap.filePath;
						d.range = {snap.filePath, static_cast<uint32_t>(nxt + 1),
						           static_cast<uint32_t>(nf + 1),
						           static_cast<uint32_t>(nxt + 1),
						           static_cast<uint32_t>(nextRaw.size() + 1)};
						results.push_back(std::move(d));
					}
					break;
				}
			}
		}
	}

	// Deterministic order
	std::sort(results.begin(), results.end(), [](const LintDiagnostic &a, const LintDiagnostic &b) {
		if (a.range.line != b.range.line) return a.range.line < b.range.line;
		if (a.range.col != b.range.col) return a.range.col < b.range.col;
		return a.ruleCode < b.ruleCode;
	});
	return results;
}

inline nlohmann::json lintDiagnosticToJson(const LintDiagnostic &d) {
	nlohmann::json j{
		{"code", d.ruleCode},
		{"severity", d.severity},
		{"message", d.message},
		{"file", d.file},
		{"range", {
			{"file", d.range.file},
			{"line", d.range.line},
			{"col", d.range.col},
			{"endLine", d.range.endLine},
			{"endCol", d.range.endCol}
		}},
		{"safeFixAvailable", d.safeFixAvailable}
	};
	if (!d.suggestedFixDescription.empty()) {
		j["suggestedFix"] = d.suggestedFixDescription;
	}
	if (d.suggestedEdit.has_value()) {
		j["edit"] = {
			{"newText", d.suggestedEdit->newText},
			{"range", {
				{"file", d.suggestedEdit->range.file},
				{"line", d.suggestedEdit->range.line},
				{"col", d.suggestedEdit->range.col},
				{"endLine", d.suggestedEdit->range.endLine},
				{"endCol", d.suggestedEdit->range.endCol}
			}}
		};
	}
	return j;
}

inline std::vector<LintDiagnostic> lintSource(ACompiler &compiler, const std::string &path,
                                              const std::string &source,
                                              const LintOptions &options = {}) {
	auto snap = LanguageIntelligenceEngine::analyzeForLint(compiler, path, source);
	if (!snap) return {};
	auto out = lintSnapshot(*snap, options);
	snap->dispose();
	return out;
}

inline std::string lintAnalysisJson(const ACompiler &compiler, uint64_t analysisId,
                                    const LintOptions &options = {}) {
	auto snap = compiler.resolveAnalysis(analysisId);
	if (!snap) return "[]";
	auto items = lintSnapshot(*snap, options);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &d : items) arr.push_back(lintDiagnosticToJson(d));
	return arr.dump();
}

inline std::string lintSourceJson(ACompiler &compiler, const std::string &path,
                                  const std::string &source,
                                  const LintOptions &options = {}) {
	auto items = lintSource(compiler, path, source, options);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &d : items) arr.push_back(lintDiagnosticToJson(d));
	return arr.dump();
}

} // namespace Tooling
} // namespace Autolang

#endif
