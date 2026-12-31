#ifndef LANGUAGE_INTELLIGENCE_HPP
#define LANGUAGE_INTELLIGENCE_HPP

#include "ReflectionEngine.hpp"
#include "ReflectionMeta.hpp"
#include "ScriptAnalysis.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "frontend/parser/ClassInfo.hpp"
#include "frontend/parser/FunctionInfo.hpp"
#include "frontend/parser/IntrinsicFunctions.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/FunctionFlags.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Autolang {

enum class RefKind : uint8_t {
	Declaration = 0,
	Read = 1,
	Write = 2,
	Call = 3,
	TypeReference = 4
};

inline const char *refKindToString(RefKind kind) noexcept {
	switch (kind) {
		case RefKind::Declaration: return "declaration";
		case RefKind::Read: return "read";
		case RefKind::Write: return "write";
		case RefKind::Call: return "call";
		case RefKind::TypeReference: return "type_reference";
	}
	return "read";
}

inline std::string formatTypeMeta(const TypeMeta &t) {
	std::string out = t.name;
	if (!t.inputs.empty()) {
		out += '<';
		for (size_t i = 0; i < t.inputs.size(); ++i) {
			if (i > 0) out += ", ";
			out += formatTypeMeta(t.inputs[i]);
		}
		out += '>';
	}
	if (t.nullable) out += '?';
	return out;
}

struct AnalysisTypeEntry {
	SourceRange range;
	TypeMeta type;
	uint32_t depth = 0;
	bool isDeclaration = false;
};

struct AnalysisTokenEntry {
	std::string symbolId;
	SourceRange range;
	RefKind refKind = RefKind::Read;
};

struct ScopeVarEntry {
	std::string symbolId;
	std::string name;
	std::string kind; // "global" | "constant" | "parameter" | "local" | "property" | "method"
	std::string typeStr;
	std::string documentation;
	std::string parentId;
	SourceRange declRange;
	SourceRange scopeRange;
	bool isStatic = false;
	bool isVal = false;
	bool isMember = false;
	bool onlyStaticContext = false;
	uint32_t depth = 0;
};

struct RecoveredLibInfo {
	std::string path;
	std::string rawData;
	uint32_t flags = 0;
};

struct OccurrenceKey {
	std::string_view symbolId;
	std::string_view file;
	uint32_t line;
	uint32_t col;
	uint32_t endLine;
	uint32_t endCol;

	bool operator==(const OccurrenceKey &o) const noexcept {
		return line == o.line && col == o.col && endLine == o.endLine &&
		       endCol == o.endCol && symbolId == o.symbolId && file == o.file;
	}
};

struct OccurrenceKeyHash {
	using is_avalanching = void;
	uint64_t operator()(const OccurrenceKey &k) const noexcept {
		uint64_t h = ankerl::unordered_dense::detail::wyhash::hash(k.symbolId.data(), k.symbolId.size());
		h ^= ankerl::unordered_dense::detail::wyhash::hash(k.file.data(), k.file.size()) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
		uint64_t coords = (static_cast<uint64_t>(k.line) << 32) | static_cast<uint64_t>(k.col);
		uint64_t ends = (static_cast<uint64_t>(k.endLine) << 32) | static_cast<uint64_t>(k.endCol);
		h ^= ankerl::unordered_dense::hash<uint64_t>{}(coords) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
		h ^= ankerl::unordered_dense::hash<uint64_t>{}(ends) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
		return h;
	}
};

class LanguageIntelligenceEngine;

struct AnalysisSnapshot {
	uint64_t id = 0;
	std::string filePath;
	std::string source;
	bool ok = true;
	std::vector<Diagnostic> diagnostics;
	ScriptSymbols symbols;
	HashMap<std::string, SymbolLocation> symbolTable;
	std::vector<AnalysisTypeEntry> typeEntries;
	std::vector<AnalysisTokenEntry> occurrences;
	std::vector<ScopeVarEntry> scopeVars;
	HashSet<uint32_t> constructorFuncIds;
	// Call graph & dependency analysis (Phase B2/B3/B4)
	std::vector<std::string> importedLibraries;
	std::vector<std::string> usedClasses;
	std::vector<CallGraphNode> callGraphNodes;
	std::vector<CallGraphEdge> callGraphEdges;
	// Line and symbol indexes for fast IDE queries
	HashMap<uint32_t, std::vector<size_t>> typeByLine;
	HashMap<uint32_t, std::vector<size_t>> occByLine;
	HashMap<std::string_view, std::vector<size_t>> refsBySymbolId;
	std::vector<ClassMeta> builtinClasses;
	std::vector<FunctionMeta> builtinFunctions;
	std::vector<std::string> typealiasNames;
	// Snapshot of compiler config & registered libraries for isolated completion/signature recovery
	struct BuiltinCache {
		std::vector<ClassMeta> builtinClasses;
		std::vector<FunctionMeta> builtinFunctions;
		std::vector<std::string> typealiasNames;
		HashMap<std::string, SymbolLocation> symbolTable;
		HashMap<uint32_t, std::string> classIdMap;
		HashMap<uint32_t, std::string> funcIdMap;
	};
	std::shared_ptr<const BuiltinCache> builtinCache;
	ACompilerConfig recoveryConfig;
	std::vector<RecoveredLibInfo> recoveredLibs;
	std::vector<std::string> standardAutoImports;
	bool ignoreForeignImports = false;
	bool disposed = false;

	void rebuildIndexes() {
		typeByLine.clear();
		occByLine.clear();
		refsBySymbolId.clear();

		for (size_t i = 0; i < typeEntries.size(); ++i) {
			const auto &r = typeEntries[i].range;
			uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
			for (uint32_t ln = r.line; ln <= eLine; ++ln) {
				typeByLine[ln].push_back(i);
			}
		}
		for (size_t i = 0; i < occurrences.size(); ++i) {
			const auto &occ = occurrences[i];
			const auto &r = occ.range;
			uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
			for (uint32_t ln = r.line; ln <= eLine; ++ln) {
				occByLine[ln].push_back(i);
			}
			refsBySymbolId[occ.symbolId].push_back(i);
		}
	}

	void dispose() {
		disposed = true;
		diagnostics.clear();
		symbols.classes.clear();
		symbols.functions.clear();
		symbols.globals.clear();
		symbolTable.clear();
		typeEntries.clear();
		occurrences.clear();
		scopeVars.clear();
		constructorFuncIds.clear();
		importedLibraries.clear();
		usedClasses.clear();
		callGraphNodes.clear();
		callGraphEdges.clear();
		typeByLine.clear();
		occByLine.clear();
		refsBySymbolId.clear();
		builtinClasses.clear();
		builtinFunctions.clear();
		typealiasNames.clear();
		recoveredLibs.clear();
		standardAutoImports.clear();
		source.clear();
	}

	const std::vector<Diagnostic> &getDiagnostics() const noexcept { return diagnostics; }
	const ScriptSymbols &getSymbols() const noexcept { return symbols; }

	static bool posInRange(const SourceRange &r, uint32_t line, uint32_t col) noexcept {
		if (r.line == 0 || r.col == 0) return false;
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		if (line < r.line || line > eLine) return false;
		if (line == r.line && col < r.col) return false;
		if (line == eLine && col >= eCol) return false;
		return true;
	}

	static bool posInOrAtEndOfRange(const SourceRange &r, uint32_t line, uint32_t col) noexcept {
		if (r.line == 0 || r.col == 0) return false;
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		if (line < r.line || line > eLine) return false;
		if (line == r.line && col < r.col) return false;
		if (line == eLine && col > eCol) return false;
		return true;
	}

	static bool isPosAtOrAfter(uint32_t line, uint32_t col, uint32_t otherLine, uint32_t otherCol) noexcept {
		return line > otherLine || (line == otherLine && col >= otherCol);
	}

	static bool isRangeWithin(const SourceRange &inner, const SourceRange &outer) noexcept {
		if (!fileMatches(inner.file, outer.file)) return false;
		if (outer.line == 0 || inner.line == 0) return false;
		uint32_t oEndLine = outer.endLine > 0 ? outer.endLine : outer.line;
		uint32_t oEndCol = outer.endCol > outer.col ? outer.endCol : (outer.col + 1);
		uint32_t iEndLine = inner.endLine > 0 ? inner.endLine : inner.line;
		uint32_t iEndCol = inner.endCol > inner.col ? inner.endCol : (inner.col + 1);
		if (inner.line < outer.line || (inner.line == outer.line && inner.col < outer.col)) return false;
		if (iEndLine > oEndLine || (iEndLine == oEndLine && iEndCol > oEndCol)) return false;
		return true;
	}

	static uint64_t rangeSpanScore(const SourceRange &r) noexcept {
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		uint64_t lines = static_cast<uint64_t>(eLine - r.line);
		uint64_t cols = lines == 0 ? static_cast<uint64_t>(eCol - r.col) : static_cast<uint64_t>(eCol);
		return lines * 100000ULL + cols;
	}

	static bool fileMatches(std::string_view targetFile, std::string_view entryFile) noexcept {
		return targetFile.empty() || entryFile.empty() || targetFile == entryFile;
	}

	std::optional<TypeMeta> typeAt(const std::string &file, uint32_t line, uint32_t col) const {
		if (disposed) return std::nullopt;
		auto itLine = typeByLine.find(line);
		if (itLine == typeByLine.end()) return std::nullopt;

		const AnalysisTypeEntry *best = nullptr;
		uint64_t bestScore = UINT64_MAX;
		for (size_t idx : itLine->second) {
			const auto &entry = typeEntries[idx];
			if (!fileMatches(file, entry.range.file) || !posInRange(entry.range, line, col)) continue;
			uint64_t score = rangeSpanScore(entry.range);
			if (!best || score < bestScore || (score == bestScore && entry.depth >= best->depth)) {
				best = &entry;
				bestScore = score;
			}
		}
		if (best) return best->type;

		for (size_t idx : itLine->second) {
			const auto &entry = typeEntries[idx];
			if (!fileMatches(file, entry.range.file) || !posInOrAtEndOfRange(entry.range, line, col)) continue;
			uint64_t score = rangeSpanScore(entry.range);
			if (!best || score < bestScore) {
				best = &entry;
				bestScore = score;
			}
		}
		return best ? std::optional<TypeMeta>(best->type) : std::nullopt;
	}

	std::optional<TypeMeta> typeAt(uint32_t line, uint32_t col) const {
		return typeAt(filePath, line, col);
	}

	// Type of the receiver whose last character is at (line, col). When it ends with a trailing
	// lambda (`xs.filter { ... }.`), the receiver is the whole call, not the lambda.
	std::optional<TypeMeta> receiverTypeAt(const std::string &file, uint32_t line, uint32_t col) const {
		if (disposed) return std::nullopt;
		auto charAt = [&](uint32_t l, uint32_t c) -> char {
			std::string_view text = extractLineView(source, l);
			size_t offset = resolveCursorByteOffset(text, c);
			return offset < text.size() ? text[offset] : '\0';
		};
		if (charAt(line, col) == '}') {
			const AnalysisTypeEntry *best = nullptr;
			uint64_t bestScore = UINT64_MAX;
			auto itLine = typeByLine.find(line);
			if (itLine != typeByLine.end()) {
				for (size_t idx : itLine->second) {
					const auto &entry = typeEntries[idx];
					if (!fileMatches(file, entry.range.file) || !posInRange(entry.range, line, col)) continue;
					if (charAt(entry.range.line, entry.range.col) == '{') continue;
					uint64_t score = rangeSpanScore(entry.range);
					if (!best || score < bestScore) {
						best = &entry;
						bestScore = score;
					}
				}
			}
			if (best) return best->type;
		}
		return typeAt(file, line, col);
	}

	const AnalysisTokenEntry *findOccurrenceAt(const std::string &file, uint32_t line, uint32_t col) const {
		auto itLine = occByLine.find(line);
		if (itLine == occByLine.end()) return nullptr;

		const AnalysisTokenEntry *best = nullptr;
		uint64_t bestScore = UINT64_MAX;
		for (size_t idx : itLine->second) {
			const auto &occ = occurrences[idx];
			if (!fileMatches(file, occ.range.file) || !posInRange(occ.range, line, col)) continue;
			uint64_t score = rangeSpanScore(occ.range);
			if (!best || score < bestScore) {
				best = &occ;
				bestScore = score;
			}
		}
		if (best) return best;

		for (size_t idx : itLine->second) {
			const auto &occ = occurrences[idx];
			if (!fileMatches(file, occ.range.file) || !posInOrAtEndOfRange(occ.range, line, col)) continue;
			uint64_t score = rangeSpanScore(occ.range);
			if (!best || score < bestScore) {
				best = &occ;
				bestScore = score;
			}
		}
		return best;
	}

	std::optional<SymbolLocation> definitionAt(const std::string &file, uint32_t line, uint32_t col) const {
		if (disposed) return std::nullopt;
		const auto *occ = findOccurrenceAt(file, line, col);
		if (!occ) return std::nullopt;
		auto it = symbolTable.find(occ->symbolId);
		return (it != symbolTable.end()) ? std::optional<SymbolLocation>(it->second) : std::nullopt;
	}

	std::optional<SymbolLocation> definitionAt(uint32_t line, uint32_t col) const {
		return definitionAt(filePath, line, col);
	}

	std::vector<ReferenceItem> findReferences(const std::string &file, uint32_t line, uint32_t col,
	                                          bool includeDeclaration = true) const {
		std::vector<ReferenceItem> results;
		if (disposed) return results;
		const auto *occ = findOccurrenceAt(file, line, col);
		if (!occ) return results;
		auto itRefs = refsBySymbolId.find(occ->symbolId);
		if (itRefs == refsBySymbolId.end()) return results;

		results.reserve(itRefs->second.size());
		for (size_t idx : itRefs->second) {
			const auto &item = occurrences[idx];
			if (!includeDeclaration && item.refKind == RefKind::Declaration) continue;
			results.push_back(ReferenceItem{item.symbolId, item.range, refKindToString(item.refKind)});
		}
		return results;
	}

	static bool isValidIdentifier(std::string_view name) noexcept {
		if (name.empty()) return false;
		unsigned char first = static_cast<unsigned char>(name[0]);
		if (!(std::isalpha(first) || name[0] == '_')) return false;
		for (size_t i = 1; i < name.size(); ++i) {
			unsigned char c = static_cast<unsigned char>(name[i]);
			if (!(std::isalnum(c) || name[i] == '_')) return false;
		}
		return true;
	}

	static bool isReservedKeyword(std::string_view name) noexcept {
		if (Lexer::isKeyword(name)) return true;
		return name == "true" || name == "false" || name == "null" || name == "this" || name == "super";
	}

	std::vector<const ScopeVarEntry *> getVisibleScopeVars(const std::string &file, uint32_t line, uint32_t col) const {
		std::vector<const ScopeVarEntry *> visible;
		// Check whether cursor is inside a static method of a class (to hide instance members)
		bool inStaticMethod = false;
		uint32_t deepestMethodDepth = 0;
		for (const auto &sv : scopeVars) {
			if (!sv.isMember && sv.kind == "parameter" && sv.onlyStaticContext &&
			    fileMatches(file, sv.scopeRange.file) && posInOrAtEndOfRange(sv.scopeRange, line, col)) {
				if (sv.depth >= deepestMethodDepth) {
					deepestMethodDepth = sv.depth;
					inStaticMethod = true;
				}
			}
		}

		for (const auto &sv : scopeVars) {
			if (!fileMatches(file, sv.scopeRange.file)) continue;
			if (!posInOrAtEndOfRange(sv.scopeRange, line, col)) continue;
			if (sv.isMember) {
				if (inStaticMethod && !sv.isStatic) continue;
				visible.push_back(&sv);
			} else {
				if (!isPosAtOrAfter(line, col, sv.declRange.line, sv.declRange.col)) continue;
				visible.push_back(&sv);
			}
		}
		// Sort inner scopes first so inner names shadow outer ones
		std::sort(visible.begin(), visible.end(), [](const ScopeVarEntry *a, const ScopeVarEntry *b) {
			if (a->depth != b->depth) return a->depth > b->depth;
			if (a->isMember != b->isMember) return !a->isMember;
			if (a->declRange.line != b->declRange.line) return a->declRange.line > b->declRange.line;
			return a->declRange.col > b->declRange.col;
		});
		return visible;
	}

	bool hasVariableInScope(const std::string &file, uint32_t line, uint32_t col, std::string_view name) const {
		for (const auto &sv : scopeVars) {
			if (sv.name != name) continue;
			if (sv.isMember && sv.kind == "method") continue;
			if (!fileMatches(file, sv.scopeRange.file)) continue;
			if (!posInOrAtEndOfRange(sv.scopeRange, line, col)) continue;
			if (!sv.isMember && !isPosAtOrAfter(line, col, sv.declRange.line, sv.declRange.col)) continue;
			return true;
		}
		return false;
	}

	PrepareRenameResult prepareRename(const std::string &file, uint32_t line, uint32_t col) const {
		PrepareRenameResult res;
		if (disposed) {
			res.reason = "Analysis snapshot has been disposed";
			return res;
		}
		const auto *occ = findOccurrenceAt(file, line, col);
		if (!occ) {
			res.reason = "No symbol at the given position";
			return res;
		}
		auto it = symbolTable.find(occ->symbolId);
		if (it == symbolTable.end()) {
			res.reason = "Symbol definition could not be resolved";
			return res;
		}
		const auto &sym = it->second;
		if (sym.isBuiltin) {
			res.reason = "Cannot rename built-in or native symbol '" + sym.name + "'";
			return res;
		}
		res.canRename = true;
		res.placeholder = sym.name;
		res.range = occ->range;
		return res;
	}

	RenameResult getRenameEdits(const std::string &file, uint32_t line, uint32_t col,
	                            const std::string &newName) const {
		RenameResult res;
		auto prep = prepareRename(file, line, col);
		if (!prep.canRename) {
			res.reason = prep.reason;
			return res;
		}
		if (!isValidIdentifier(newName)) {
			res.reason = "Invalid identifier '" + newName + "'";
			return res;
		}
		if (isReservedKeyword(newName)) {
			res.reason = "Cannot rename to reserved keyword '" + newName + "'";
			return res;
		}
		const auto *occ = findOccurrenceAt(file, line, col);
		auto it = symbolTable.find(occ->symbolId);
		if (it == symbolTable.end()) {
			res.reason = "Symbol definition could not be resolved";
			return res;
		}
		const auto &sym = it->second;
		std::string_view kindView = sym.kind;

		auto refs = findReferences(file, line, col, true);
		if (refs.empty()) {
			res.reason = "No references found for symbol '" + sym.name + "'";
			return res;
		}

		// Refuse class/enum rename if analysis had errors that could hide type references
		if ((kindView == "class" || kindView == "enum") && !ok) {
			res.reason = "Cannot safely rename '" + sym.name + "' while the file contains errors";
			return res;
		}

		// Validate every occurrence span covers the exact symbol text (never emit partial/broken edits)
		for (const auto &ref : refs) {
			if (ref.range.file == filePath && !source.empty()) {
				std::string_view refLine = extractLineView(source, ref.range.line);
				if (ref.range.line != ref.range.endLine) {
					res.reason = "Cannot safely rename '" + sym.name + "': multi-line occurrence range";
					return res;
				}
				size_t bStart = resolveCursorByteOffset(refLine, ref.range.col);
				size_t bEnd = resolveCursorByteOffset(refLine, ref.range.endCol);
				if (bEnd > refLine.size() || bStart >= bEnd || refLine.substr(bStart, bEnd - bStart) != sym.name) {
					res.reason = "Cannot safely rename '" + sym.name + "': could not reliably locate reference at line " + std::to_string(ref.range.line);
					return res;
				}
			}
		}

		// 1. Direct declaration collisions
		if (kindView == "global" || kindView == "constant") {
			for (const auto &g : symbols.globals) {
				if (g.name == newName && g.id != sym.symbolId) {
					res.reason = "A global symbol named '" + newName + "' already exists";
					return res;
				}
			}
			for (const auto &f : symbols.functions) {
				if (f.name == newName && f.symbolId != sym.symbolId) {
					res.reason = "A function named '" + newName + "' already exists in the same scope";
					return res;
				}
			}
		} else if (kindView == "class" || kindView == "enum") {
			for (const auto &c : symbols.classes) {
				if (c.name == newName && c.symbolId != sym.symbolId) {
					res.reason = "A class or enum named '" + newName + "' already exists";
					return res;
				}
			}
			for (const auto &c : builtinClasses) {
				if (c.name == newName) {
					res.reason = "A built-in class or enum named '" + newName + "' already exists";
					return res;
				}
			}
		} else if (kindView == "function") {
			for (const auto &f : symbols.functions) {
				if (f.name == newName && f.symbolId != sym.symbolId) {
					res.reason = "A function named '" + newName + "' already exists";
					return res;
				}
			}
		} else if (kindView == "property" || kindView == "method") {
			std::string parentId;
			for (const auto &sv : scopeVars) {
				if (sv.symbolId == sym.symbolId) {
					parentId = sv.parentId;
					break;
				}
			}
			if (!parentId.empty()) {
				for (const auto &sv : scopeVars) {
					if (sv.isMember && sv.parentId == parentId && sv.name == newName && sv.symbolId != sym.symbolId) {
						res.reason = "A member named '" + newName + "' already exists in the same class";
						return res;
					}
				}
			}
		}

		// 2. Scope-aware capture / shadowing conflict checks (A4)
		const ScopeVarEntry *symScope = nullptr;
		for (const auto &sv : scopeVars) {
			if (sv.symbolId == sym.symbolId) {
				symScope = &sv;
				break;
			}
		}

		if (kindView == "local" || kindView == "parameter") {
			if (symScope) {
				// Check collision with any other declaration visible in the same scope or capturing/captured
				for (const auto &other : scopeVars) {
					if (other.symbolId == sym.symbolId || other.isMember || other.name != newName) continue;
					if (!fileMatches(symScope->scopeRange.file, other.scopeRange.file)) continue;

					// Same scope or enclosing scope (e.g., local renamed to parameter of same function,
					// or two locals in the same block/function)
					bool sameScope = (other.scopeRange.line == symScope->scopeRange.line &&
					                  other.scopeRange.col == symScope->scopeRange.col &&
					                  other.scopeRange.endLine == symScope->scopeRange.endLine &&
					                  other.scopeRange.endCol == symScope->scopeRange.endCol);
					if (sameScope) {
						res.reason = "Name '" + newName + "' conflicts with another " + other.kind + " in the same scope";
						return res;
					}
					// An outer local/parameter is visible at sym's declaration or any of sym's references
					if (other.kind == "local" || other.kind == "parameter") {
						if (isRangeWithin(symScope->declRange, other.scopeRange) &&
						    isPosAtOrAfter(symScope->declRange.line, symScope->declRange.col, other.declRange.line, other.declRange.col)) {
							res.reason = "Renaming to '" + newName + "' would shadow an enclosing " + other.kind;
							return res;
						}
						if (isRangeWithin(other.declRange, symScope->scopeRange) &&
						    isPosAtOrAfter(other.declRange.line, other.declRange.col, symScope->declRange.line, symScope->declRange.col)) {
							res.reason = "Renaming to '" + newName + "' would collide with an inner " + other.kind;
							return res;
						}
					}
					// Global variable with same name used inside sym's scope -> would be captured
					if (other.kind == "global" || other.kind == "constant") {
						auto itOtherRefs = refsBySymbolId.find(other.symbolId);
						if (itOtherRefs != refsBySymbolId.end()) {
							for (size_t idx : itOtherRefs->second) {
								const auto &otherRef = occurrences[idx];
								if (otherRef.refKind == RefKind::Declaration) continue;
								if (fileMatches(otherRef.range.file, symScope->scopeRange.file) &&
								    posInOrAtEndOfRange(symScope->scopeRange, otherRef.range.line, otherRef.range.col) &&
								    isPosAtOrAfter(otherRef.range.line, otherRef.range.col, symScope->declRange.line, symScope->declRange.col)) {
									res.reason = "Renaming to '" + newName + "' would shadow global '" + newName + "' used in this scope";
									return res;
								}
							}
						}
					}
				}
			}
			// Check every reference of sym isn't captured by an inner declaration named newName
			for (const auto &ref : refs) {
				if (ref.kind == "declaration") continue;
				for (const auto &other : scopeVars) {
					if (other.symbolId == sym.symbolId || other.isMember || other.name != newName) continue;
					if (other.kind == "global" || other.kind == "constant") continue;
					if (!fileMatches(ref.range.file, other.scopeRange.file)) continue;
					if (posInOrAtEndOfRange(other.scopeRange, ref.range.line, ref.range.col) &&
					    isPosAtOrAfter(ref.range.line, ref.range.col, other.declRange.line, other.declRange.col)) {
						res.reason = "Renaming to '" + newName + "' would be captured by '" + newName + "' at line " + std::to_string(ref.range.line);
						return res;
					}
				}
			}
		} else if (kindView == "global" || kindView == "constant") {
			// Check if any local/parameter named newName captures a reference to this global
			for (const auto &ref : refs) {
				if (ref.kind == "declaration") continue;
				for (const auto &other : scopeVars) {
					if (other.symbolId == sym.symbolId || other.isMember || other.name != newName) continue;
					if (!fileMatches(ref.range.file, other.scopeRange.file)) continue;
					if (posInOrAtEndOfRange(other.scopeRange, ref.range.line, ref.range.col) &&
					    isPosAtOrAfter(ref.range.line, ref.range.col, other.declRange.line, other.declRange.col)) {
						res.reason = "Renaming global '" + sym.name + "' to '" + newName + "' would be captured by " + other.kind + " '" + newName + "' at line " + std::to_string(ref.range.line);
						return res;
					}
				}
			}
		}

		res.edits.reserve(refs.size());
		for (const auto &ref : refs) {
			res.edits.push_back(TextEdit{ref.range, newName});
		}
		res.ok = true;
		return res;
	}

	static std::string_view extractLineView(std::string_view src, uint32_t targetLine) noexcept {
		if (targetLine == 0) return {};
		uint32_t curLine = 1;
		size_t start = 0;
		for (size_t i = 0; i < src.size(); ++i) {
			if (curLine == targetLine) {
				start = i;
				break;
			}
			if (src[i] == '\n') {
				++curLine;
				if (curLine == targetLine) {
					start = i + 1;
					break;
				}
			}
		}
		if (curLine != targetLine) return {};
		size_t end = start;
		while (end < src.size() && src[end] != '\n' && src[end] != '\r') {
			++end;
		}
		return src.substr(start, end - start);
	}

	static size_t lineStartOffset(std::string_view src, uint32_t targetLine) noexcept {
		if (targetLine <= 1) return 0;
		uint32_t curLine = 1;
		for (size_t i = 0; i < src.size(); ++i) {
			if (src[i] == '\n') {
				++curLine;
				if (curLine == targetLine) return i + 1;
			}
		}
		return src.size();
	}

	// Shared helper: convert 1-based Unicode code point column to byte offset in UTF-8 line
	static size_t resolveCursorByteOffset(std::string_view lineText, uint32_t col) noexcept {
		uint32_t cp = 1;
		size_t cursorByte = 0;
		while (cursorByte < lineText.size() && cp < col) {
			unsigned char u = static_cast<unsigned char>(lineText[cursorByte]);
			if ((u & 0xC0) != 0x80) ++cp;
			++cursorByte;
			while (cursorByte < lineText.size() &&
			       (static_cast<unsigned char>(lineText[cursorByte]) & 0xC0) == 0x80) {
				++cursorByte;
			}
		}
		return cursorByte;
	}

	static bool isIdentChar(char c) noexcept {
		unsigned char u = static_cast<unsigned char>(c);
		return std::isalnum(u) || c == '_';
	}

	static bool matchesPrefixCI(std::string_view label, std::string_view prefix) noexcept {
		if (prefix.empty()) return true;
		if (label.size() < prefix.size()) return false;
		for (size_t i = 0; i < prefix.size(); ++i) {
			if (std::tolower(static_cast<unsigned char>(label[i])) !=
			    std::tolower(static_cast<unsigned char>(prefix[i]))) {
				return false;
			}
		}
		return true;
	}

	std::shared_ptr<AnalysisSnapshot> buildRecoverySnapshot(const std::string &repairedCode) const;

	const ClassMeta *findClassByName(std::string_view name, const AnalysisSnapshot *extraSnap = nullptr) const {
		for (const auto &c : symbols.classes) {
			if (c.name == name) return &c;
		}
		for (const auto &c : builtinClasses) {
			if (c.name == name) return &c;
		}
		if (extraSnap) {
			for (const auto &c : extraSnap->symbols.classes) {
				if (c.name == name) return &c;
			}
			for (const auto &c : extraSnap->builtinClasses) {
				if (c.name == name) return &c;
			}
		}
		return nullptr;
	}

	static std::string_view extractBareReceiverBeforeDot(std::string_view lineText, size_t dotStart, size_t &outRecvEnd) noexcept {
		size_t rEnd = dotStart;
		while (rEnd > 0 && std::isblank(static_cast<unsigned char>(lineText[rEnd - 1]))) {
			--rEnd;
		}
		outRecvEnd = rEnd;
		if (rEnd == 0 || !isIdentChar(lineText[rEnd - 1])) return {};
		size_t rStart = rEnd;
		while (rStart > 0 && isIdentChar(lineText[rStart - 1])) {
			--rStart;
		}
		size_t beforeIdent = rStart;
		while (beforeIdent > 0 && std::isblank(static_cast<unsigned char>(lineText[beforeIdent - 1]))) {
			--beforeIdent;
		}
		// If preceded by '.', it's a chained member access, not a bare receiver
		if (beforeIdent > 0 && lineText[beforeIdent - 1] == '.') return {};
		return lineText.substr(rStart, rEnd - rStart);
	}

	static std::string buildRepairedMemberAccessCode(std::string_view src, uint32_t line,
	                                                 size_t dotStartInLine, size_t cursorByteInLine,
	                                                 bool hasTrailingMemberIdent) {
		size_t lStart = lineStartOffset(src, line);
		size_t cutStart = lStart + dotStartInLine;
		size_t cutEnd = lStart + cursorByteInLine;
		// When repairing `a.b¦`, remove `.b` so the receiver `a` stands as a valid expression
		std::string repaired;
		repaired.reserve(src.size() + 8);
		repaired.append(src.data(), cutStart);
		if (hasTrailingMemberIdent) {
			// Skip the trailing identifier after cursor (e.g. `K.¦dem(1)` -> keep `K`)
			size_t skip = cutEnd;
			while (skip < src.size() && isIdentChar(src[skip])) ++skip;
			if (skip < src.size() && src[skip] == '(') {
				int depth = 1;
				++skip;
				while (skip < src.size() && depth > 0) {
					if (src[skip] == '(') ++depth;
					else if (src[skip] == ')') --depth;
					++skip;
				}
			}
			cutEnd = skip;
		}
		repaired.append(src.data() + cutEnd, src.size() - cutEnd);
		return ReflectionEngine::autoCloseUnclosedBrackets(repaired);
	}

	static std::string buildRepairedCallCode(std::string_view src, size_t openParenByte) {
		std::string repaired;
		repaired.reserve(openParenByte + 16);
		repaired.append(src.data(), openParenByte);
		return ReflectionEngine::autoCloseUnclosedBrackets(repaired);
	}

	std::string formatMethodSig(std::string_view mName, const FunctionMeta &f) const {
		std::string sig(mName);
		sig += '(';
		for (size_t i = 0; i < f.params.size(); ++i) {
			if (i > 0) sig += ", ";
			sig += f.params[i].name + ": " + formatTypeMeta(f.params[i].type);
		}
		sig += "): " + formatTypeMeta(f.returnType);
		return sig;
	}

	bool isConstructorFunc(const FunctionMeta &f, const ClassMeta &cls, const AnalysisSnapshot *extraSnap = nullptr) const {
		if (constructorFuncIds.count(f.id)) return true;
		if (extraSnap && extraSnap->constructorFuncIds.count(f.id)) return true;
		if (f.name == cls.name) return true;
		return false;
	}

	std::vector<CompletionItem> collectClassMemberCompletions(const ClassMeta *cls, std::string_view prefix,
	                                                          bool wantStatic, const AnalysisSnapshot *extraSnap = nullptr) const {
		std::vector<CompletionItem> items;
		if (!cls) return items;
		HashSet<std::string_view> seenProps;
		HashSet<std::string_view> seenMethods;
		HashSet<std::string_view> seenEnumEntries;

		for (const auto &p : cls->properties) {
			if (p.isStatic != wantStatic) continue;
			if (matchesPrefixCI(p.name, prefix) && seenProps.insert(p.name).second) {
				items.push_back(CompletionItem{
					p.name, "property", formatTypeMeta(p.type), "", p.name, p.isStatic, p.isVal
				});
			}
		}
		for (const auto &[mName, overloads] : cls->functions) {
			if (mName.empty() || mName[0] == '.' || overloads.empty()) continue;
			// Pick first overload matching static/instance & not a constructor
			const FunctionMeta *chosen = nullptr;
			for (const auto &f : overloads) {
				if (isConstructorFunc(f, *cls, extraSnap)) continue;
				if (f.isStatic != wantStatic) continue;
				chosen = &f;
				break;
			}
			if (!chosen) continue;
			if (matchesPrefixCI(mName, prefix) && seenMethods.insert(mName).second) {
				items.push_back(CompletionItem{
					mName, "method", formatMethodSig(mName, *chosen), chosen->description, mName, chosen->isStatic, false
				});
			}
		}
		if (wantStatic) {
			for (const auto &ev : cls->enumEntries) {
				if (matchesPrefixCI(ev, prefix) && seenEnumEntries.insert(ev).second) {
					items.push_back(CompletionItem{
						ev, "enum_member", cls->name + "." + ev, "", ev, true, false
					});
				}
			}
		}
		return items;
	}

	std::vector<CompletionItem> getCompletions(const std::string &file, uint32_t line, uint32_t col,
	                                           bool allowRecovery = true) const {
		std::vector<CompletionItem> items;
		if (disposed) return items;

		std::string_view lineText = extractLineView(source, line);
		size_t cursorByte = resolveCursorByteOffset(lineText, col);

		size_t prefixStart = cursorByte;
		while (prefixStart > 0 && isIdentChar(lineText[prefixStart - 1])) {
			--prefixStart;
		}
		std::string_view prefix = lineText.substr(prefixStart, cursorByte - prefixStart);

		size_t beforePrefix = prefixStart;
		while (beforePrefix > 0 && std::isblank(static_cast<unsigned char>(lineText[beforePrefix - 1]))) {
			--beforePrefix;
		}
		bool isMemberAccess = (beforePrefix > 0 && lineText[beforePrefix - 1] == '.');

		if (isMemberAccess) {
			size_t dotPos = beforePrefix - 1;
			size_t dotStart = dotPos;
			if (dotStart > 0 && lineText[dotStart - 1] == '?') --dotStart;

			size_t recvEnd = dotStart;
			std::string_view bareRecv = extractBareReceiverBeforeDot(lineText, dotStart, recvEnd);

			// 1. Static receiver check (C): bare identifier not shadowed by a variable matching a class/enum
			if (!bareRecv.empty() && !hasVariableInScope(file, line, col, bareRecv)) {
				const ClassMeta *staticCls = findClassByName(bareRecv);
				if (staticCls) {
					return collectClassMemberCompletions(staticCls, prefix, true);
				}
			}

			// 2. Try resolving instance receiver type on current snapshot
			uint32_t recvCol = Lexer::byteOffsetToCol(lineText.data(), static_cast<uint32_t>(recvEnd > 0 ? recvEnd - 1 : 0));
			std::optional<TypeMeta> recvType;
			std::shared_ptr<AnalysisSnapshot> recoverySnap;

			// If cursor is on a static call like `K.¦dem(1)` where K might be in a repaired copy, check current typeAt carefully
			if (recvEnd > 0 && ok) {
				recvType = receiverTypeAt(file, line, recvCol);
			}

			// 3. Recovery for incomplete code (B)
			if (!recvType.has_value() && allowRecovery && recvEnd > 0) {
				bool hasTrailingIdent = (cursorByte < lineText.size() && isIdentChar(lineText[cursorByte]));
				std::string repaired = buildRepairedMemberAccessCode(source, line, dotStart, cursorByte, hasTrailingIdent);
				recoverySnap = buildRecoverySnapshot(repaired);
				if (recoverySnap) {
					if (!bareRecv.empty() && !recoverySnap->hasVariableInScope(file, line, recvCol + 1, bareRecv)) {
						const ClassMeta *staticCls = findClassByName(bareRecv, recoverySnap.get());
						if (staticCls) {
							return collectClassMemberCompletions(staticCls, prefix, true, recoverySnap.get());
						}
					}
					recvType = recoverySnap->receiverTypeAt(file, line, recvCol);
					// Fallback for statements like `return s.` inside an Int function where `s` has a scope type
					if (!recvType.has_value() && !bareRecv.empty()) {
						auto rVars = recoverySnap->getVisibleScopeVars(file, line, recvCol + 1);
						for (const auto *sv : rVars) {
							if (sv->name == bareRecv && !sv->typeStr.empty() && !(sv->isMember && sv->kind == "method")) {
								std::string baseType = sv->typeStr;
								auto lt = baseType.find('<');
								if (lt != std::string::npos) baseType = baseType.substr(0, lt);
								if (!baseType.empty() && baseType.back() == '?') baseType.pop_back();
								TypeMeta tm;
								tm.name = std::move(baseType);
								recvType = std::move(tm);
								break;
							}
						}
					}
				}
			}

			if (!recvType.has_value() && recvEnd > 0) {
				recvType = receiverTypeAt(file, line, recvCol);
			}

			if (!recvType.has_value()) return items;

			std::string_view targetName = recvType->name;
			const ClassMeta *targetCls = findClassByName(targetName, recoverySnap.get());
			if (!targetCls) return items;
			return collectClassMemberCompletions(targetCls, prefix, false, recoverySnap.get());
		}

		// Scope completion (D)
		HashSet<std::string_view> seenVars;
		HashSet<std::string_view> seenFuncs;
		HashSet<std::string_view> seenClasses;

		auto visibleVars = getVisibleScopeVars(file, line, col);
		for (const auto *sv : visibleVars) {
			if (!matchesPrefixCI(sv->name, prefix)) continue;
			if (sv->isMember && sv->kind == "method") {
				if (seenFuncs.insert(sv->name).second) {
					items.push_back(CompletionItem{
						sv->name, "method", sv->typeStr, sv->documentation, sv->name, sv->isStatic, false
					});
				}
			} else if (seenVars.insert(sv->name).second) {
				std::string itemKind = sv->isMember ? "property" : "variable";
				items.push_back(CompletionItem{
					sv->name, itemKind, sv->typeStr, sv->documentation, sv->name, sv->isStatic, sv->isVal
				});
			}
		}

		auto pushFuncs = [&](const std::vector<FunctionMeta> &list) {
			for (const auto &f : list) {
				if (matchesPrefixCI(f.name, prefix) && seenFuncs.insert(f.name).second) {
					items.push_back(CompletionItem{
						f.name, "function", formatTypeMeta(f.returnType), f.description, f.name, false, false
					});
				}
			}
		};
		auto pushClasses = [&](const std::vector<ClassMeta> &list) {
			for (const auto &c : list) {
				if (matchesPrefixCI(c.name, prefix) && seenClasses.insert(c.name).second) {
					items.push_back(CompletionItem{
						c.name, c.kind.empty() ? "class" : c.kind, "", c.description, c.name, false, false
					});
				}
			}
		};
		pushFuncs(symbols.functions);
		pushClasses(symbols.classes);
		pushFuncs(builtinFunctions);
		pushClasses(builtinClasses);
		for (const auto &entry : INTRINSIC_FUNCTION_TABLE) {
			if (!matchesPrefixCI(entry.name, prefix) || seenClasses.count(entry.name)) continue;
			if (!seenFuncs.insert(entry.name).second) continue;
			std::string name(entry.name);
			items.push_back(CompletionItem{
				name, "function", std::string(entry.returnClass), "", name, false, false
			});
		}
		for (const auto &name : typealiasNames) {
			if (!matchesPrefixCI(name, prefix) || seenFuncs.count(name)) continue;
			if (!seenClasses.insert(name).second) continue;
			items.push_back(CompletionItem{name, "typealias", "", "", name, false, false});
		}
		return items;
	}

	static size_t trySkipGenericAngleBrackets(std::string_view src, size_t ltPos, size_t limit) noexcept {
		// Only treat '<' as generic arg list if preceded by an identifier or '>'
		size_t prev = ltPos;
		while (prev > 0 && std::isblank(static_cast<unsigned char>(src[prev - 1]))) --prev;
		if (prev == 0 || (!isIdentChar(src[prev - 1]) && src[prev - 1] != '>')) return 0;

		int depth = 1;
		size_t p = ltPos + 1;
		while (p < limit && depth > 0) {
			char c = src[p];
			if (c == '<') {
				++depth;
			} else if (c == '>') {
				--depth;
			} else if (!(isIdentChar(c) || c == ',' || c == '?' || c == ' ' || c == '\t')) {
				return 0;
			}
			++p;
		}
		return (depth == 0) ? p : 0;
	}

	SignatureHelpResult getSignatureHelp(const std::string &file, uint32_t line, uint32_t col,
	                                     bool allowRecovery = true) const {
		SignatureHelpResult res;
		if (disposed || source.empty()) return res;

		size_t lineStart = lineStartOffset(source, line);
		std::string_view lineText = extractLineView(source, line);
		size_t cursorByte = lineStart + resolveCursorByteOffset(lineText, col);
		if (cursorByte > source.size()) cursorByte = source.size();

		struct Frame {
			char opener; // '(', '[', '{'
			size_t pos;
			int commaCount;
		};
		std::vector<Frame> stack;
		bool inString = false;
		bool inTripleString = false;
		bool inLineComment = false;
		bool inBlockComment = false;
		char quoteChar = 0;

		for (size_t i = 0; i < cursorByte; ++i) {
			char ch = source[i];
			char next = (i + 1 < cursorByte) ? source[i + 1] : '\0';
			if (inLineComment) {
				if (ch == '\n') inLineComment = false;
				continue;
			}
			if (inBlockComment) {
				if (ch == '*' && next == '/') {
					inBlockComment = false;
					++i;
				}
				continue;
			}
			if (inTripleString) {
				if (ch == '"' && next == '"' && i + 2 < cursorByte && source[i + 2] == '"') {
					inTripleString = false;
					i += 2;
				}
				continue;
			}
			if (inString) {
				if (ch == '\\' && i + 1 < cursorByte) {
					++i;
				} else if (ch == quoteChar) {
					inString = false;
				}
				continue;
			}
			if (ch == '/' && next == '/') {
				inLineComment = true;
				++i;
				continue;
			}
			if (ch == '/' && next == '*') {
				inBlockComment = true;
				++i;
				continue;
			}
			if (ch == '"' && next == '"' && i + 2 < cursorByte && source[i + 2] == '"') {
				inTripleString = true;
				i += 2;
				continue;
			}
			if (ch == '"' || ch == '\'') {
				inString = true;
				quoteChar = ch;
				continue;
			}
			if (ch == '<') {
				size_t after = trySkipGenericAngleBrackets(source, i, cursorByte);
				if (after > i) {
					i = after - 1;
					continue;
				}
			}
			if (ch == '(' || ch == '[' || ch == '{') {
				stack.push_back({ch, i, 0});
			} else if (ch == ')' || ch == ']' || ch == '}') {
				char want = (ch == ')') ? '(' : ((ch == ']') ? '[' : '{');
				if (!stack.empty() && stack.back().opener == want) {
					stack.pop_back();
				}
			} else if (ch == ',') {
				if (!stack.empty() && stack.back().opener == '(') {
					++stack.back().commaCount;
				}
			}
		}

		// Find innermost enclosing '(' frame
		int callIdx = -1;
		for (int idx = static_cast<int>(stack.size()) - 1; idx >= 0; --idx) {
			if (stack[idx].opener == '(') {
				callIdx = idx;
				break;
			}
		}
		if (callIdx < 0) return res;

		size_t openParenPos = stack[callIdx].pos;
		int commaCount = stack[callIdx].commaCount;

		// Find callee name before '('
		size_t nameEnd = openParenPos;
		while (nameEnd > 0 && (std::isblank(static_cast<unsigned char>(source[nameEnd - 1])) ||
		                       source[nameEnd - 1] == '\n' || source[nameEnd - 1] == '\r')) {
			--nameEnd;
		}
		size_t nameStart = nameEnd;
		while (nameStart > 0 && isIdentChar(source[nameStart - 1])) {
			--nameStart;
		}
		if (nameStart == nameEnd) return res;
		std::string_view funcName = std::string_view(source).substr(nameStart, nameEnd - nameStart);

		// Check if callee is preceded by '.' or '?.'
		size_t beforeName = nameStart;
		while (beforeName > 0 && std::isblank(static_cast<unsigned char>(source[beforeName - 1]))) {
			--beforeName;
		}
		bool isMemberCall = (beforeName > 0 && source[beforeName - 1] == '.');

		HashSet<uint32_t> seenFuncIds;
		auto appendSignature = [&](const FunctionMeta &f) {
			if (!seenFuncIds.insert(f.id).second) return;
			SignatureInfo si;
			si.documentation = f.description;
			si.returnType = formatTypeMeta(f.returnType);
			std::string label = f.name + "(";
			si.parameters.reserve(f.params.size());
			for (size_t i = 0; i < f.params.size(); ++i) {
				if (i > 0) label += ", ";
				std::string pType = formatTypeMeta(f.params[i].type);
				std::string pLabel = f.params[i].name + ": " + pType;
				label += pLabel;
				si.parameters.push_back(SignatureParameterInfo{std::move(pLabel), std::move(pType), f.params[i].hasDefault});
			}
			label += "): " + si.returnType;
			si.label = std::move(label);
			res.signatures.push_back(std::move(si));
		};

		if (isMemberCall) {
			size_t dotStart = beforeName - 1;
			if (dotStart > 0 && source[dotStart - 1] == '?') --dotStart;

			// Locate the line and column of the receiver end
			uint32_t recvLine = 1;
			size_t recvLineStart = 0;
			for (size_t i = 0; i < dotStart; ++i) {
				if (source[i] == '\n') {
					++recvLine;
					recvLineStart = i + 1;
				}
			}
			std::string_view recvLineView = extractLineView(source, recvLine);
			size_t recvDotInLine = dotStart - recvLineStart;
			size_t recvEndInLine = recvDotInLine;
			std::string_view bareRecv = extractBareReceiverBeforeDot(recvLineView, recvDotInLine, recvEndInLine);

			uint32_t recvCol = Lexer::byteOffsetToCol(recvLineView.data(), static_cast<uint32_t>(recvEndInLine > 0 ? recvEndInLine - 1 : 0));

			// Static class receiver check
			if (!bareRecv.empty() && !hasVariableInScope(file, recvLine, recvCol + 1, bareRecv)) {
				const ClassMeta *staticCls = findClassByName(bareRecv);
				if (staticCls) {
					auto it = staticCls->functions.find(std::string(funcName));
					if (it != staticCls->functions.end()) {
						for (const auto &f : it->second) {
							if (f.isStatic && !isConstructorFunc(f, *staticCls)) {
								appendSignature(f);
							}
						}
					}
					if (!res.signatures.empty()) {
						res.activeParameter = static_cast<uint32_t>(commaCount);
						return res;
					}
				}
			}

			// Instance receiver type lookup (with recovery if unfinished)
			std::optional<TypeMeta> recvType;
			std::shared_ptr<AnalysisSnapshot> recoverySnap;
			if (recvEndInLine > 0 && ok) {
				recvType = typeAt(file, recvLine, recvCol);
			}
			if (!recvType.has_value() && allowRecovery && recvEndInLine > 0) {
				std::string repaired = buildRepairedCallCode(source, dotStart);
				recoverySnap = buildRecoverySnapshot(repaired);
				if (recoverySnap) {
					recvType = recoverySnap->typeAt(file, recvLine, recvCol);
				}
			}
			if (!recvType.has_value() && recvEndInLine > 0) {
				recvType = typeAt(file, recvLine, recvCol);
			}
			if (recvType.has_value()) {
				const ClassMeta *cls = findClassByName(recvType->name, recoverySnap.get());
				if (cls) {
					auto it = cls->functions.find(std::string(funcName));
					if (it != cls->functions.end()) {
						for (const auto &f : it->second) {
							if (!f.isStatic && !isConstructorFunc(f, *cls, recoverySnap.get())) {
								appendSignature(f);
							}
						}
					}
				}
			}
			res.activeParameter = static_cast<uint32_t>(commaCount);
			return res;
		}

		// Top-level function call (deduplicated across symbols.functions and builtinFunctions)
		for (const auto &f : symbols.functions) {
			if (f.name == funcName) appendSignature(f);
		}
		for (const auto &f : builtinFunctions) {
			if (f.name == funcName) appendSignature(f);
		}
		// Constructor call (e.g. P(1, 2))
		if (res.signatures.empty()) {
			const ClassMeta *cls = findClassByName(funcName);
			if (cls) {
				auto it = cls->functions.find(cls->name);
				if (it != cls->functions.end()) {
					for (const auto &f : it->second) {
						appendSignature(f);
					}
				}
			}
		}
		res.activeParameter = static_cast<uint32_t>(commaCount);
		return res;
	}
};

class LanguageIntelligenceEngine {
  public:
	static SourceRange makeRange(const std::string &file, uint32_t line, uint32_t col,
	                             uint32_t endLine, uint32_t endColInclusive) {
		SourceRange r;
		r.file = file;
		r.line = line > 0 ? line : 1;
		r.col = col > 0 ? col : 1;
		r.endLine = endLine > 0 ? endLine : r.line;
		r.endCol = (endColInclusive >= r.col) ? (endColInclusive + 1) : (r.col + 1);
		return r;
	}

	static SourceRange makeRangeExclusive(const std::string &file, uint32_t line, uint32_t col,
	                                      uint32_t endLine, uint32_t endColExclusive) {
		SourceRange r;
		r.file = file;
		r.line = line > 0 ? line : 1;
		r.col = col > 0 ? col : 1;
		r.endLine = endLine > 0 ? endLine : r.line;
		r.endCol = endColExclusive > r.col ? endColExclusive : (r.col + 1);
		return r;
	}

	static SourceRange makeSelectionFromToken(const ACompiler &compiler, uint32_t tokenIndex,
	                                          const std::string &fallbackFile, uint32_t fallbackLine,
	                                          uint32_t fallbackCol, std::string_view name) {
		if (tokenIndex < compiler.parserContext.tokens.size()) {
			uint32_t resolvedIdx = tokenIndex;
			// Advance past leading keywords like `fun` or `@override` to match the symbol name token
			for (uint32_t offset = 0; offset < 8 && tokenIndex + offset < compiler.parserContext.tokens.size(); ++offset) {
				const auto &cand = compiler.parserContext.tokens[tokenIndex + offset];
				if (cand.type == Lexer::TokenType::IDENTIFIER &&
				    cand.indexData < compiler.parserContext.lexerString.size() &&
				    compiler.parserContext.lexerString[cand.indexData] == name &&
				    (fallbackLine == 0 || cand.line == fallbackLine) &&
				    (fallbackCol == 0 || cand.col >= fallbackCol)) {
					resolvedIdx = tokenIndex + offset;
					break;
				}
			}
			const auto &tok = compiler.parserContext.tokens[resolvedIdx];
			bool tokMatchesName = (tok.type == Lexer::TokenType::IDENTIFIER &&
			                       tok.indexData < compiler.parserContext.lexerString.size() &&
			                       compiler.parserContext.lexerString[tok.indexData] == name);
			if (tok.line > 0 && tok.col > 0 && (tokMatchesName || fallbackCol == 0)) {
				SourceRange r;
				r.file = fallbackFile;
				r.line = tok.line;
				r.col = tok.col;
				r.endLine = tok.endLine > 0 ? tok.endLine : tok.line;
				r.endCol = tok.endCol > tok.col ? tok.endCol : (tok.col + static_cast<uint32_t>(name.empty() ? 1 : name.size()));
				return r;
			}
		}
		SourceRange r;
		r.file = fallbackFile;
		r.line = fallbackLine > 0 ? fallbackLine : 1;
		r.col = fallbackCol > 0 ? fallbackCol : 1;
		r.endLine = r.line;
		r.endCol = r.col + static_cast<uint32_t>(name.empty() ? 1 : name.size());
		return r;
	}

	static std::string buildFunctionSignature(const FunctionMeta &f) {
		std::string sig = "fun " + f.name + "(";
		for (size_t i = 0; i < f.params.size(); ++i) {
			if (i > 0) sig += ", ";
			sig += f.params[i].name + ": " + formatTypeMeta(f.params[i].type);
		}
		sig += "): " + formatTypeMeta(f.returnType);
		return sig;
	}

	static SourceRange blockToRange(const std::string &file, const BlockNode &block, const SourceRange &fallback) {
		if (block.line > 0 && block.endLine > 0) {
			SourceRange r;
			r.file = file;
			r.line = block.line;
			r.col = block.col > 0 ? block.col : 1;
			r.endLine = block.endLine;
			r.endCol = block.endCol > 0 ? block.endCol : 100000;
			return r;
		}
		return fallback;
	}

	static void collectScopeVarsInBlockImpl(const ACompiler &compiler,
	                                        const std::string &file,
	                                        const BlockNode &block,
	                                        const SourceRange &blockRange,
	                                        uint32_t depth,
	                                        const HashMap<const void *, std::string> &declIdMap,
	                                        HashSet<const void *> &seenDecls,
	                                        std::vector<ScopeVarEntry> &out) {
		auto pushDecl = [&](DeclarationNode *decl, const char *defaultKind, const SourceRange &scopeR, uint32_t d, bool fromSet = false) {
			// File-scope variables (depth 0) are collected as globals. Variables of a
			// top-level block also carry isGlobal but are visible only inside that block.
			if (!decl || (d == 0 && decl->isGlobal)) return;
			// Reassignments (SetNode) reuse the outer DeclarationNode*; never re-emit
			// an already indexed parameter/property/global or a previously seen local.
			if (fromSet && declIdMap.find(decl) != declIdMap.end()) return;
			if (!seenDecls.insert(decl).second) return;
			std::string name = ReflectionEngine::getDeclName(compiler, decl);
			if (name.empty() || name == "this" || name[0] == '.') return;
			auto itId = declIdMap.find(decl);
			std::string symId = (itId != declIdMap.end()) ? itId->second : ("local:" + file + ":" + name + ":" + std::to_string(decl->line) + ":" + std::to_string(decl->col));
			std::string typeStr;
			if (ReflectionEngine::hasResolvedType(compiler, decl)) {
				auto tm = decl->classDeclaration
				              ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, decl->classDeclaration)
				              : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, decl->classId, decl->nullable);
				typeStr = formatTypeMeta(tm);
			}
			SourceRange dRange = makeRange(file, decl->line, decl->col, decl->line,
			                               decl->col + static_cast<uint32_t>(name.size() - 1));
			out.push_back(ScopeVarEntry{
				std::move(symId), std::move(name), defaultKind, std::move(typeStr), "", "",
				dRange, scopeR, false, decl->isVal, false, false, d
			});
		};

		for (auto *stmt : block.nodes) {
			if (!stmt) continue;
			switch (stmt->kind) {
				case NodeType::DECLARATION: {
					pushDecl(static_cast<DeclarationNode *>(stmt), "local", blockRange, depth);
					break;
				}
				case NodeType::SET: {
					auto *sn = static_cast<SetNode *>(stmt);
					if (sn->detach && sn->detach->kind == NodeType::VAR) {
						auto *vn = static_cast<VarNode *>(sn->detach);
						if (vn->declaration) {
							pushDecl(vn->declaration, "local", blockRange, depth, true);
						}
					}
					break;
				}
				case NodeType::DESTRUCTURE: {
					auto *dn = static_cast<DestructureNode *>(stmt);
					for (auto *t : dn->targets) {
						if (t) pushDecl(t, "local", blockRange, depth);
					}
					break;
				}
				case NodeType::FOR: {
					auto *fn = static_cast<ForNode *>(stmt);
					SourceRange fRange = blockToRange(file, fn->body,
					                                  makeRange(file, fn->line, fn->col > 0 ? fn->col : 1,
					                                            fn->endLine > 0 ? fn->endLine : fn->line,
					                                            fn->endCol > 0 ? fn->endCol : 100000));
					if (fn->detach && fn->detach->declaration) {
						pushDecl(fn->detach->declaration, "local", fRange, depth + 1);
					}
					if (fn->detachValue && fn->detachValue->declaration) {
						pushDecl(fn->detachValue->declaration, "local", fRange, depth + 1);
					}
					for (auto *dt : fn->destructureTargets) {
						if (dt) pushDecl(dt, "local", fRange, depth + 1);
					}
					collectScopeVarsInBlockImpl(compiler, file, fn->body, fRange, depth + 1, declIdMap, seenDecls, out);
					break;
				}
				case NodeType::IF:
				case NodeType::WHEN: {
					// `when` keeps its branches as a chain of IfNode
					auto *ifn = stmt->kind == NodeType::WHEN ? static_cast<WhenNode *>(stmt)->ifNode
					                                         : static_cast<IfNode *>(stmt);
					if (!ifn)
						break;
					SourceRange tRange = blockToRange(file, ifn->ifTrue, blockRange);
					collectScopeVarsInBlockImpl(compiler, file, ifn->ifTrue, tRange, depth + 1, declIdMap, seenDecls, out);
					if (ifn->ifFalse) {
						SourceRange fRange = blockToRange(file, *ifn->ifFalse, blockRange);
						collectScopeVarsInBlockImpl(compiler, file, *ifn->ifFalse, fRange, depth + 1, declIdMap, seenDecls, out);
					}
					break;
				}
				case NodeType::WHILE: {
					auto *wh = static_cast<WhileNode *>(stmt);
					SourceRange wRange = blockToRange(file, wh->body, blockRange);
					collectScopeVarsInBlockImpl(compiler, file, wh->body, wRange, depth + 1, declIdMap, seenDecls, out);
					break;
				}
				case NodeType::BLOCK: {
					auto *bn = static_cast<BlockNode *>(stmt);
					SourceRange bRange = blockToRange(file, *bn, blockRange);
					collectScopeVarsInBlockImpl(compiler, file, *bn, bRange, depth + 1, declIdMap, seenDecls, out);
					break;
				}
				case NodeType::TRY_CATCH: {
					auto *tcn = static_cast<TryCatchNode *>(stmt);
					SourceRange tFallback = blockRange;
					if (tcn->line > 0 && tcn->endLine > 0) {
						tFallback = makeRange(file, tcn->line, tcn->col > 0 ? tcn->col : 1,
						                      tcn->endLine, tcn->endCol > 0 ? tcn->endCol : 100000);
					}
					SourceRange trRange = blockToRange(file, tcn->body, tFallback);
					collectScopeVarsInBlockImpl(compiler, file, tcn->body, trRange, depth + 1, declIdMap, seenDecls, out);
					for (const auto &clause : tcn->catchClauses) {
						SourceRange cRange = blockToRange(file, clause.body, tFallback);
						if (clause.exceptionDeclaration) {
							pushDecl(clause.exceptionDeclaration, "local", cRange, depth + 1);
						}
						collectScopeVarsInBlockImpl(compiler, file, clause.body, cRange, depth + 1, declIdMap, seenDecls, out);
					}
					if (!tcn->catchBody.nodes.empty()) {
						SourceRange cRange = blockToRange(file, tcn->catchBody, tFallback);
						collectScopeVarsInBlockImpl(compiler, file, tcn->catchBody, cRange, depth + 1, declIdMap, seenDecls, out);
					}
					if (!tcn->finallyBody.nodes.empty()) {
						SourceRange fRange = blockToRange(file, tcn->finallyBody, tFallback);
						collectScopeVarsInBlockImpl(compiler, file, tcn->finallyBody, fRange, depth + 1, declIdMap, seenDecls, out);
					}
					break;
				}
				default:
					break;
			}
		}
	}

	static void collectScopeVarsInBlock(const ACompiler &compiler,
	                                    const std::string &file,
	                                    const BlockNode &block,
	                                    const SourceRange &blockRange,
	                                    uint32_t depth,
	                                    const HashMap<const void *, std::string> &declIdMap,
	                                    std::vector<ScopeVarEntry> &out) {
		HashSet<const void *> seenDecls;
		collectScopeVarsInBlockImpl(compiler, file, block, blockRange, depth, declIdMap, seenDecls, out);
	}

	static std::shared_ptr<AnalysisSnapshot> analyze(ACompiler &compiler,
	                                                 const std::string &filePath,
	                                                 const std::string &code) {
		return analyzeInternal(compiler, filePath, code, nullptr, false);
	}

	static std::shared_ptr<AnalysisSnapshot> analyzeForLint(ACompiler &compiler,
	                                                        const std::string &filePath,
	                                                        const std::string &code) {
		return analyzeInternal(compiler, filePath, code, nullptr, true);
	}

	// Code still being typed has open brackets, which stops parsing before any symbol is known.
	// Report that error, but take the symbols from a copy with the brackets closed at the end
	// (positions in the original text do not move).
	static std::shared_ptr<AnalysisSnapshot> analyzeInternal(ACompiler &compiler,
	                                                         const std::string &filePath,
	                                                         const std::string &code,
	                                                         const HashSet<std::string> *userProjectFiles,
	                                                         bool lightweightForLint = false) {
		auto snap = analyzeSource(compiler, filePath, code, userProjectFiles, lightweightForLint);
		if (snap->ok) return snap;
		std::string closed = ReflectionEngine::autoCloseUnclosedBrackets(code);
		if (closed == code) return snap;
		auto symbolsSnap = analyzeSource(compiler, filePath, closed, userProjectFiles, lightweightForLint);
		symbolsSnap->source = code;
		symbolsSnap->ok = false;
		symbolsSnap->diagnostics = std::move(snap->diagnostics);
		return symbolsSnap;
	}

	static std::shared_ptr<AnalysisSnapshot> analyzeSource(ACompiler &compiler,
	                                                       const std::string &filePath,
	                                                       const std::string &code,
	                                                       const HashSet<std::string> *userProjectFiles,
	                                                       bool lightweightForLint = false) {
		auto snap = std::make_shared<AnalysisSnapshot>();
		std::string virtualPath = filePath.empty() ? "input.al" : filePath;
		snap->filePath = virtualPath;
		snap->source = code;

		// Save compiler config and registered library headers for isolated recovery
		if (!lightweightForLint) {
			snap->recoveryConfig.strictMode = compiler.getStrictMode();
			snap->recoveryConfig.showWarnings = compiler.getShowWarnings();
			snap->recoveryConfig.allowImplicitVarDeclaration = compiler.getAllowImplicitVarDeclaration();
			for (size_t i = compiler.standardLibraryCount; i < compiler.builtInLibraries.size(); ++i) {
				const auto &lib = compiler.builtInLibraries[i];
				if (!lib || lib->rawData.empty()) continue;
				RecoveredLibInfo info;
				info.path = lib->path;
				info.rawData = lib->rawData;
				info.flags = lib->flags;
				snap->recoveredLibs.push_back(std::move(info));
			}
			for (const auto &[path, lib] : compiler.autoImportMap) {
				auto it = compiler.builtInLibrariesMap.find(path);
				if (it != compiler.builtInLibrariesMap.end() && it->second < compiler.standardLibraryCount) {
					snap->standardAutoImports.push_back(path);
				}
			}
		}

		StreamSilencer silencer;
		SuppressErrorOutput suppressed(compiler.parserContext);
		ReflectionEngine::analyzeCode(compiler, virtualPath, code);

		snap->ok = !compiler.hasError() && !compiler.hasException();

		// 1. Diagnostics
		snap->diagnostics = ReflectionEngine::sortedDiagnostics(compiler);

		// Cache immutable built-in reflection metadata on the compiler baseline so
		// repeated analyze() calls do not rebuild 67 ClassMeta + 3,020 FunctionMeta.
		bool canUseBaselineBuiltinCache = (!lightweightForLint && compiler.isBaselineValid() &&
		                                   compiler.baseline != nullptr);
		if (canUseBaselineBuiltinCache) {
			if (compiler.parserContext.importMap.size() > compiler.baseline->includedAutoImports.size() + 1) {
				canUseBaselineBuiltinCache = false;
			}
		}

		HashMap<const void *, std::string> declIdMap;
		HashMap<uint32_t, std::string> funcIdMap;
		HashMap<uint32_t, std::string> classIdMap;

		if (!lightweightForLint) {
			if (canUseBaselineBuiltinCache && compiler.baseline->analysisBuiltinCache) {
				auto cached = std::static_pointer_cast<const AnalysisSnapshot::BuiltinCache>(
				    compiler.baseline->analysisBuiltinCache);
				snap->builtinCache = cached;
				snap->builtinClasses = cached->builtinClasses;
				snap->builtinFunctions = cached->builtinFunctions;
				snap->symbolTable = cached->symbolTable;
				classIdMap = cached->classIdMap;
				funcIdMap = cached->funcIdMap;
			} else {
				snap->builtinClasses = ReflectionEngine::getClasses<NativeReflectionAdapter>(compiler);
				snap->builtinFunctions = ReflectionEngine::getFunctions<NativeReflectionAdapter>(compiler);
			}
			// Always collect typealiasNames (small map ~73 items) so user-defined typealiases are never missed.
			for (const auto &[aliasId, alias] : compiler.parserContext.typealiasMap) {
				if (alias && aliasId < compiler.parserContext.lexerString.size()) {
					snap->typealiasNames.emplace_back(compiler.parserContext.lexerString[aliasId]);
				}
			}
			std::sort(snap->typealiasNames.begin(), snap->typealiasNames.end());
		}

		auto fileOfMode = [&](const LibraryData *mode) -> std::string {
			return (mode && !mode->path.empty()) ? mode->path : virtualPath;
		};
		auto isBuiltinLibrary = [&](const std::string &path) -> bool {
			if (path.empty()) return false;
			if (path == "stdlib") return true;
			if (userProjectFiles && userProjectFiles->find(path) != userProjectFiles->end()) return false;
			return compiler.builtInLibrariesMap.find(path) != compiler.builtInLibrariesMap.end();
		};

		// 2. Register built-in symbols (classes, their methods/static methods, and top-level functions) for Go to Definition (F)
		if (!lightweightForLint && !snap->builtinCache) {
			for (const auto &cls : snap->builtinClasses) {
				std::string clsMod = cls.library.empty() ? "stdlib" : cls.library;
				std::string symId = "class:builtin:" + cls.name;
				classIdMap[cls.classId] = symId;
				snap->symbolTable[symId] = SymbolLocation{
					symId, cls.name, cls.enumEntries.empty() ? "class" : "enum",
					clsMod, "", "", cls.description, true,
					std::nullopt, std::nullopt
				};
				for (const auto &[mName, overloads] : cls.functions) {
					for (const auto &fn : overloads) {
						if (funcIdMap.find(fn.id) != funcIdMap.end()) continue;
						std::string mSymId = "method:builtin:" + cls.name + ":" + fn.name + ":" + std::to_string(fn.id);
						funcIdMap[fn.id] = mSymId;
						snap->symbolTable[mSymId] = SymbolLocation{
							mSymId, fn.name, "method",
							clsMod, formatTypeMeta(fn.returnType),
							buildFunctionSignature(fn), fn.description, true,
							std::nullopt, std::nullopt
						};
					}
				}
			}
			for (const auto &fn : snap->builtinFunctions) {
				std::string symId = "func:builtin:" + fn.name + ":" + std::to_string(fn.id);
				if (funcIdMap.find(fn.id) == funcIdMap.end()) {
					funcIdMap[fn.id] = symId;
				}
				snap->symbolTable[symId] = SymbolLocation{
					symId, fn.name, "function",
					fn.library.empty() ? "stdlib" : fn.library, formatTypeMeta(fn.returnType),
					buildFunctionSignature(fn), fn.description, true,
					std::nullopt, std::nullopt
				};
			}
			if (canUseBaselineBuiltinCache && compiler.baseline) {
				auto toCache = std::make_shared<AnalysisSnapshot::BuiltinCache>();
				toCache->builtinClasses = snap->builtinClasses;
				toCache->builtinFunctions = snap->builtinFunctions;
				toCache->typealiasNames = snap->typealiasNames;
				toCache->symbolTable = snap->symbolTable;
				toCache->classIdMap = classIdMap;
				toCache->funcIdMap = funcIdMap;
				compiler.baseline->analysisBuiltinCache = toCache;
				snap->builtinCache = toCache;
			}
		}

		// File range for globals
		uint32_t maxLine = 1;
		for (char c : code) {
			if (c == '\n') ++maxLine;
		}
		SourceRange fileRange{virtualPath, 1, 1, maxLine + 1, 100000};

		// 3. Collect user/imported Classes, properties, and methods
		const size_t startNewClasses = compiler.getBaselineNewClassesCount();
		const size_t startNewFunctions = compiler.getBaselineNewFunctionsCount();
		const size_t startAllClassDecls = compiler.getBaselineAllClassDeclsCount();
		HashSet<ClassId> seenClasses;
		for (size_t i = startNewClasses; i < compiler.parserContext.newClasses.getSize(); ++i) {
			auto *cNode = compiler.parserContext.newClasses[i];
			if (!cNode) continue;
			ClassId cid = cNode->classId;
			if (cid >= compiler.parserContext.classInfo.size() || !compiler.parserContext.classInfo[cid]) continue;
			ClassInfo *cInfo = compiler.parserContext.classInfo[cid];
			std::string cFile = fileOfMode(cInfo->mode);
			if (isBuiltinLibrary(cFile) || !seenClasses.insert(cid).second) continue;

			ClassMeta cm = ReflectionEngine::buildClassMeta<NativeReflectionAdapter>(compiler, cid);
			if (cm.name.empty() || cm.name.find('<') != std::string::npos) continue;

			bool isEnum = (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid] &&
			               (compiler.vm.data.classes[cid]->classFlags & ClassFlags::CLASS_IS_ENUM));
			cm.kind = isEnum ? "enum" : "class";
			cm.module = cFile;
			cm.symbolId = "class:" + cFile + ":" + cm.name + ":" + std::to_string(cNode->line) + ":" + std::to_string(cNode->col);
			uint32_t classEndLine = cNode->endLine > 0 ? cNode->endLine : (cNode->body.endLine > 0 ? cNode->body.endLine : cNode->line);
			if (cNode->body.endLine > classEndLine) classEndLine = cNode->body.endLine;
			for (auto *mDecl : cInfo->member) {
				if (mDecl && mDecl->line > classEndLine) classEndLine = mDecl->line;
				if (mDecl && mDecl->endLine > classEndLine) classEndLine = mDecl->endLine;
			}
			for (const auto &[mName, overloads] : cm.functions) {
				for (const auto &fm : overloads) {
					if (fm.id < compiler.parserContext.functionInfo.size() && compiler.parserContext.functionInfo[fm.id]) {
						auto *fi = compiler.parserContext.functionInfo[fm.id];
						if (fi->body.endLine > classEndLine) classEndLine = fi->body.endLine;
					}
				}
			}
			if (cInfo->primaryConstructor) {
				snap->constructorFuncIds.insert(cInfo->primaryConstructor->funcId);
				funcIdMap[cInfo->primaryConstructor->funcId] = cm.symbolId;
				if (cInfo->primaryConstructor->endLine > classEndLine) classEndLine = cInfo->primaryConstructor->endLine;
			}
			for (auto *secCtor : cInfo->secondaryConstructor) {
				if (!secCtor) continue;
				snap->constructorFuncIds.insert(secCtor->funcId);
				funcIdMap[secCtor->funcId] = cm.symbolId;
				if (secCtor->endLine > classEndLine) classEndLine = secCtor->endLine;
			}
			cm.range = makeRange(cFile, cNode->line, cNode->col, classEndLine,
			                     cNode->endCol > 0 ? cNode->endCol : 100000);
			// Use exact class/enum name token position (A1)
			if (cNode->nameLine > 0 && cNode->nameCol > 0) {
				cm.selectionRange = makeRangeExclusive(cFile, cNode->nameLine, cNode->nameCol,
				                                       cNode->nameEndLine > 0 ? cNode->nameEndLine : cNode->nameLine,
				                                       cNode->nameEndCol);
			} else {
				cm.selectionRange = makeRange(cFile, cNode->line, cNode->col, cNode->line,
				                              cNode->col + static_cast<uint32_t>(cm.name.empty() ? 0 : cm.name.size() - 1));
			}
			classIdMap[cid] = cm.symbolId;

			snap->symbolTable[cm.symbolId] = SymbolLocation{
				cm.symbolId, cm.name, cm.kind, cFile, "", "", cm.description, false, cm.range, cm.selectionRange
			};
			if (cm.selectionRange.has_value()) {
				snap->occurrences.push_back({cm.symbolId, *cm.selectionRange, RefKind::Declaration});
			}

			SourceRange classScopeRange{cFile, cNode->line, 1, classEndLine, 100000};
			cm.properties.clear();
			HashSet<std::string_view> seenProps;
			for (auto *mDecl : cInfo->member) {
				if (!mDecl) continue;
				std::string pName = ReflectionEngine::getDeclName(compiler, mDecl);
				auto dotPos = pName.find_last_of('.');
				if (dotPos != std::string::npos) pName = pName.substr(dotPos + 1);
				if (pName.empty() || !seenProps.insert(mDecl->name.empty() ? pName : mDecl->name).second) continue;

				std::string pId = "prop:" + cm.symbolId + ":" + pName + ":" + std::to_string(mDecl->line) + ":" + std::to_string(mDecl->col);
				declIdMap[mDecl] = pId;
				VarMeta vm;
				vm.id = pId;
				vm.name = pName;
				vm.kind = "property";
				vm.module = fileOfMode(mDecl->mode);
				vm.parentId = cm.symbolId;
				vm.type = mDecl->classDeclaration
				              ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, mDecl->classDeclaration)
				              : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, mDecl->classId, mDecl->nullable);
				vm.isStatic = false;
				vm.isVal = mDecl->isVal;
				vm.isLateinit = mDecl->isLateInit;
				vm.hasDefault = mDecl->hasInitialValue;
				vm.range = makeRange(vm.module, mDecl->line, mDecl->col, mDecl->endLine, mDecl->endCol);
				vm.selectionRange = makeRange(vm.module, mDecl->line, mDecl->col, mDecl->line,
				                              mDecl->col + static_cast<uint32_t>(pName.empty() ? 0 : pName.size() - 1));

				std::string pTypeStr = formatTypeMeta(vm.type);
				snap->symbolTable[pId] = SymbolLocation{
					pId, pName, "property", vm.module, pTypeStr, "", "", false, vm.range, vm.selectionRange
				};
				snap->occurrences.push_back({pId, *vm.selectionRange, RefKind::Declaration});
				snap->scopeVars.push_back(ScopeVarEntry{
					pId, pName, "property", pTypeStr, "", cm.symbolId,
					*vm.selectionRange, classScopeRange, vm.isStatic, vm.isVal, true, false, 1
				});
				cm.properties.push_back(std::move(vm));
			}

			for (auto &[mName, overloads] : cm.functions) {
				for (auto &fm : overloads) {
					Function *vmFunc = (fm.id < compiler.vm.data.functions.size()) ? compiler.vm.data.functions[fm.id] : nullptr;
					bool isCtor = (vmFunc && (vmFunc->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR));
					if (isCtor) {
						snap->constructorFuncIds.insert(fm.id);
						// Map constructor calls directly to the owning class symbol (A1);
						// do not let a subclass overwrite an inherited base constructor ID.
						if (funcIdMap.find(fm.id) == funcIdMap.end()) {
							funcIdMap[fm.id] = cm.symbolId;
						}
						continue;
					}
					fm.kind = "method";
					fm.module = cFile;
					fm.parentId = cm.symbolId;
					fm.symbolId = "func:" + cFile + ":" + cm.name + ":" + fm.name + ":" + std::to_string(fm.id);
					funcIdMap[fm.id] = fm.symbolId;
					if (fm.id < compiler.parserContext.functionInfo.size() && compiler.parserContext.functionInfo[fm.id]) {
						auto *fInfo = compiler.parserContext.functionInfo[fm.id];
						fm.range = makeRange(cFile, fInfo->body.line > 0 ? fInfo->body.line : cNode->line, 1,
						                     fInfo->body.endLine > 0 ? fInfo->body.endLine : cNode->endLine,
						                     fInfo->body.endCol > 0 ? fInfo->body.endCol : cNode->endCol);
						if (fInfo->tokenIndex < compiler.parserContext.tokens.size()) {
							fm.selectionRange = makeSelectionFromToken(compiler, fInfo->tokenIndex, cFile, cNode->line, cNode->col, fm.name);
						}
						// Method parameters & body locals (D)
						SourceRange mScope = fm.range.has_value() ? *fm.range : classScopeRange;
						if (fInfo->parameter) {
							size_t startPi = (!fm.isStatic && !fInfo->parameter->parameters.empty() &&
							                  fInfo->parameter->parameters[0] &&
							                  (fInfo->parameter->parameters[0]->name == "this" ||
							                   fInfo->parameter->parameters[0]->baseName == lexerIdthis))
							                     ? 1
							                     : 0;
							for (size_t pi = startPi; pi < fInfo->parameter->parameters.size(); ++pi) {
								auto *pDecl = fInfo->parameter->parameters[pi];
								if (!pDecl) continue;
								std::string pName = ReflectionEngine::getDeclName(compiler, pDecl);
								if (pName.empty() || pName == "this" || pName[0] == '.') continue;
								std::string pId = "param:" + fm.symbolId + ":" + pName + ":" + std::to_string(pDecl->line) + ":" + std::to_string(pDecl->col);
								declIdMap[pDecl] = pId;
								auto pTypeMeta = pDecl->classDeclaration
								                     ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, pDecl->classDeclaration)
								                     : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, pDecl->classId, pDecl->nullable);
								std::string pTypeStr = formatTypeMeta(pTypeMeta);
								SourceRange pRange = makeRange(cFile, pDecl->line, pDecl->col, pDecl->endLine, pDecl->endCol);
								SourceRange pSel = makeRange(cFile, pDecl->line, pDecl->col, pDecl->line,
								                             pDecl->col + static_cast<uint32_t>(pName.size() - 1));
								snap->symbolTable[pId] = SymbolLocation{
									pId, pName, "parameter", cFile, pTypeStr, "", "", false, pRange, pSel
								};
								snap->occurrences.push_back({pId, pSel, RefKind::Declaration});
								snap->scopeVars.push_back(ScopeVarEntry{
									pId, pName, "parameter", pTypeStr, "", fm.symbolId,
									pSel, mScope, false, pDecl->isVal, false, fm.isStatic, 2
								});
							}
						}
						collectScopeVarsInBlock(compiler, cFile, fInfo->body, mScope, 2, declIdMap, snap->scopeVars);
					}
					std::string sig = buildFunctionSignature(fm);
					snap->symbolTable[fm.symbolId] = SymbolLocation{
						fm.symbolId, fm.name, "method", cFile, formatTypeMeta(fm.returnType),
						sig, fm.description, false, fm.range, fm.selectionRange
					};
					if (fm.selectionRange.has_value()) {
						snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, RefKind::Declaration});
					}
					snap->scopeVars.push_back(ScopeVarEntry{
						fm.symbolId, fm.name, "method", sig, fm.description, cm.symbolId,
						fm.selectionRange.has_value() ? *fm.selectionRange : classScopeRange,
						classScopeRange, fm.isStatic, false, true, false, 1
					});
				}
			}

			if (cFile == virtualPath) {
				snap->symbols.classes.push_back(std::move(cm));
			}
		}

		// 4. Collect user/imported Functions
		HashSet<FunctionId> seenFuncs;
		for (size_t i = startNewFunctions; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fNode = compiler.parserContext.newFunctions[i];
			if (!fNode || fNode->contextCallClassId.has_value()) continue;
			std::string fFile = fileOfMode(fNode->mode);
			FunctionId fid = fNode->id;
			if (isBuiltinLibrary(fFile) || !seenFuncs.insert(fid).second) continue;

			std::string fName;
			if (fid < compiler.vm.data.functions.size() && compiler.vm.data.functions[fid]) {
				fName = compiler.vm.data.stringArena.get(compiler.vm.data.functions[fid]->nameStringOffset);
			} else if (fNode->nameId < compiler.parserContext.lexerString.size()) {
				fName = std::string(compiler.parserContext.lexerString[fNode->nameId]);
			}
			if (fName.empty() || fName[0] == '.') continue;

			FunctionMeta fm = ReflectionEngine::buildFunctionMeta<NativeReflectionAdapter>(compiler, fid, std::nullopt, fName);
			fm.kind = "function";
			fm.module = fFile;
			fm.symbolId = "func:" + fFile + ":" + fName + ":" + std::to_string(fid);
			funcIdMap[fid] = fm.symbolId;
			fm.range = makeRange(fFile, fNode->line, fNode->col, fNode->endLine, fNode->endCol);
			if (fid < compiler.parserContext.functionInfo.size() && compiler.parserContext.functionInfo[fid]) {
				auto *fInfo = compiler.parserContext.functionInfo[fid];
				fm.selectionRange = makeSelectionFromToken(compiler, fInfo->tokenIndex, fFile, fNode->line, fNode->col, fName);
				SourceRange fScope = blockToRange(fFile, fInfo->body, fm.range.has_value() ? *fm.range : fileRange);
				if (fInfo->parameter) {
					for (size_t pi = 0; pi < fInfo->parameter->parameters.size() && pi < fm.params.size(); ++pi) {
						auto *pDecl = fInfo->parameter->parameters[pi];
						if (!pDecl) continue;
						const std::string &pName = fm.params[pi].name;
						std::string pId = "param:" + fm.symbolId + ":" + pName + ":" + std::to_string(pDecl->line) + ":" + std::to_string(pDecl->col);
						declIdMap[pDecl] = pId;
						fm.params[pi].id = pId;
						fm.params[pi].kind = "parameter";
						fm.params[pi].module = fFile;
						fm.params[pi].parentId = fm.symbolId;
						fm.params[pi].range = makeRange(fFile, pDecl->line, pDecl->col, pDecl->endLine, pDecl->endCol);
						fm.params[pi].selectionRange = makeRange(fFile, pDecl->line, pDecl->col, pDecl->line,
						                                         pDecl->col + static_cast<uint32_t>(pName.empty() ? 0 : pName.size() - 1));
						std::string pTypeStr = formatTypeMeta(fm.params[pi].type);
						snap->symbolTable[pId] = SymbolLocation{
							pId, pName, "parameter", fFile, pTypeStr, "", "", false, fm.params[pi].range, fm.params[pi].selectionRange
						};
						snap->occurrences.push_back({pId, *fm.params[pi].selectionRange, RefKind::Declaration});
						snap->scopeVars.push_back(ScopeVarEntry{
							pId, pName, "parameter", pTypeStr, "", fm.symbolId,
							*fm.params[pi].selectionRange, fScope, false, pDecl->isVal, false, false, 1
						});
					}
				}
				collectScopeVarsInBlock(compiler, fFile, fInfo->body, fScope, 1, declIdMap, snap->scopeVars);
			}
			snap->symbolTable[fm.symbolId] = SymbolLocation{
				fm.symbolId, fName, "function", fFile, formatTypeMeta(fm.returnType),
				buildFunctionSignature(fm), fm.description, false, fm.range, fm.selectionRange
			};
			if (fm.selectionRange.has_value()) {
				snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, RefKind::Declaration});
			}
			if (fFile == virtualPath) {
				snap->symbols.functions.push_back(std::move(fm));
			}
		}

		// 5. Collect Global Variables & top-level block scopes
		if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
			auto *mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
			if (mainInfo && !mainInfo->scopes.scopes.empty()) {
				const auto &fileScope = mainInfo->scopes.scopes.front();
				HashSet<const DeclarationNode *> seenDecls;
				for (const auto &[nameId, decl] : fileScope) {
					if (!decl || !decl->isGlobal || !seenDecls.insert(decl).second) continue;
					std::string gFile = fileOfMode(decl->mode);
					if (isBuiltinLibrary(gFile)) continue;
					std::string vName = ReflectionEngine::getDeclName(compiler, decl);
					if (vName.empty() || vName[0] == '.') continue;

					std::string gId = "global:" + gFile + ":" + vName + ":" + std::to_string(decl->line) + ":" + std::to_string(decl->col);
					declIdMap[decl] = gId;
					VarMeta vm;
					vm.id = gId;
					vm.name = vName;
					vm.kind = decl->isVal ? "constant" : "global";
					vm.module = gFile;
					vm.type = decl->classDeclaration
					              ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, decl->classDeclaration)
					              : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, decl->classId, decl->nullable);
					vm.isStatic = false;
					vm.isVal = decl->isVal;
					vm.isLateinit = decl->isLateInit;
					vm.hasDefault = decl->hasInitialValue;
					vm.range = makeRange(gFile, decl->line, decl->col, decl->endLine, decl->endCol);
					vm.selectionRange = makeRange(gFile, decl->line, decl->col, decl->line,
					                              decl->col + static_cast<uint32_t>(vName.empty() ? 0 : vName.size() - 1));

					std::string gTypeStr = formatTypeMeta(vm.type);
					snap->symbolTable[gId] = SymbolLocation{
						gId, vName, vm.kind, gFile, gTypeStr, "", "", false, vm.range, vm.selectionRange
					};
					snap->occurrences.push_back({gId, *vm.selectionRange, RefKind::Declaration});
					snap->scopeVars.push_back(ScopeVarEntry{
						gId, vName, vm.kind, gTypeStr, "", "",
						*vm.selectionRange, fileRange, false, vm.isVal, false, false, 0
					});
					if (gFile == virtualPath) {
						snap->symbols.globals.push_back(std::move(vm));
					}
				}
			}
			if (mainInfo) {
				collectScopeVarsInBlock(compiler, virtualPath, mainInfo->body, fileRange, 0, declIdMap, snap->scopeVars);
			}
		}

		// 5b. Collect lambda/closure parameters and inner blocks (D & A4)
		for (auto *closure : compiler.parserContext.allClosureNode) {
			if (!closure) continue;
			std::string clFile = fileOfMode(closure->mode);
			if (isBuiltinLibrary(clFile)) continue;
			SourceRange clScope = blockToRange(clFile, closure->body,
			                                   makeRange(clFile, closure->line, closure->col > 0 ? closure->col : 1,
			                                             closure->endLine > 0 ? closure->endLine : closure->line,
			                                             closure->endCol > 0 ? closure->endCol : 100000));
			if (closure->parameter) {
				for (auto *pDecl : closure->parameter->parameters) {
					if (!pDecl) continue;
					std::string pName = ReflectionEngine::getDeclName(compiler, pDecl);
					if (pName.empty() || pName == "this" || pName[0] == '.') continue;
					std::string pId = "param:lambda:" + clFile + ":" + pName + ":" + std::to_string(pDecl->line) + ":" + std::to_string(pDecl->col);
					if (declIdMap.find(pDecl) == declIdMap.end()) {
						declIdMap[pDecl] = pId;
					} else {
						pId = declIdMap[pDecl];
					}
					std::string pTypeStr;
					if (ReflectionEngine::hasResolvedType(compiler, pDecl)) {
						auto tm = pDecl->classDeclaration
						              ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, pDecl->classDeclaration)
						              : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, pDecl->classId, pDecl->nullable);
						pTypeStr = formatTypeMeta(tm);
					}
					SourceRange pSel = makeRange(clFile, pDecl->line > 0 ? pDecl->line : closure->line,
					                             pDecl->col > 0 ? pDecl->col : closure->col,
					                             pDecl->line > 0 ? pDecl->line : closure->line,
					                             (pDecl->col > 0 ? pDecl->col : closure->col) + static_cast<uint32_t>(pName.size() - 1));
					snap->scopeVars.push_back(ScopeVarEntry{
						pId, pName, "parameter", pTypeStr, "", "",
						pSel, clScope, false, pDecl->isVal, false, false, 3
					});
				}
			}
			collectScopeVarsInBlock(compiler, clFile, closure->body, clScope, 3, declIdMap, snap->scopeVars);
		}

		// 6. Index AST expressions (2-pass: declarations first, references second)
		std::vector<HasClassIdNode *> exprs;
		ReflectionEngine::collectAllExpressions(compiler, exprs);

		auto isIndexableUserNode = [&](const HasClassIdNode *node) -> bool {
			return node && node->line != 0 && node->col != 0 && node->endCol != 0 &&
			       !node->isImplicitSyntaxCast() &&
			       !(node->mode && isBuiltinLibrary(node->mode->path));
		};

		// Helper to emit RefKind::TypeReference from ClassDeclaration recursively (A2)
		auto resolveUserClassSymId = [&](ClassId cid) -> std::string {
			auto it = classIdMap.find(cid);
			if (it != classIdMap.end() && it->second.rfind("class:builtin:", 0) != 0) {
				return it->second;
			}
			if (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid]) {
				ClassId baseCid = compiler.vm.data.classes[cid]->genericBaseClassId;
				if (baseCid != 0 && baseCid != DefaultClass::nullClassId) {
					auto itBase = classIdMap.find(baseCid);
					if (itBase != classIdMap.end() && itBase->second.rfind("class:builtin:", 0) != 0) {
						return itBase->second;
					}
				}
			}
			return {};
		};

		HashSet<const ClassDeclaration *> visitedClassDecls;
		auto collectTypeRefsFromDecl = [&](auto &self, ClassDeclaration *cd) -> void {
			if (!cd || !visitedClassDecls.insert(cd).second) return;
			std::string cdFile = fileOfMode(cd->mode);
			if (!isBuiltinLibrary(cdFile) && cd->line > 0 && cd->col > 0 && cd->endCol > cd->col) {
				std::string symId;
				if (cd->classId.has_value()) {
					symId = resolveUserClassSymId(*cd->classId);
				}
				if (!symId.empty()) {
					SourceRange tr = makeRangeExclusive(cdFile, cd->line, cd->col,
					                                    cd->endLine > 0 ? cd->endLine : cd->line, cd->endCol);
					snap->occurrences.push_back({symId, tr, RefKind::TypeReference});
				}
			}
			for (auto *sub : cd->inputClassId) {
				self(self, sub);
			}
		};

		// Pass 6a: types and remaining local declarations
		for (auto *node : exprs) {
			if (!isIndexableUserNode(node)) continue;
			std::string nFile = fileOfMode(node->mode);
			SourceRange nRange = makeRange(nFile, node->line, node->col, node->endLine, node->endCol);

			if (!lightweightForLint && ReflectionEngine::hasResolvedType(compiler, node)) {
				TypeMeta tm;
				if (ReflectionEngine::hasResolvedConcreteClassId(compiler, node)) {
					if (node->classId == DefaultClass::functionClassId && node->classDeclaration) {
						tm = ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, node->classDeclaration);
					} else {
						tm = ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, node->classId, node->isNullable());
					}
				} else if (node->classDeclaration) {
					tm = ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, node->classDeclaration);
				}
				if (!tm.name.empty() && tm.name != "Void") {
					uint32_t depth = (node->kind == NodeType::VAR || node->kind == NodeType::CONST_VAL || node->kind == NodeType::GET_PROP) ? 10 : 1;
					snap->typeEntries.push_back(AnalysisTypeEntry{nRange, std::move(tm), depth, node->kind == NodeType::DECLARATION});
				}
			}

			if (node->kind == NodeType::DECLARATION) {
				auto *decl = static_cast<DeclarationNode *>(node);
				if (decl->classDeclaration) {
					collectTypeRefsFromDecl(collectTypeRefsFromDecl, decl->classDeclaration);
				}
				if (declIdMap.find(decl) == declIdMap.end()) {
					std::string dName = ReflectionEngine::getDeclName(compiler, decl);
					if (!dName.empty() && dName != "this" && dName[0] != '.') {
						std::string dId = "local:" + nFile + ":" + dName + ":" + std::to_string(decl->line) + ":" + std::to_string(decl->col);
						declIdMap[decl] = dId;
						SourceRange selRange = makeRange(nFile, decl->line, decl->col, decl->line,
						                                 decl->col + static_cast<uint32_t>(dName.empty() ? 0 : dName.size() - 1));
						std::string typeStr;
						if (ReflectionEngine::hasResolvedType(compiler, decl)) {
							auto dType = decl->classDeclaration
							                 ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, decl->classDeclaration)
							                 : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, decl->classId, decl->nullable);
							typeStr = formatTypeMeta(dType);
						}
						snap->symbolTable[dId] = SymbolLocation{
							dId, dName, "local", nFile, std::move(typeStr), "", "", false, nRange, selRange
						};
						snap->occurrences.push_back({dId, selRange, RefKind::Declaration});
					}
				}
			}
		}

		// Collect TypeReferences from class headers, members, function/method signatures, closures, and allClassDeclarations
		for (size_t i = startNewClasses; i < compiler.parserContext.newClasses.getSize(); ++i) {
			auto *cNode = compiler.parserContext.newClasses[i];
			if (!cNode) continue;
			if (cNode->superDeclaration) collectTypeRefsFromDecl(collectTypeRefsFromDecl, cNode->superDeclaration);
			if (cNode->classId < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[cNode->classId]) {
				auto *cInfo = compiler.parserContext.classInfo[cNode->classId];
				if (isBuiltinLibrary(fileOfMode(cInfo->mode))) continue;
				for (auto *mDecl : cInfo->member) {
					if (mDecl && mDecl->classDeclaration) collectTypeRefsFromDecl(collectTypeRefsFromDecl, mDecl->classDeclaration);
				}
			}
		}
		for (size_t i = startNewFunctions; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fNode = compiler.parserContext.newFunctions[i];
			if (!fNode) continue;
			if (isBuiltinLibrary(fileOfMode(fNode->mode))) continue;
			if (fNode->id < compiler.parserContext.functionInfo.size() && compiler.parserContext.functionInfo[fNode->id]) {
				auto *fInfo = compiler.parserContext.functionInfo[fNode->id];
				if (fInfo->returnClass) collectTypeRefsFromDecl(collectTypeRefsFromDecl, fInfo->returnClass);
				if (fInfo->parameter) {
					for (auto *pDecl : fInfo->parameter->parameters) {
						if (pDecl && pDecl->classDeclaration) collectTypeRefsFromDecl(collectTypeRefsFromDecl, pDecl->classDeclaration);
					}
				}
			}
		}
		for (size_t dIdx = startAllClassDecls; dIdx < compiler.parserContext.allClassDeclarations.size(); ++dIdx) {
			collectTypeRefsFromDecl(collectTypeRefsFromDecl, compiler.parserContext.allClassDeclarations[dIdx]);
		}

		// Pass 6b: references (read / write / call / type_reference)
		for (auto *node : exprs) {
			if (!isIndexableUserNode(node)) continue;
			std::string nFile = fileOfMode(node->mode);
			SourceRange nRange = makeRange(nFile, node->line, node->col, node->endLine, node->endCol);

			switch (node->kind) {
				case NodeType::VAR: {
					auto *vn = static_cast<VarNode *>(node);
					if (vn->declaration) {
						auto it = declIdMap.find(vn->declaration);
						if (it != declIdMap.end()) {
							snap->occurrences.push_back({it->second, nRange, vn->isStore ? RefKind::Write : RefKind::Read});
						}
					}
					break;
				}
				case NodeType::GET_PROP: {
					auto *gp = static_cast<GetPropNode *>(node);
					if (gp->declaration) {
						auto it = declIdMap.find(gp->declaration);
						if (it != declIdMap.end()) {
							SourceRange mRange = (gp->memberLine > 0 && gp->memberCol > 0)
							                         ? makeRangeExclusive(nFile, gp->memberLine, gp->memberCol, gp->memberEndLine, gp->memberEndCol)
							                         : nRange;
							snap->occurrences.push_back({it->second, mRange, gp->isStore ? RefKind::Write : RefKind::Read});
						}
					}
					break;
				}
				case NodeType::CALL: {
					auto *cn = static_cast<CallNode *>(node);
					if (cn->optimized) {
						auto it = funcIdMap.find(cn->funcId);
						if (it != funcIdMap.end()) {
							std::string_view cName = (cn->nameId < compiler.parserContext.lexerString.size())
							                             ? compiler.parserContext.lexerString[cn->nameId]
							                             : std::string_view{};
							SourceRange callRange = makeSelectionFromToken(compiler, cn->tokenIndex, nFile, cn->line, cn->col, cName);
							snap->occurrences.push_back({it->second, callRange, RefKind::Call});
						} else if (cn->caller && cn->caller->kind == NodeType::CLASS_ACCESS &&
						           cn->nameId < compiler.parserContext.lexerString.size() &&
						           cn->caller->classId < compiler.vm.data.classes.size() &&
						           compiler.vm.data.classes[cn->caller->classId] &&
						           compiler.parserContext.lexerString[cn->nameId] ==
						               compiler.vm.data.classes[cn->caller->classId]->getName(compiler.vm.data)) {
							// Fallback for constructor CallNode whose funcId was not matched in funcIdMap
							std::string ctorSymId = resolveUserClassSymId(cn->caller->classId);
							if (!ctorSymId.empty()) {
								std::string_view cName = compiler.parserContext.lexerString[cn->nameId];
								SourceRange callRange = makeSelectionFromToken(compiler, cn->tokenIndex, nFile, cn->line, cn->col, cName);
								snap->occurrences.push_back({ctorSymId, callRange, RefKind::Call});
							}
						}
						// Static receiver `ClassName.method(...)` where caller ClassAccessNode may lack span (A2)
						if (cn->caller && cn->caller->kind == NodeType::CLASS_ACCESS &&
						    !snap->constructorFuncIds.count(cn->funcId)) {
							std::string recvSymId = resolveUserClassSymId(cn->caller->classId);
							if (!recvSymId.empty()) {
								if (cn->caller->line > 0 && cn->caller->col > 0 && cn->caller->endCol > 0) {
									snap->occurrences.push_back({recvSymId, makeRange(nFile, cn->caller->line, cn->caller->col, cn->caller->endLine, cn->caller->endCol), RefKind::TypeReference});
								} else if (cn->tokenIndex >= 2 && cn->tokenIndex < compiler.parserContext.tokens.size()) {
									// Walk back past '.' to find the receiver identifier token
									uint32_t ti = cn->tokenIndex;
									// Find the actual method identifier token first
									std::string_view cName = (cn->nameId < compiler.parserContext.lexerString.size())
									                             ? compiler.parserContext.lexerString[cn->nameId]
									                             : std::string_view{};
									for (uint32_t off = 0; off < 4 && ti + off < compiler.parserContext.tokens.size(); ++off) {
										const auto &cand = compiler.parserContext.tokens[ti + off];
										if (cand.type == Lexer::TokenType::IDENTIFIER &&
										    cand.indexData < compiler.parserContext.lexerString.size() &&
										    compiler.parserContext.lexerString[cand.indexData] == cName) {
											ti += off;
											break;
										}
									}
									if (ti >= 2 && compiler.parserContext.tokens[ti - 1].type == Lexer::TokenType::DOT &&
									    compiler.parserContext.tokens[ti - 2].type == Lexer::TokenType::IDENTIFIER) {
										const auto &rTok = compiler.parserContext.tokens[ti - 2];
										snap->occurrences.push_back({recvSymId, makeRangeExclusive(nFile, rTok.line, rTok.col, rTok.endLine > 0 ? rTok.endLine : rTok.line, rTok.endCol), RefKind::TypeReference});
									}
								}
							}
						}
					}
					break;
				}
				case NodeType::BINARY: {
					auto *bn = static_cast<BinaryNode *>(node);
					if ((bn->op == Lexer::TokenType::IS || bn->op == Lexer::TokenType::NOT_IS) &&
					    bn->right && bn->right->kind == NodeType::CLASS_ACCESS) {
						std::string symId = resolveUserClassSymId(bn->right->classId);
						if (!symId.empty() && bn->right->line > 0 && bn->right->col > 0 && bn->right->endCol > 0) {
							snap->occurrences.push_back({symId, makeRange(nFile, bn->right->line, bn->right->col, bn->right->endLine, bn->right->endCol), RefKind::TypeReference});
						}
					}
					break;
				}
				case NodeType::CLASS_ACCESS: {
					std::string symId = resolveUserClassSymId(node->classId);
					if (!symId.empty()) {
						snap->occurrences.push_back({symId, nRange, RefKind::TypeReference});
					}
					break;
				}
				case NodeType::RUNTIME_CAST: {
					auto *rcn = static_cast<RuntimeCastNode *>(node);
					std::string symId = resolveUserClassSymId(rcn->classId);
					if (!symId.empty() && rcn->targetLine > 0 && rcn->targetCol > 0 && rcn->targetEndCol > 0) {
						SourceRange tRange = makeRange(nFile, rcn->targetLine, rcn->targetCol, rcn->targetEndLine, rcn->targetEndCol);
						snap->occurrences.push_back({symId, tRange, RefKind::TypeReference});
					}
					break;
				}
				default:
					break;
			}
		}

		// Zero-allocation deduplication using OccurrenceKey referencing snap->occurrences (never moved during scan);
		// prefer Declaration over synthetic initializer Write at the same span.
		{
			std::vector<size_t> dedupedIdx;
			dedupedIdx.reserve(snap->occurrences.size());
			HashMap<OccurrenceKey, size_t, OccurrenceKeyHash> seenOccIdx;
			for (size_t i = 0; i < snap->occurrences.size(); ++i) {
				const auto &occ = snap->occurrences[i];
				OccurrenceKey key{occ.symbolId, occ.range.file, occ.range.line, occ.range.col, occ.range.endLine, occ.range.endCol};
				auto it = seenOccIdx.find(key);
				if (it == seenOccIdx.end()) {
					seenOccIdx.emplace(key, dedupedIdx.size());
					dedupedIdx.push_back(i);
				} else if (occ.refKind == RefKind::Declaration) {
					snap->occurrences[dedupedIdx[it->second]].refKind = RefKind::Declaration;
				}
			}
			std::vector<AnalysisTokenEntry> deduped;
			deduped.reserve(dedupedIdx.size());
			for (size_t idx : dedupedIdx) {
				deduped.push_back(std::move(snap->occurrences[idx]));
			}
			snap->occurrences = std::move(deduped);
		}

		// Collect call graph, imported libraries, and used classes for Dependency / Capability / Side Effect analysis
		{
			auto resolveFuncDisplay = [&](uint32_t fid, std::string &outLib,
			                              std::string &outRawNative,
			                              bool &outIsNative, bool &outIsHostNative,
			                              bool &outIsCtor, bool &outIsStatic,
			                              bool &outIsBuiltin) -> std::string {
				outLib.clear();
				outRawNative.clear();
				outIsNative = outIsHostNative = outIsCtor = outIsStatic = outIsBuiltin = false;
				if (fid >= compiler.vm.data.functions.size() || !compiler.vm.data.functions[fid]) {
					return "";
				}
				Function *fn = compiler.vm.data.functions[fid];
				outIsNative = (fn->functionFlags & FunctionFlags::FUNC_IS_NATIVE) != 0;
				outIsHostNative = (fn->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE) != 0;
				outIsCtor = ((fn->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR) != 0) ||
				            ((fn->functionFlags & FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR) != 0);
				outIsStatic = (fn->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0;
				if (fn->path && fn->path[0] != '\0') {
					outLib = fn->path;
				}
				if (fn->nativeNameStringOffset != 0) {
					const char *rn = compiler.vm.data.stringArena.get(fn->nativeNameStringOffset);
					if (rn) outRawNative = rn;
				}
				std::string fName = fn->getName(compiler.vm.data);
				std::string cName;
				if (fid < compiler.parserContext.functionInfo.size() &&
				    compiler.parserContext.functionInfo[fid] &&
				    compiler.parserContext.functionInfo[fid]->clazz) {
					cName = compiler.parserContext.functionInfo[fid]->clazz->getName(compiler.vm.data);
				}
				outIsBuiltin = outLib.empty() || isBuiltinLibrary(outLib);
				if (outLib.empty() && outIsNative) {
					outLib = "stdlib";
				}
				if (!cName.empty() && !fName.empty()) {
					if (outIsCtor && fName == cName) return cName;
					if (fName.rfind(cName + ".", 0) == 0) return fName;
					return cName + "." + fName;
				}
				return fName;
			};

			// Imported libraries (explicit + user libs)
			if (compiler.mainSource) {
				std::set<std::string> impSet;
				for (const auto &[depPath, depLib] : compiler.mainSource->dependencies) {
					if (!depLib || depPath.empty() || depPath == "stdlib") continue;
					impSet.insert(depPath);
				}
				snap->importedLibraries.assign(impSet.begin(), impSet.end());
			}

			// Register entry point node
			CallGraphNode entryNode;
			entryNode.id = ".main";
			entryNode.name = ".main";
			entryNode.qualifiedName = ".main";
			entryNode.isEntryPoint = true;
			snap->callGraphNodes.push_back(std::move(entryNode));

			std::set<std::string> seenNodeIds;
			seenNodeIds.insert(".main");
			std::set<std::string> usedClassSet;

			auto ensureNode = [&](const std::string &nodeId, const std::string &qName,
			                      const std::string &lib, bool isNat, bool isHostNat,
			                      bool isCtor, bool isStat, bool isBuiltin) {
				if (seenNodeIds.insert(nodeId).second) {
					CallGraphNode n;
					n.id = nodeId;
					n.name = qName;
					n.qualifiedName = qName;
					n.library = lib;
					n.isNative = isNat;
					n.isHostNative = isHostNat;
					n.isConstructor = isCtor;
					n.isStatic = isStat;
					n.isBuiltin = isBuiltin;
					snap->callGraphNodes.push_back(std::move(n));
				}
			};

			HashSet<const void *> visitedGraphNodes;
			std::function<void(const std::string &, ExprNode *)> walkExpr;
			std::function<void(const std::string &, const BlockNode &)> walkBlock;

			walkBlock = [&](const std::string &callerId, const BlockNode &blk) {
				for (auto *stmt : blk.nodes) {
					walkExpr(callerId, stmt);
				}
			};

			walkExpr = [&](const std::string &callerId, ExprNode *expr) {
				if (!expr) return;
				if (!visitedGraphNodes.insert(expr).second) return;

				switch (expr->kind) {
					case NodeType::CALL: {
						auto *cn = static_cast<CallNode *>(expr);
						std::string cFile = fileOfMode(cn->mode);
						SourceRange loc = makeRange(cFile, cn->line, cn->col, cn->endLine, cn->endCol);
						if (cn->caller) walkExpr(callerId, cn->caller);
						for (auto *arg : cn->arguments) walkExpr(callerId, arg);

						if (cn->optimized && cn->funcId < compiler.vm.data.functions.size() &&
						    compiler.vm.data.functions[cn->funcId]) {
							std::string lib, rawNat;
							bool isNat, isHostNat, isCtor, isStat, isBuiltin;
							std::string qName = resolveFuncDisplay(
							    cn->funcId, lib, rawNat, isNat, isHostNat, isCtor, isStat, isBuiltin);
							// Skip synthetic call to user main added at bottom if empty/hidden
							if (qName.empty() || qName[0] == '.') break;
							std::string calleeId = "func:" + std::to_string(cn->funcId);
							ensureNode(calleeId, qName, lib, isNat, isHostNat, isCtor, isStat, isBuiltin);
							CallGraphEdge edge;
							edge.callerId = callerId;
							edge.calleeId = calleeId;
							edge.calleeName = qName;
							edge.rawNativeName = std::move(rawNat);
							edge.library = lib;
							edge.isNative = isNat;
							edge.isHostNative = isHostNat;
							edge.isConstructor = isCtor;
							edge.isStatic = isStat;
							edge.isBuiltin = isBuiltin;
							edge.location = loc;
							snap->callGraphEdges.push_back(std::move(edge));
							// Track owner class
							auto dotPos = qName.find('.');
							if (dotPos != std::string::npos) {
								usedClassSet.insert(qName.substr(0, dotPos));
							} else if (isCtor) {
								usedClassSet.insert(qName);
							}
						} else if (cn->nameId < compiler.parserContext.lexerString.size()) {
							std::string name(compiler.parserContext.lexerString[cn->nameId]);
							CallGraphEdge edge;
							edge.callerId = callerId;
							edge.calleeName = name;
							if (cn->caller && cn->caller->classId == DefaultClass::functionClassId) {
								edge.isDynamic = true;
							} else {
								edge.isUnresolved = true;
							}
							edge.location = loc;
							snap->callGraphEdges.push_back(std::move(edge));
						}
						break;
					}
					case NodeType::CLASS_ACCESS: {
						auto *can = static_cast<ClassAccessNode *>(expr);
						if (can->classId < compiler.vm.data.classes.size() &&
						    compiler.vm.data.classes[can->classId]) {
							std::string clsName = compiler.vm.data.classes[can->classId]->getName(compiler.vm.data);
							if (!clsName.empty() && clsName[0] != '.') {
								usedClassSet.insert(clsName);
							}
						}
						break;
					}
					case NodeType::BLOCK:
						walkBlock(callerId, *static_cast<BlockNode *>(expr));
						break;
					case NodeType::IF: {
						auto *ifn = static_cast<IfNode *>(expr);
						walkExpr(callerId, ifn->condition);
						walkBlock(callerId, ifn->ifTrue);
						if (ifn->ifFalse) walkBlock(callerId, *ifn->ifFalse);
						break;
					}
					case NodeType::WHEN: {
						auto *wn = static_cast<WhenNode *>(expr);
						if (wn->ifNode) walkExpr(callerId, wn->ifNode);
						break;
					}
					case NodeType::WHILE: {
						auto *wh = static_cast<WhileNode *>(expr);
						walkExpr(callerId, wh->condition);
						walkBlock(callerId, wh->body);
						break;
					}
					case NodeType::FOR: {
						auto *fn = static_cast<ForNode *>(expr);
						walkExpr(callerId, fn->data);
						walkBlock(callerId, fn->body);
						break;
					}
					case NodeType::TRY_CATCH: {
						auto *tcn = static_cast<TryCatchNode *>(expr);
						walkBlock(callerId, tcn->body);
						for (const auto &cl : tcn->catchClauses) walkBlock(callerId, cl.body);
						walkBlock(callerId, tcn->catchBody);
						walkBlock(callerId, tcn->finallyBody);
						break;
					}
					case NodeType::SET: {
						auto *sn = static_cast<SetNode *>(expr);
						walkExpr(callerId, sn->detach);
						walkExpr(callerId, sn->value);
						break;
					}
					case NodeType::RET: {
						auto *rn = static_cast<ReturnNode *>(expr);
						walkExpr(callerId, rn->value);
						break;
					}
					case NodeType::THROW: {
						auto *tn = static_cast<ThrowNode *>(expr);
						walkExpr(callerId, tn->value);
						break;
					}
					case NodeType::BINARY: {
						auto *bn = static_cast<BinaryNode *>(expr);
						walkExpr(callerId, bn->left);
						walkExpr(callerId, bn->right);
						break;
					}
					case NodeType::UNARY: {
						auto *un = static_cast<UnaryNode *>(expr);
						walkExpr(callerId, un->value);
						break;
					}
					case NodeType::GET_PROP: {
						auto *gp = static_cast<GetPropNode *>(expr);
						walkExpr(callerId, gp->caller);
						break;
					}
					case NodeType::OPTIONAL_ACCESS: {
						auto *oa = static_cast<OptionalAccessNode *>(expr);
						walkExpr(callerId, oa->value);
						break;
					}
					case NodeType::NULL_COALESCING: {
						auto *nc = static_cast<NullCoalescingNode *>(expr);
						walkExpr(callerId, nc->left);
						walkExpr(callerId, nc->right);
						break;
					}
					case NodeType::CAST: {
						auto *cn = static_cast<CastNode *>(expr);
						walkExpr(callerId, cn->value);
						break;
					}
					case NodeType::RUNTIME_CAST: {
						auto *rcn = static_cast<RuntimeCastNode *>(expr);
						walkExpr(callerId, rcn->value);
						break;
					}
					case NodeType::CREATE_ARRAY: {
						auto *an = static_cast<CreateArrayNode *>(expr);
						for (auto *el : an->values) walkExpr(callerId, el);
						break;
					}
					case NodeType::CREATE_SET: {
						auto *sn = static_cast<CreateSetNode *>(expr);
						for (auto *el : sn->values) walkExpr(callerId, el);
						break;
					}
					case NodeType::CREATE_MAP: {
						auto *mn = static_cast<CreateMapNode *>(expr);
						for (auto &pair : mn->values) {
							walkExpr(callerId, pair.first);
							walkExpr(callerId, pair.second);
						}
						break;
					}
					case NodeType::PAIR: {
						auto *pn = static_cast<PairNode *>(expr);
						walkExpr(callerId, pn->first);
						walkExpr(callerId, pn->second);
						break;
					}
					case NodeType::CREATE_CLOSURE: {
						auto *cl = static_cast<CreateClosureNode *>(expr);
						// Closures run inside their enclosing function (conservative call graph).
						walkBlock(callerId, cl->body);
						break;
					}
					default:
						break;
				}
			};

			// Walk .main body (top-level statements)
			if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size() &&
			    compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId]) {
				walkBlock(".main", compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId]->body);
			}

			// Walk all user-defined functions
			for (size_t i = startNewFunctions; i < compiler.parserContext.newFunctions.getSize(); ++i) {
				auto *fNode = compiler.parserContext.newFunctions[i];
				if (!fNode || (fNode->functionFlags & FunctionFlags::FUNC_IS_NATIVE)) continue;
				if (isBuiltinLibrary(fileOfMode(fNode->mode))) continue;
				std::string lib, rawNat;
				bool isNat, isHostNat, isCtor, isStat, isBuiltin;
				std::string qName = resolveFuncDisplay(
				    fNode->id, lib, rawNat, isNat, isHostNat, isCtor, isStat, isBuiltin);
				std::string nodeId = "func:" + std::to_string(fNode->id);
				ensureNode(nodeId, qName, lib, isNat, isHostNat, isCtor, isStat, isBuiltin);
				if (fNode->id < compiler.parserContext.functionInfo.size() &&
				    compiler.parserContext.functionInfo[fNode->id]) {
					walkBlock(nodeId, compiler.parserContext.functionInfo[fNode->id]->body);
				}
			}

			snap->usedClasses.assign(usedClassSet.begin(), usedClassSet.end());
		}

		snap->rebuildIndexes();
		return snap;
	}

	static std::shared_ptr<AnalysisSnapshot> analyzeProject(ACompiler &compiler,
	                                                        const std::string &entryPath,
	                                                        const std::map<std::string, std::string> &files) {
		// Use an isolated compiler instance when built-ins have already been loaded
		// so we never mutate or fail on the caller's already-initialized compiler state.
		ACompilerConfig cfg;
		cfg.strictMode = compiler.getStrictMode();
		cfg.showWarnings = compiler.getShowWarnings();
		cfg.allowImplicitVarDeclaration = compiler.getAllowImplicitVarDeclaration();
		ACompiler projectCompiler(cfg);
		projectCompiler.setIgnoreForeignImports(true);

		HashSet<std::string> userFiles;
		userFiles.insert(entryPath);
		std::string entrySource;
		for (const auto &[path, content] : files) {
			if (path == entryPath) {
				entrySource = content;
				continue;
			}
			userFiles.insert(path);
			projectCompiler.registerBuiltInLibrary(path, content, LibraryConfig(false, true, true));
		}
		return analyzeInternal(projectCompiler, entryPath, entrySource, &userFiles);
	}
};

inline std::shared_ptr<AnalysisSnapshot> AnalysisSnapshot::buildRecoverySnapshot(const std::string &repairedCode) const {
	ACompiler recCompiler(recoveryConfig);
	recCompiler.setIgnoreForeignImports(true);
	recCompiler.autoImportMap.clear();
	for (const auto &path : standardAutoImports) {
		auto it = recCompiler.builtInLibrariesMap.find(path);
		if (it != recCompiler.builtInLibrariesMap.end()) {
			recCompiler.autoImportMap[path] = recCompiler.builtInLibraries[it->second].get();
		}
	}
	for (const auto &lib : recoveredLibs) {
		// The recovery copy is only checked, never run, so it needs no native functions
		LibraryConfig lCfg(
			(lib.flags & LibraryFlags::AUTO_IMPORT) != 0,
			(lib.flags & LibraryFlags::ALLOW_LATEINIT_KEYWORD) != 0,
			(lib.flags & LibraryFlags::ALLOW_NON_NULL_ASSERTION) != 0,
			true
		);
		recCompiler.registerBuiltInLibrary(lib.path, lib.rawData, lCfg);
	}
	return LanguageIntelligenceEngine::analyze(recCompiler, filePath, repairedCode);
}

} // namespace Autolang

#endif
