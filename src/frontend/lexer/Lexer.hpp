#ifndef LEXER_HPP
#define LEXER_HPP

#include "frontend/reflection/DiagnosticDetails.hpp"
#include "shared/Type.hpp"
#include "third_party/ankerl/unordered_dense.h"
#include <exception>
#include <optional>
#include <fstream>
#include <iostream>
#include <vector>

#define AUTOLANG_DEBUG_

inline void printDebug(std::string msg) {
#ifdef AUTOLANG_DEBUG
	std::cerr << msg << '\n';
#endif
}

inline void printDebug(long msg) {
#ifdef AUTOLANG_DEBUG
	std::cerr << msg << '\n';
#endif
}

namespace Autolang {

struct LibraryData;
struct ParserContext;

namespace Lexer {

enum TokenType : uint8_t {
	COMMENT_SINGLE_LINE,
	// ===== Literals =====
	NUMBER,
	STRING,
	IDENTIFIER,
	CHAR,

	START_COMMENT,

	// ===== Operators =====
	PLUS,
	PLUS_PLUS,
	MINUS,
	MINUS_MINUS,
	STAR,
	SLASH,
	PERCENT,
	EQUAL,
	PLUS_EQUAL,
	MINUS_EQUAL,
	STAR_EQUAL,
	SLASH_EQUAL,
	PERCENT_EQUAL,

	// ===== Comparisons =====
	EQEQ,
	NOTEQ,
	EQEQEQ,
	NOTEQEQ,
	LT,
	GT,
	LTE,
	GTE,

	// ===== Logical operators =====
	AND_AND,
	OR_OR,

	// ===== Delimiters =====
	LPAREN,
	RPAREN,
	LBRACE,
	RBRACE,
	LBRACKET,
	RBRACKET,
	COMMA,
	DOT,
	QMARK_DOT, //    ?. operator
	DOT_DOT,
	DOT_DOT_LT,
	SEMICOLON,
	COLON,
	COLON_COLON,
	QMARK, //   Question mark ?
	QMARK_QMARK,
	EXMARK,  //   Exclamation mark !
	AT_SIGN, // @

	// ===== Keywords =====
	IF,
	ELSE,
	WHILE,
	FOR,
	FUNC,
	RETURN,
	VAL,
	VAR,
	BREAK,
	CONTINUE,
	NOT,
	AND,
	OR,
	IN_,
	PUBLIC,
	PRIVATE,
	PROTECTED,
	CLASS,
	CONSTRUCTOR,
	STATIC,
	TRY,
	CATCH,
	FINALLY,
	THROW,
	EXTENDS,
	NATIVE,
#ifdef __EMSCRIPTEN__
	JS_OBJECT,
#elif __PYBIND11__
	PY_OBJECT,
#endif
	GO_OBJECT,
	HOST_OBJECT,
	OVERRIDE,
	NO_OVERRIDE,
	NO_CONSTRUCTOR,
	NO_EXTENDS,
	NATIVE_DATA,
	IMPORT,
	END_IMPORT,
	WAIT_INPUT,
	IS,
	NOT_IS,
	NOT_IN,
	SAFE_CAST,
	UNSAFE_CAST,
	LATEINIT,
	ENUM,
	SEMI_COLON,
	CONST,
	WHEN,
	MINUS_GT,
	TYPEALIAS,
	OPERATOR,
	IMPLICIT,
	DESCRIPTION,
	TO,
	JSON,

	// ===== Special =====
	NON_NULL,
	END_OF_FILE,
	INVALID
};

struct Token {
	uint32_t line = 0;
	uint32_t col = 1;
	uint32_t endLine = 0;
	uint32_t endCol = 1;
	LexerStringId indexData = 0;
	TokenType type = TokenType::INVALID;
	Token() {}
	Token(uint32_t line, TokenType type, LexerStringId indexData)
	    : line(line), col(1), endLine(line), endCol(1), indexData(indexData), type(type) {}
	Token(uint32_t line, TokenType type)
	    : line(line), col(1), endLine(line), endCol(1), indexData(0), type(type) {}
	Token(uint32_t line, uint32_t col, uint32_t endLine, uint32_t endCol, TokenType type, LexerStringId indexData = 0)
	    : line(line), col(col), endLine(endLine), endCol(endCol), indexData(indexData), type(type) {}
	std::string toString(ParserContext &context);
};

class LexerError : public std::exception {
  public:
	uint32_t line;
	uint32_t col = 1;
	uint32_t endLine = 0;
	uint32_t endCol = 1;
	std::string message;
	std::string hint;
	std::string code = "SYNTAX";
	DiagnosticDetails details;
	// Only the line is known: col 0 means "unknown" until the parser locates it
	// (see locateParserError); it is reported as column 1 otherwise.
	LexerError(uint32_t line, std::string msg, std::string hint = "", std::string code = "SYNTAX")
	    : line(line), col(0), endLine(line), endCol(0), message(std::move(msg)), hint(std::move(hint)), code(std::move(code)) {}
	LexerError(uint32_t line, uint32_t col, uint32_t endLine, uint32_t endCol, std::string msg, std::string hint = "", std::string code = "SYNTAX")
	    : line(line), col(col), endLine(endLine), endCol(endCol), message(std::move(msg)), hint(std::move(hint)), code(std::move(code)) {}
	const char *what() const noexcept override { return message.c_str(); }
};

inline uint32_t byteOffsetToCol(const char *line, uint32_t byteOffset) {
	if (!line) return 1;
	uint32_t col = 1;
	for (uint32_t k = 0; k < byteOffset; ++k) {
		unsigned char c = static_cast<unsigned char>(line[k]);
		if ((c & 0xC0) != 0x80) {
			col++;
		}
	}
	return col;
}

struct Estimate {
	uint32_t declaration = 0;
	uint32_t classes = 0;
	uint32_t functions = 0;
	uint32_t constructorNode = 0;
	// uint32_t ifNode = 0;
	// uint32_t whileNode = 0;
	// uint32_t returnNode = 0;
	// uint32_t setNode = 0;
	// uint32_t binaryNode = 0;
	// uint32_t tryCatchNode = 0;
	// uint32_t throwNode = 0;
};

// Phần cú pháp còn dang dở khi mã nguồn kết thúc giữa chừng
enum class UnfinishedKind : uint8_t {
	NONE,
	PAREN,
	BRACKET,
	STRING,
	TEMPLATE,
	COMMENT,
};

struct OpenBlock {
	uint32_t line = 0; // 1-based
	uint32_t col = 0;  // 1-based, code point
};

struct ClosedBlock {
	uint32_t line = 0;    // dòng của '{'
	uint32_t endLine = 0; // dòng của '}'
};

// Cấu trúc khối của một đoạn mã có thể chưa viết xong
struct BlockStructure {
	struct Bracket {
		UnfinishedKind kind; // NONE: khối '{'
		OpenBlock position;
	};
	std::vector<Bracket> brackets;
	std::vector<ClosedBlock> closedBlocks;
	std::vector<ClosedBlock> multiLineParens; // cặp '(' ... ')' đã đóng, nằm trên nhiều dòng
	uint32_t templateDepth = 0;
	UnfinishedKind unfinished = UnfinishedKind::NONE;
	uint32_t lastLine = 0; // dòng cuối cùng của mã
};

struct Context {
	ParserContext *mainContext;
	const char *line;
	size_t lineSize;
	size_t nextLinePosition = 0;
	size_t totalSize;
	uint32_t linePos;
	uint32_t pos;
	uint32_t absolutePos;
	std::vector<char> bracketStack;
	std::vector<Token> tokens;
	LibraryData *library;
	std::vector<Offset> *importOffset;

	bool hasError = false;

	// The innermost bracket that is still open at the end of the code. It is reported
	// when the parser runs out of code, unless it finds an error at an exact token
	std::optional<LexerError> unclosedBracket;

	// Khác nullptr khi chỉ quét cấu trúc khối (scanBlockStructure): dấu ngoặc được ghi
	// vào đây, lỗi từ vựng được bỏ qua để quét tiếp tới hết mã
	BlockStructure *structure = nullptr;

	Estimate estimate;
	Context() {
		tokens.reserve(256);
		bracketStack.reserve(16);
	}
	inline void refresh() {
		bracketStack.clear();
		tokens.clear();
		hasError = false;
		unclosedBracket.reset();
	}
};

inline bool isEndOfLine(Context &context, uint32_t i) { return i >= context.lineSize; }
bool nextLine(Context &context, const char *lines, uint32_t &i);
bool isOperator(char chr);
bool isKeyword(std::string_view name);
void loadFile(ParserContext *mainContext, LibraryData *library);
void load(ParserContext *mainContext, LibraryData *library,
          std::vector<Offset> *importOffset);
template <bool addLParen, bool isChar, bool isRawString>
// openQuote* is only given when continuing a string after an interpolation
void loadQuote(Context &context, uint32_t &i, uint32_t openQuoteLine = 0,
               uint32_t openQuoteCol = 0);
std::string loadIdentifier(Context &context, uint32_t &i);
std::string_view loadIdentifierView(Context &context, uint32_t &i);
std::string loadNumber(Context &context, uint32_t &i);
TokenType loadOp(Context &context, uint32_t &i);
bool loadNextTokenNoCloseBracket(Context &context, uint32_t &i);
void pushAndEnsureBracket(Context &context, uint32_t &i);
void pushIdentifier(Context &context, uint32_t &i);
uint32_t pushLexerString(Context &context, std::string &&str);
uint32_t pushLexerString(Context &context, std::string_view str);
uint32_t pushLexerString(Context &context, const char *str);
char getCloseBracket(char chr);
// Quét cấu trúc khối của mã có thể chưa viết xong. Không ghi chẩn đoán.
BlockStructure scanBlockStructure(ParserContext *mainContext, const std::string &path,
                                  const std::string &code);
// Quét phần `${...}` bắt đầu tại '{', chỉ dùng khi context.structure khác nullptr
void scanTemplate(Context &context, uint32_t &i);
// Ghi nhận chuỗi hoặc ký tự chưa đóng nếu mã kết thúc ngay trên dòng của nó
void noteUnfinishedLiteral(Context &context, bool atEndOfCode = false);

} // namespace Lexer
} // namespace Autolang

#endif