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
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Autolang {

struct AnalysisTypeEntry {
	SourceRange range;
	TypeMeta type;
	std::string symbolId;
	bool isDeclaration = false;
	uint32_t depth = 0;
};

struct AnalysisTokenEntry {
	std::string symbolId;
	SourceRange range;
	std::string refKind; // "declaration" | "read" | "write" | "call" | "type_reference"
};

struct AnalysisScopeEntry {
	SourceRange range;
	std::vector<VarMeta> vars;
};

struct AnalysisSnapshot {
	std::string filePath;
	std::string source;
	bool ok = true;
	std::vector<Diagnostic> diagnostics;
	ScriptSymbols symbols;
	std::unordered_map<std::string, SymbolLocation> symbolTable;
	std::vector<AnalysisTypeEntry> typeEntries;
	std::vector<AnalysisTokenEntry> occurrences;
	std::vector<VarMeta> fileGlobals;
	std::vector<ClassMeta> builtinClasses;
	std::vector<FunctionMeta> builtinFunctions;
	bool disposed = false;

	void dispose() {
		disposed = true;
		diagnostics.clear();
		symbols.classes.clear();
		symbols.functions.clear();
		symbols.globals.clear();
		symbolTable.clear();
		typeEntries.clear();
		occurrences.clear();
		fileGlobals.clear();
		builtinClasses.clear();
		builtinFunctions.clear();
		source.clear();
	}

	const std::vector<Diagnostic> &getDiagnostics() const { return diagnostics; }
	const ScriptSymbols &getSymbols() const { return symbols; }

	static bool posInRange(const SourceRange &r, uint32_t line, uint32_t col) {
		if (r.line == 0 || r.col == 0) return false;
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		if (line < r.line || line > eLine) return false;
		if (line == r.line && col < r.col) return false;
		if (line == eLine && col >= eCol) return false;
		return true;
	}

	static bool posInOrAtEndOfRange(const SourceRange &r, uint32_t line, uint32_t col) {
		if (r.line == 0 || r.col == 0) return false;
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		if (line < r.line || line > eLine) return false;
		if (line == r.line && col < r.col) return false;
		if (line == eLine && col > eCol) return false;
		return true;
	}

	static uint64_t rangeSpanScore(const SourceRange &r) {
		uint32_t eLine = r.endLine > 0 ? r.endLine : r.line;
		uint32_t eCol = r.endCol > r.col ? r.endCol : (r.col + 1);
		uint64_t lines = static_cast<uint64_t>(eLine - r.line);
		uint64_t cols = lines == 0 ? static_cast<uint64_t>(eCol - r.col) : static_cast<uint64_t>(eCol);
		return lines * 100000ULL + cols;
	}

	static bool fileMatches(const std::string &targetFile, const std::string &entryFile) {
		if (targetFile.empty() || entryFile.empty()) return true;
		return targetFile == entryFile;
	}

	std::optional<TypeMeta> typeAt(const std::string &file, uint32_t line, uint32_t col) const {
		if (disposed) return std::nullopt;
		const AnalysisTypeEntry *best = nullptr;
		// 1. Exact innermost match (start <= pos < endExclusive)
		for (const auto &entry : typeEntries) {
			if (!fileMatches(file, entry.range.file)) continue;
			if (!posInRange(entry.range, line, col)) continue;
			if (!best || rangeSpanScore(entry.range) < rangeSpanScore(best->range) ||
			    (rangeSpanScore(entry.range) == rangeSpanScore(best->range) && entry.depth >= best->depth)) {
				best = &entry;
			}
		}
		if (best) return best->type;

		// 2. Boundary match (cursor immediately after identifier: endExclusive == col)
		for (const auto &entry : typeEntries) {
			if (!fileMatches(file, entry.range.file)) continue;
			if (!posInOrAtEndOfRange(entry.range, line, col)) continue;
			if (!best || rangeSpanScore(entry.range) < rangeSpanScore(best->range)) {
				best = &entry;
			}
		}
		if (best) return best->type;
		return std::nullopt;
	}

	std::optional<TypeMeta> typeAt(uint32_t line, uint32_t col) const {
		return typeAt(filePath, line, col);
	}

	const AnalysisTokenEntry *findOccurrenceAt(const std::string &file, uint32_t line, uint32_t col) const {
		const AnalysisTokenEntry *best = nullptr;
		for (const auto &occ : occurrences) {
			if (!fileMatches(file, occ.range.file)) continue;
			if (!posInRange(occ.range, line, col)) continue;
			if (!best || rangeSpanScore(occ.range) < rangeSpanScore(best->range)) {
				best = &occ;
			}
		}
		if (best) return best;
		for (const auto &occ : occurrences) {
			if (!fileMatches(file, occ.range.file)) continue;
			if (!posInOrAtEndOfRange(occ.range, line, col)) continue;
			if (!best || rangeSpanScore(occ.range) < rangeSpanScore(best->range)) {
				best = &occ;
			}
		}
		return best;
	}

	std::optional<SymbolLocation> definitionAt(const std::string &file, uint32_t line, uint32_t col) const {
		if (disposed) return std::nullopt;
		const auto *occ = findOccurrenceAt(file, line, col);
		if (!occ) return std::nullopt;
		auto it = symbolTable.find(occ->symbolId);
		if (it == symbolTable.end()) return std::nullopt;
		return it->second;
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
		const std::string &symId = occ->symbolId;
		for (const auto &item : occurrences) {
			if (item.symbolId != symId) continue;
			if (!includeDeclaration && item.refKind == "declaration") continue;
			ReferenceItem ref;
			ref.symbolId = item.symbolId;
			ref.range = item.range;
			ref.kind = item.refKind;
			results.push_back(std::move(ref));
		}
		return results;
	}

	static bool isValidIdentifier(const std::string &name) {
		if (name.empty()) return false;
		unsigned char first = static_cast<unsigned char>(name[0]);
		if (!(std::isalpha(first) || name[0] == '_')) return false;
		for (size_t i = 1; i < name.size(); ++i) {
			unsigned char c = static_cast<unsigned char>(name[i]);
			if (!(std::isalnum(c) || name[i] == '_')) return false;
		}
		return true;
	}

	static bool isReservedKeyword(const std::string &name) {
		static const std::unordered_set<std::string> kw = {
			"var", "val", "let", "const", "not", "NOT", "while", "if", "else",
			"and", "AND", "for", "in", "or", "OR", "fun", "return", "continue",
			"break", "try", "catch", "finally", "throw", "class", "static",
			"private", "public", "protected", "constructor", "extends", "native",
			"override", "no_override", "no_constructor", "no_extends", "native_data",
			"import", "is", "as", "wait_input", "lateinit", "enum", "when",
			"typealias", "operator", "implicit", "until", "true", "false", "null", "this", "super"
		};
		return kw.count(name) > 0;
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
		// Check top-level duplicate collision
		if (sym.kind == "global") {
			for (const auto &g : symbols.globals) {
				if (g.name == newName && g.id != sym.symbolId) {
					res.reason = "A global symbol named '" + newName + "' already exists";
					return res;
				}
			}
		} else if (sym.kind == "class" || sym.kind == "enum") {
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
		for (const auto &ref : refs) {
			TextEdit edit;
			edit.range = ref.range;
			edit.newText = newName;
			res.edits.push_back(std::move(edit));
		}
		res.ok = true;
		return res;
	}

	static std::string extractLineText(const std::string &src, uint32_t targetLine) {
		if (targetLine == 0) return "";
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
		if (curLine != targetLine) return "";
		size_t end = start;
		while (end < src.size() && src[end] != '\n' && src[end] != '\r') {
			++end;
		}
		return src.substr(start, end - start);
	}

	std::vector<CompletionItem> getCompletions(const std::string &file, uint32_t line, uint32_t col) const {
		std::vector<CompletionItem> items;
		if (disposed) return items;

		std::string lineText = extractLineText(source, line);
		// Convert 1-based code point col to byte offset before cursor
		uint32_t cp = 1;
		size_t cursorByte = 0;
		while (cursorByte < lineText.size() && cp < col) {
			unsigned char u = static_cast<unsigned char>(lineText[cursorByte]);
			if ((u & 0xC0) != 0x80) ++cp;
			++cursorByte;
			while (cursorByte < lineText.size() && (static_cast<unsigned char>(lineText[cursorByte]) & 0xC0) == 0x80) {
				++cursorByte;
			}
		}
		if (cursorByte > lineText.size()) cursorByte = lineText.size();

		// Trim partial identifier before cursor
		size_t prefixStart = cursorByte;
		while (prefixStart > 0 && (std::isalnum(static_cast<unsigned char>(lineText[prefixStart - 1])) || lineText[prefixStart - 1] == '_')) {
			--prefixStart;
		}
		std::string prefix = lineText.substr(prefixStart, cursorByte - prefixStart);

		// Check if preceded by '.' or '?.'
		size_t beforePrefix = prefixStart;
		while (beforePrefix > 0 && std::isblank(static_cast<unsigned char>(lineText[beforePrefix - 1]))) {
			--beforePrefix;
		}
		bool isMemberAccess = (beforePrefix > 0 && lineText[beforePrefix - 1] == '.');

		auto matchesPrefix = [&](const std::string &label) {
			if (prefix.empty()) return true;
			if (label.size() < prefix.size()) return false;
			for (size_t i = 0; i < prefix.size(); ++i) {
				if (std::tolower(static_cast<unsigned char>(label[i])) !=
				    std::tolower(static_cast<unsigned char>(prefix[i]))) {
					return false;
				}
			}
			return true;
		};

		if (isMemberAccess) {
			size_t dotPos = beforePrefix - 1;
			if (dotPos > 0 && lineText[dotPos - 1] == '?') --dotPos;
			// Compute 1-based code point column just before the dot
			uint32_t recvCol = Lexer::byteOffsetToCol(lineText.c_str(), static_cast<uint32_t>(dotPos > 0 ? dotPos - 1 : 0));
			auto recvType = typeAt(file, line, recvCol);
			if (recvType.has_value()) {
				std::string targetName = recvType->name;
				std::unordered_set<std::string> seen;
				auto addMembersFromClass = [&](const ClassMeta &cls) {
					for (const auto &p : cls.properties) {
						if (matchesPrefix(p.name) && seen.insert("p:" + p.name).second) {
							CompletionItem ci;
							ci.label = p.name;
							ci.kind = "property";
							ci.detail = p.type.name + (p.type.nullable ? "?" : "");
							ci.insertText = p.name;
							ci.isStatic = p.isStatic;
							ci.isVal = p.isVal;
							items.push_back(std::move(ci));
						}
					}
					for (const auto &[mName, overloads] : cls.functions) {
						if (mName.empty() || mName[0] == '.' || !matchesPrefix(mName)) continue;
						if (seen.insert("m:" + mName).second && !overloads.empty()) {
							const auto &f = overloads[0];
							CompletionItem ci;
							ci.label = mName;
							ci.kind = "method";
							std::string sig = mName + "(";
							for (size_t i = 0; i < f.params.size(); ++i) {
								if (i > 0) sig += ", ";
								sig += f.params[i].name + ": " + f.params[i].type.name + (f.params[i].type.nullable ? "?" : "");
							}
							sig += "): " + f.returnType.name + (f.returnType.nullable ? "?" : "");
							ci.detail = sig;
							ci.documentation = f.description;
							ci.insertText = mName;
							ci.isStatic = f.isStatic;
							items.push_back(std::move(ci));
						}
					}
					for (const auto &ev : cls.enumEntries) {
						if (matchesPrefix(ev) && seen.insert("e:" + ev).second) {
							CompletionItem ci;
							ci.label = ev;
							ci.kind = "enum_member";
							ci.detail = cls.name + "." + ev;
							ci.insertText = ev;
							ci.isStatic = true;
							items.push_back(std::move(ci));
						}
					}
				};
				for (const auto &cls : symbols.classes) {
					if (cls.name == targetName) addMembersFromClass(cls);
				}
				for (const auto &cls : builtinClasses) {
					if (cls.name == targetName) addMembersFromClass(cls);
				}
			}
			return items;
		}

		// Scope / top-level completions
		std::unordered_set<std::string> seen;
		for (const auto &g : symbols.globals) {
			if (matchesPrefix(g.name) && seen.insert("v:" + g.name).second) {
				CompletionItem ci;
				ci.label = g.name;
				ci.kind = "variable";
				ci.detail = g.type.name + (g.type.nullable ? "?" : "");
				ci.insertText = g.name;
				ci.isVal = g.isVal;
				items.push_back(std::move(ci));
			}
		}
		// Include local variables/params whose enclosing function contains cursor
		for (const auto &fn : symbols.functions) {
			if (fn.range.has_value() && posInOrAtEndOfRange(*fn.range, line, col)) {
				for (const auto &p : fn.params) {
					if (matchesPrefix(p.name) && seen.insert("v:" + p.name).second) {
						CompletionItem ci;
						ci.label = p.name;
						ci.kind = "variable";
						ci.detail = p.type.name + (p.type.nullable ? "?" : "");
						ci.insertText = p.name;
						ci.isVal = p.isVal;
						items.push_back(std::move(ci));
					}
				}
			}
		}
		for (const auto &f : symbols.functions) {
			if (matchesPrefix(f.name) && seen.insert("f:" + f.name).second) {
				CompletionItem ci;
				ci.label = f.name;
				ci.kind = "function";
				ci.detail = f.returnType.name;
				ci.documentation = f.description;
				ci.insertText = f.name;
				items.push_back(std::move(ci));
			}
		}
		for (const auto &c : symbols.classes) {
			if (matchesPrefix(c.name) && seen.insert("c:" + c.name).second) {
				CompletionItem ci;
				ci.label = c.name;
				ci.kind = c.kind.empty() ? "class" : c.kind;
				ci.documentation = c.description;
				ci.insertText = c.name;
				items.push_back(std::move(ci));
			}
		}
		for (const auto &f : builtinFunctions) {
			if (matchesPrefix(f.name) && seen.insert("f:" + f.name).second) {
				CompletionItem ci;
				ci.label = f.name;
				ci.kind = "function";
				ci.detail = f.returnType.name;
				ci.documentation = f.description;
				ci.insertText = f.name;
				items.push_back(std::move(ci));
			}
		}
		for (const auto &c : builtinClasses) {
			if (matchesPrefix(c.name) && seen.insert("c:" + c.name).second) {
				CompletionItem ci;
				ci.label = c.name;
				ci.kind = c.kind.empty() ? "class" : c.kind;
				ci.documentation = c.description;
				ci.insertText = c.name;
				items.push_back(std::move(ci));
			}
		}
		return items;
	}

	SignatureHelpResult getSignatureHelp(const std::string & /*file*/, uint32_t line, uint32_t col) const {
		SignatureHelpResult res;
		if (disposed) return res;

		std::string lineText = extractLineText(source, line);
		if (lineText.empty()) return res;

		uint32_t cp = 1;
		size_t cursorByte = 0;
		while (cursorByte < lineText.size() && cp < col) {
			unsigned char u = static_cast<unsigned char>(lineText[cursorByte]);
			if ((u & 0xC0) != 0x80) ++cp;
			++cursorByte;
			while (cursorByte < lineText.size() && (static_cast<unsigned char>(lineText[cursorByte]) & 0xC0) == 0x80) {
				++cursorByte;
			}
		}
		if (cursorByte > lineText.size()) cursorByte = lineText.size();

		// Scan backwards for unmatched '(' and count top-level commas
		int parenDepth = 0;
		int commaCount = 0;
		size_t openParenPos = std::string::npos;
		for (size_t i = cursorByte; i > 0; --i) {
			char ch = lineText[i - 1];
			if (ch == ')') {
				++parenDepth;
			} else if (ch == '(') {
				if (parenDepth == 0) {
					openParenPos = i - 1;
					break;
				}
				--parenDepth;
			} else if (ch == ',' && parenDepth == 0) {
				++commaCount;
			}
		}
		if (openParenPos == std::string::npos) return res;

		size_t nameEnd = openParenPos;
		while (nameEnd > 0 && std::isblank(static_cast<unsigned char>(lineText[nameEnd - 1]))) {
			--nameEnd;
		}
		size_t nameStart = nameEnd;
		while (nameStart > 0 && (std::isalnum(static_cast<unsigned char>(lineText[nameStart - 1])) || lineText[nameStart - 1] == '_')) {
			--nameStart;
		}
		if (nameStart == nameEnd) return res;
		std::string funcName = lineText.substr(nameStart, nameEnd - nameStart);

		auto pushFuncSig = [&](const FunctionMeta &f) {
			SignatureInfo si;
			si.documentation = f.description;
			si.returnType = f.returnType.name + (f.returnType.nullable ? "?" : "");
			std::string label = f.name + "(";
			for (size_t i = 0; i < f.params.size(); ++i) {
				if (i > 0) label += ", ";
				std::string pType = f.params[i].type.name + (f.params[i].type.nullable ? "?" : "");
				std::string pLabel = f.params[i].name + ": " + pType;
				label += pLabel;
				SignatureParameterInfo pi;
				pi.label = pLabel;
				pi.type = pType;
				pi.hasDefault = f.params[i].hasDefault;
				si.parameters.push_back(std::move(pi));
			}
			label += "): " + si.returnType;
			si.label = label;
			res.signatures.push_back(std::move(si));
		};

		for (const auto &f : symbols.functions) {
			if (f.name == funcName) pushFuncSig(f);
		}
		for (const auto &f : builtinFunctions) {
			if (f.name == funcName) pushFuncSig(f);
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

	static SourceRange makeSelectionFromToken(const ACompiler &compiler, uint32_t tokenIndex,
	                                          const std::string &fallbackFile, uint32_t fallbackLine,
	                                          uint32_t fallbackCol, const std::string &name) {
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
				r.endCol = tok.endCol > tok.col ? tok.endCol : (tok.col + static_cast<uint32_t>(name.size() > 0 ? name.size() : 1));
				return r;
			}
		}
		SourceRange r;
		r.file = fallbackFile;
		r.line = fallbackLine > 0 ? fallbackLine : 1;
		r.col = fallbackCol > 0 ? fallbackCol : 1;
		r.endLine = r.line;
		r.endCol = r.col + static_cast<uint32_t>(name.size() > 0 ? name.size() : 1);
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
		                     if (a.line != b.line) return a.line < b.line;
		                     return a.col < b.col;
		                 });
		for (const auto &diag : compiler.parserContext.diagnostics) {
			Diagnostic d = diag;
			if (d.severity == "ERROR") d.severity = "error";
			else if (d.severity == "WARNING") d.severity = "warning";
			else if (d.severity == "INFO") d.severity = "info";
			if (d.endLine == 0) d.endLine = d.line;
			if (d.endCol <= d.col) d.endCol = d.col + 1;
			if (d.code.empty()) d.code = classifyErrorCode(d.message);
			snap->diagnostics.push_back(std::move(d));
		}

		// Built-in metadata cache inside snapshot (for completions & signature help)
		snap->builtinClasses = ReflectionEngine::getClasses<NativeReflectionAdapter>(compiler);
		snap->builtinFunctions = ReflectionEngine::getFunctions<NativeReflectionAdapter>(compiler);

		// Internal maps (never exposed as public pointers)
		std::unordered_map<const void *, std::string> declIdMap;
		std::unordered_map<uint32_t, std::string> funcIdMap;
		std::unordered_map<uint32_t, std::string> classIdMap;

		auto fileOfMode = [&](const LibraryData *mode) -> std::string {
			if (mode && !mode->path.empty()) return mode->path;
			return virtualPath;
		};

		auto isBuiltinLibrary = [&](const std::string &path) -> bool {
			if (path.empty()) return false;
			if (path == "stdlib") return true;
			return compiler.builtInLibrariesMap.find(path) != compiler.builtInLibrariesMap.end();
		};

		// 2. Register built-in functions/classes into symbolTable for Go to Definition
		for (const auto &cls : snap->builtinClasses) {
			std::string symId = "class:builtin:" + cls.name;
			classIdMap[cls.classId] = symId;
			SymbolLocation loc;
			loc.symbolId = symId;
			loc.name = cls.name;
			loc.kind = cls.enumEntries.empty() ? "class" : "enum";
			loc.module = cls.library.empty() ? "stdlib" : cls.library;
			loc.description = cls.description;
			loc.isBuiltin = true;
			snap->symbolTable[symId] = std::move(loc);
		}
		for (const auto &fn : snap->builtinFunctions) {
			std::string symId = "func:builtin:" + fn.name + ":" + std::to_string(fn.id);
			funcIdMap[fn.id] = symId;
			SymbolLocation loc;
			loc.symbolId = symId;
			loc.name = fn.name;
			loc.kind = "function";
			loc.module = fn.library.empty() ? "stdlib" : fn.library;
			loc.type = fn.returnType.name;
			loc.signature = buildFunctionSignature(fn);
			loc.description = fn.description;
			loc.isBuiltin = true;
			snap->symbolTable[symId] = std::move(loc);
		}

		// 3. Collect user/imported Classes & their properties/methods/enum entries
		std::unordered_set<ClassId> seenClasses;
		for (size_t i = 0; i < compiler.parserContext.newClasses.getSize(); ++i) {
			auto *cNode = compiler.parserContext.newClasses[i];
			if (!cNode) continue;
			ClassId cid = cNode->classId;
			if (cid >= compiler.parserContext.classInfo.size() || !compiler.parserContext.classInfo[cid]) continue;
			ClassInfo *cInfo = compiler.parserContext.classInfo[cid];
			std::string cFile = fileOfMode(cInfo->mode);
			if (isBuiltinLibrary(cFile)) continue;
			if (!seenClasses.insert(cid).second) continue;

			ClassMeta cm = ReflectionEngine::buildClassMeta<NativeReflectionAdapter>(compiler, cid);
			if (cm.name.empty() || cm.name.find('<') != std::string::npos) continue;

			bool isEnum = (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid] &&
			               (compiler.vm.data.classes[cid]->classFlags & ClassFlags::CLASS_IS_ENUM));
			cm.kind = isEnum ? "enum" : "class";
			cm.module = cFile;
			cm.symbolId = "class:" + cFile + ":" + cm.name + ":" + std::to_string(cNode->line) + ":" + std::to_string(cNode->col);
			cm.range = makeRange(cFile, cNode->line, cNode->col, cNode->endLine, cNode->endCol);
			cm.selectionRange = makeRange(cFile, cNode->line, cNode->col, cNode->line, cNode->col + static_cast<uint32_t>(cm.name.size() > 0 ? cm.name.size() - 1 : 0));
			classIdMap[cid] = cm.symbolId;

			SymbolLocation cLoc;
			cLoc.symbolId = cm.symbolId;
			cLoc.name = cm.name;
			cLoc.kind = cm.kind;
			cLoc.module = cFile;
			cLoc.description = cm.description;
			cLoc.isBuiltin = false;
			cLoc.range = cm.range;
			cLoc.selectionRange = cm.selectionRange;
			snap->symbolTable[cm.symbolId] = cLoc;
			if (cm.selectionRange.has_value()) {
				snap->occurrences.push_back({cm.symbolId, *cm.selectionRange, "declaration"});
			}

			// Properties with exact DeclarationNode spans
			cm.properties.clear();
			std::unordered_set<std::string> seenProps;
			for (auto *mDecl : cInfo->member) {
				if (!mDecl) continue;
				std::string pName = ReflectionEngine::getDeclName(compiler, mDecl);
				auto dotPos = pName.find_last_of('.');
				if (dotPos != std::string::npos) pName = pName.substr(dotPos + 1);
				if (pName.empty() || !seenProps.insert(pName).second) continue;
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
				                              mDecl->col + static_cast<uint32_t>(pName.size() > 0 ? pName.size() - 1 : 0));

				SymbolLocation pLoc;
				pLoc.symbolId = pId;
				pLoc.name = pName;
				pLoc.kind = "property";
				pLoc.module = vm.module;
				pLoc.type = vm.type.name + (vm.type.nullable ? "?" : "");
				pLoc.isBuiltin = false;
				pLoc.range = vm.range;
				pLoc.selectionRange = vm.selectionRange;
				snap->symbolTable[pId] = pLoc;
				snap->occurrences.push_back({pId, *vm.selectionRange, "declaration"});
				cm.properties.push_back(std::move(vm));
			}

			// Methods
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
					SymbolLocation mLoc;
					mLoc.symbolId = fm.symbolId;
					mLoc.name = fm.name;
					mLoc.kind = "method";
					mLoc.module = cFile;
					mLoc.type = fm.returnType.name;
					mLoc.signature = buildFunctionSignature(fm);
					mLoc.description = fm.description;
					mLoc.isBuiltin = false;
					mLoc.range = fm.range;
					mLoc.selectionRange = fm.selectionRange;
					snap->symbolTable[fm.symbolId] = mLoc;
					if (fm.selectionRange.has_value()) {
						snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, "declaration"});
					}
				}
			}

			if (cFile == virtualPath) {
				snap->symbols.classes.push_back(std::move(cm));
			}
		}

		// 4. Collect user/imported Functions
		std::unordered_set<FunctionId> seenFuncs;
		for (size_t i = 0; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fNode = compiler.parserContext.newFunctions[i];
			if (!fNode || fNode->contextCallClassId.has_value()) continue;
			std::string fFile = fileOfMode(fNode->mode);
			if (isBuiltinLibrary(fFile)) continue;
			FunctionId fid = fNode->id;
			if (!seenFuncs.insert(fid).second) continue;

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
				// Register parameters
				if (fInfo->parameter) {
					for (size_t pi = 0; pi < fInfo->parameter->parameters.size() && pi < fm.params.size(); ++pi) {
						auto *pDecl = fInfo->parameter->parameters[pi];
						if (!pDecl) continue;
						std::string pName = fm.params[pi].name;
						std::string pId = "param:" + fm.symbolId + ":" + pName + ":" + std::to_string(pDecl->line) + ":" + std::to_string(pDecl->col);
						declIdMap[pDecl] = pId;
						fm.params[pi].id = pId;
						fm.params[pi].kind = "parameter";
						fm.params[pi].module = fFile;
						fm.params[pi].parentId = fm.symbolId;
						fm.params[pi].range = makeRange(fFile, pDecl->line, pDecl->col, pDecl->endLine, pDecl->endCol);
						fm.params[pi].selectionRange = makeRange(fFile, pDecl->line, pDecl->col, pDecl->line,
						                                         pDecl->col + static_cast<uint32_t>(pName.size() > 0 ? pName.size() - 1 : 0));
						SymbolLocation pLoc;
						pLoc.symbolId = pId;
						pLoc.name = pName;
						pLoc.kind = "parameter";
						pLoc.module = fFile;
						pLoc.type = fm.params[pi].type.name + (fm.params[pi].type.nullable ? "?" : "");
						pLoc.isBuiltin = false;
						pLoc.range = fm.params[pi].range;
						pLoc.selectionRange = fm.params[pi].selectionRange;
						snap->symbolTable[pId] = pLoc;
						snap->occurrences.push_back({pId, *fm.params[pi].selectionRange, "declaration"});
					}
				}
			}
			SymbolLocation fLoc;
			fLoc.symbolId = fm.symbolId;
			fLoc.name = fName;
			fLoc.kind = "function";
			fLoc.module = fFile;
			fLoc.type = fm.returnType.name;
			fLoc.signature = buildFunctionSignature(fm);
			fLoc.description = fm.description;
			fLoc.isBuiltin = false;
			fLoc.range = fm.range;
			fLoc.selectionRange = fm.selectionRange;
			snap->symbolTable[fm.symbolId] = fLoc;
			if (fm.selectionRange.has_value()) {
				snap->occurrences.push_back({fm.symbolId, *fm.selectionRange, "declaration"});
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
				std::unordered_set<std::string> seenVars;
				for (const auto &[nameId, decl] : fileScope) {
					if (!decl || !decl->isGlobal) continue;
					std::string gFile = fileOfMode(decl->mode);
					if (isBuiltinLibrary(gFile)) continue;
					std::string vName = ReflectionEngine::getDeclName(compiler, decl);
					if (vName.empty() || vName[0] == '.') continue;
					if (!seenVars.insert(gFile + ":" + vName).second) continue;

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
					                              decl->col + static_cast<uint32_t>(vName.size() > 0 ? vName.size() - 1 : 0));

					SymbolLocation gLoc;
					gLoc.symbolId = gId;
					gLoc.name = vName;
					gLoc.kind = vm.kind;
					gLoc.module = gFile;
					gLoc.type = vm.type.name + (vm.type.nullable ? "?" : "");
					gLoc.isBuiltin = false;
					gLoc.range = vm.range;
					gLoc.selectionRange = vm.selectionRange;
					snap->symbolTable[gId] = gLoc;
					snap->occurrences.push_back({gId, *vm.selectionRange, "declaration"});
					if (gFile == virtualPath) {
						snap->symbols.globals.push_back(std::move(vm));
					}
				}
			}
		}

		// 6. Index all AST expressions for type resolution, Go to Definition, and Find All References
		std::vector<HasClassIdNode *> exprs;
		ReflectionEngine::collectAllExpressions(compiler, exprs);
		for (auto *node : exprs) {
			if (!node || node->line == 0 || node->col == 0 || node->endCol == 0) continue;
			if (node->isImplicitSyntaxCast()) continue;
			std::string nFile = fileOfMode(node->mode);
			if (isBuiltinLibrary(nFile)) continue;

			SourceRange nRange = makeRange(nFile, node->line, node->col, node->endLine, node->endCol);

			// Index type info if resolved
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
					AnalysisTypeEntry te;
					te.range = nRange;
					te.type = std::move(tm);
					te.isDeclaration = (node->kind == NodeType::DECLARATION);
					te.depth = (node->kind == NodeType::VAR || node->kind == NodeType::CONST_VAL || node->kind == NodeType::GET_PROP) ? 10 : 1;
					snap->typeEntries.push_back(std::move(te));
				}
			}

			// Index local DeclarationNodes not yet registered
			if (node->kind == NodeType::DECLARATION) {
				auto *decl = static_cast<DeclarationNode *>(node);
				if (declIdMap.find(decl) == declIdMap.end()) {
					std::string dName = ReflectionEngine::getDeclName(compiler, decl);
					if (!dName.empty() && dName != "this" && dName[0] != '.') {
						std::string dId = "local:" + nFile + ":" + dName + ":" + std::to_string(decl->line) + ":" + std::to_string(decl->col);
						declIdMap[decl] = dId;
						SourceRange selRange = makeRange(nFile, decl->line, decl->col, decl->line,
						                                 decl->col + static_cast<uint32_t>(dName.size() > 0 ? dName.size() - 1 : 0));
						SymbolLocation dLoc;
						dLoc.symbolId = dId;
						dLoc.name = dName;
						dLoc.kind = decl->isVal ? "local" : "local";
						dLoc.module = nFile;
						if (ReflectionEngine::hasResolvedType(compiler, decl)) {
							auto dType = decl->classDeclaration
							                 ? ReflectionEngine::buildTypeMeta<NativeReflectionAdapter>(compiler, decl->classDeclaration)
							                 : ReflectionEngine::buildTypeMetaFromClassId<NativeReflectionAdapter>(compiler, decl->classId, decl->nullable);
							dLoc.type = dType.name + (dType.nullable ? "?" : "");
						}
						dLoc.isBuiltin = false;
						dLoc.range = nRange;
						dLoc.selectionRange = selRange;
						snap->symbolTable[dId] = dLoc;
						snap->occurrences.push_back({dId, selRange, "declaration"});
					}
				}
			} else if (node->kind == NodeType::VAR) {
				auto *vn = static_cast<VarNode *>(node);
				if (vn->declaration) {
					auto it = declIdMap.find(vn->declaration);
					if (it != declIdMap.end()) {
						snap->occurrences.push_back({it->second, nRange, vn->isStore ? "write" : "read"});
					}
				}
			} else if (node->kind == NodeType::GET_PROP) {
				auto *gp = static_cast<GetPropNode *>(node);
				if (gp->declaration) {
					auto it = declIdMap.find(gp->declaration);
					if (it != declIdMap.end()) {
						SourceRange mRange = (gp->memberLine > 0 && gp->memberCol > 0)
						                         ? makeRange(nFile, gp->memberLine, gp->memberCol, gp->memberEndLine, gp->memberEndCol)
						                         : nRange;
						snap->occurrences.push_back({it->second, mRange, gp->isStore ? "write" : "read"});
					}
				}
			} else if (node->kind == NodeType::CALL) {
				auto *cn = static_cast<CallNode *>(node);
				if (cn->optimized) {
					auto it = funcIdMap.find(cn->funcId);
					if (it != funcIdMap.end()) {
						std::string cName;
						if (cn->nameId < compiler.parserContext.lexerString.size()) {
							cName = std::string(compiler.parserContext.lexerString[cn->nameId]);
						}
						SourceRange callRange = makeSelectionFromToken(compiler, cn->tokenIndex, nFile, cn->line, cn->col, cName);
						snap->occurrences.push_back({it->second, callRange, "call"});
					}
				}
			}
		}

		// Deduplicate occurrences: keep one entry per (symbolId, file, range),
		// preferring "declaration" over synthetic constructor initializer writes at the same span.
		{
			std::vector<AnalysisTokenEntry> deduped;
			std::unordered_map<std::string, size_t> seenOccIdx;
			deduped.reserve(snap->occurrences.size());
			for (auto &occ : snap->occurrences) {
				std::string key = occ.symbolId + "|" + occ.range.file + "|" +
				                  std::to_string(occ.range.line) + ":" + std::to_string(occ.range.col) + "-" +
				                  std::to_string(occ.range.endLine) + ":" + std::to_string(occ.range.endCol);
				auto it = seenOccIdx.find(key);
				if (it == seenOccIdx.end()) {
					seenOccIdx[key] = deduped.size();
					deduped.push_back(std::move(occ));
				} else if (occ.refKind == "declaration") {
					deduped[it->second].refKind = "declaration";
				}
			}
			snap->occurrences = std::move(deduped);
		}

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
