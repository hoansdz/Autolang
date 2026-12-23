#ifndef LEXER_CPP
#define LEXER_CPP

#include "frontend/lexer/Lexer.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ParserContext.hpp"
#include <fstream>

#define ESTIMATE_CASE_ADD(op, val)                                             \
	case TokenType::op:                                                        \
		++context.estimate.val;                                                \
		break;

namespace Autolang {
namespace Lexer {

struct TransparentStringHash {
	using is_transparent = void;
	using is_avalanching = void;
	uint64_t operator()(std::string_view sv) const noexcept {
		return ankerl::unordered_dense::detail::wyhash::hash(sv.data(), sv.size());
	}
	uint64_t operator()(const std::string &s) const noexcept {
		return ankerl::unordered_dense::detail::wyhash::hash(s.data(), s.size());
	}
	uint64_t operator()(const char *s) const noexcept {
		return ankerl::unordered_dense::detail::wyhash::hash(s, std::strlen(s));
	}
};

static const ankerl::unordered_dense::map<std::string, TokenType, TransparentStringHash, std::equal_to<>> KEYWORDS = {
    {"to", TokenType::TO},
    {"var", TokenType::VAR},
    {"val", TokenType::VAL},
    {"let", TokenType::VAL},
    {"const", TokenType::VAL},
    {"not", TokenType::NOT},
    {"NOT", TokenType::NOT},
    {"while", TokenType::WHILE},
    {"if", TokenType::IF},
    {"else", TokenType::ELSE},
    {"and", TokenType::AND_AND},
    {"AND", TokenType::AND_AND},
    {"for", TokenType::FOR},
    {"in", TokenType::IN_},
    {"or", TokenType::OR_OR},
    {"OR", TokenType::OR_OR},
    {"fun", TokenType::FUNC},
    {"return", TokenType::RETURN},
    {"continue", TokenType::CONTINUE},
    {"break", TokenType::BREAK},
    {"try", TokenType::TRY},
    {"catch", TokenType::CATCH},
    {"finally", TokenType::FINALLY},
    {"throw", TokenType::THROW},
    {"class", TokenType::CLASS},
    {"static", TokenType::STATIC},
    {"private", TokenType::PRIVATE},
    {"public", TokenType::PUBLIC},
    {"protected", TokenType::PROTECTED},
    {"constructor", TokenType::CONSTRUCTOR},
    {"extends", TokenType::EXTENDS},
    {"native", TokenType::NATIVE},
#ifdef __EMSCRIPTEN__
    {"js_object", TokenType::JS_OBJECT},
#elif __PYBIND11__
    {"py_object", TokenType::PY_OBJECT},
#endif
    {"go_object", TokenType::GO_OBJECT},
    {"host_object", TokenType::HOST_OBJECT},
    {"override", TokenType::OVERRIDE},
    {"no_override", TokenType::NO_OVERRIDE},
    {"no_constructor", TokenType::NO_CONSTRUCTOR},
    {"no_extends", TokenType::NO_EXTENDS},
    {"native_data", TokenType::NATIVE_DATA},
    {"import", TokenType::IMPORT},
    {"is", TokenType::IS},
    {"as", TokenType::UNSAFE_CAST},
    {"wait_input", TokenType::WAIT_INPUT},
    {"lateinit", TokenType::LATEINIT},
    {"enum", TokenType::ENUM},
    {"when", TokenType::WHEN},
    {"typealias", TokenType::TYPEALIAS},
    {"operator", TokenType::OPERATOR},
    {"implicit", TokenType::IMPLICIT},
    {"description", TokenType::DESCRIPTION},
    {"json", TokenType::JSON},
    {"until", TokenType::DOT_DOT_LT},
};

void loadFile(ParserContext *mainContext, LibraryData *library) {
	std::ifstream file(library->path, std::ios::binary | std::ios::ate);
	if (!file.is_open()) {
		throw LexerError(0, "File " + library->path + " doesn't exists", "Verify file path and ensure source file exists");
	}
	library->flags |= LibraryFlags::IS_FILE;
	std::streamsize size = file.tellg();
	file.seekg(0, std::ios::beg);
	library->rawData.resize(size);
	file.read(library->rawData.data(), size);
	if (!file) {
		throw LexerError(0, "An error occurred while reading the file", "Check file permissions and read access");
	}
	file.close();
}

static uint32_t readUtf8CodePointLen(const char *line, size_t lineSize, uint32_t pos) {
	if (pos >= lineSize) return 0;
	unsigned char lead = static_cast<unsigned char>(line[pos]);
	uint32_t expected = 1;
	if ((lead & 0xE0) == 0xC0) expected = 2;
	else if ((lead & 0xF0) == 0xE0) expected = 3;
	else if ((lead & 0xF8) == 0xF0) expected = 4;
	else return 1; // Invalid continuation/lead byte: consume 1 byte safely

	if (pos + expected > lineSize) {
		return static_cast<uint32_t>(lineSize - pos);
	}
	for (uint32_t k = 1; k < expected; ++k) {
		if ((static_cast<unsigned char>(line[pos + k]) & 0xC0) != 0x80) {
			return k;
		}
	}
	return expected;
}

// Đọc một token; nếu gặp lỗi từ vựng thì bỏ qua đúng ký tự gây lỗi để đọc tiếp
static void loadNextTokenOrSkip(Context &context, uint32_t &i) {
	uint32_t before = i;
	try {
		loadNextTokenNoCloseBracket(context, i);
	} catch (const LexerError &err) {
		if (!context.structure) {
			context.mainContext->logError(err);
			context.hasError = true;
		}
		if (i == before && !isEndOfLine(context, i)) {
			unsigned char u = static_cast<unsigned char>(context.line[i]);
			if (u >= 0x80) {
				i += readUtf8CodePointLen(context.line, context.lineSize, i);
			} else {
				++i;
			}
		}
	}
}

void load(ParserContext *mainContext, LibraryData *library,
          std::vector<Offset> *importOffset) {
	auto &context = library->lexerContext;
	context.library = library;
	context.mainContext = mainContext;
	context.totalSize = library->rawData.size();
	context.absolutePos = 0;
	context.linePos = 0;
	context.lineSize = 0;
	context.nextLinePosition = 0;
	context.importOffset = importOffset;
	ParserContext::mode = library;
	uint32_t i = 0;
	while (nextLine(context, library->rawData.data(), i)) {
		while (!isEndOfLine(context, i)) {
			loadNextTokenOrSkip(context, i);
		}
	}
	context.tokens.emplace_back(context.linePos + 1, 1, context.linePos + 1, 1, TokenType::END_IMPORT);
}

// Phần dang dở nằm trong cùng, không tính khối '{'
static UnfinishedKind innermostUnfinished(const BlockStructure &structure) {
	for (size_t k = structure.brackets.size(); k-- > 0;) {
		if (structure.brackets[k].kind != UnfinishedKind::NONE) {
			return structure.brackets[k].kind;
		}
	}
	return UnfinishedKind::NONE;
}

static void openBracket(Context &context, uint32_t i, UnfinishedKind kind) {
	context.structure->brackets.push_back(
	    {kind, {context.linePos, byteOffsetToCol(context.line, i)}});
}

// Ngoặc đóng sai cặp không bao giờ được sửa bởi phần mã viết sau, nên các ngoặc tròn/vuông
// còn mở bên trong khối bị bỏ qua khi khối đó đóng; lỗi đã có checkScript báo
static void closeBracket(Context &context, UnfinishedKind kind) {
	auto &structure = *context.structure;
	auto &brackets = structure.brackets;
	for (size_t k = brackets.size(); k-- > 0;) {
		UnfinishedKind current = brackets[k].kind;
		bool isBrace = current == UnfinishedKind::NONE || current == UnfinishedKind::TEMPLATE;
		bool matched = kind == UnfinishedKind::NONE ? isBrace : current == kind;
		if (!matched) {
			if (isBrace) return;
			continue;
		}
		if (current == UnfinishedKind::NONE && structure.templateDepth == 0) {
			structure.closedBlocks.push_back({brackets[k].position.line, context.linePos});
		} else if (current == UnfinishedKind::TEMPLATE) {
			--structure.templateDepth;
		}
		brackets.resize(k);
		return;
	}
}

void scanTemplate(Context &context, uint32_t &i) {
	auto &structure = *context.structure;
	size_t base = structure.brackets.size();
	openBracket(context, i, UnfinishedKind::TEMPLATE);
	++structure.templateDepth;
	uint32_t startCol = byteOffsetToCol(context.line, i);
	context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::LPAREN);
	++i;
	do {
		while (!isEndOfLine(context, i)) {
			loadNextTokenOrSkip(context, i);
			if (structure.brackets.size() <= base) {
				context.tokens.emplace_back(context.linePos, 0, context.linePos, 0, TokenType::RPAREN);
				return;
			}
		}
	} while (nextLine(context, context.library->rawData.data(), i));
	if (structure.unfinished == UnfinishedKind::NONE) {
		structure.unfinished = innermostUnfinished(structure);
	}
	context.tokens.emplace_back(context.linePos, 0, context.linePos, 0, TokenType::RPAREN);
}

void noteUnfinishedLiteral(Context &context, bool atEndOfCode) {
	if (!context.structure || context.structure->unfinished != UnfinishedKind::NONE) {
		return;
	}
	if (atEndOfCode || context.absolutePos + context.lineSize >= context.totalSize) {
		context.structure->unfinished = UnfinishedKind::STRING;
	}
}

BlockStructure scanBlockStructure(ParserContext *mainContext, const std::string &path,
                                  const std::string &code) {
	BlockStructure structure;
	LibraryData library(path, 0);
	library.rawData = code;
	library.lexerContext.structure = &structure;
	std::vector<Offset> importOffset;
	LibraryData *previousMode = ParserContext::mode;
	size_t diagnosticCount = mainContext->diagnostics.size();
	load(mainContext, &library, &importOffset);
	// Cảnh báo từ vựng sẽ được lần kiểm tra thật ghi lại
	mainContext->diagnostics.resize(diagnosticCount);
	ParserContext::mode = previousMode;
	structure.lastLine = library.lexerContext.linePos;
	if (structure.unfinished == UnfinishedKind::NONE) {
		structure.unfinished = innermostUnfinished(structure);
	}
	return structure;
}

bool loadNextTokenNoCloseBracket(Context &context, uint32_t &i) {
	char chr = context.line[i];
	unsigned char uchr = static_cast<unsigned char>(chr);
	if (std::isblank(uchr) || uchr < 32) {
		++i;
		return true;
	}
	if (uchr >= 0x80) {
		// Consume full UTF-8 code point sequence (do not split multi-byte UTF-8)
		uint32_t startByte = i;
		uint32_t cpLen = readUtf8CodePointLen(context.line, context.lineSize, i);
		std::string badUtf8(context.line + startByte, cpLen);
		uint32_t startCol = byteOffsetToCol(context.line, startByte);
		i += cpLen;
		uint32_t endCol = byteOffsetToCol(context.line, i);
		throw LexerError(
		    context.linePos, startCol, context.linePos, endCol,
		    "Unsupported non-ASCII character: '" + badUtf8 + "'",
		    "Identifiers and tokens must use ASCII characters outside strings and comments");
	}
	if (uchr == 127) {
		uint32_t startCol = byteOffsetToCol(context.line, i);
		++i;
		throw LexerError(
		    context.linePos, startCol, context.linePos, startCol + 1,
		    "Unknown character: ASCII value 127",
		    "Remove or replace invalid character");
	}
	if (std::isalpha(uchr) || chr == '_') {
		context.pos = i;
		++i;
		pushIdentifier(context, i);
		return true;
	}
	if (std::isdigit(uchr)) {
		context.pos = i;
		++i;
		auto numStr = pushLexerString(context, loadNumber(context, i));
		uint32_t startCol = byteOffsetToCol(context.line, context.pos);
		uint32_t endCol = byteOffsetToCol(context.line, i);
		context.tokens.emplace_back(
		    context.linePos, startCol, context.linePos, endCol, TokenType::NUMBER,
		    numStr);
		return true;
	}
	if (context.structure) {
		switch (chr) {
			case '(':
				openBracket(context, i++, UnfinishedKind::PAREN);
				return true;
			case '[':
				openBracket(context, i++, UnfinishedKind::BRACKET);
				return true;
			case '{':
				openBracket(context, i++, UnfinishedKind::NONE);
				return true;
			case ')':
				closeBracket(context, UnfinishedKind::PAREN);
				++i;
				return true;
			case ']':
				closeBracket(context, UnfinishedKind::BRACKET);
				++i;
				return true;
			case '}':
				closeBracket(context, UnfinishedKind::NONE);
				++i;
				return true;
			default:
				break;
		}
	}
	switch (chr) {
		case '@': {
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::AT_SIGN);
			++i;
			return true;
		}
		case '\"': {
			context.pos = i + 1;
			++i;
			if (!isEndOfLine(context, i + 1) && context.line[i] == '\"' &&
			    context.line[i + 1] == '\"') {
				i += 2;
				loadQuote<true, false, true>(context, i);
			} else {
				loadQuote<true, false, false>(context, i);
			}

			return true;
		}
		case '\'': {
			context.pos = i + 1;
			++i;
			loadQuote<true, true, false>(context, i);
			return true;
		}
		case '(':
		case '{':
		case '[': {
			pushAndEnsureBracket(context, i);
			return true;
		}
		case ')': {
			if (context.bracketStack.empty() ||
			    context.bracketStack.back() != '(')
				throw LexerError(context.linePos, byteOffsetToCol(context.line, i), context.linePos, byteOffsetToCol(context.line, i) + 1,
				                 "Unexpected ')', you must use '(' before", "Remove extra ')' or add matching '(' before");
			context.bracketStack.pop_back();
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::RPAREN);
			// ++i;
			return false;
		}
		case ']': {
			if (context.bracketStack.empty() ||
			    context.bracketStack.back() != '[')
				throw LexerError(context.linePos, byteOffsetToCol(context.line, i), context.linePos, byteOffsetToCol(context.line, i) + 1,
				                 "Unexpected ']', you must use '[' before", "Remove extra ']' or add matching '[' before");
			context.bracketStack.pop_back();
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::RBRACKET);
			// ++i;
			return false;
		}
		case '}': {
			if (context.bracketStack.empty() ||
			    context.bracketStack.back() != '{')
				throw LexerError(context.linePos, byteOffsetToCol(context.line, i), context.linePos, byteOffsetToCol(context.line, i) + 1,
				                 "Unexpected '}', you must use '{' before", "Remove extra '}' or add matching '{' before");
			context.bracketStack.pop_back();
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::RBRACE);
			// ++i;
			return false;
		}
		case ',': {
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::COMMA);
			++i;
			return true;
		}
		case ':': {
			uint32_t startCol = byteOffsetToCol(context.line, i);
			if (!isEndOfLine(context, i + 1) && context.line[i + 1] == ':') {
				context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 2, TokenType::COLON_COLON);
				i += 2;
				return true;
			}
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::COLON);
			++i;
			return true;
		}
		case ';': {
			uint32_t startCol = byteOffsetToCol(context.line, i);
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::SEMI_COLON);
			++i;
			return true;
		}
	}

	if (isOperator(chr)) {
		uint32_t startByte = i;
		auto op = loadOp(context, i);
		switch (op) {
			// ESTIMATE_CASE_ADD(EQUAL, setNode)
			// ESTIMATE_CASE_ADD(PLUS_EQUAL, setNode)
			// ESTIMATE_CASE_ADD(MINUS_EQUAL, setNode)
			// ESTIMATE_CASE_ADD(STAR_EQUAL, setNode)
			// ESTIMATE_CASE_ADD(SLASH_EQUAL, setNode)
			case TokenType::COMMENT_SINGLE_LINE: {
				while (!isEndOfLine(context, i)) {
					++i;
				}
				nextLine(context, context.library->rawData.data(), i);
				return true;
			}
			case TokenType::START_COMMENT: {
			start:;
				uint32_t firstLine = context.linePos;
				while (!isEndOfLine(context, i)) {
					if (context.line[i++] != '*')
						continue;
					if (isEndOfLine(context, i))
						break;
					if (context.line[i++] != '/')
						continue;
					goto end;
				}
				if (!nextLine(context, context.library->rawData.data(), i)) {
					if (context.structure) {
						context.structure->unfinished = UnfinishedKind::COMMENT;
					}
					throw LexerError(firstLine, "Cannot find */", "Close multi-line comment with '*/'");
				}
				goto start;
			end:;
				return true;
			}
			default:
				break;
		}
		uint32_t startCol = byteOffsetToCol(context.line, startByte);
		uint32_t endCol = byteOffsetToCol(context.line, i);
		context.tokens.emplace_back(context.linePos, startCol, context.linePos, endCol, op);
		return true;
	}
	throw LexerError(
	    context.linePos, byteOffsetToCol(context.line, i), context.linePos, byteOffsetToCol(context.line, i) + 1,
	    std::string("Unknown character: '") + chr +
	        "' - ASCII value: " + std::to_string(static_cast<int>(chr)) +
	        "", "Remove or replace invalid character");
}

void pushAndEnsureBracket(Context &context, uint32_t &i) {
	char chr = context.line[i];
	uint32_t startCol = byteOffsetToCol(context.line, i);
	switch (chr) {
		case '(':
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::LPAREN);
			break;
		case '{':
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::LBRACE);
			break;
		case '[': {
			context.tokens.emplace_back(context.linePos, startCol, context.linePos, startCol + 1, TokenType::LBRACKET);
			break;
		}
	}
	context.bracketStack.push_back(chr);
	++i;
start:;
	uint32_t firstLine = context.linePos;
	while (!isEndOfLine(context, i)) {
		if (loadNextTokenNoCloseBracket(context, i))
			continue;
		++i;
		return;
	}
	if (!nextLine(context, context.library->rawData.data(), i)) {
		if (context.mainContext && context.mainContext->autoCloseBracketsOnEof) {
			if (!context.bracketStack.empty() && context.bracketStack.back() == chr) {
				context.bracketStack.pop_back();
			}
			return;
		}
		throw LexerError(firstLine, std::string("Expected '") +
		                                getCloseBracket(chr) +
		                                "' but not found", std::string("Close bracket with '") +
		                                getCloseBracket(chr) + "'");
	}
	goto start;
}

TokenType loadOp(Context &context, uint32_t &i) {
	char first = context.line[i++];
	switch (first) {
		case '+':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == '+') { ++i; return TokenType::PLUS_PLUS; }
				if (context.line[i] == '=') { ++i; return TokenType::PLUS_EQUAL; }
			}
			return TokenType::PLUS;
		case '-':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == '-') { ++i; return TokenType::MINUS_MINUS; }
				if (context.line[i] == '=') { ++i; return TokenType::MINUS_EQUAL; }
				if (context.line[i] == '>') { ++i; return TokenType::MINUS_GT; }
			}
			return TokenType::MINUS;
		case '*':
			if (!isEndOfLine(context, i) && context.line[i] == '=') {
				++i; return TokenType::STAR_EQUAL;
			}
			return TokenType::STAR;
		case '/':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == '/') { ++i; return TokenType::COMMENT_SINGLE_LINE; }
				if (context.line[i] == '*') { ++i; return TokenType::START_COMMENT; }
				if (context.line[i] == '=') { ++i; return TokenType::SLASH_EQUAL; }
			}
			return TokenType::SLASH;
		case '%':
			if (!isEndOfLine(context, i) && context.line[i] == '=') {
				++i; return TokenType::PERCENT_EQUAL;
			}
			return TokenType::PERCENT;
		case '=':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == '=') {
					++i;
					if (!isEndOfLine(context, i) && context.line[i] == '=') {
						++i; return TokenType::EQEQEQ;
					}
					return TokenType::EQEQ;
				}
				if (context.line[i] == '>') { ++i; return TokenType::MINUS_GT; }
			}
			return TokenType::EQUAL;
		case '!':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == 'i' && !isEndOfLine(context, i + 1)) {
					if (context.line[i + 1] == 's' && (isEndOfLine(context, i + 2) || (!std::isalnum((unsigned char)context.line[i + 2]) && context.line[i + 2] != '_'))) {
						i += 2;
						return TokenType::NOT_IS;
					}
					if (context.line[i + 1] == 'n' && (isEndOfLine(context, i + 2) || (!std::isalnum((unsigned char)context.line[i + 2]) && context.line[i + 2] != '_'))) {
						i += 2;
						return TokenType::NOT_IN;
					}
				}
				if (context.line[i] == '=') {
					++i;
					if (!isEndOfLine(context, i) && context.line[i] == '=') {
						++i; return TokenType::NOTEQEQ;
					}
					return TokenType::NOTEQ;
				}
			}
			return TokenType::EXMARK;
		case '<':
			if (!isEndOfLine(context, i) && context.line[i] == '=') {
				++i; return TokenType::LTE;
			}
			return TokenType::LT;
		case '>':
			if (!isEndOfLine(context, i) && context.line[i] == '=') {
				++i; return TokenType::GTE;
			}
			return TokenType::GT;
		case '&':
			if (!isEndOfLine(context, i) && context.line[i] == '&') {
				++i; return TokenType::AND_AND;
			}
			return TokenType::AND;
		case '|':
			if (!isEndOfLine(context, i) && context.line[i] == '|') {
				++i; return TokenType::OR_OR;
			}
			return TokenType::OR;
		case '?':
			if (!isEndOfLine(context, i)) {
				if (context.line[i] == '.') { ++i; return TokenType::QMARK_DOT; }
				if (context.line[i] == '?') { ++i; return TokenType::QMARK_QMARK; }
				if (context.line[i] == ':') { ++i; return TokenType::QMARK_QMARK; }
			}
			return TokenType::QMARK;
		case '.':
			if (!isEndOfLine(context, i) && context.line[i] == '.') {
				++i;
				if (!isEndOfLine(context, i) && context.line[i] == '<') {
					++i; return TokenType::DOT_DOT_LT;
				}
				return TokenType::DOT_DOT;
			}
			return TokenType::DOT;
		case ':':
			if (!isEndOfLine(context, i) && context.line[i] == ':') {
				++i; return TokenType::COLON_COLON;
			}
			return TokenType::COLON;
		default:
			throw LexerError(context.linePos, byteOffsetToCol(context.line, i - 1), context.linePos, byteOffsetToCol(context.line, i),
			                 std::string("Cannot find operator: ") + first + "", "Check operator syntax");
	}
}

void pushIdentifier(Context &context, uint32_t &i) {
	std::string_view identifier = loadIdentifierView(context, i);
	uint32_t startCol = byteOffsetToCol(context.line, context.pos);
	uint32_t endCol = byteOffsetToCol(context.line, i);
	auto it = KEYWORDS.find(identifier);
	if (it == KEYWORDS.end()) {
		context.tokens.emplace_back(
		    context.linePos, startCol, context.linePos, endCol, TokenType::IDENTIFIER,
		    pushLexerString(context, identifier));
		return;
	}
	switch (it->second) {
		case TokenType::NOT:
		case TokenType::TO: {
			context.tokens.emplace_back(
			    context.linePos, startCol, context.linePos, endCol, it->second,
			    pushLexerString(context, identifier));
			return;
		}
		case TokenType::VAL: {
			if (identifier == "let") {
				context.tokens.emplace_back(
				    context.linePos, startCol, context.linePos, endCol, it->second,
				    pushLexerString(context, identifier));
				return;
			}
			++context.estimate.declaration;
			break;
		}
		ESTIMATE_CASE_ADD(VAR, declaration)
		// ESTIMATE_CASE_ADD(IF, ifNode)
		// ESTIMATE_CASE_ADD(WHILE, whileNode)
		// ESTIMATE_CASE_ADD(RETURN, returnNode)
		// ESTIMATE_CASE_ADD(TRY, tryCatchNode)
		// ESTIMATE_CASE_ADD(THROW, throwNode)
		case TokenType::UNSAFE_CAST: {
			if (!isEndOfLine(context, i)) {
				if (context.line[i] != '?') {
					break;
				}
				++i;
				uint32_t safeEndCol = byteOffsetToCol(context.line, i);
				context.tokens.emplace_back(context.linePos, startCol, context.linePos, safeEndCol, SAFE_CAST);
				return;
			}
			break;
		}
		case TokenType::DESCRIPTION:
		case TokenType::JSON:
		case TokenType::GO_OBJECT:
		case TokenType::HOST_OBJECT: {
			if (context.tokens.empty() ||
			    context.tokens.back().type != TokenType::AT_SIGN) {
				context.tokens.emplace_back(
				    context.linePos, startCol, context.linePos, endCol, TokenType::IDENTIFIER,
				    pushLexerString(context, identifier));
				return;
			}
			break;
		}
		case TokenType::IMPORT: {
			if (context.tokens.empty() ||
			    context.tokens.back().type != TokenType::AT_SIGN) {
				if (!context.mainContext || !context.mainContext->ignoreForeignImports) {
					throw LexerError(context.linePos, startCol, context.linePos, endCol,
					                 "import must have @ in prefix", "Write '@import' instead of 'import'");
				}
				size_t start = i;
				while (start < context.lineSize && (context.line[start] == ' ' || context.line[start] == '\t')) {
					start++;
				}
				size_t end = start;
				while (end < context.lineSize && context.line[end] != ';' && context.line[end] != '\r' && context.line[end] != '\n') {
					end++;
				}
				std::string restOfLine = std::string(context.line + start, end - start);
				while (!restOfLine.empty() && (restOfLine.back() == ' ' || restOfLine.back() == '\t')) {
					restOfLine.pop_back();
				}
				std::string fullImport = "import" + (restOfLine.empty() ? "" : " " + restOfLine);
				if (context.mainContext) {
					context.mainContext->warning(context.linePos,
					    "Foreign import statement '" + fullImport + "' is ignored. AutoLang uses '@import(\"path\")' to import modules.");
				}
				i = (end < context.lineSize && context.line[end] == ';') ? (uint32_t)(end + 1) : (uint32_t)context.lineSize;
				return;
			}
			// if (!context.mode->allowImportOtherFile) {
			// 	throw LexerError(context.linePos, "@import isn't allowed here");
			// }
			if (!context.bracketStack.empty()) {
				throw LexerError(context.linePos, startCol, context.linePos, endCol,
				                 "@import is only allowed at file scope", "Move @import statement to the top of the file outside any function or class");
			}
			context.importOffset->push_back(context.tokens.size());
			break;
		}

		// ESTIMATE_CASE_ADD(PLUS, binaryNode)
		// ESTIMATE_CASE_ADD(MINUS, binaryNode)
		// ESTIMATE_CASE_ADD(STAR, binaryNode)
		// ESTIMATE_CASE_ADD(SLASH, binaryNode)
		// ESTIMATE_CASE_ADD(PERCENT, binaryNode)
		// ESTIMATE_CASE_ADD(LT, binaryNode)
		// ESTIMATE_CASE_ADD(GT, binaryNode)
		// ESTIMATE_CASE_ADD(LTE, binaryNode)
		// ESTIMATE_CASE_ADD(GTE, binaryNode)
		// ESTIMATE_CASE_ADD(EQEQ, binaryNode)
		// ESTIMATE_CASE_ADD(NOTEQ, binaryNode)
		// ESTIMATE_CASE_ADD(EQEQEQ, binaryNode)
		// ESTIMATE_CASE_ADD(NOTEQEQ, binaryNode)
		// ESTIMATE_CASE_ADD(AND_AND, binaryNode)
		// ESTIMATE_CASE_ADD(OR_OR, binaryNode)
		// ESTIMATE_CASE_ADD(AND, binaryNode)
		// ESTIMATE_CASE_ADD(OR, binaryNode)
		default:
			break;
	}
	context.tokens.emplace_back(context.linePos, startCol, context.linePos, endCol, it->second);
}

std::string_view loadIdentifierView(Context &context, uint32_t &i) {
	for (; !isEndOfLine(context, i); ++i) {
		char chr = context.line[i];
		if (std::isblank(static_cast<unsigned char>(chr)))
			break;
		if (std::isalnum(static_cast<unsigned char>(chr)) || chr == '_') {
			continue;
		}
		break;
	}
	return std::string_view(context.line + context.pos, i - context.pos);
}

std::string loadIdentifier(Context &context, uint32_t &i) {
	return std::string(loadIdentifierView(context, i));
}

bool isOperator(char chr) {
	switch (chr) {
		case '?':
		case '&':
		case '|':
		case '.':
		case '+':
		case '-':
		case '*':
		case '/':
		case '%':
		case '!':
		case '=':
		case '<':
		case '>':
		case ':': {
			return true;
		}
		default:
			return false;
	}
}

bool isKeyword(std::string_view name) {
	return KEYWORDS.find(name) != KEYWORDS.end();
}

uint32_t pushLexerString(Context &context, std::string_view str) {
	auto it = context.mainContext->lexerStringMap.find(str);
	if (it == context.mainContext->lexerStringMap.end()) {
		uint32_t id = static_cast<uint32_t>(context.mainContext->lexerString.size());
		std::string_view arenaStr = context.mainContext->stringArena.allocateView(str);
		context.mainContext->lexerStringMap[arenaStr] = id;
		context.mainContext->lexerString.push_back(arenaStr);
		return id;
	}
	return it->second;
}

uint32_t pushLexerString(Context &context, std::string &&str) {
	return pushLexerString(context, std::string_view(str));
}

uint32_t pushLexerString(Context &context, const char *str) {
	return pushLexerString(context, std::string_view(str));
}

bool nextLine(Context &context, const char *lines, uint32_t &i) {
	context.absolutePos = context.nextLinePosition;
	if (context.absolutePos >= context.totalSize)
		return false;
	context.line = lines + context.absolutePos;
	context.lineSize = 0;
	i = 0;
	++context.linePos;
	while (context.absolutePos + context.lineSize < context.totalSize) {
		switch (context.line[context.lineSize]) {
			case '\n':
				context.nextLinePosition =
				    context.absolutePos + context.lineSize + 1;
				goto out;
			case '\r':
				if (context.absolutePos + context.lineSize + 1 <
				        context.totalSize &&
				    context.line[context.lineSize + 1] == '\n') {
					context.nextLinePosition =
					    context.absolutePos + context.lineSize + 2;
				} else {
					context.nextLinePosition =
					    context.absolutePos + context.lineSize + 1;
				}
				goto out;
		}
		++context.lineSize;
	}
	if (context.absolutePos + context.lineSize >= context.totalSize) {
		context.nextLinePosition = context.totalSize;
	}
out:;
	// printDebug(context.nextLinePosition);
	// printDebug(std::to_string(context.linePos)+ ", " +
	// std::to_string(context.absolutePos) + "] " +
	// std::to_string(context.lineSize) + "} " + std::string(context.line,
	// context.lineSize));
	return true;
}

char getCloseBracket(char chr) {
	switch (chr) {
		case '(':
			return ')';
		case '[':
			return ']';
		case '{':
			return '}';
		case '<':
			return '>';
	}
	return '\0';
}

} // namespace Lexer
} // namespace Autolang
#endif