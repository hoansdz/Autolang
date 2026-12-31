#ifndef DEBUGGER_EXPRESSION_CPP
#define DEBUGGER_EXPRESSION_CPP

#include "frontend/ACompiler.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "frontend/parser/GenericData.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/DefaultOperator.hpp"
#include <cassert>
#include <cctype>
#include <cstdlib>
#include <string>

namespace Autolang {

static bool hasGenericParamFrom(ClassDeclaration *cd, GenericData *gdata, int depth = 0) {
	if (!cd || !gdata || depth > 16) return false;
	if (cd->isGenericDeclaration) {
		if (gdata->findDeclaration(cd->baseClassLexerStringId)) return true;
		for (auto &decl : gdata->genericDeclarations) {
			if (decl->nameId == cd->baseClassLexerStringId) return true;
		}
	}
	for (auto *child : cd->inputClassId) {
		if (hasGenericParamFrom(child, gdata, depth + 1)) return true;
	}
	return false;
}

HasClassIdNode *loadExpression(in_func, int minPrecedence, size_t &i) {
	size_t startExprToken = i;
	HasClassIdNode *left = parsePrimary(in_data, i);
	size_t endExprToken = i;
	Lexer::Token *token = &context.tokens[i];
	uint32_t firstLine = token->line;
	uint32_t tokenIndex = i;
	bool hadBinaryOp = false;
	while (nextToken(&token, context.tokens, i)) {
		switch (token->type) {
			case Lexer::TokenType::COMMA:
			case Lexer::TokenType::RPAREN:
			case Lexer::TokenType::RBRACKET:
			case Lexer::TokenType::RBRACE: {
				--i;
				return left;
			}
			default:
				break;
		};
		if (left->kind == NodeType::SKIP || left->kind == NodeType::RET ||
		    left->kind == NodeType::THROW) {
			--i;
			return left;
		}
		if (token->type == Lexer::TokenType::IF && token->line == firstLine && minPrecedence == 0) {
			HasClassIdNode *cond = nullptr;
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(context.tokens[i].line, "Expected condition after 'if'");
			}
			if (expect(token, Lexer::TokenType::LPAREN)) {
				nextTokenSameLine(&token, context.tokens, i, firstLine);
				cond = loadExpression(in_data, 0, i);
				if (!nextToken(&token, context.tokens, i) || !expect(token, Lexer::TokenType::RPAREN)) {
					--i;
					throw ParserError(context.tokens[i].line, "Expected ')' after condition");
				}
			} else {
				cond = loadExpression(in_data, 2, i);
			}
			if (!nextToken(&token, context.tokens, i) || !expect(token, Lexer::TokenType::ELSE)) {
				--i;
				throw ParserError(context.tokens[i].line, "Expected 'else' in conditional expression");
			}
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(context.tokens[i].line, "Expected expression after 'else'");
			}
			HasClassIdNode *exprFalse = loadExpression(in_data, 0, i);
			uint32_t ifStartLine = left ? left->line : firstLine;
			uint32_t ifStartCol = left ? left->col : 1;
			IfNode *ifNode = context.ifPool.push(ifStartLine, true);
			ifNode->condition = cond;
			ifNode->ifTrue.nodes.push_back(left);
			ifNode->ifFalse = context.blockNodePool.push(firstLine);
			ifNode->ifFalse->nodes.push_back(exprFalse);
			ifNode->col = ifStartCol;
			if (i < context.tokens.size()) {
				ifNode->setEndFromToken(context.tokens[i]);
			}
			left = ifNode;
			continue;
		}
		bool isCustomInfix = false;
		LexerStringId infixMethodId = 0;
		int precedence = -1;
		if (token->type == Lexer::TokenType::IDENTIFIER &&
		    firstLine == token->line) {
			if (ParserContext::isInfixFunctionName(token->indexData)) {
				isCustomInfix = true;
				infixMethodId = token->indexData;
				precedence = ParserContext::getInfixPrecedence(token->indexData);
			}
		}
		if (!isCustomInfix) {
			precedence = getPrecedence(token->type);
		}
		if (precedence == -1 || precedence < minPrecedence)
			break;
		Lexer::TokenType op = token->type;
		if (firstLine != token->line &&
		    (op == Lexer::TokenType::IS || op == Lexer::TokenType::NOT_IS ||
		     op == Lexer::TokenType::IN_ || op == Lexer::TokenType::NOT_IN ||
		     op == Lexer::TokenType::TO)) {
			break;
		}
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    context.tokens[i].line, context.tokens[i].col,
			    context.tokens[i].endLine ? context.tokens[i].endLine : context.tokens[i].line,
			    context.tokens[i].endCol ? context.tokens[i].endCol : (context.tokens[i].col + 1),
			    "Expected expression after operator but not found", ""
			    "Provide a valid right operand expression after operator");
		}
		HasClassIdNode *right = nullptr;
		if (op == Lexer::TokenType::QMARK_QMARK && token->type == Lexer::TokenType::LBRACE &&
		    !hasArrowAtCurrentBraceLevel(context.tokens, i)) {
			auto blockNode = context.blockNodePool.push(token->line);
			loadBody<false>(in_data, blockNode->nodes, i, true, blockNode);
			right = blockNode;
		} else {
			right = loadExpression(in_data, precedence + 1, i);
		}
		uint32_t leftStartLine = left ? left->line : firstLine;
		uint32_t leftStartCol = (left && left->col > 0) ? left->col : context.tokens[startExprToken].col;
		hadBinaryOp = true;
		if (isCustomInfix) {
			left = context.callNodePool.push(
			    leftStartLine, tokenIndex, left->classId, left, infixMethodId,
			    std::vector<HasClassIdNode *>{right}, false,
			    left->isNullable(), false);
			left->col = leftStartCol;
			if (i < context.tokens.size()) {
				left->setEndFromToken(context.tokens[i]);
			}
			continue;
		}
		if (op == Lexer::TokenType::UNSAFE_CAST ||
		    op == Lexer::TokenType::SAFE_CAST ||
		    op == Lexer::TokenType::IS ||
		    op == Lexer::TokenType::NOT_IS) {
			if (i + 1 < context.tokens.size() &&
			    context.tokens[i + 1].line == context.tokens[i].line &&
			    context.tokens[i + 1].type == Lexer::TokenType::QMARK) {
				++i;
				right->setNullable(true);
			}
		}
		switch (op) {
			case Lexer::TokenType::DOT_DOT_LT: {
				left = context.rangeNode.push(leftStartLine, left, right, true);
				left->col = leftStartCol;
				if (i < context.tokens.size()) left->setEndFromToken(context.tokens[i]);
				continue;
			}
			case Lexer::TokenType::DOT_DOT: {
				left = context.rangeNode.push(leftStartLine, left, right, false);
				left->col = leftStartCol;
				if (i < context.tokens.size()) left->setEndFromToken(context.tokens[i]);
				continue;
			}
			case Lexer::TokenType::QMARK_QMARK: {
				left = context.nullCoalescingPool.push(leftStartLine, left, right);
				left->col = leftStartCol;
				if (i < context.tokens.size()) left->setEndFromToken(context.tokens[i]);
				continue;
			}
			case Lexer::TokenType::TO: {
				left = context.pairPool.push(leftStartLine, left, right);
				left->col = leftStartCol;
				if (i < context.tokens.size()) left->setEndFromToken(context.tokens[i]);
				continue;
			}
			default:
				break;
		}
		// auto binaryNode = context.binaryNodePool.push(op, left, right);
		left = context.binaryNodePool.push(
		    leftStartLine, tokenIndex, context.currentClassId, op, left, right);
		left->col = leftStartCol;
		if (i < context.tokens.size()) {
			left->setEndFromToken(context.tokens[i]);
		}
		// auto binaryNode =
		//     std::make_unique<BinaryNode>(firstLine, op, left.release(),
		//     right);
		// if (minPrecedence == 0) {
		// 	left.reset(binaryNode);
		// 	auto node = binaryNode->calculate(in_data);
		// 	if (node != nullptr) {
		// 		// binaryNode->left = nullptr;
		// 		// binaryNode->right = nullptr;
		// 		left.reset(node);
		// 		continue;
		// 	}
		// }
		// left.reset(binaryNode.release());
		// std::cerr<<"op "<<binaryNode<<":"<<Lexer::Token(0,
		// binaryNode->op,
		// "").toString()<<'\n';
	}
	--i;
	if (left && left->col > 0 && hadBinaryOp) {
		size_t lastTok = (i < context.tokens.size()) ? i : endExprToken;
		if (lastTok < context.tokens.size()) {
			left->setEndFromToken(context.tokens[lastTok]);
		}
	}
	return left;
}

HasClassIdNode *parsePrimary(in_func, size_t &i) {
	size_t startPrimaryToken = i;
	bool wasParenthesized = false;
	Lexer::Token *token = &context.tokens[i];
	parserCursor.mark(*token);
	uint32_t firstLine = token->line;
	HasClassIdNode *node;
	switch (token->type) {
		case Lexer::TokenType::COLON_COLON: {
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine) ||
			    !expect(token, Lexer::TokenType::IDENTIFIER)) {
				--i;
				throw ParserError(firstLine, "Expected identifier after '::'");
			}
			auto unknowNode = context.unknowNodePool.push(
			    firstLine, i, std::nullopt, context.currentFunctionId,
			    token->indexData, true, false, true);
			unknowNode->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
			node = unknowNode;
			break;
		}
		case Lexer::TokenType::IDENTIFIER:
		case Lexer::TokenType::TO: {
			node = loadIdentifier(in_data, i);
			if (!node) {
				throw ParserError(*token, "Unexpected identifier expression");
			}
			if (node->kind != NodeType::CALL ||
			    (context.currentClassId &&
			     context.currentFunctionId == context.mainFunctionId)) {
				break;
			}
			auto n = static_cast<CallNode *>(node);
			if (!n->caller) {
				auto declarationNode = context.findDeclaration(
				    in_data, token->line, n->nameId, true);
				n->funcObject = declarationNode;
			}
			break;
		}
		case Lexer::TokenType::PLUS_PLUS:
		case Lexer::TokenType::MINUS_MINUS:
		case Lexer::TokenType::PLUS:
		case Lexer::TokenType::EXMARK:
		case Lexer::TokenType::NOT:
		case Lexer::TokenType::MINUS: {
			auto op = token->type;
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    firstLine, "Expected value after '" +
				                   Lexer::Token(0, op).toString(context) + "'");
			}
			auto operand = parsePrimary(in_data, i);
			auto unary = context.unaryNodePool.push(
			    firstLine,
			    op == Lexer::TokenType::EXMARK ? Lexer::TokenType::NOT : op,
			    operand);
			if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
				unary->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
			}
			return unary;
		}
		case Lexer::TokenType::NUMBER: {
			node = loadNumber(in_data, i);
			if (node) {
				node->setSpan(*token, *token);
			}
			break;
		}
		case Lexer::TokenType::STRING: {
			node = context.constValuePool.push(
			    firstLine, context.lexerString[token->indexData]);
			node->setSpan(*token, *token);
			break;
		}
		case Lexer::TokenType::CHAR: {
			std::string_view data = context.lexerString[token->indexData];
			size_t idx = 0;
			uint32_t codePoint = 0;
			if (!data.empty()) {
				codePoint = AString::utf8ToCodePoint(data, idx);
			}
			node = context.constValuePool.push(
			    firstLine, static_cast<char32_t>(codePoint));
			node->setSpan(*token, *token);
			break;
		}
		case Lexer::TokenType::LT: {
			bool isGeneric = false;
			std::vector<ClassDeclaration *> inputVecs;
			loadListGenericDeclarationType(in_data, i, firstLine, false,
			                               inputVecs, isGeneric);
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(firstLine, "Expected array after <Type>");
			}
			switch (token->type) {
				case Lexer::TokenType::LBRACKET: {
					if (inputVecs.size() != 1) {
						throw ParserError(
						    *token,
						    "'Array' expects 1 type argument but " +
						        std::to_string(inputVecs.size()) +
						        " were given");
					}
					auto classDeclaration =
					    context.classDeclarationAllocator.push();
					classDeclaration->baseClassLexerStringId = lexerIdArray;
					classDeclaration->inputClassId = std::move(inputVecs);
					classDeclaration->line = firstLine;
					classDeclaration->isGeneric = isGeneric;
					if (!isGeneric) {
						context.allClassDeclarations.push_back(
						    classDeclaration);
					}
					auto list = loadListArgument<true>(in_data, i);
					node = context.createArrayPool.push(
					    firstLine, classDeclaration, std::move(list));
					break;
				}
				default: {
					throw ParserError(firstLine, "Expected '[' after <Type>");
				}
			}
			break;
		}
		case Lexer::TokenType::LBRACKET: {
			auto list = loadListArgument<true>(in_data, i);
			node = context.createArrayPool.push(firstLine, nullptr,
			                                    std::move(list));
			break;
		}
		case Lexer::TokenType::LBRACE: {
			node = loadClosure(in_data, i);
			break;
		}
		case Lexer::TokenType::LPAREN: {
			wasParenthesized = true;
			auto list = loadListArgument(in_data, i);
			if (list.size() != 1) {
				if (list.empty()) {
					throw ParserError(firstLine,
					                  "Expected value but empty bracket found");
				}
				throw ParserError(firstLine,
				                  "Expected value but arguments found");
			}
			node = list[0];
			break;
		}
		case Lexer::TokenType::IF: {
			node = loadIf(in_data, i, true);
			break;
		}
		case Lexer::TokenType::WHEN: {
			node = loadWhen(in_data, i, true);
			break;
		}
		case Lexer::TokenType::TRY: {
			node = loadTryCatch(in_data, i, true);
			break;
		}
		case Lexer::TokenType::BREAK:
		case Lexer::TokenType::CONTINUE: {
			if (!context.canBreakContinue)
				throw ParserError(
				    *token,
				    "'" + Lexer::Token(0, token->type).toString(context) +
				        "' only allowed inside a loop", "Move 'break' or "
				        "'continue' inside a 'for' or 'while' loop");
			if (token->type == Lexer::TokenType::BREAK) context.loopHasBreak = true;
			node = context.skipNodePool.push(token->type, token->line);
			break;
		}
		case Lexer::TokenType::RETURN: {
			node = loadReturn(in_data, i);
			break;
		}
		case Lexer::TokenType::THROW: {
			node = loadThrow(in_data, i);
			break;
		}
		default:
			throw ParserError(firstLine, "Expected value but token '" +
			                                 token->toString(context) +
			                                 "' found");
	}
	if (!node) {
		throw ParserError(firstLine, "Expected expression");
	}
	if (startPrimaryToken < context.tokens.size() && i < context.tokens.size() &&
	    (!wasParenthesized || node->col == 0)) {
		node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
	}
	size_t endPrimaryToken = i;
	if (node->kind == NodeType::SKIP || node->kind == NodeType::RET ||
	    node->kind == NodeType::THROW) {
		return node;
	}
	bool addOptionalNode = false;
	while (true) {
		uint32_t endLine = context.tokens[i].line;
		if (!nextToken(&token, context.tokens, i))
			goto ret;
		switch (token->type) {
			case Lexer::TokenType::COLON_COLON: {
				if (token->line != endLine)
					goto ret;
				if (!nextTokenSameLine(&token, context.tokens, i, endLine) ||
				    !expect(token, Lexer::TokenType::IDENTIFIER)) {
					--i;
					throw ParserError(endLine,
					                  "Expected function name after '::'");
				}
				node = context.functionAccessPool.push(firstLine, node,
				                                       token->indexData);
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				break;
			}
			case Lexer::TokenType::LBRACKET: {
				if (token->line != endLine)
					goto ret;
				uint32_t bracketLine = token->line;
				size_t tokenIndex = i;
				auto arguments = loadListArgument(in_data, i);
				bool isForceNonNull = nextTokenIfMarkNonNull(in_data, i);
				node = context.callNodePool.push(
				    bracketLine, tokenIndex, context.currentClassId, node,
				    lexerIdLRBRACKET, std::move(arguments),
				    context.justFindStatic, !isForceNonNull, false);
				if (isForceNonNull) {
					static_cast<CallNode *>(node)->isForceNonNull = true;
				}
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				break;
			}
			case Lexer::TokenType::LPAREN: {
				if (token->line != endLine)
					goto ret;
				size_t tokenIndex = i;
				std::vector<LexerStringId> argumentNames;
				auto arguments = loadListArgument<true>(in_data, i, &argumentNames);
				bool isForceNonNull = nextTokenIfMarkNonNull(in_data, i);
				auto callNode = context.callNodePool.push(
				    firstLine, tokenIndex, context.currentClassId, nullptr, 0,
				    false, std::move(arguments),
				    !isForceNonNull, false, std::move(argumentNames));
				if (isForceNonNull) {
					callNode->isForceNonNull = true;
				}
				callNode->funcObject = node;
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					callNode->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				node = callNode;
				break;
			}
			case Lexer::TokenType::PLUS_PLUS: {
				if (token->line != endLine)
					goto ret;
				node = context.unaryNodePool.push(firstLine, token->type,
				                                  node, false);
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				break;
			}
			case Lexer::TokenType::MINUS_MINUS: {
				if (token->line != endLine)
					goto ret;
				node = context.unaryNodePool.push(firstLine, token->type,
				                                  node, false);
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				break;
			}
			case Lexer::TokenType::EXMARK: {
				if (token->line != endLine)
					goto ret;
				if (!(context.mode->flags &
				      LibraryFlags::ALLOW_NON_NULL_ASSERTION)) {
					throw ParserError(*token,
					                  "Non-null assertion operator '!' is "
					                  "disabled (enable 'allowNonNullAssertion' "
					                  "option to use it)");
				}
				switch (node->kind) {
					case NodeType::VAR:
					case NodeType::UNKNOW:
					case NodeType::GET_PROP:
					case NodeType::CALL:
						node->setNullable(false);
						static_cast<NullableNode *>(node)->isForceNonNull = true;
						break;
					case NodeType::OPTIONAL_ACCESS:
						static_cast<NullableNode *>(node)->isForceNonNull = true;
						break;
					default: {
						// Any other expression, such as (a ?: b)! or (if ..)!
						auto optNode =
						    context.optionalAccessNodePool.push(firstLine, node);
						optNode->copySpanFrom(node);
						optNode->isForceNonNull = true;
						node = optNode;
						break;
					}
				}
				while (
				    nextTokenSameLine(&token, context.tokens, i, token->line) &&
				    expect(token, Lexer::TokenType::EXMARK)) {
				}
				--i;
				if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
					node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
				}
				if (!nextToken(&token, context.tokens, i) ||
				    !expect(token, Lexer::TokenType::DOT)) {
					goto ret;
				}
			}
			case Lexer::TokenType::QMARK_DOT:
			case Lexer::TokenType::DOT: {
				bool accessNullable =
				    token->type == Lexer::TokenType::QMARK_DOT;
				if (!addOptionalNode && accessNullable)
					addOptionalNode = true;
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected identifier after '.' but not found");
				}
				switch (token->type) {
					case Lexer::TokenType::VAL:
						if (token->indexData != 0) {
							token->type = Lexer::TokenType::IDENTIFIER;
						}
						break;
					case Lexer::TokenType::TO:
					case Lexer::TokenType::NOT:
						token->type = Lexer::TokenType::IDENTIFIER;
						break;
					default:
						break;
				}
				if (!expect(token, Lexer::TokenType::IDENTIFIER)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected identifier after '.' but not found");
				}
				auto temp = loadIdentifier(in_data, i, false);
				if (node->kind == NodeType::UNKNOW) {
					std::string_view nodeName =
					    context.lexerString[static_cast<UnknowNode *>(node)->nameId];
					std::string propStr = token->toString(context);
					std::string_view propName = propStr;
					char combinedBuf[128];
					std::string_view combined;
					if (nodeName.length() + 1 + propName.length() < sizeof(combinedBuf)) {
						memcpy(combinedBuf, nodeName.data(), nodeName.length());
						combinedBuf[nodeName.length()] = '.';
						memcpy(combinedBuf + nodeName.length() + 1, propName.data(), propName.length());
						combined = std::string_view(combinedBuf, nodeName.length() + 1 + propName.length());
					} else {
						std::string s = std::string(nodeName) + "." + std::string(propName);
						combined = context.stringArena.allocateView(s);
					}

					auto aliasIt = context.classAliasMap.find(combined);
					if (aliasIt != context.classAliasMap.end()) {
						ExprNode::deleteNode(temp);
						ExprNode::deleteNode(node);
						node = context.classAccessPool.push(firstLine, aliasIt->second);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						break;
					}
				}
				switch (temp->kind) {
					case NodeType::VAR: {
						node = context.getPropPool.push(
						    firstLine, nullptr, context.currentClassId, node,
						    token->indexData, false, temp->isNullable(),
						    accessNullable);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						{
							auto *gp = static_cast<GetPropNode *>(node);
							gp->memberLine = token->line;
							gp->memberCol = token->col;
							gp->memberEndLine = token->endLine ? token->endLine : token->line;
							gp->memberEndCol = token->endCol ? token->endCol : (token->col + 1);
						}
						static_cast<GetPropNode *>(node)->isForceNonNull =
						    static_cast<NullableNode *>(temp)->isForceNonNull;
						ExprNode::deleteNode(temp);
						break;
					}
					case NodeType::UNKNOW: {
						node = context.getPropPool.push(
						    firstLine, nullptr, context.currentClassId, node,
						    token->indexData, false,
						    static_cast<UnknowNode *>(temp)->nullable,
						    accessNullable);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						{
							auto *gp = static_cast<GetPropNode *>(node);
							gp->memberLine = token->line;
							gp->memberCol = token->col;
							gp->memberEndLine = token->endLine ? token->endLine : token->line;
							gp->memberEndCol = token->endCol ? token->endCol : (token->col + 1);
						}
						static_cast<GetPropNode *>(node)->isForceNonNull =
						    static_cast<NullableNode *>(temp)->isForceNonNull;
						ExprNode::deleteNode(temp);
						break;
					}
					case NodeType::CONST_VAL: {
						throw ParserError(firstLine,
						                  "Cannot call a constant value");
					}
					default: {
						assert(temp->kind == NodeType::CALL);
						auto callNode = static_cast<CallNode *>(temp);
						callNode->caller = node;
						callNode->accessNullable = accessNullable;
						callNode->nameLine = token->line;
						callNode->nameCol = token->col;
						callNode->nameEndLine = token->endLine ? token->endLine : token->line;
						callNode->nameEndCol = token->endCol ? token->endCol : (token->col + 1);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							callNode->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						if (callNode->inputGenericArguments) {
							callNode->inputGenericArguments->isFunction = true;
						}
						node = temp;
						break;
					}
				}
				break;
			}
			case Lexer::TokenType::PLUS_EQUAL:
			case Lexer::TokenType::MINUS_EQUAL:
			case Lexer::TokenType::STAR_EQUAL:
			case Lexer::TokenType::SLASH_EQUAL:
			case Lexer::TokenType::PERCENT_EQUAL:
			case Lexer::TokenType::EQUAL: {
				Lexer::TokenType op = token->type;
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected expression after '=' but not found");
				}
				if (addOptionalNode) {
					--i;
					throw ParserError(
					    context.tokens[startPrimaryToken],
					    "Invalid assignment target, you must use non "
					    "null variables to assignment");
				}
				auto value = loadExpression(in_data, 0, i);
				switch (node->kind) {
					case NodeType::GET_PROP:
					case NodeType::VAR: {
						auto varNode = static_cast<AccessNode *>(node);
						if (varNode->declaration) {
							if (varNode->declaration->isVal) {
								if (!varNode->declaration->hasInitialValue) {
									varNode->declaration->hasInitialValue = true;
									varNode->declaration->isVal = false;
									varNode->isVal = false;
									if (context.currentClosureNode && !varNode->declaration->isGlobal) {
										varNode->declaration->isCapturedByClosure = true;
									}
								} else if (!context.strictMode) {
									varNode->declaration->isVal = false;
									varNode->isVal = false;
									if (context.currentClosureNode && !varNode->declaration->isGlobal) {
										varNode->declaration->isCapturedByClosure = true;
									}
									context.warning(
									    token->line,
									    std::string(varNode->declaration->name) +
									        " was declared as 'val' but is reassigned; treating as 'var' because strictMode is disabled");
								} else {
									ExprNode::deleteNode(value);
									throw ParserError(
									    *token,
									    std::string(varNode->declaration->name) +
									        " cannot be changed because it's val");
								}
							}
						}
						auto setNode = context.setValuePool.push(
						    firstLine, varNode, value, context.justFindStatic,
						    op);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							setNode->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						return setNode;
					}
					case NodeType::CALL:
					case NodeType::UNKNOW: {
						auto setNode = context.setValuePool.push(
						    firstLine, node, value, context.justFindStatic,
						    op);
						if (startPrimaryToken < context.tokens.size() && i < context.tokens.size()) {
							setNode->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
						}
						return setNode;
					}
					default:
						break;
				}
				ExprNode::deleteNode(value);
				throw ParserError(context.tokens[startPrimaryToken], "Invalid assignment target");
			}
			default:
				goto ret;
		}
	}
ret:
	--i;
	if (node && startPrimaryToken < context.tokens.size() && i < context.tokens.size() &&
	    (!wasParenthesized || i > endPrimaryToken || node->col == 0)) {
		node->setSpan(context.tokens[startPrimaryToken], context.tokens[i]);
	}
	if (addOptionalNode) {
		auto optNode = context.optionalAccessNodePool.push(firstLine, node);
		optNode->copySpanFrom(node);
		// The '!' that ends a?.b! is about the whole chain
		optNode->isForceNonNull = node->isNullableNode() &&
		                          static_cast<NullableNode *>(node)->isForceNonNull;
		return optNode;
	}
	return node;
}

bool nextTokenIfMarkNonNull(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	if (nextTokenSameLine(&token, context.tokens, i, token->line) &&
	    expect(token, Lexer::TokenType::EXMARK)) {
		if (!(context.mode->flags & LibraryFlags::ALLOW_NON_NULL_ASSERTION)) {
			throw ParserError(
			    *token,
			    "Non-null assertion operator '!' is disabled (enable "
			    "'allowNonNullAssertion' option to use it)");
		}
		while (nextTokenSameLine(&token, context.tokens, i, token->line) &&
		       expect(token, Lexer::TokenType::EXMARK)) {
		}
		--i;
		return true;
	}
	--i;
	return false;
}

// General rule to distinguish between less-than comparison operator '<' and generic '<...>' in expression context:
// In an expression, an identifier followed by '<' is recognized as a generic instantiation/call
// if and only if:
// 1. There is a matching '>' closing bracket balancing the generic nesting depth back to 0.
// 2. All tokens inside the '< ... >' list conform strictly to valid type argument syntax:
//    - Type names (IDENTIFIER), separators (','), nested generic brackets ('<', '>'),
//      nullable markers ('?'), array brackets ('[', ']'), and qualified name dots ('.').
//    - Function types '( ... ) -> ReturnType' are allowed, but '->' MUST immediately follow
//      the closing ')' of the parameter list. Any '->' appearing immediately after an
//      IDENTIFIER (e.g. 'a < t ->') indicates a 'when' branch or lambda arrow, NOT a type.
//    - No binary operators (==, !=, <=, >=, &&, ||, +, -, *, /), control keywords (when, if, else, val, var...),
//      or literal constants (number, string) are permitted inside '< ... >'.
// 3. Immediately following the matching '>' bracket, the token in expression context must be
//    one of the call or member access operators:
//    - '(' : function or constructor call, e.g. Array<Int>(), func<T>()
//    - '{' : trailing closure call, e.g. func<T> { ... }
//    - '.' : static member access, e.g. Box<Int>.defaultVal
//    - '::' : class or callable reference, e.g. Box<Int>::class
// If any of these conditions fails, '<' is definitively parsed as the less-than binary comparison operator.
static bool isGenericExpression(const std::vector<Lexer::Token> &tokens, size_t ltIndex) {
	size_t n = tokens.size();
	if (ltIndex >= n || tokens[ltIndex].type != Lexer::TokenType::LT) {
		return false;
	}

	size_t k = ltIndex + 1;
	if (k >= n) {
		return false;
	}

	// First token after '<' must be a valid type starter: IDENTIFIER or '(' for function type
	if (tokens[k].type != Lexer::TokenType::IDENTIFIER &&
	    tokens[k].type != Lexer::TokenType::LPAREN) {
		return false;
	}

	int depth = 1;
	int parenDepth = 0;
	bool expectArrowAfterParen = false;

	for (; k < n; ++k) {
		const auto &tok = tokens[k];

		if (expectArrowAfterParen) {
			if (tok.type != Lexer::TokenType::MINUS_GT) {
				return false;
			}
			expectArrowAfterParen = false;
			continue;
		}

		switch (tok.type) {
			case Lexer::TokenType::LT: {
				if (parenDepth == 0) {
					depth++;
				}
				break;
			}
			case Lexer::TokenType::GT: {
				if (parenDepth == 0) {
					depth--;
					if (depth == 0) {
						// Found matching closing '>' for generic type arguments.
						// In expression context, generic type/call is valid unless followed on the same line
						// by a right-hand operand of a chained comparison: e.g. (a < b) > c or (a < b) > 10.
						if (k + 1 < n) {
							const auto &nextTok = tokens[k + 1];
							if (nextTok.line == tok.line &&
							    (nextTok.type == Lexer::TokenType::IDENTIFIER ||
							     nextTok.type == Lexer::TokenType::NUMBER ||
							     nextTok.type == Lexer::TokenType::STRING ||
							     nextTok.type == Lexer::TokenType::CHAR)) {
								return false;
							}
							return true;
						}
						return true;
					}
				}
				break;
			}
			case Lexer::TokenType::LPAREN: {
				parenDepth++;
				break;
			}
			case Lexer::TokenType::RPAREN: {
				parenDepth--;
				if (parenDepth < 0) {
					// Closing ')' belongs to outer expression context (e.g. if (a < t) or foo(a < t))
					return false;
				}
				if (parenDepth == 0) {
					// Just closed parameter list of a function type inside generic argument: (Params) -> Return
					expectArrowAfterParen = true;
				}
				break;
			}
			case Lexer::TokenType::COMMA: {
				break;
			}
			case Lexer::TokenType::QMARK:
			case Lexer::TokenType::EXMARK:
			case Lexer::TokenType::DOT:
			case Lexer::TokenType::LBRACKET:
			case Lexer::TokenType::RBRACKET: {
				break;
			}
			case Lexer::TokenType::IDENTIFIER: {
				// Fast rejection: inside generic type args, an IDENTIFIER cannot be immediately followed by:
				// another IDENTIFIER (two types without comma), literals, or '->' (when branch condition).
				if (k + 1 < n) {
					auto nextType = tokens[k + 1].type;
					if (nextType == Lexer::TokenType::IDENTIFIER ||
					    nextType == Lexer::TokenType::NUMBER ||
					    nextType == Lexer::TokenType::STRING ||
					    nextType == Lexer::TokenType::CHAR ||
					    nextType == Lexer::TokenType::MINUS_GT) {
						return false;
					}
				}
				break;
			}
			default: {
				// Any comparison/arithmetic/logical operators, control keywords, or punctuation
				// definitively disqualify this as a generic type list.
				return false;
			}
		}
	}
	return false;
}

HasClassIdNode *loadIdentifier(in_func, size_t &i, bool allowAddThis) {
	size_t identifierTokenIndex = i;
	Lexer::Token *identifier = &context.tokens[i];
	Lexer::Token *token;
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		if (!allowAddThis) {
			// std::cerr << "B " << context.lexerString[identifier->indexData]
			// << "\n";
			// Never happen because closure end with '}'
			// addThisToClosure(in_data, i);
			auto node = context.unknowNodePool.push(
			    identifier->line, i, context.currentClassId,
			    context.currentFunctionId, identifier->indexData, true,
			    context.justFindStaticMember);
			node->setSpan(*identifier, *identifier);
			return node;
		}
		return findIdentifierNode(in_data, i, identifier->indexData, true);
	}
	bool nullable = true;
	switch (token->type) {
		case Lexer::TokenType::LT: {
			if (!isGenericExpression(context.tokens, i)) {
				goto doneLT;
			}
			auto firstLine = token->line;
			i -= 2;
			// std::cerr << "Creating " << context.tokens[i].toString(context)
			//           << "\n";
			auto classDeclaration =
			    loadClassDeclaration(in_data, i, token->line, true);
			auto funcInfo = context.getCurrentFunctionInfo(in_data);
			bool hasNext = nextToken(&token, context.tokens, i);
			bool isTrailingClosure = false;
			if (hasNext && expect(token, Lexer::TokenType::LBRACE)) {
				if (context.allowTrailingClosure) {
					isTrailingClosure = true;
				}
			}
			if (!hasNext || (!isTrailingClosure && !expect(token, Lexer::TokenType::LPAREN))) {
				bool isGeneric = classDeclaration->isGenerics(in_data);
				if (!isGeneric) {
					context.allClassDeclarations.push_back(classDeclaration);
				}
				--i;
				auto name = classDeclaration->getName(in_data);

				LexerStringId newNameId =
				    context.createLexerStringIfNotExists(name);

				auto node = context.unknowNodePool.push(
				    identifier->line, i, context.currentClassId,
				    context.currentFunctionId, newNameId, true,
				    context.justFindStaticMember);
				if (i < context.tokens.size()) {
					node->setSpan(*identifier, context.tokens[i]);
				}
				if (isGeneric) {
					if (context.currentClassId) {
						auto classInfo = context.getCurrentClassInfo(in_data);
						if (classInfo && classInfo->genericData &&
						    hasGenericParamFrom(classDeclaration, classInfo->genericData)) {
							classInfo->genericData
							    ->mustRenameNodes[classDeclaration] = node;
						}
					}
					if (context.preloadGenericData &&
					    hasGenericParamFrom(classDeclaration, context.preloadGenericData)) {
						context.preloadGenericData
						    ->mustRenameNodes[classDeclaration] = node;
					}
					if (context.currentFunctionId != context.mainFunctionId) {
						auto funcInfo = context.getCurrentFunctionInfo(in_data);
						if (funcInfo && funcInfo->genericData &&
						    hasGenericParamFrom(classDeclaration, funcInfo->genericData)) {
							funcInfo->genericData
							    ->mustRenameNodes[classDeclaration] = node;
						}
					}
				}
				return node;
			}
			size_t tokenIndex = i;
			std::vector<LexerStringId> argumentNames;
			std::vector<HasClassIdNode *> arguments;
			if (isTrailingClosure) {
				addThisToClosure(in_data, i);
				auto closureNode = loadClosure(in_data, i);
				arguments.push_back(closureNode);
				argumentNames.push_back(0);
			} else {
				arguments = loadListArgument<true>(in_data, i, &argumentNames);
				if (context.allowTrailingClosure && nextToken(&token, context.tokens, i) &&
				    expect(token, Lexer::TokenType::LBRACE)) {
					addThisToClosure(in_data, i);
					auto closureNode = loadClosure(in_data, i);
					arguments.push_back(closureNode);
					argumentNames.push_back(0);
				} else {
					if (context.allowTrailingClosure) {
						--i;
						token = &context.tokens[i];
					}
				}
			}
			bool isForceNonNull = nextTokenIfMarkNonNull(in_data, i);
			auto callNode = context.callNodePool.push(
			    identifier->line, tokenIndex, context.currentClassId, nullptr,
			    context.createLexerStringIfNotExists(
			        classDeclaration->getName(in_data)),
			    std::move(arguments), context.justFindStatic, !isForceNonNull,
			    false, std::move(argumentNames));
			callNode->inputGenericArguments = classDeclaration;
			if (isForceNonNull) {
				callNode->isForceNonNull = true;
			}
			if (i < context.tokens.size()) {
				callNode->setSpan(*identifier, context.tokens[i]);
			}
			// if (classDeclaration->isGenerics(in_data)) {

			// Must rename in both if T in class, R in function
			bool isGeneric = classDeclaration->isGenerics(in_data);
			if (!isGeneric) {
				context.genericCallers.push_back(classDeclaration);
			} else {
				if (context.currentClassId) {
					auto classInfo = context.getCurrentClassInfo(in_data);
					if (classInfo && classInfo->genericData &&
					    hasGenericParamFrom(classDeclaration, classInfo->genericData)) {
						classInfo->genericData
						    ->mustRenameNodes[classDeclaration] = callNode;
					}
				}
				if (context.preloadGenericData &&
				    hasGenericParamFrom(classDeclaration, context.preloadGenericData)) {
					context.preloadGenericData
					    ->mustRenameNodes[classDeclaration] = callNode;
				}
				if (context.currentFunctionId != context.mainFunctionId) {
					auto funcInfo = context.getCurrentFunctionInfo(in_data);
					if (funcInfo && funcInfo->genericData &&
					    hasGenericParamFrom(classDeclaration, funcInfo->genericData)) {
						funcInfo->genericData
						    ->mustRenameNodes[classDeclaration] = callNode;
					}
				}
			}
			// }
			return callNode;
		}
		case Lexer::TokenType::LPAREN: {
			// Like the postfix calls in parsePrimary: '(' on the next line starts
			// a new statement. "${a}" also begins with this token.
			if (token->line != identifier->line) {
				break;
			}
			uint32_t firstLine = token->line;
			std::vector<LexerStringId> argumentNames;
			auto arguments = loadListArgument<true>(in_data, i, &argumentNames);
			if (context.allowTrailingClosure && nextToken(&token, context.tokens, i) &&
			    expect(token, Lexer::TokenType::LBRACE)) {
				auto closureNode = loadClosure(in_data, i);
				arguments.push_back(closureNode);
				argumentNames.push_back(0);
			} else {
				if (context.allowTrailingClosure) {
					--i;
					token = &context.tokens[i];
				}
			}
			switch (identifier->indexData) {
				case lexerIdInt: {
					if (!argumentNames.empty() && argumentNames[0] != 0) {
						throw ParserError(*identifier,
						                  "Invalid call: Int does not support named arguments");
					}
					if (arguments.size() != 1) {
						throw ParserError(*identifier,
						                  "Invalid call: Int expects 1 "
						                  "argument, but " +
						                      std::to_string(arguments.size()) +
						                      " were provided");
					}
					auto castNode = context.castPool.push(arguments[0],
					                                      DefaultClass::intClassId);
					if (i < context.tokens.size()) {
						castNode->setSpan(*identifier, context.tokens[i]);
					}
					return castNode;
				}
				case lexerIdChar: {
					if (!argumentNames.empty() && argumentNames[0] != 0) {
						throw ParserError(*identifier,
						                  "Invalid call: Char does not support named arguments");
					}
					if (arguments.size() != 1) {
						throw ParserError(*identifier,
						                  "Invalid call: Char expects 1 "
						                  "argument, but " +
						                      std::to_string(arguments.size()) +
						                      " were provided");
					}
					auto castNode = context.castPool.push(arguments[0],
					                                      DefaultClass::charClassId);
					if (i < context.tokens.size()) {
						castNode->setSpan(*identifier, context.tokens[i]);
					}
					return castNode;
				}
				case lexerIdFloat: {
					if (!argumentNames.empty() && argumentNames[0] != 0) {
						throw ParserError(*identifier,
						                  "Invalid call: Float does not support named arguments");
					}
					if (arguments.size() != 1) {
						throw ParserError(*identifier,
						                  "Invalid call: Float expects 1 "
						                  "argument, but " +
						                      std::to_string(arguments.size()) +
						                      " were provided");
					}
					auto castNode = context.castPool.push(arguments[0],
					                                      DefaultClass::floatClassId);
					if (i < context.tokens.size()) {
						castNode->setSpan(*identifier, context.tokens[i]);
					}
					return castNode;
				}
				case lexerIdBool: {
					if (!argumentNames.empty() && argumentNames[0] != 0) {
						throw ParserError(*identifier,
						                  "Invalid call: Bool does not support named arguments");
					}
					if (arguments.size() != 1) {
						throw ParserError(*identifier,
						                  "Invalid call: Bool expects 1 "
						                  "argument, but " +
						                      std::to_string(arguments.size()) +
						                      " were provided");
					}
					auto castNode = context.castPool.push(arguments[0],
					                                      DefaultClass::boolClassId);
					if (i < context.tokens.size()) {
						castNode->setSpan(*identifier, context.tokens[i]);
					}
					return castNode;
				}
				case lexerIdgetClassId: {
					if (!argumentNames.empty() && argumentNames[0] != 0) {
						throw ParserError(*identifier,
						                  "Invalid call: getClassId does not support named arguments");
					}
					if (arguments.size() != 1) {
						throw ParserError(*identifier,
						                  "Invalid call: Bool expects 1 "
						                  "argument, but " +
						                      std::to_string(arguments.size()) +
						                      " were provided");
					}
					break;
				}
			}

			{
				size_t tokenIndex = i;
				auto funcObject = context.findDeclaration(
				    in_data, token->line, token->indexData, false);
				if (funcObject) {
					auto isForceNonNull = nextTokenIfMarkNonNull(in_data, i);
					auto callNode = context.callNodePool.push(
					    identifier->line, identifierTokenIndex, context.currentClassId, nullptr,
					    identifier->indexData, context.justFindStatic,
					    std::move(arguments), !isForceNonNull, false,
					    std::move(argumentNames));
					if (i < context.tokens.size()) {
						callNode->setSpan(*identifier, context.tokens[i]);
					}
					if (isForceNonNull) {
						callNode->isForceNonNull = true;
					}
					return callNode;
				}
			}

			addThisToClosure(in_data, i);
			size_t tokenIndex = i;
			auto isForceNonNull = nextTokenIfMarkNonNull(in_data, i);
			auto callNode = context.callNodePool.push(
			    identifier->line, identifierTokenIndex, context.currentClassId, nullptr,
			    identifier->indexData, std::move(arguments),
			    context.justFindStatic, !isForceNonNull, false,
			    std::move(argumentNames));
			if (i < context.tokens.size()) {
				callNode->setSpan(*identifier, context.tokens[i]);
			}
			if (isForceNonNull) {
				callNode->isForceNonNull = isForceNonNull;
			}
			auto funcInfo = context.getCurrentFunctionInfo(in_data);
			if (context.currentClassId) {
				if (context.currentFunctionId != context.mainFunctionId &&
				    funcInfo->genericData) {
					auto genericDeclaration =
					    funcInfo->findGenericDeclaration(identifier->indexData);
					if (genericDeclaration) {
						genericDeclaration->allCallNodes.push_back(callNode);
					}
				} else {
					auto classInfo = context.getCurrentClassInfo(in_data);
					auto genericDeclaration = classInfo->findGenericDeclaration(
					    identifier->indexData);
					if (genericDeclaration) {
						genericDeclaration->allCallNodes.push_back(callNode);
					}
				}
			} else if (context.currentFunctionId == context.mainFunctionId &&
			           funcInfo->genericData) {
				auto genericDeclaration =
				    funcInfo->findGenericDeclaration(identifier->indexData);
				if (genericDeclaration) {
					genericDeclaration->allCallNodes.push_back(callNode);
				}
			}
			return callNode;
		}
		case Lexer::TokenType::LBRACE: {
			if (!context.allowTrailingClosure) {
				break;
			}
			addThisToClosure(in_data, i);
			uint32_t firstLine = identifier->line;
			size_t tokenIndex = i;
			auto closureNode = loadClosure(in_data, i);
			auto cNode = context.callNodePool.push(
			    firstLine, tokenIndex, context.currentClassId, nullptr,
			    identifier->indexData,
			    std::vector<HasClassIdNode *>{closureNode},
			    context.justFindStatic, true, false);
			if (i < context.tokens.size()) {
				cNode->setSpan(*identifier, context.tokens[i]);
			} else {
				cNode->setSpan(*identifier, *identifier);
			}
			return cNode;
		}
		case Lexer::TokenType::EXMARK: {
			if (!(context.mode->flags &
			      LibraryFlags::ALLOW_NON_NULL_ASSERTION)) {
				throw ParserError(*token,
				                  "Non-null assertion operator '!' is "
				                  "disabled (enable 'allowNonNullAssertion' "
				                  "option to use it)");
			}
			while (nextTokenSameLine(&token, context.tokens, i, token->line) &&
			       expect(token, Lexer::TokenType::EXMARK)) {
			}
			nullable = false;
			break;
		}
		default:
			// Leave LBRACKET for parsePrimary's postfix loop so standalone (arr[i])
			// and member-access (a.b[i]) indexing attach to the full target expression.
			break;
	}
doneLT:;
	--i;
	token = &context.tokens[i];
	if (!allowAddThis) {
		addThisToClosure(in_data, i);
		auto node = context.unknowNodePool.push(
		    identifier->line, i, context.currentClassId, context.currentFunctionId,
		    identifier->indexData, nullable, context.justFindStaticMember);
		node->setSpan(*identifier, *token);
		if (!nullable) {
			node->isForceNonNull = true;
		}
		return node;
	}
	auto node = findIdentifierNode(in_data, i, identifier->indexData, nullable);
	if (node) {
		node->setSpan(*identifier, *token);
	}
	if (!nullable && node->isNullableNode()) {
		static_cast<NullableNode *>(node)->isForceNonNull = true;
	}
	return node;
}

bool addThisToClosure(in_func, size_t &i) {
	if (context.currentClosureNode && context.currentClassId &&
	    !context.currentClosureNode->declarationThis) {
		auto declarationThis =
		    context.classInfo[*context.currentClassId]->declarationThis;
		for (int i = context.closureScopes.size(); i-- > 0;) {
			auto closure = context.closureScopes[i];
			if (closure->declarationThis) {
				break;
			}
			closure->declarationThis = declarationThis;
			closure->scopes[0][lexerIdthis] = declarationThis;
		}
		return true;
	}
	return false;
}

HasClassIdNode *findIdentifierNode(in_func, size_t &i, LexerStringId nameId,
                                   bool nullable) {
	if (nameId == lexerIdthis) {
		if (!context.currentClassId) {
			auto u = context.unknowNodePool.push(
			    context.tokens[i].line, i, std::nullopt, context.currentFunctionId,
			    nameId, nullable, context.justFindStaticMember);
			u->setSpan(context.tokens[i], context.tokens[i]);
			return u;
		}
		addThisToClosure(in_data, i);
		if (context.currentFunctionId == context.mainFunctionId ||
		    !(context.getCurrentFunction(in_data)->functionFlags &
		      FunctionFlags::FUNC_IS_STATIC)) {
			auto declarationThis =
			    context.classInfo[*context.currentClassId]->declarationThis;
			auto v = context.varPool.push(context.tokens[i].line, declarationThis,
			                              false, false);
			v->setSpan(context.tokens[i], context.tokens[i]);
			return v;
		}
		auto u = context.unknowNodePool.push(
		    context.tokens[i].line, i, context.currentClassId,
		    context.currentFunctionId, nameId, nullable,
		    context.justFindStaticMember);
		u->setSpan(context.tokens[i], context.tokens[i]);
		return u;
	}
	auto varNode = findVarNode(in_data, i, nameId, nullable);
	if (varNode) {
		varNode->setSpan(context.tokens[i], context.tokens[i]);
		return varNode;
	}
	// std::cerr << "C " << context.lexerString[nameId] << "\n";
	addThisToClosure(in_data, i);
	auto unknowNode = context.unknowNodePool.push(
	    context.tokens[i].line, i, context.currentClassId,
	    context.currentFunctionId, nameId, nullable,
	    context.justFindStaticMember);
	unknowNode->setSpan(context.tokens[i], context.tokens[i]);
	if (context.preloadGenericData) {
		auto declaration = context.preloadGenericData->findDeclaration(nameId);
		if (declaration) {
			auto classDeclaration = context.classDeclarationAllocator.push();
			classDeclaration->line = context.tokens[i].line;
			classDeclaration->baseClassLexerStringId = nameId;
			classDeclaration->isGeneric = true;
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordGenericDeclAllDeclsTouch(declaration, declaration->allClassDeclarations.size());
			}
			declaration->allClassDeclarations.push_back(classDeclaration);
			context.preloadGenericData->mustRenameNodes[classDeclaration] =
			    unknowNode;
		}
	}
	if (context.currentClassId) {
		auto classInfo = context.getCurrentClassInfo(in_data);
		if (classInfo && classInfo->genericData) {
			auto declaration = classInfo->genericData->findDeclaration(nameId);
			if (declaration) {
				auto classDeclaration = context.classDeclarationAllocator.push();
				classDeclaration->line = context.tokens[i].line;
				classDeclaration->baseClassLexerStringId = nameId;
				classDeclaration->isGeneric = true;
				if (context.undoLog && context.undoLog->active) {
					context.undoLog->recordGenericDeclAllDeclsTouch(declaration, declaration->allClassDeclarations.size());
				}
				declaration->allClassDeclarations.push_back(classDeclaration);
				classInfo->genericData->mustRenameNodes[classDeclaration] =
				    unknowNode;
			}
		}
	}
	return unknowNode;
}

HasClassIdNode *findVarNode(in_func, size_t &i, LexerStringId nameId,
                            bool nullable) {
	auto constValueNode = findConstValueNode(in_data, i, nameId);
	if (constValueNode)
		return constValueNode;
	auto node =
	    context.findDeclaration(in_data, context.tokens[i].line, nameId, true);
	if (!node)
		return nullptr;
	if (static_cast<AccessNode *>(node)->nullable) // #
		static_cast<AccessNode *>(node)->nullable = nullable;
	return node;
}

ConstValueNode *findConstValueNode(in_func, size_t &i, LexerStringId nameId) {
	switch (nameId) {
		case lexerId__FILE__: {
			return context.constValuePool.push(context.tokens[i].line, context.mode->path);
		}
		case lexerId__LINE__: {
			return context.constValuePool.push(
			    context.tokens[i].line, static_cast<int64_t>(context.tokens[i].line));
		}
		case lexerId__FUNC__: {
			return context.constValuePool.push(
			    context.tokens[i].line, context.getCurrentFunction(in_data)->getName(compile));
		}
		case lexerId__CLASS__: {
			if (context.currentClassId) {
				auto classInfo = context.getCurrentClassInfo(in_data);
				if (classInfo->genericData) {
					return nullptr;
				}
			}
			return context.constValuePool.push(
			    context.tokens[i].line, context.currentClassId
			           ? context.getCurrentClass(in_data)->getName(compile)
			           : "");
		}
		case lexerIdtrue: {
			return context.constValuePool.push(context.tokens[i].line, DefaultClass::trueObject, 1);
		}
		case lexerIdfalse: {
			return context.constValuePool.push(context.tokens[i].line, DefaultClass::falseObject, 2);
		}
		case lexerIdnull: {
			return context.constValuePool.push(context.tokens[i].line, DefaultClass::nullObject, 0);
		}
		default:
			break;
	}
	return nullptr;
}

ConstValueNode *loadNumber(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	std::string_view data = context.lexerString[token->indexData];
	bool isHex = (data.size() >= 2 && data[0] == '0' && (data[1] == 'x' || data[1] == 'X'));
	bool isBin = (data.size() >= 2 && data[0] == '0' && (data[1] == 'b' || data[1] == 'B'));
	bool isOct = (data.size() >= 2 && data[0] == '0' && (data[1] == 'o' || data[1] == 'O'));

	uint32_t type = Autolang::DefaultClass::intClassId;
	if (!isHex && !isBin && !isOct) {
		for (char c : data) {
			switch (c) {
				case '.':
				case 'e':
				case 'E': {
					type = Autolang::DefaultClass::floatClassId;
					goto foundFlag;
				}
			}
		}
		if (!data.empty()) {
			switch (data.back()) {
				case 'f':
				case 'F':
				case 'd':
				case 'D':
					type = Autolang::DefaultClass::floatClassId;
					break;
				default:
					break;
			}
		}
	}
foundFlag:
	std::string strData(data);
	try {
		if (type == Autolang::DefaultClass::floatClassId) {
			if (!strData.empty()) {
				switch (strData.back()) {
					case 'f':
					case 'F':
					case 'd':
					case 'D':
						strData.pop_back();
						break;
					default:
						break;
				}
			}
			return context.constValuePool.push(token->line, static_cast<double>(std::stod(strData)));
		} else {
			while (!strData.empty()) {
				switch (strData.back()) {
					case 'l':
					case 'L':
					case 'u':
					case 'U':
						strData.pop_back();
						continue;
					default:
						break;
				}
				break;
			}
			if (strData.empty()) {
				return context.constValuePool.push(token->line, static_cast<int64_t>(0));
			}
			if (isHex) {
				return context.constValuePool.push(token->line, static_cast<int64_t>(std::stoull(strData, nullptr, 16)));
			}
			if (isBin) {
				return context.constValuePool.push(token->line, static_cast<int64_t>(std::stoull(strData.substr(2), nullptr, 2)));
			}
			if (isOct) {
				return context.constValuePool.push(token->line, static_cast<int64_t>(std::stoull(strData.substr(2), nullptr, 8)));
			}
			try {
				return context.constValuePool.push(token->line, static_cast<int64_t>(std::stoll(strData)));
			} catch (const std::out_of_range &) {
				return context.constValuePool.push(token->line, static_cast<int64_t>(std::stoull(strData)));
			}
		}
	} catch (const std::exception &) {
		throw ParserError(*token, "Invalid numeric literal: " + std::string(data));
	}
}

} // namespace Autolang

#endif
