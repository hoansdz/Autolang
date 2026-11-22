	#ifndef DEBUGGER_HPP
#define DEBUGGER_HPP

#include "frontend/parser/node/CreateFuncNode.hpp"
#include "frontend/parser/node/CreateNode.hpp"
#include "frontend/parser/node/Node.hpp"
#include "shared/DefaultClass.hpp"
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace Autolang {

struct ParserContext;
struct ClassInfo;

struct ParserError : Autolang::Lexer::LexerError {
	ParserError(uint32_t line, std::string msg, std::string hint = "", std::string code = "")
	    : Autolang::Lexer::LexerError(line, std::move(msg), std::move(hint), std::move(code)) {}
	ParserError(uint32_t line, uint32_t col, uint32_t endLine, uint32_t endCol,
	            std::string msg, std::string hint = "", std::string code = "")
	    : Autolang::Lexer::LexerError(line, col, endLine, endCol, std::move(msg), std::move(hint), std::move(code)) {}
	ParserError(const Lexer::Token &tok, std::string msg, std::string hint = "", std::string code = "")
	    : Autolang::Lexer::LexerError(tok.line, tok.col ? tok.col : 1, tok.endLine ? tok.endLine : tok.line,
	                                  tok.endCol ? tok.endCol : (tok.col ? tok.col + 1 : 2),
	                                  std::move(msg), std::move(hint), std::move(code)) {}
};

inline void lexerData(in_func, ACompiler &compiler, LibraryData *library,
                      std::vector<Offset> *importOffset) {
	// auto startLexer = std::chrono::high_resolution_clock::now();
	Lexer::load(&context, library, importOffset);
	// auto lexerTime = std::chrono::high_resolution_clock::now();
	// auto total = std::chrono::duration_cast<std::chrono::milliseconds>(
	//                  lexerTime - startLexer)
	//                  .count();
	// std::cerr << "Lexer file " << library->path << " in  " << total << "
	// ms\n";
}
LibraryData *loadImport(in_func, LibraryData *currentLibrary,
                        std::vector<Lexer::Token> &tokens, ACompiler &compiler,
                        size_t i);
void estimate(in_func, Lexer::Context &lexerContext);
void freeData(in_func);
template <bool isLazy>
ClassId loadClassGenerics(in_func, std::string &name,
                          ClassDeclaration *classDeclaration);
void loadFunctionGenerics(in_func, std::string &name,
                          ClassDeclaration *classDeclaration);
void loadMemberFunctionGenerics(in_func, ClassId callerClassId,
                                const std::string &name,
                                ClassDeclaration *classDeclaration,
                                LexerStringId baseNameId);
GenericData *loadGenericParameters(in_func, size_t &i);
void resetClassDeclTree(ClassDeclaration *decl);
void ensureNoKeyword(in_func, size_t &i);
void ensureNoAnnotations(in_func, size_t &i);
Lexer::TokenType getAndEnsureOneAccessModifier(in_func, size_t &i);
void ensureEndline(in_func, size_t &i);
ExprNode *loadLine(in_func, size_t &i);
template <bool hasParams = true>
CreateClosureNode *loadClosure(in_func, size_t &i);
template <bool trailingComma = false>
std::vector<HasClassIdNode *>
loadListArgument(in_func, size_t &i,
                 std::vector<LexerStringId> *argumentNames = nullptr);
template <Lexer::TokenType closeBracket = Lexer::TokenType::RPAREN,
          bool mustHaveColon = true, bool allowDefaultValue = true>
Parameter *loadListDeclaration(in_func, size_t &i, bool allowVar = false);
std::vector<ClassDeclaration *> loadListClassDeclaration(in_func, size_t &i,
                                                         uint32_t line,
                                                         bool allowReturnVoid,
                                                         bool &isGeneric);
ClassDeclaration *loadClassDeclaration(in_func, size_t &i, uint32_t line,
                                       bool allowReturnVoid,
                                       bool allowArrow = true);
bool hasArrowAtCurrentBraceLevel(const std::vector<Lexer::Token> &tokens,
                                 size_t start);
bool hasItIdentifierAtCurrentBraceLevel(const ParserContext &context,
                                       const std::vector<Lexer::Token> &tokens,
                                       size_t start);
void loadListGenericDeclarationType(in_func, size_t &i, uint32_t line,
                                    bool allowReturnVoid,
                                    std::vector<ClassDeclaration *> &inputVecs,
                                    bool &isGeneric);
HasClassIdNode *inferenceNodeFromLBrace(in_func, size_t &i,
                                        NodeType canBeNodeType);
HasClassIdNode *loadSet(in_func, size_t &i, HasClassIdNode *firstExpression);
HasClassIdNode *loadMap(in_func, size_t &i, HasClassIdNode *firstExpression);
void loadTypealias(in_func, size_t &i);
HasClassIdNode *parsePrimary(in_func, size_t &i);
HasClassIdNode *loadExpression(in_func, int minPrecedence, size_t &i);
void loadEnum(in_func, size_t &i);
HasClassIdNode *loadDeclaration(in_func, size_t &i);
HasClassIdNode *parsePrimary(in_func, size_t &i);
HasClassIdNode *loadIdentifier(in_func, size_t &i, bool allowAddThis = true);
bool nextTokenIfMarkNonNull(in_func, size_t &i);
void loadAnnotations(in_func, size_t &i);
template <bool loadedLBrace>
bool loadBody(in_func, SmallVector<ExprNode *, 8> &nodes, size_t &i,
              bool createScope = true, BlockNode *block = nullptr);
IfNode *loadIf(in_func, size_t &i, bool mustReturnValue);
HasClassIdNode *loadWhen(in_func, size_t &i, bool mustReturnValue);
ExprNode *loadFor(in_func, size_t &i);
WhileNode *loadWhile(in_func, size_t &i);
TryCatchNode *loadTryCatch(in_func, size_t &i, bool mustReturnValue = false);
ThrowNode *loadThrow(in_func, size_t &i);
CreateFuncNode *loadFunc(in_func, size_t &i);
void loadConstructor(in_func, size_t &i);
void loadConstructorBody(in_func, size_t &i, uint32_t firstLine,
                         uint32_t functionFlags, AClass *clazz,
                         ClassInfo *classInfo);
CreateClassNode *loadClass(in_func, size_t &i);
// void loadClassInit(in_func, size_t& i);
ReturnNode *loadReturn(in_func, size_t &i);
ConstValueNode *loadNumber(in_func, size_t &i);
HasClassIdNode *findIdentifierNode(in_func, size_t &i, LexerStringId nameId,
                                   bool nullable);
HasClassIdNode *findVarNode(in_func, size_t &i, LexerStringId nameId,
                            bool nullable);
ConstValueNode *findConstValueNode(in_func, size_t &i, LexerStringId nameId);
bool addThisToClosure(in_func, size_t &i);
char getOpenBracket(Lexer::TokenType type);
bool isCloseBracket(char openBracket, Lexer::TokenType closeBracket);
int getPrecedence(Lexer::TokenType type);

inline bool expect(Lexer::Token *token, Lexer::TokenType type) {
	return token->type == type;
}

inline bool expectSameLine(Lexer::Token *token, Lexer::TokenType type,
                           uint32_t line) {
	return token->type == type || token->line == line;
}

inline bool nextToken(Lexer::Token **token, std::vector<Lexer::Token> &tokens,
                      size_t &i) {
	++i;
	if (i >= tokens.size())
		return false;
	*token = &tokens[i];
	return true;
}

inline bool nextTokenSameLine(Lexer::Token **token,
                              std::vector<Lexer::Token> &tokens, size_t &i,
                              uint32_t line) {
	++i;
	if (i >= tokens.size())
		return false;
	*token = &tokens[i];
	return (*token)->line == line;
}

} // namespace Autolang

#endif