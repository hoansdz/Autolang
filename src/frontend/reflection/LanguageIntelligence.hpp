#ifndef LANGUAGE_INTELLIGENCE_HPP
#define LANGUAGE_INTELLIGENCE_HPP

#include "ReflectionEngine.hpp"
#include "ReflectionMeta.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/ClassInfo.hpp"
#include "frontend/parser/FunctionInfo.hpp"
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

struct AnalysisSnapshot {
	std::string filePath;
	std::string source;
	bool ok = true;
	std::vector<Diagnostic> diagnostics;
	ScriptSymbols symbols;
	HashMap<std::string, SymbolLocation> symbolTable;
	std::vector<AnalysisTypeEntry> typeEntries;
	std::vector<AnalysisTokenEntry> occurrences;
	// Line and symbol indexes for fast IDE queries
	HashMap<uint32_t, std::vector<size_t>> typeByLine;
	HashMap<uint32_t, std::vector<size_t>> occByLine;
	HashMap<std::string_view, std::vector<size_t>> refsBySymbolId;
	std::vector<ClassMeta> builtinClasses;
	std::vector<FunctionMeta> builtinFunctions;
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
		typeByLine.clear();
		occByLine.clear();
		refsBySymbolId.clear();
		builtinClasses.clear();
		builtinFunctions.clear();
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
		if (kindView == "global" || kindView == "constant") {
			for (const auto &g : symbols.globals) {
				if (g.name == newName && g.id != sym.symbolId) {
					res.reason = "A global symbol named '" + newName + "' already exists";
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
		}

		auto refs = findReferences(file, line, col, true);
		if (refs.empty()) {
			res.reason = "No references found for symbol '" + sym.name + "'";
			return res;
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

	std::vector<CompletionItem> getCompletions(const std::string &file, uint32_t line, uint32_t col) const {
		std::vector<CompletionItem> items;
		if (disposed) return items;

		std::string_view lineText = extractLineView(source, line);
		size_t cursorByte = resolveCursorByteOffset(lineText, col);

		size_t prefixStart = cursorByte;
		while (prefixStart > 0 &&
		       (std::isalnum(static_cast<unsigned char>(lineText[prefixStart - 1])) || lineText[prefixStart - 1] == '_')) {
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
			if (dotPos > 0 && lineText[dotPos - 1] == '?') --dotPos;
			uint32_t recvCol = Lexer::byteOffsetToCol(lineText.data(), static_cast<uint32_t>(dotPos > 0 ? dotPos - 1 : 0));
			auto recvType = typeAt(file, line, recvCol);
			if (!recvType.has_value()) return items;

			std::string_view targetName = recvType->name;
			HashSet<std::string_view> seenProps;
			HashSet<std::string_view> seenMethods;
			HashSet<std::string_view> seenEnumEntries;

			auto addMembersFromClass = [&](const ClassMeta &cls) {
				for (const auto &p : cls.properties) {
					if (matchesPrefixCI(p.name, prefix) && seenProps.insert(p.name).second) {
						items.push_back(CompletionItem{
							p.name, "property",
							p.type.name + (p.type.nullable ? "?" : ""),
							"", p.name, p.isStatic, p.isVal
						});
					}
				}
				for (const auto &[mName, overloads] : cls.functions) {
					if (mName.empty() || mName[0] == '.' || overloads.empty()) continue;
					if (matchesPrefixCI(mName, prefix) && seenMethods.insert(mName).second) {
						const auto &f = overloads[0];
						std::string sig = mName + "(";
						for (size_t i = 0; i < f.params.size(); ++i) {
							if (i > 0) sig += ", ";
							sig += f.params[i].name + ": " + f.params[i].type.name + (f.params[i].type.nullable ? "?" : "");
						}
						sig += "): " + f.returnType.name + (f.returnType.nullable ? "?" : "");
						items.push_back(CompletionItem{
							mName, "method", std::move(sig), f.description, mName, f.isStatic, false
						});
					}
				}
				for (const auto &ev : cls.enumEntries) {
					if (matchesPrefixCI(ev, prefix) && seenEnumEntries.insert(ev).second) {
						items.push_back(CompletionItem{
							ev, "enum_member", cls.name + "." + ev, "", ev, true, false
						});
					}
				}
			};
			for (const auto &cls : symbols.classes) {
				if (cls.name == targetName) addMembersFromClass(cls);
			}
			for (const auto &cls : builtinClasses) {
				if (cls.name == targetName) addMembersFromClass(cls);
			}
			return items;
		}

		HashSet<std::string_view> seenVars;
		HashSet<std::string_view> seenFuncs;
		HashSet<std::string_view> seenClasses;

		for (const auto &g : symbols.globals) {
			if (matchesPrefixCI(g.name, prefix) && seenVars.insert(g.name).second) {
				items.push_back(CompletionItem{
					g.name, "variable", g.type.name + (g.type.nullable ? "?" : ""),
					"", g.name, false, g.isVal
				});
			}
		}
		for (const auto &fn : symbols.functions) {
			if (fn.range.has_value() && posInOrAtEndOfRange(*fn.range, line, col)) {
				for (const auto &p : fn.params) {
					if (matchesPrefixCI(p.name, prefix) && seenVars.insert(p.name).second) {
						items.push_back(CompletionItem{
							p.name, "variable", p.type.name + (p.type.nullable ? "?" : ""),
							"", p.name, false, p.isVal
						});
					}
				}
			}
		}
		auto pushFuncs = [&](const std::vector<FunctionMeta> &list) {
			for (const auto &f : list) {
				if (matchesPrefixCI(f.name, prefix) && seenFuncs.insert(f.name).second) {
					items.push_back(CompletionItem{
						f.name, "function", f.returnType.name, f.description, f.name, false, false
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
		return items;
	}

	SignatureHelpResult getSignatureHelp(const std::string & /*file*/, uint32_t line, uint32_t col) const {
		SignatureHelpResult res;
		if (disposed) return res;

		std::string_view lineText = extractLineView(source, line);
		if (lineText.empty()) return res;

		size_t cursorByte = resolveCursorByteOffset(lineText, col);

		struct CallFrame {
			size_t openParenPos;
			int commaCount;
		};
		std::vector<CallFrame> callStack;
		bool inString = false;
		char quoteChar = 0;
		for (size_t i = 0; i < cursorByte; ++i) {
			char ch = lineText[i];
			if (inString) {
				if (ch == '\\' && i + 1 < cursorByte) {
					++i;
				} else if (ch == quoteChar) {
					inString = false;
				}
				continue;
			}
			if (ch == '"' || ch == '\'') {
				inString = true;
				quoteChar = ch;
				continue;
			}
			if (ch == '/' && i + 1 < cursorByte && lineText[i + 1] == '/') {
				break;
			}
			if (ch == '(') {
				callStack.push_back({i, 0});
			} else if (ch == ')') {
				if (!callStack.empty()) callStack.pop_back();
			} else if (ch == ',') {
				if (!callStack.empty()) ++callStack.back().commaCount;
			}
		}
		if (callStack.empty()) return res;

		size_t openParenPos = callStack.back().openParenPos;
		int commaCount = callStack.back().commaCount;

		size_t nameEnd = openParenPos;
		while (nameEnd > 0 && std::isblank(static_cast<unsigned char>(lineText[nameEnd - 1]))) {
			--nameEnd;
		}
		size_t nameStart = nameEnd;
		while (nameStart > 0 &&
		       (std::isalnum(static_cast<unsigned char>(lineText[nameStart - 1])) || lineText[nameStart - 1] == '_')) {
			--nameStart;
		}
		if (nameStart == nameEnd) return res;
		std::string_view funcName = lineText.substr(nameStart, nameEnd - nameStart);

		auto pushMatching = [&](const std::vector<FunctionMeta> &list) {
			for (const auto &f : list) {
				if (f.name != funcName) continue;
				SignatureInfo si;
				si.documentation = f.description;
				si.returnType = f.returnType.name + (f.returnType.nullable ? "?" : "");
				std::string label = f.name + "(";
				si.parameters.reserve(f.params.size());
				for (size_t i = 0; i < f.params.size(); ++i) {
					if (i > 0) label += ", ";
					std::string pType = f.params[i].type.name + (f.params[i].type.nullable ? "?" : "");
					std::string pLabel = f.params[i].name + ": " + pType;
					label += pLabel;
					si.parameters.push_back(SignatureParameterInfo{std::move(pLabel), std::move(pType), f.params[i].hasDefault});
				}
				label += "): " + si.returnType;
				si.label = std::move(label);
				res.signatures.push_back(std::move(si));
			}
		};

		pushMatching(symbols.functions);
		pushMatching(builtinFunctions);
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

	static SourceRange makeSelectionFromToken(const ACompiler &compiler, uint32_t tokenIndex,
	                                          const std::string &fallbackFile, uint32_t fallbackLine,
	                                          uint32_t fallbackCol, std::string_view name) {
		if (tokenIndex < compiler.parserContext.tokens.size()) {
			uint32_t resolvedIdx = tokenIndex;
			// Advance past leading keywords like `fun` or `@override` to match the symbol name token
			for (uint32_t offset = 0; offset < 4 && tokenIndex + offset < compiler.parserContext.tokens.size(); ++offset) {
				const auto &cand = compiler.parserContext.tokens[tokenIndex + offset];
				if (cand.type == Lexer::TokenType::IDENTIFIER &&
				    cand.indexData < compiler.parserContext.lexerString.size() &&
				    compiler.parserContext.lexerString[cand.indexData] == name) {
					resolvedIdx = tokenIndex + offset;
					break;
				}
			}
			const auto &tok = compiler.parserContext.tokens[resolvedIdx];
			if (tok.line > 0 && tok.col > 0) {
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
			sig += f.params[i].name + ": " + f.params[i].type.name + (f.params[i].type.nullable ? "?" : "");
		}
		sig += "): " + f.returnType.name + (f.returnType.nullable ? "?" : "");
		return sig;
	}

	static std::shared_ptr<AnalysisSnapshot> analyze(ACompiler &compiler,
	                                                 const std::string &filePath,
	                                                 const std::string &code) {
		auto snap = std::make_shared<AnalysisSnapshot>();
		std::string virtualPath = filePath.empty() ? "input.al" : filePath;
		snap->filePath = virtualPath;
		snap->source = code;

		StreamSilencer silencer;
		compiler.parserContext.suppressErrorOutput = true;
		if (compiler.shouldRefresh || compiler.hasError() || compiler.hasException()) {
			compiler.refresh();
		}
		compiler.parserContext.suppressErrorOutput = true;
		compiler.shouldRefresh = true;
		compiler.loadMainSource(virtualPath.c_str(), code.c_str(), 0, EMPTY_NATIVE_MAP);
		if (!compiler.hasError()) {
			try {
				compiler.generateBytecodes();
			} catch (...) {}
		}

		snap->ok = !compiler.hasError() && !compiler.hasException();

		// 1. Diagnostics
		std::stable_sort(compiler.parserContext.diagnostics.begin(),
		                 compiler.parserContext.diagnostics.end(),
		                 [](const auto &a, const auto &b) {
		                     return (a.line != b.line) ? (a.line < b.line) : (a.col < b.col);
		                 });
		snap->diagnostics.reserve(compiler.parserContext.diagnostics.size());
		for (const auto &diag : compiler.parserContext.diagnostics) {
			Diagnostic d = diag;
			if (d.endLine == 0) d.endLine = d.line;
			if (d.endCol <= d.col) d.endCol = d.col + 1;
			if (d.code.empty()) d.code = classifyErrorCode(d.message);
			snap->diagnostics.push_back(std::move(d));
		}

		snap->builtinClasses = ReflectionEngine::getClasses<NativeReflectionAdapter>(compiler);
		snap->builtinFunctions = ReflectionEngine::getFunctions<NativeReflectionAdapter>(compiler);

		HashMap<const void *, std::string> declIdMap;
		HashMap<uint32_t, std::string> funcIdMap;
		HashMap<uint32_t, std::string> classIdMap;

		auto fileOfMode = [&](const LibraryData *mode) -> std::string {
			return (mode && !mode->path.empty()) ? mode->path : virtualPath;
		};
		auto isBuiltinLibrary = [&](const std::string &path) -> bool {
			return !path.empty() && (path == "stdlib" || compiler.builtInLibrariesMap.find(path) != compiler.builtInLibrariesMap.end());
		};

		// 2. Register built-in symbols for Go to Definition
		for (const auto &cls : snap->builtinClasses) {
			std::string symId = "class:builtin:" + cls.name;
			classIdMap[cls.classId] = symId;
			snap->symbolTable[symId] = SymbolLocation{
				symId, cls.name, cls.enumEntries.empty() ? "class" : "enum",
				cls.library.empty() ? "stdlib" : cls.library, "", "", cls.description, true,
				std::nullopt, std::nullopt
			};
		}
		for (const auto &fn : snap->builtinFunctions) {
			std::string symId = "func:builtin:" + fn.name + ":" + std::to_string(fn.id);
			funcIdMap[fn.id] = symId;
			snap->symbolTable[symId] = SymbolLocation{
				symId, fn.name, "function",
				fn.library.empty() ? "stdlib" : fn.library, fn.returnType.name,
				buildFunctionSignature(fn), fn.description, true,
				std::nullopt, std::nullopt
			};
		}

		// 3. Collect user/imported Classes, properties, and methods
		HashSet<ClassId> seenClasses;
		for (size_t i = 0; i < compiler.parserContext.newClasses.getSize(); ++i) {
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
			cm.range = makeRange(cFile, cNode->line, cNode->col, cNode->endLine, cNode->endCol);
			cm.selectionRange = makeRange(cFile, cNode->line, cNode->col, cNode->line,
			                              cNode->col + static_cast<uint32_t>(cm.name.empty() ? 0 : cm.name.size() - 1));
			classIdMap[cid] = cm.symbolId;

			snap->symbolTable[cm.symbolId] = SymbolLocation{
				cm.symbolId, cm.name, cm.kind, cFile, "", "", cm.description, false, cm.range, cm.selectionRange
			};
			if (cm.selectionRange.has_value()) {
				snap->occurrences.push_back({cm.symbolId, *cm.selectionRange, RefKind::Declaration});
			}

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

				snap->symbolTable[pId] = SymbolLocation{
					pId, pName, "property", vm.module,
					vm.type.name + (vm.type.nullable ? "?" : ""), "", "", false, vm.range, vm.selectionRange
				};
				snap->occurrences.push_back({pId, *vm.selectionRange, RefKind::Declaration});
				cm.properties.push_back(std::move(vm));
			}

			for (auto &[mName, overloads] : cm.functions) {
				for (auto &fm : overloads) {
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
					}
					snap->symbolTable[fm.symbolId] = SymbolLocation{
						fm.symbolId, fm.name, "method", cFile, fm.returnType.name,
						buildFunctionSignature(fm), fm.description, false, fm.range, fm.selectionRange
					};
					if (fm.selectionRange.has_value()) {
						snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, RefKind::Declaration});
					}
				}
			}

			if (cFile == virtualPath) {
				snap->symbols.classes.push_back(std::move(cm));
			}
		}

		// 4. Collect user/imported Functions
		HashSet<FunctionId> seenFuncs;
		for (size_t i = 0; i < compiler.parserContext.newFunctions.getSize(); ++i) {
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
						snap->symbolTable[pId] = SymbolLocation{
							pId, pName, "parameter", fFile,
							fm.params[pi].type.name + (fm.params[pi].type.nullable ? "?" : ""),
							"", "", false, fm.params[pi].range, fm.params[pi].selectionRange
						};
						snap->occurrences.push_back({pId, *fm.params[pi].selectionRange, RefKind::Declaration});
					}
				}
			}
			snap->symbolTable[fm.symbolId] = SymbolLocation{
				fm.symbolId, fName, "function", fFile, fm.returnType.name,
				buildFunctionSignature(fm), fm.description, false, fm.range, fm.selectionRange
			};
			if (fm.selectionRange.has_value()) {
				snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, RefKind::Declaration});
			}
			if (fFile == virtualPath) {
				snap->symbols.functions.push_back(std::move(fm));
			}
		}

		// 5. Collect Global Variables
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

					snap->symbolTable[gId] = SymbolLocation{
						gId, vName, vm.kind, gFile,
						vm.type.name + (vm.type.nullable ? "?" : ""),
						"", "", false, vm.range, vm.selectionRange
					};
					snap->occurrences.push_back({gId, *vm.selectionRange, RefKind::Declaration});
					if (gFile == virtualPath) {
						snap->symbols.globals.push_back(std::move(vm));
					}
				}
			}
		}

		// 6. Index AST expressions (2-pass: declarations first, references second)
		std::vector<HasClassIdNode *> exprs;
		ReflectionEngine::collectAllExpressions(compiler, exprs);

		auto isIndexableUserNode = [&](const HasClassIdNode *node) -> bool {
			return node && node->line != 0 && node->col != 0 && node->endCol != 0 &&
			       !node->isImplicitSyntaxCast() &&
			       !(node->mode && isBuiltinLibrary(node->mode->path));
		};

		// Pass 6a: types and remaining local declarations
		for (auto *node : exprs) {
			if (!isIndexableUserNode(node)) continue;
			std::string nFile = fileOfMode(node->mode);
			SourceRange nRange = makeRange(nFile, node->line, node->col, node->endLine, node->endCol);

			if (ReflectionEngine::hasResolvedType(compiler, node)) {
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
							typeStr = dType.name + (dType.nullable ? "?" : "");
						}
						snap->symbolTable[dId] = SymbolLocation{
							dId, dName, "local", nFile, std::move(typeStr), "", "", false, nRange, selRange
						};
						snap->occurrences.push_back({dId, selRange, RefKind::Declaration});
					}
				}
			}
		}

		// Pass 6b: references (read / write / call)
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
							                         ? makeRange(nFile, gp->memberLine, gp->memberCol, gp->memberEndLine, gp->memberEndCol)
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
						}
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
		cfg.autoCloseBracketsOnEof = compiler.getAutoCloseBracketsOnEof();
		cfg.allowImplicitVarDeclaration = compiler.getAllowImplicitVarDeclaration();
		ACompiler projectCompiler(cfg);
		projectCompiler.setIgnoreForeignImports(true);

		std::string entrySource;
		for (const auto &[path, content] : files) {
			if (path == entryPath) {
				entrySource = content;
				continue;
			}
			projectCompiler.registerBuiltInLibrary(path, content, LibraryConfig(false, true, true));
		}
		return analyze(projectCompiler, entryPath, entrySource);
	}
};

} // namespace Autolang

#endif
