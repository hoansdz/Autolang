#ifndef AUTOLANG_TOOLING_FORMATTER_HPP
#define AUTOLANG_TOOLING_FORMATTER_HPP

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Autolang {
namespace Tooling {

struct FormatOptions {
	uint32_t indentSize = 4;
	bool useTabs = false;
	uint32_t lineWidth = 100;
	// "lf", "crlf", or "preserve"
	std::string newline = "lf";
	bool finalNewline = true;
};

struct FormatResult {
	std::string formatted;
	bool changed = false;
};

namespace FormatterDetail {

enum class TokKind : uint8_t {
	Word,
	Number,
	String,
	Char,
	LineComment,
	BlockComment,
	Operator,
	Punct,
	Newline,
	Other
};

struct RawToken {
	TokKind kind = TokKind::Other;
	std::string text;
	uint32_t line = 1;
	uint32_t blankLinesBefore = 0;
};

inline bool isIdentStart(unsigned char c) noexcept {
	return std::isalpha(c) || c == '_' || c >= 0x80;
}

inline bool isIdentPart(unsigned char c) noexcept {
	return std::isalnum(c) || c == '_' || c >= 0x80;
}

inline std::string detectNewline(std::string_view src) noexcept {
	for (size_t i = 0; i + 1 < src.size(); ++i) {
		if (src[i] == '\r' && src[i + 1] == '\n') return "\r\n";
		if (src[i] == '\n') return "\n";
	}
	return "\n";
}

inline std::string resolveNewline(std::string_view src, const FormatOptions &opts) {
	if (opts.newline == "crlf") return "\r\n";
	if (opts.newline == "preserve") return detectNewline(src);
	return "\n";
}

inline std::string makeIndent(int level, const FormatOptions &opts) {
	if (level <= 0) return "";
	if (opts.useTabs) return std::string(static_cast<size_t>(level), '\t');
	return std::string(static_cast<size_t>(level) * opts.indentSize, ' ');
}

// Tokenizes AutoLang source while preserving comments, strings, raw strings,
// escape sequences, and interpolation segments verbatim.
inline std::vector<RawToken> tokenize(std::string_view src) {
	std::vector<RawToken> out;
	size_t i = 0;
	uint32_t line = 1;
	const size_t n = src.size();

	while (i < n) {
		char c = src[i];
		if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
			++i;
			continue;
		}
		if (c == '\r' || c == '\n') {
			RawToken t;
			t.kind = TokKind::Newline;
			t.line = line;
			if (c == '\r' && i + 1 < n && src[i + 1] == '\n') {
				t.text = "\n";
				i += 2;
			} else {
				t.text = "\n";
				++i;
			}
			++line;
			out.push_back(std::move(t));
			continue;
		}

		// Line comment
		if (c == '/' && i + 1 < n && src[i + 1] == '/') {
			size_t start = i;
			i += 2;
			while (i < n && src[i] != '\n' && src[i] != '\r') ++i;
			out.push_back({TokKind::LineComment, std::string(src.substr(start, i - start)), line, 0});
			continue;
		}

		// Block comment (supports nested comments safely)
		if (c == '/' && i + 1 < n && src[i + 1] == '*') {
			size_t start = i;
			uint32_t startLine = line;
			i += 2;
			int depth = 1;
			while (i < n && depth > 0) {
				if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') {
					++depth;
					i += 2;
				} else if (src[i] == '*' && i + 1 < n && src[i + 1] == '/') {
					--depth;
					i += 2;
				} else {
					if (src[i] == '\n') ++line;
					else if (src[i] == '\r') {
						++line;
						if (i + 1 < n && src[i + 1] == '\n') ++i;
					}
					++i;
				}
			}
			out.push_back({TokKind::BlockComment, std::string(src.substr(start, i - start)), startLine, 0});
			continue;
		}

		// Triple-quoted string """..."""
		if (c == '"' && i + 2 < n && src[i + 1] == '"' && src[i + 2] == '"') {
			size_t start = i;
			uint32_t startLine = line;
			i += 3;
			while (i < n) {
				if (src[i] == '"' && i + 2 < n && src[i + 1] == '"' && src[i + 2] == '"') {
					i += 3;
					break;
				}
				if (src[i] == '\n') ++line;
				else if (src[i] == '\r') {
					++line;
					if (i + 1 < n && src[i + 1] == '\n') ++i;
				}
				++i;
			}
			out.push_back({TokKind::String, std::string(src.substr(start, i - start)), startLine, 0});
			continue;
		}

		// Double-quoted string (preserves escape sequences and ${...} verbatim)
		if (c == '"') {
			size_t start = i;
			uint32_t startLine = line;
			++i;
			int interpDepth = 0;
			while (i < n) {
				char ch = src[i];
				if (ch == '\\' && i + 1 < n) {
					if (src[i + 1] == '\n') ++line;
					i += 2;
					continue;
				}
				if (ch == '$' && i + 1 < n && src[i + 1] == '{') {
					++interpDepth;
					i += 2;
					continue;
				}
				if (interpDepth > 0) {
					if (ch == '{') ++interpDepth;
					else if (ch == '}') --interpDepth;
					else if (ch == '\n') ++line;
					++i;
					continue;
				}
				if (ch == '"') {
					++i;
					break;
				}
				if (ch == '\n') ++line;
				++i;
			}
			out.push_back({TokKind::String, std::string(src.substr(start, i - start)), startLine, 0});
			continue;
		}

		// Char literal
		if (c == '\'') {
			size_t start = i;
			uint32_t startLine = line;
			++i;
			while (i < n) {
				if (src[i] == '\\' && i + 1 < n) {
					i += 2;
					continue;
				}
				if (src[i] == '\'') {
					++i;
					break;
				}
				if (src[i] == '\n') break;
				++i;
			}
			out.push_back({TokKind::Char, std::string(src.substr(start, i - start)), startLine, 0});
			continue;
		}

		// Number literal (int, float, hex, binary, scientific notation)
		if (std::isdigit(static_cast<unsigned char>(c))) {
			size_t start = i;
			++i;
			while (i < n && (std::isalnum(static_cast<unsigned char>(src[i])) || src[i] == '_')) ++i;
			if (i + 1 < n && src[i] == '.' && std::isdigit(static_cast<unsigned char>(src[i + 1]))) {
				++i;
				while (i < n && (std::isdigit(static_cast<unsigned char>(src[i])) || src[i] == '_')) ++i;
				if (i < n && (src[i] == 'e' || src[i] == 'E')) {
					++i;
					if (i < n && (src[i] == '+' || src[i] == '-')) ++i;
					while (i < n && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
				}
			}
			if (i < n && (src[i] == 'f' || src[i] == 'F' || src[i] == 'L' || src[i] == 'l')) ++i;
			out.push_back({TokKind::Number, std::string(src.substr(start, i - start)), line, 0});
			continue;
		}

		// Identifier or keyword
		if (isIdentStart(static_cast<unsigned char>(c))) {
			size_t start = i;
			++i;
			while (i < n && isIdentPart(static_cast<unsigned char>(src[i]))) ++i;
			out.push_back({TokKind::Word, std::string(src.substr(start, i - start)), line, 0});
			continue;
		}

		// Multi-character operators (longest match first)
		std::string_view rem = src.substr(i);
		static constexpr std::string_view kMultiOps[] = {
			"===", "!==", "..<",
			"==", "!=", "<=", ">=", "&&", "||", "++", "--",
			"+=", "-=", "*=", "/=", "%=", "->", "?.", "?:", "??", "..", "::"
		};
		bool matched = false;
		for (std::string_view op : kMultiOps) {
			if (rem.size() >= op.size() && rem.substr(0, op.size()) == op) {
				out.push_back({TokKind::Operator, std::string(op), line, 0});
				i += op.size();
				matched = true;
				break;
			}
		}
		if (matched) continue;

		// Single-char punctuation / operator
		std::string single(1, c);
		if (c == '(' || c == ')' || c == '{' || c == '}' || c == '[' || c == ']' ||
		    c == ',' || c == ';' || c == ':' || c == '.' || c == '@') {
			out.push_back({TokKind::Punct, std::move(single), line, 0});
		} else {
			out.push_back({TokKind::Operator, std::move(single), line, 0});
		}
		++i;
	}
	return out;
}

inline bool isBinarySpacedOp(const std::string &t) noexcept {
	return t == "=" || t == "+=" || t == "-=" || t == "*=" || t == "/=" || t == "%=" ||
	       t == "==" || t == "!=" || t == "===" || t == "!==" ||
	       t == "<=" || t == ">=" || t == "&&" || t == "||" ||
	       t == "->" || t == "?:" || t == "??" || t == "+" || t == "*" || t == "/" || t == "%";
}

inline bool isKeywordRequiringSpaceBeforeParen(const std::string &w) noexcept {
	return w == "if" || w == "else" || w == "for" || w == "while" || w == "when" ||
	       w == "catch" || w == "return" || w == "throw";
}

inline bool isValueEnding(const RawToken &t) noexcept {
	if (t.kind == TokKind::Number || t.kind == TokKind::String || t.kind == TokKind::Char) return true;
	if (t.kind == TokKind::Word) {
		return t.text != "return" && t.text != "throw" && t.text != "if" && t.text != "else" &&
		       t.text != "while" && t.text != "for" && t.text != "when" && t.text != "val" &&
		       t.text != "var" && t.text != "let" && t.text != "fun" && t.text != "class" &&
		       t.text != "enum" && t.text != "typealias" && t.text != "in" && t.text != "is" &&
		       t.text != "as";
	}
	if (t.kind == TokKind::Punct) return t.text == ")" || t.text == "]" || t.text == "}";
	if (t.kind == TokKind::Operator) return t.text == "++" || t.text == "--" || t.text == "!" || t.text == "?";
	return false;
}

inline bool isProbablyUnary(const RawToken *prev) noexcept {
	if (!prev || prev->kind == TokKind::Newline) return true;
	if (prev->kind == TokKind::Operator) {
		return prev->text != "++" && prev->text != "--" && prev->text != "!" && prev->text != "?";
	}
	if (prev->kind == TokKind::Punct) {
		return prev->text == "(" || prev->text == "[" || prev->text == "{" ||
		       prev->text == "," || prev->text == ";" || prev->text == ":";
	}
	if (prev->kind == TokKind::Word) {
		return prev->text == "return" || prev->text == "throw" || prev->text == "if" ||
		       prev->text == "while" || prev->text == "when" || prev->text == "in" ||
		       prev->text == "is" || prev->text == "as";
	}
	return false;
}

// Detects whether `<` opens a generic argument/parameter list rather than a comparison.
inline bool isGenericAngleOpen(const std::vector<RawToken> &toks, size_t idx) noexcept {
	if (idx == 0) return false;
	const auto &prev = toks[idx - 1];
	if (prev.kind != TokKind::Word) return false;
	if (prev.text == "fun") return true;
	// Look ahead for matching `>` before `;`, `{`, `}`, `\n`
	int depth = 1;
	for (size_t j = idx + 1; j < toks.size(); ++j) {
		const auto &t = toks[j];
		if (t.kind == TokKind::Newline || t.text == ";" || t.text == "{" || t.text == "}") return false;
		if (t.kind == TokKind::Operator && t.text == "<") {
			++depth;
		} else if (t.kind == TokKind::Operator && t.text == ">") {
			--depth;
			if (depth == 0) {
				// Heuristic: uppercase start type name before `<` or followed by `(`, `:`, `,`, `)`, `=`, `?`
				bool upperType = !prev.text.empty() && std::isupper(static_cast<unsigned char>(prev.text[0]));
				if (upperType) return true;
				if (j + 1 < toks.size()) {
					const auto &after = toks[j + 1];
					if (after.text == "(" || after.text == ":" || after.text == "," ||
					    after.text == ")" || after.text == "?" || after.kind == TokKind::Newline) {
						return true;
					}
				}
				return false;
			}
		} else if (t.kind == TokKind::Operator &&
		           (t.text == "==" || t.text == "!=" || t.text == "&&" || t.text == "||" ||
		            t.text == "+" || t.text == "-" || t.text == "*" || t.text == "/")) {
			return false;
		}
	}
	return false;
}

inline bool needsSpaceBetween(const RawToken &prev, const RawToken &curr,
                              bool prevIsGenericAngle, bool currIsGenericOpen,
                              bool currIsGenericClose, bool prevIsUnary,
                              bool currIsUnary, bool isTrailingBangOrQmark) noexcept {
	if (prev.kind == TokKind::Newline || curr.kind == TokKind::Newline) return false;

	// Never put space before these
	if (curr.kind == TokKind::Punct && (curr.text == "," || curr.text == ";" ||
	                                    curr.text == ")" || curr.text == "]" ||
	                                    curr.text == ".")) {
		return false;
	}
	if (curr.kind == TokKind::Operator && (curr.text == "?." || curr.text == "++" || curr.text == "--")) {
		return false;
	}
	if (curr.text == ":" && prev.text != "?") return false; // `a: Int` (no space before `:`)
	if (curr.kind == TokKind::Operator && (curr.text == "?" || curr.text == "!") && isTrailingBangOrQmark) {
		return false;
	}
	if (currIsGenericOpen || currIsGenericClose) return false;

	// Never put space after these
	if (prev.kind == TokKind::Punct && (prev.text == "(" || prev.text == "[" ||
	                                    prev.text == "." || prev.text == "@")) {
		return false;
	}
	if (prev.kind == TokKind::Operator && prev.text == "?.") return false;
	if (prev.kind == TokKind::Operator && (prev.text == ".." || prev.text == "..<")) return false;
	if (curr.kind == TokKind::Operator && (curr.text == ".." || curr.text == "..<")) return false;
	if (prevIsUnary) return false;
	if (prevIsGenericAngle && prev.text == "<") return false;

	// Space before line/block comment
	if (curr.kind == TokKind::LineComment || curr.kind == TokKind::BlockComment) return true;
	if (prev.kind == TokKind::BlockComment) return true;

	// Space before `{`
	if (curr.text == "{") return prev.text != "{";
	// Space after `,`, `;`, `:`
	if (prev.kind == TokKind::Punct && (prev.text == "," || prev.text == ";" || prev.text == ":")) {
		return true;
	}
	// Space after `}` before keyword/else/catch/finally/word
	if (prev.text == "}" && curr.text != "}") return true;

	// Parentheses spacing
	if (curr.text == "(") {
		if (prev.kind == TokKind::Word && isKeywordRequiringSpaceBeforeParen(prev.text)) return true;
		if (prev.kind == TokKind::Operator && isBinarySpacedOp(prev.text)) return true;
		if (prev.kind == TokKind::Operator && (prev.text == "-" || prev.text == "<" || prev.text == ">")) return true;
		return false;
	}

	// Bracket indexing spacing `arr[0]`, `val a: Int[]`
	if (curr.text == "[") {
		if (prev.kind == TokKind::Operator && (isBinarySpacedOp(prev.text) || prev.text == "<" || prev.text == ">")) {
			return true;
		}
		if (prev.kind == TokKind::Word && (prev.text == "return" || prev.text == "in" || prev.text == "is")) {
			return true;
		}
		return false;
	}

	// Angle brackets for comparisons
	if (!currIsGenericOpen && curr.text == "<") return true;
	if (prev.text == "<" && !prevIsGenericAngle) return true;
	if (!currIsGenericClose && curr.text == ">") return true;
	if (prev.text == ">" && !prevIsGenericAngle) return true;

	// Binary spaced operators (check before unary minus so `a = -5` keeps space after `=`)
	if (isBinarySpacedOp(prev.text)) return true;
	if (curr.text == "-") {
		if (prev.kind == TokKind::Word &&
		    (prev.text == "return" || prev.text == "throw" || prev.text == "if" ||
		     prev.text == "while" || prev.text == "when" || prev.text == "in" ||
		     prev.text == "is" || prev.text == "as")) {
			return true;
		}
		return !currIsUnary;
	}
	if (prev.text == "-") return true;
	if (isBinarySpacedOp(curr.text)) return true;

	// Space between adjacent words/numbers (e.g., `val x`, `else if`)
	if ((prev.kind == TokKind::Word || prev.kind == TokKind::Number) &&
	    (curr.kind == TokKind::Word || curr.kind == TokKind::Number || curr.kind == TokKind::String ||
	     curr.kind == TokKind::Char || curr.kind == TokKind::Punct && curr.text == "@")) {
		return true;
	}
	if (prev.kind == TokKind::String || prev.kind == TokKind::Char) {
		return curr.kind == TokKind::Word || curr.kind == TokKind::Number ||
		       curr.kind == TokKind::String || curr.kind == TokKind::Char;
	}
	if (prev.text == ")" && (curr.kind == TokKind::Word || curr.kind == TokKind::Number)) return true;
	if (prev.text == "]" && (curr.kind == TokKind::Word || curr.kind == TokKind::Number)) return true;

	// Generic close `>` followed by identifier (e.g., `fun <T> foo()`)
	if (prev.text == ">" && prevIsGenericAngle &&
	    (curr.kind == TokKind::Word || curr.kind == TokKind::Number)) {
		return true;
	}

	// Trailing `!` or `?` followed by another identifier/operator
	if ((prev.text == "!" || prev.text == "?") &&
	    (curr.kind == TokKind::Word || curr.kind == TokKind::Number || curr.kind == TokKind::String)) {
		return true;
	}

	return false;
}

} // namespace FormatterDetail

inline FormatResult formatSource(std::string_view source, const FormatOptions &options = {}) {
	using namespace FormatterDetail;
	const std::string nl = resolveNewline(source, options);
	auto tokens = tokenize(source);

	// Group tokens by logical line while counting blank lines.
	struct LineItem {
		std::vector<RawToken> tokens;
		uint32_t blankLinesBefore = 0;
	};
	std::vector<LineItem> lines;
	uint32_t pendingBlanks = 0;
	LineItem current;
	bool hasAnyTokenOnLine = false;

	for (auto &tok : tokens) {
		if (tok.kind == TokKind::Newline) {
			if (hasAnyTokenOnLine) {
				current.blankLinesBefore = std::min<uint32_t>(pendingBlanks, 1);
				lines.push_back(std::move(current));
				current = LineItem{};
				hasAnyTokenOnLine = false;
				pendingBlanks = 0;
			} else if (!lines.empty()) {
				++pendingBlanks;
			}
		} else {
			current.tokens.push_back(std::move(tok));
			hasAnyTokenOnLine = true;
		}
	}
	if (hasAnyTokenOnLine) {
		current.blankLinesBefore = std::min<uint32_t>(pendingBlanks, 1);
		lines.push_back(std::move(current));
	}

	std::string out;
	out.reserve(source.size() + 64);

	int braceIndent = 0;
	int parenIndent = 0;

	for (size_t li = 0; li < lines.size(); ++li) {
		const auto &line = lines[li];
		if (line.tokens.empty()) continue;

		// Emit at most one blank line between logical lines.
		if (li > 0 && line.blankLinesBefore > 0) {
			out += nl;
		}

		// Calculate leading dedent for lines starting with closing delimiters.
		int leadingCloseBrace = 0;
		int leadingCloseParen = 0;
		for (const auto &t : line.tokens) {
			if (t.text == "}") ++leadingCloseBrace;
			else if (t.text == ")" || t.text == "]") ++leadingCloseParen;
			else break;
		}

		int effectiveIndent = std::max(0, braceIndent - leadingCloseBrace) +
		                      std::max(0, parenIndent - leadingCloseParen);
		out += makeIndent(effectiveIndent, options);

		// Track generic angle bracket nesting within the line.
		std::vector<bool> isGenericTok(line.tokens.size(), false);
		int genericDepth = 0;
		for (size_t ti = 0; ti < line.tokens.size(); ++ti) {
			const auto &t = line.tokens[ti];
			if (t.kind == TokKind::Operator && t.text == "<" &&
			    (genericDepth > 0 || isGenericAngleOpen(line.tokens, ti))) {
				isGenericTok[ti] = true;
				++genericDepth;
			} else if (t.kind == TokKind::Operator && t.text == ">" && genericDepth > 0) {
				isGenericTok[ti] = true;
				--genericDepth;
			}
		}

		// Emit line tokens with normalized spacing.
		for (size_t ti = 0; ti < line.tokens.size(); ++ti) {
			const auto &t = line.tokens[ti];
			if (ti > 0) {
				const auto &prev = line.tokens[ti - 1];
				const RawToken *prevPrev = (ti >= 2) ? &line.tokens[ti - 2] : nullptr;
				bool prevIsUnary = (prev.kind == TokKind::Operator &&
				                    (prev.text == "-" || prev.text == "!" || prev.text == "+") &&
				                    isProbablyUnary(prevPrev));
				bool currIsUnary = (t.kind == TokKind::Operator &&
				                    (t.text == "-" || t.text == "!" || t.text == "+") &&
				                    isProbablyUnary(&prev));
				bool isTrailingBangOrQmark =
				    (t.kind == TokKind::Operator && (t.text == "?" || t.text == "!") &&
				     !currIsUnary && isValueEnding(prev));
				bool currIsGenericOpen = isGenericTok[ti] && t.text == "<";
				bool currIsGenericClose = isGenericTok[ti] && t.text == ">";

				if (needsSpaceBetween(prev, t, isGenericTok[ti - 1], currIsGenericOpen,
				                      currIsGenericClose, prevIsUnary, currIsUnary,
				                      isTrailingBangOrQmark)) {
					out += ' ';
				}
			}
			out += t.text;
		}

		// Update indentation depth for subsequent lines.
		for (const auto &t : line.tokens) {
			if (t.kind == TokKind::Punct) {
				if (t.text == "{") ++braceIndent;
				else if (t.text == "}") braceIndent = std::max(0, braceIndent - 1);
				else if (t.text == "(" || t.text == "[") ++parenIndent;
				else if (t.text == ")" || t.text == "]") parenIndent = std::max(0, parenIndent - 1);
			}
		}

		if (li + 1 < lines.size()) {
			out += nl;
		}
	}

	if (!out.empty() && options.finalNewline) {
		if (nl.size() == 2) {
			if (out.size() < 2 || out[out.size() - 2] != '\r' || out[out.size() - 1] != '\n') {
				if (out.back() == '\n') out.pop_back();
				out += nl;
			}
		} else if (out.back() != '\n') {
			out += nl;
		}
	}

	FormatResult res;
	res.changed = (out != source);
	res.formatted = std::move(out);
	return res;
}

inline FormatResult formatRange(std::string_view source, uint32_t startLine,
                                uint32_t endLine, const FormatOptions &options = {}) {
	if (startLine == 0 || endLine == 0 || endLine < startLine) {
		return FormatResult{std::string(source), false};
	}

	auto splitLines = [](std::string_view text) {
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
	};

	const std::string nl = FormatterDetail::resolveNewline(source, options);
	auto origLines = splitLines(source);
	if (origLines.empty()) {
		return FormatResult{std::string(source), false};
	}

	uint32_t s = std::max<uint32_t>(1, startLine);
	uint32_t e = std::min<uint32_t>(static_cast<uint32_t>(origLines.size()), endLine);

	// Extract selected slice, preserve original leading indent depth from line s.
	std::string slice;
	std::string leadingIndent;
	for (char c : origLines[s - 1]) {
		if (c == ' ' || c == '\t') leadingIndent += c;
		else break;
	}

	for (uint32_t ln = s; ln <= e; ++ln) {
		slice += origLines[ln - 1];
		if (ln < e) slice += '\n';
	}

	FormatOptions sliceOpts = options;
	sliceOpts.finalNewline = false;
	sliceOpts.newline = "lf";
	auto formattedSlice = formatSource(slice, sliceOpts);
	auto newLines = splitLines(formattedSlice.formatted);

	std::string out;
	out.reserve(source.size() + 32);
	for (uint32_t ln = 1; ln < s; ++ln) {
		out += origLines[ln - 1];
		out += nl;
	}
	for (size_t k = 0; k < newLines.size(); ++k) {
		if (!newLines[k].empty()) out += leadingIndent;
		out += newLines[k];
		if (k + 1 < newLines.size() || e < origLines.size()) {
			out += nl;
		}
	}
	for (uint32_t ln = e + 1; ln <= origLines.size(); ++ln) {
		out += origLines[ln - 1];
		if (ln < origLines.size()) out += nl;
	}
	if (!source.empty() && source.back() == '\n') {
		out += nl;
	}

	FormatResult res;
	res.changed = (out != source);
	res.formatted = std::move(out);
	return res;
}

} // namespace Tooling
} // namespace Autolang

#endif
