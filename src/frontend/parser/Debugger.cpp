#ifndef DEBUGGER_CPP
#define DEBUGGER_CPP

#include "frontend/parser/Debugger.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/DefaultOperator.hpp"
#include "shared/Import.hpp"
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <memory>

namespace Autolang {

void freeData(in_func) {
	for (auto *funcInfo : context.functionInfo) {
		funcInfo->body.refresh();
	}
	size_t sizeNewClasses = context.newClasses.getSize();
	for (size_t i = 0; i < sizeNewClasses; ++i) {
		context.newClasses[i]->body.refresh();
		context.newClasses[i]->body.nodes.clear();
	}
	// for (size_t i = 0 ; i < context.createConstructorPool.size; ++i) {
	// 	context.createConstructorPool[i]->body.refresh();
	// }
	// for (auto *node : context.staticNode) {
	// 	ExprNode::deleteNode(node);
	// }
	context.staticNode.clear();
	context.createConstructorPool.destroy();
	context.newClasses.refresh();
	context.newFunctions.refresh();
	context.declarationNodePool.refresh();
	// context.binaryNodePool.refresh();
}

void estimate(in_func, Lexer::Context &lexerContext) {
	uint32_t estimateNewClasses = lexerContext.estimate.classes;
	uint32_t estimateNewConstructorNode =
	    lexerContext.estimate.classes + lexerContext.estimate.constructorNode;
	uint32_t estimateNewFunctions =
	    lexerContext.estimate.functions + lexerContext.estimate.constructorNode;
	uint32_t estimateAllClasses = compile.classes.size() + estimateNewClasses;
	uint32_t estimateAllFunctions =
	    compile.functions.size() + estimateNewFunctions + estimateNewClasses;
	uint32_t estimateDeclaration =
	    lexerContext.estimate.declaration + estimateNewClasses;
	// uint32_t estimateBinaryNode = lexerContext.estimate.binaryNode;

	context.modifierflags = 0;

	// context.createConstructorPool.allocate(estimateNewConstructorNode);
	context.declarationNodePool.allocate(estimateDeclaration);
	// context.ifPool.allocate(lexerContext.estimate.ifNode);
	// context.whilePool.allocate(lexerContext.estimate.whileNode);
	// context.returnPool.allocate(lexerContext.estimate.returnNode +
	//                             lexerContext.estimate.constructorNode +
	//                             estimateNewClasses);
	// context.setValuePool.allocate(lexerContext.estimate.setNode);
	// context.tryCatchPool.allocate(lexerContext.estimate.tryCatchNode);
	// context.throwPool.allocate(lexerContext.estimate.throwNode);
	// context.binaryNodePool.allocate(estimateBinaryNode);

	context.constValue.reserve(3); // Const

	context.newClasses.allocate(estimateNewClasses);
	context.newFunctions.allocate(estimateNewFunctions);

	context.classInfo.reserve(estimateAllClasses);
	context.functionInfo.reserve(estimateAllFunctions);

	compile.classes.reserve(estimateAllClasses);
	compile.classMap.reserve(estimateAllClasses);
	compile.functions.reserve(estimateAllFunctions);
	compile.funcMap.reserve(estimateAllFunctions);

	printDebug("Estimate Declarations: " + std::to_string(estimateDeclaration));
	printDebug("Estimate New classes: " + std::to_string(estimateNewClasses));
	printDebug("Estimate New functions: " +
	           std::to_string(estimateNewFunctions));
	printDebug("Estimate All classes: " + std::to_string(estimateAllClasses));
	printDebug("Estimate All functions: " +
	           std::to_string(estimateAllFunctions));
}

void locateParserError(const std::vector<Lexer::Token> &tokens,
                       ParserError &err, size_t at) {
	if (err.col)
		return;
	if (parserCursor.line == err.line && parserCursor.col) {
		err.col = parserCursor.col;
		err.endLine = parserCursor.endLine ? parserCursor.endLine : err.line;
		err.endCol = parserCursor.endCol;
		return;
	}
	// Nearest token of the reported line. `tokens` can hold several files, so
	// search outwards from the current position instead of from the start.
	const Lexer::Token *found = nullptr;
	const size_t size = tokens.size();
	auto matches = [&](size_t index) {
		return tokens[index].line == err.line && tokens[index].col;
	};
	for (size_t j = at < size ? at + 1 : size; j-- > 0;) {
		if (matches(j)) {
			found = &tokens[j];
			break;
		}
	}
	for (size_t j = at + 1; !found && j < size; ++j) {
		if (matches(j))
			found = &tokens[j];
	}
	if (!found)
		return;
	err.col = found->col;
	err.endLine = found->endLine ? found->endLine : err.line;
	err.endCol = found->endCol;
}

ExprNode *loadLine(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	parserCursor.mark(*token);
	context.modifierflags = 0;
	context.annotationFlags = 0;
initial:;
	bool isInFunction = !context.currentClassId ||
	                    context.currentFunctionId != context.mainFunctionId ||
	                    context.currentClosureNode;
	switch (token->type) {
		case Lexer::TokenType::PLUS_PLUS:
		case Lexer::TokenType::MINUS_MINUS:
		case Lexer::TokenType::PLUS:
		case Lexer::TokenType::EXMARK:
		case Lexer::TokenType::MINUS: {
			Lexer::Token startTok = *token;
			auto op = token->type;
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(context.tokens[i].line,
				                  "Expected value after '" +
				                      Lexer::Token(0, op).toString(context) +
				                      "'", "Provide an operand or "
				                      "expression after unary operator");
			}
			auto unary = context.unaryNodePool.push(
			    startTok.line,
			    op == Lexer::TokenType::EXMARK ? Lexer::TokenType::NOT : op,
			    parsePrimary(in_data, i));
			if (i < context.tokens.size()) {
				unary->setSpan(startTok, context.tokens[i]);
			}
			return unary;
		}
		case Lexer::TokenType::END_IMPORT: {
			context.loadingLibs.pop_back();
			ParserContext::mode = context.loadingLibs.back();
			if (!nextToken(&token, context.tokens, i)) {
				return nullptr;
			}
			goto initial;
		}
		case Lexer::TokenType::LBRACE:
		case Lexer::TokenType::LPAREN:
		case Lexer::TokenType::LBRACKET:
		case Lexer::TokenType::NUMBER:
		case Lexer::TokenType::STRING:
		case Lexer::TokenType::CHAR:
		case Lexer::TokenType::COLON_COLON:
		case Lexer::TokenType::IDENTIFIER: {
			if (token->indexData == lexerIdlet) {
				size_t peek = i;
				Lexer::Token *nextToken = nullptr;
				if (nextTokenSameLine(&nextToken, context.tokens, peek, token->line) &&
				    (nextToken->type == Lexer::TokenType::IDENTIFIER ||
				     nextToken->type == Lexer::TokenType::LPAREN)) {
					token->type = Lexer::TokenType::VAL;
					auto node = loadDeclaration(in_data, i);
					return node;
				}
			}
			if (token->indexData == lexerIddata) {
				size_t peek = i;
				Lexer::Token *nextToken = nullptr;
				if (nextTokenSameLine(&nextToken, context.tokens, peek, token->line) &&
				    nextToken->type == Lexer::TokenType::CLASS) {
					i = peek;
					token = nextToken;
					if (context.currentClassId) {
						throw ParserError(*token,
						                  "Error: Class declarations are not "
						                  "allowed inside other class", "Move "
						                  "class declaration to top-level scope");
					}
					if (context.currentFunctionId != context.mainFunctionId) {
						throw ParserError(*token,
						                  "Error: Class declarations are not "
						                  "allowed inside function", "Move class "
						                  "declaration to top-level scope");
					}
					if (context.currentClosureNode) {
						throw ParserError(*token,
						                  "Error: Class declarations are not "
						                  "allowed inside closure", "Move class "
						                  "declaration to top-level scope");
					}
					auto node = loadClass(in_data, i);
					return nullptr;
				}
			}
			if (!isInFunction) {
				goto err_call_func;
			}
			return loadExpression(in_data, 0, i);
		}
		case Lexer::TokenType::VAR:
		case Lexer::TokenType::VAL: {
			auto node = loadDeclaration(in_data, i);
			return node;
		}
		case Lexer::TokenType::BREAK:
		case Lexer::TokenType::CONTINUE: {
			if (!isInFunction)
				goto err_call_func;
			if (!context.canBreakContinue)
				throw ParserError(
				    *token,
				    "'" + Lexer::Token(0, token->type).toString(context) +
				        "' only allowed inside a loop", "Move 'break' or "
				        "'continue' inside a 'for' or 'while' loop");
			if (token->type == Lexer::TokenType::BREAK) context.loopHasBreak = true;
			return context.skipNodePool.push(token->type, token->line);
		}
		case Lexer::TokenType::TRY: {
			if (!isInFunction)
				goto err_call_func;
			return loadTryCatch(in_data, i);
		}
		case Lexer::TokenType::THROW: {
			if (!isInFunction)
				goto err_call_func;
			return loadThrow(in_data, i);
		}
		case Lexer::TokenType::IF: {
			if (!isInFunction)
				goto err_call_func;
			return loadIf(in_data, i, false);
		}
		case Lexer::TokenType::WHEN: {
			if (!isInFunction)
				goto err_call_func;
			return loadWhen(in_data, i, false);
		}
		case Lexer::TokenType::FOR: {
			if (!isInFunction)
				goto err_call_func;
			bool lastCanBreakContinue = context.canBreakContinue;
			bool lastLoopHasBreak = context.loopHasBreak;
			context.canBreakContinue = true;
			context.loopHasBreak = false;
			auto node = loadFor(in_data, i);
			context.canBreakContinue = lastCanBreakContinue;
			context.loopHasBreak = lastLoopHasBreak;
			return node;
		}
		case Lexer::TokenType::WHILE: {
			if (!isInFunction)
				goto err_call_func;
			bool lastCanBreakContinue = context.canBreakContinue;
			bool lastLoopHasBreak = context.loopHasBreak;
			context.canBreakContinue = true;
			context.loopHasBreak = false;
			auto node = loadWhile(in_data, i);
			node->hasBreak = context.loopHasBreak;
			context.canBreakContinue = lastCanBreakContinue;
			context.loopHasBreak = lastLoopHasBreak;
			return node;
		}
		case Lexer::TokenType::FUNC: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: Function declarations are not "
				                  "allowed inside another function", "Move "
				                  "function declaration out to top-level or "
				                  "class scope");
			}
			if (context.currentClosureNode) {
				throw ParserError(*token,
				                  "Error: Function declarations are not "
				                  "allowed inside closure", "Move function "
				                  "declaration out of closure");
			}
			auto node = loadFunc(in_data, i);
			if (!node)
				return nullptr;
			if (context.currentClassId) {
				auto classInfo = context.getCurrentClassInfo(in_data);
				classInfo->createFunctionNodes.push_back(
				    static_cast<CreateFuncNode *>(node));
			}
			return nullptr;
		}
		case Lexer::TokenType::CONSTRUCTOR: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(
				    *token,
				    "Error: Constructor declarations are not "
				    "allowed inside another function", ""
				    "Declare constructors directly inside a class");
			}
			if (!context.currentClassId) {
				throw ParserError(
				    *token,
				    "Error: Constructor declarations are not "
				    "allowed outside class", "Move constructor "
				    "inside a class definition");
			}
			if (context.currentClosureNode) {
				throw ParserError(*token,
				                  "Error: Constructor declarations are not "
				                  "allowed inside closure", "Declare "
				                  "constructors directly inside a class body");
			}
			loadConstructor(in_data, i);
			return nullptr;
		}
		case Lexer::TokenType::ENUM: {
			if (context.currentClassId) {
				throw ParserError(*token,
				                  "Cannot declare enum in class", "Declare "
				                  "enums at file/top-level scope, not inside a "
				                  "class");
			}
			loadEnum(in_data, i);
			return nullptr;
		}
		case Lexer::TokenType::CLASS: {
			if (context.currentClassId) {
				throw ParserError(*token,
				                  "Error: Class declarations are not "
				                  "allowed inside other class", "Move "
				                  "class declaration to top-level scope");
			}
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: Class declarations are not "
				                  "allowed inside function", "Move class "
				                  "declaration to top-level scope");
			}
			if (context.currentClosureNode) {
				throw ParserError(*token,
				                  "Error: Class declarations are not "
				                  "allowed inside closure", "Move class "
				                  "declaration to top-level scope");
			}
			auto node = loadClass(in_data, i);
			return nullptr;
		}
		case Lexer::TokenType::RETURN: {
			return loadReturn(in_data, i);
		}
		case Lexer::TokenType::AT_SIGN: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: Annotation declaration are not "
				                  "allowed inside function", "Place "
				                  "annotations on top-level or class members");
			}
			loadAnnotations(in_data, i);
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				return nullptr;
			}
			goto initial;
		}
		case Lexer::TokenType::PUBLIC: {
			if (context.modifierflags & ModifierFlags::MF_PUBLIC)
				throw ParserError(
				    *token, "Duplicate modifier 'public'", "Use "
				                 "'public' modifier only once per declaration");
			if (context.modifierflags & ModifierFlags::MF_PRIVATE)
				throw ParserError(*token,
				                  "Error: Invalid modifier combination: "
				                  "'public' and 'private'", "Choose either "
				                  "'public' or 'private', not both");
			if (context.modifierflags & ModifierFlags::MF_PROTECTED)
				throw ParserError(
				    *token,
				    "Error: Invalid modifier combination: "
				    "'public' and 'protected'", "Choose either "
				    "'public' or 'protected', not both");
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'public' must be followed by a declaration", ""
				    "Follow 'public' with a class, function, or variable "
				    "declaration");
			}
			context.modifierflags |= ModifierFlags::MF_PUBLIC;
			goto initial;
		}
		case Lexer::TokenType::PRIVATE: {
			if (context.modifierflags & ModifierFlags::MF_PRIVATE)
				throw ParserError(*token,
				                  "Error: Duplicate modifier 'private'", ""
				                  "Use 'private' modifier only once per "
				                  "declaration");
			if (context.modifierflags & ModifierFlags::MF_PUBLIC)
				throw ParserError(*token,
				                  "Error: Invalid modifier combination: "
				                  "'private' and 'public'", "Choose either "
				                  "'private' or 'public', not both");
			if (context.modifierflags & ModifierFlags::MF_PROTECTED)
				throw ParserError(*token,
				                  "Error: Invalid modifier combination: "
				                  "'private' and 'protected'", "Choose "
				                  "either 'private' or 'protected', not both");
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'private' must be followed by a declaration", ""
				    "Follow 'private' with a class, function, or variable "
				    "declaration");
			}
			context.modifierflags |= ModifierFlags::MF_PRIVATE;
			goto initial;
		}
		case Lexer::TokenType::PROTECTED: {
			if (context.modifierflags & ModifierFlags::MF_PROTECTED)
				throw ParserError(*token,
				                  "Duplicate modifier 'protected'", "Use "
				                  "'protected' modifier only once per "
				                  "declaration");
			if (context.modifierflags & ModifierFlags::MF_PUBLIC)
				throw ParserError(
				    *token,
				    "Error: Invalid modifier combination: "
				    "'protected' and 'public'", "Choose either "
				    "'protected' or 'public', not both");
			if (context.modifierflags & ModifierFlags::MF_PRIVATE)
				throw ParserError(
				    *token,
				    "Error: Invalid modifier combination: "
				    "'protected' and 'private'", "Choose either "
				    "'protected' or 'private', not both");
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'protected' must be followed by a "
				    "declaration", ""
				    "Follow 'protected' with a class, function, or variable "
				    "declaration");
			}
			context.modifierflags |= ModifierFlags::MF_PROTECTED;
			goto initial;
		}
		case Lexer::TokenType::STATIC: {
			if (context.modifierflags & ModifierFlags::MF_STATIC)
				throw ParserError(
				    *token,
				    "Error: Duplicate modifier 'static'", "Use "
				    "'static' modifier only once per declaration");
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'static' must be followed by a declaration", ""
				    "Follow 'static' with a function or variable declaration");
			}
			context.modifierflags |= ModifierFlags::MF_STATIC;
			goto initial;
		}
		case Lexer::TokenType::OVERRIDE: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: 'override' is not allowed inside a function"
				                  "", "Place 'override' on top-level or class member functions");
			}
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'override' must be followed by a function declaration", ""
				    "Follow 'override' with a function, e.g. 'override fun foo()'");
			}
			context.annotationFlags |= AnnotationFlags::AN_OVERRIDE;
			goto initial;
		}
		case Lexer::TokenType::OPERATOR: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: 'operator' is not allowed inside a function"
				                  "", "Place 'operator' on top-level or class member functions");
			}
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'operator' must be followed by a function declaration", ""
				    "Follow 'operator' with a function, e.g. 'operator fun get(index: Int)'");
			}
			context.annotationFlags |= AnnotationFlags::AN_OPERATOR;
			goto initial;
		}
		case Lexer::TokenType::IMPLICIT: {
			if (context.currentFunctionId != context.mainFunctionId) {
				throw ParserError(*token,
				                  "Error: 'implicit' is not allowed inside a function"
				                  "", "Place 'implicit' on constructor or method declaration");
			}
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Error: 'implicit' must be followed by a constructor or function declaration", ""
				    "Follow 'implicit' with a constructor, e.g. 'implicit constructor(m: Map)'");
			}
			context.annotationFlags |= AnnotationFlags::AN_IMPLICIT;
			goto initial;
		}
		case Lexer::TokenType::TYPEALIAS: {
			loadTypealias(in_data, i);
			return nullptr;
		}
		case Lexer::TokenType::LATEINIT: {
			if (!(context.mode->flags & LibraryFlags::ALLOW_LATEINIT_KEYWORD)) {
				throw ParserError(
				    *token,
				    "Error: 'lateinit' keyword is disabled. "
				    "\nNote: Enable 'allowLateinitKeyword' to use it.");
			}
			if (context.modifierflags & ModifierFlags::MF_LATEINIT)
				throw ParserError(*token,
				                  "Error: Duplicate modifier 'lateinit'", ""
				                  "Use 'lateinit' modifier only once per "
				                  "declaration");
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(context.tokens[i].line,
				                  "Error: 'lateinit' must be followed by a "
				                  "declaration", ""
				                  "Follow 'lateinit' with a var declaration");
			}
			context.modifierflags |= ModifierFlags::MF_LATEINIT;
			goto initial;
		}
		case Lexer::TokenType::SEMI_COLON: {
			return nullptr;
		}
		default:
			throw ParserError(
			    *token,
			    "Unexpected token " + token->toString(context) +
			        "", "Ensure correct syntax or remove unexpected token");
	}
	++i;
	return nullptr;
err_call_func:;
	throw ParserError(
	    *token,
	    "Command are not allowed outside a function ", "Move statements or "
	    "expressions inside a function body");
	// err_call_class:;
	// 	throw ParserError(*token, "Command are not allowed outside class
	// ");
}

template <bool loadedLBrace>
bool loadBody(in_func, SmallVector<ExprNode *, 8> &nodes, size_t &i,
              bool createScope, BlockNode *block) {
	Lexer::Token *token = &context.tokens[i];
	Lexer::Token firstToken = *token;
	uint32_t firstLine = token->line;
	uint32_t firstCol = token->col;
	if (createScope)
		context.pushScope(in_data);
	if constexpr (!loadedLBrace) {
		if (token->type != Lexer::TokenType::LBRACE) {
			if (block) {
				block->line = token->line;
				block->col = token->col;
			}
			auto lineNode = loadLine(in_data, i);
			if (lineNode != nullptr) {
				if (block) {
					block->endLine = lineNode->endLine ? lineNode->endLine : lineNode->line;
					block->endCol = lineNode->endCol;
				}
				nodes.push_back(lineNode);
			}
			if (createScope)
				context.popScope(in_data);
			return true;
		}
		if (block) {
			block->line = token->line;
			block->col = token->col;
		}
	} else {
		if (block) {
			if (i > 0 && context.tokens[i - 1].type == Lexer::TokenType::LBRACE) {
				block->line = context.tokens[i - 1].line;
				block->col = context.tokens[i - 1].col;
			} else {
				block->line = firstLine;
				block->col = firstCol;
			}
		}
	}
	while (nextToken(&token, context.tokens, i)) {
		if (token->type == Lexer::TokenType::RBRACE) {
			if (block) {
				block->endLine = token->endLine ? token->endLine : token->line;
				block->endCol = ExprNode::tokenLastCol(*token);
			}
			if (createScope)
				context.popScope(in_data);
			return true;
		}
		try {
			auto node = loadLine(in_data, i);
			ensureEndline(in_data, i);
			if (node == nullptr)
				continue;
			if (context.annotationFlags || context.modifierflags) {
				throw ParserError(
				    *node,
				    "Bug: Annotations and modifiers hasn't reset yet");
			}
			nodes.push_back(node);
		} catch (ParserError &err) {
			context.hasError = true;
			locateParserError(context.tokens, err, i);
			context.logError(err);
			Lexer::Token *token;
			uint32_t countScope = 1;
			while (nextToken(&token, context.tokens, i)) {
				switch (token->type) {
					case Lexer::TokenType::LBRACE: {
						++countScope;
						break;
					}
					case Lexer::TokenType::RBRACE: {
						--countScope;
						if (countScope == 0) {
							if (block) {
								block->endLine = token->endLine ? token->endLine : token->line;
								block->endCol = ExprNode::tokenLastCol(*token);
							}
							if (createScope) {
								context.popScope(in_data);
							}
							return false;
						}
						break;
					}
					default:
						break;
				}
			}
		}
	}
	throwIfBracketUnclosed(context);
	throw ParserError(
	    firstToken,
	    "Expected } but not found", "Close the block with a matching '}' "
	    "bracket");
}

void throwIfBracketUnclosed(ParserContext &context) {
	if (!context.mainLexerContext || !context.mainLexerContext->unclosedBracket) return;
	Lexer::LexerError err = std::move(*context.mainLexerContext->unclosedBracket);
	context.mainLexerContext->unclosedBracket.reset();
	throw ParserError(err.line, err.col, err.endLine, err.endCol, err.message, err.hint, err.code);
}

void ensureEndline(in_func, size_t &i) {
	if (i >= context.tokens.size())
		return;
	Lexer::Token *token = &context.tokens[i];
	if (nextTokenSameLine(&token, context.tokens, i, token->line)) {
		bool hadSemicolon = false;
		while (token->type == Lexer::TokenType::SEMI_COLON) {
			hadSemicolon = true;
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				return;
			}
		}
		if (token->type == Lexer::TokenType::RBRACE) {
			--i;
			return;
		}
		if (hadSemicolon) {
			--i;
			return;
		}
		Lexer::Token extraToken = *token;
		std::string line = token->toString(context);
		while (nextTokenSameLine(&token, context.tokens, i, token->line)) {
			line += " " + token->toString(context);
			break;
		}
		--i;
		throw ParserError(
		    extraToken,
		    "Multiple commands are not allowed on a single line: " + line +
		        "", "Separate commands onto distinct lines or use ';'");
	}
	--i;
}

template bool loadBody<false>(in_func, SmallVector<ExprNode *, 8> &nodes,
                              size_t &i, bool createScope, BlockNode *block);
template bool loadBody<true>(in_func, SmallVector<ExprNode *, 8> &nodes,
                             size_t &i, bool createScope, BlockNode *block);

bool hasArrowAtCurrentBraceLevel(const std::vector<Lexer::Token> &tokens,
                                 size_t start) {
	size_t depthParen = 0;
	size_t depthBracket = 0;
	size_t depthBrace = 0;
	for (size_t k = start; k < tokens.size(); ++k) {
		switch (tokens[k].type) {
			case Lexer::TokenType::LPAREN:
				depthParen++;
				break;
			case Lexer::TokenType::RPAREN:
				if (depthParen > 0)
					depthParen--;
				break;
			case Lexer::TokenType::LBRACKET:
				depthBracket++;
				break;
			case Lexer::TokenType::RBRACKET:
				if (depthBracket > 0)
					depthBracket--;
				break;
			case Lexer::TokenType::LBRACE:
				depthBrace++;
				break;
			case Lexer::TokenType::RBRACE:
				if (depthBrace == 0 && depthParen == 0 && depthBracket == 0)
					return false;
				if (depthBrace > 0)
					depthBrace--;
				break;
			case Lexer::TokenType::MINUS_GT:
				if (depthParen == 0 && depthBracket == 0 && depthBrace == 0) {
					return true;
				}
				break;
			default:
				break;
		}
	}
	return false;
}

bool hasItIdentifierAtCurrentBraceLevel(const ParserContext &context,
                                       const std::vector<Lexer::Token> &tokens,
                                       size_t start) {
	if (start < tokens.size() && tokens[start].type == Lexer::TokenType::LBRACE) {
		start++;
	}
	size_t depthParen = 0;
	size_t depthBracket = 0;
	size_t closureDepth = 0;
	std::vector<bool> braceStack;
	for (size_t k = start; k < tokens.size(); ++k) {
		switch (tokens[k].type) {
			case Lexer::TokenType::LPAREN:
				depthParen++;
				break;
			case Lexer::TokenType::RPAREN:
				if (depthParen > 0)
					depthParen--;
				break;
			case Lexer::TokenType::LBRACKET:
				depthBracket++;
				break;
			case Lexer::TokenType::RBRACKET:
				if (depthBracket > 0)
					depthBracket--;
				break;
			case Lexer::TokenType::LBRACE: {
				bool controlBlock = false;
				if (k > 0) {
					switch (tokens[k - 1].type) {
						case Lexer::TokenType::ELSE:
						case Lexer::TokenType::TRY:
						case Lexer::TokenType::FINALLY:
						case Lexer::TokenType::WHEN:
							controlBlock = true;
							break;
						case Lexer::TokenType::RPAREN: {
							int pDepth = 0;
							size_t p = k - 1;
							while (p > 0) {
								if (tokens[p].type == Lexer::TokenType::RPAREN) {
									pDepth++;
								} else if (tokens[p].type == Lexer::TokenType::LPAREN) {
									pDepth--;
									if (pDepth == 0) {
										switch (tokens[p - 1].type) {
											case Lexer::TokenType::IF:
											case Lexer::TokenType::WHILE:
											case Lexer::TokenType::FOR:
											case Lexer::TokenType::CATCH:
											case Lexer::TokenType::WHEN:
												controlBlock = true;
												break;
											default:
												break;
										}
										break;
									}
								}
								p--;
							}
							break;
						}
						default:
							break;
					}
				}
				braceStack.push_back(controlBlock);
				if (!controlBlock) {
					closureDepth++;
				}
				break;
			}
			case Lexer::TokenType::RBRACE:
				if (braceStack.empty() && depthParen == 0 && depthBracket == 0)
					return false;
				if (!braceStack.empty()) {
					if (!braceStack.back()) {
						if (closureDepth > 0)
							closureDepth--;
					}
					braceStack.pop_back();
				}
				break;
			case Lexer::TokenType::IDENTIFIER:
				if (closureDepth == 0) {
					if (k > 0 && (tokens[k - 1].type == Lexer::TokenType::DOT ||
					              tokens[k - 1].type == Lexer::TokenType::QMARK_DOT)) {
						break;
					}
					if (tokens[k].indexData == lexerIdit) {
						return true;
					}
				}
				break;
			default:
				break;
		}
	}
	return false;
}

} // namespace Autolang

#endif