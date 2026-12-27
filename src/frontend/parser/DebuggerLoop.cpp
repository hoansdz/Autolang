#ifndef DEBUGGER_LOOP_CPP
#define DEBUGGER_LOOP_CPP

#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

WhileNode *loadWhile(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	uint32_t firstLine = token->line;
	WhileNode *node = context.whilePool.push(firstLine); // WhilePool managed
	// Condition
	if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected condition expression in while statement", "Provide a "
		    "boolean condition expression after while");
	}
	bool hasOuterParen = false;
	if (expect(token, Lexer::TokenType::LPAREN)) {
		int depth = 0;
		for (size_t s = i; s < context.tokens.size(); ++s) {
			if (context.tokens[s].type == Lexer::TokenType::LPAREN) {
				depth++;
			} else if (context.tokens[s].type == Lexer::TokenType::RPAREN) {
				depth--;
				if (depth == 0) {
					size_t nextIdx = s + 1;
					if (nextIdx < context.tokens.size()) {
						auto nextType = context.tokens[nextIdx].type;
						if (nextType == Lexer::TokenType::LBRACE ||
						    nextType == Lexer::TokenType::RETURN ||
						    nextType == Lexer::TokenType::THROW ||
						    nextType == Lexer::TokenType::VAR ||
						    nextType == Lexer::TokenType::VAL ||
						    getPrecedence(nextType) == -1) {
							hasOuterParen = true;
						}
					} else {
						hasOuterParen = true;
					}
					break;
				}
			}
		}
		if (hasOuterParen) {
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(
				    firstLine,
				    "Expected condition expression in while statement", "Provide a "
				    "boolean condition expression inside while (...)");
			}
		}
	}
	std::optional<ParserContext::NoTrailingClosureScope> noTrailingClosure;
	if (!hasOuterParen) noTrailingClosure.emplace(context);
	node->condition = loadExpression(in_data, 0, i);
	noTrailingClosure.reset();
	if (hasOuterParen) {
		if (!nextToken(&token, context.tokens, i) ||
		    !expect(token, Lexer::TokenType::RPAREN)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected closing ')' after while condition", "Close the while "
			    "condition with ')'");
		}
	}
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(
		    context.tokens[i].line,
		    "Expected body after while statement", "Provide a loop body "
		    "enclosed in '{ ... }' after while (...)");
	}
	extractSmartCasts(in_data, node->condition, node->trueCasts, node->falseCasts);
	for (auto &cast : node->trueCasts) cast.apply();
	loadBody<false>(in_data, node->body.nodes, i, true, &node->body);
	node->endLine = node->body.endLine;
	node->endCol = node->body.endCol;
	for (auto &cast : node->trueCasts) cast.restore();
	return node;
}

ExprNode *loadFor(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	uint32_t firstLine = token->line;

	if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected loop variable in for statement", "Declare a loop "
		    "variable after 'for', e.g. for (item in list) or for item in list");
	}
	bool hasOuterParen = false;
	if (expect(token, Lexer::TokenType::LPAREN)) {
		int depth = 0;
		bool isCStyleFor = false;
		for (size_t s = i; s < context.tokens.size(); ++s) {
			if (context.tokens[s].type == Lexer::TokenType::LPAREN) {
				depth++;
			} else if (context.tokens[s].type == Lexer::TokenType::RPAREN) {
				depth--;
				if (depth == 0) {
					size_t nextIdx = s + 1;
					if (nextIdx < context.tokens.size() &&
					    context.tokens[nextIdx].type == Lexer::TokenType::IN_) {
						hasOuterParen = false;
					} else {
						hasOuterParen = true;
					}
					break;
				}
			} else if (depth == 1 && context.tokens[s].type == Lexer::TokenType::SEMI_COLON) {
				isCStyleFor = true;
			}
		}

		if (isCStyleFor) {
			context.pushScope(in_data);
			ExprNode *initNode = nullptr;
			if (nextToken(&token, context.tokens, i)) {
				if (!expect(token, Lexer::TokenType::SEMI_COLON)) {
					if (expect(token, Lexer::TokenType::VAR) || expect(token, Lexer::TokenType::VAL)) {
						initNode = loadDeclaration(in_data, i);
					} else {
						initNode = loadExpression(in_data, 0, i);
					}
					if (!nextToken(&token, context.tokens, i) || !expect(token, Lexer::TokenType::SEMI_COLON)) {
						--i;
						throw ParserError(context.tokens[i].line, "Expected ';' after for loop initialization");
					}
				}
			}

			HasClassIdNode *condition = nullptr;
			if (nextToken(&token, context.tokens, i)) {
				if (!expect(token, Lexer::TokenType::SEMI_COLON)) {
					condition = loadExpression(in_data, 0, i);
					if (!nextToken(&token, context.tokens, i) || !expect(token, Lexer::TokenType::SEMI_COLON)) {
						--i;
						throw ParserError(context.tokens[i].line, "Expected ';' after for loop condition");
					}
				} else {
					condition = context.constValuePool.push(firstLine, true);
				}
			}

			ExprNode *step = nullptr;
			if (nextToken(&token, context.tokens, i)) {
				if (!expect(token, Lexer::TokenType::RPAREN)) {
					step = loadExpression(in_data, 0, i);
					if (!nextToken(&token, context.tokens, i) || !expect(token, Lexer::TokenType::RPAREN)) {
						--i;
						throw ParserError(context.tokens[i].line, "Expected ')' after for loop step");
					}
				}
			}

			WhileNode *whileNode = context.whilePool.push(firstLine);
			whileNode->condition = condition;

			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(context.tokens[i].line, "Expected body after for statement");
			}

			loadBody<false>(in_data, whileNode->body.nodes, i);
			whileNode->hasBreak = context.loopHasBreak;
			if (step) {
				whileNode->step.nodes.push_back(step);
			}

			context.popScope(in_data);

			auto blockNode = context.blockNodePool.push(firstLine);
			if (initNode) {
				blockNode->nodes.push_back(initNode);
			}
			blockNode->nodes.push_back(whileNode);
			return blockNode;
		}

		if (hasOuterParen) {
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(
				    firstLine,
				    "Expected loop variable name in for statement", "Declare a loop "
				    "variable after 'for (', e.g. for (i in ...)");
			}
		}
	} else if (context.strictMode) {
		throw ParserError(
		    firstLine,
		    "For loop expression must be enclosed in parentheses 'for (...) ' in strict mode", "Add parentheses around the for loop condition, e.g. for (i in 1..5)");
	}
	bool isDestructuring = false;
	if (expect(token, Lexer::TokenType::LPAREN)) {
		isDestructuring = true;
		if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
			--i;
			throw ParserError(
			    *token,
			    "Expected loop variable name in for statement", "Declare a loop "
			    "variable after 'for ((', e.g. for ((k, v) in ...)");
		}
	}
	VarNode *declaration = nullptr;
	VarNode *declarationValue = nullptr;
	std::vector<DeclarationNode *> destructureTargets;

	context.pushScope(in_data);

	if (isDestructuring) {
		while (true) {
			if ((expect(token, Lexer::TokenType::IDENTIFIER) ||
			     expect(token, Lexer::TokenType::TO)) &&
			    token->indexData == lexerIdunderscore) {
				destructureTargets.push_back(nullptr);
			} else if (expect(token, Lexer::TokenType::IDENTIFIER) ||
			           expect(token, Lexer::TokenType::TO)) {
				auto baseName = token->indexData;
				const auto &name = context.lexerString[token->indexData];
				auto decl = context.makeDeclarationNode(
				    in_data, token->line, baseName, name, nullptr, true,
				    context.currentFunctionId == context.mainFunctionId &&
				        !context.currentClosureNode,
				    true, true, true, token->col, token->endLine,
				    ExprNode::tokenLastCol(*token));
				decl->classId = Autolang::DefaultClass::nullClassId;
				destructureTargets.push_back(decl);
			} else {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Expected variable name or '_' in destructuring loop variables", ""
				    "Provide variable names or '_' to ignore, e.g. for ((a, b, c) in ...)");
			}

			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    *token,
				    "Expected ',' or ')' in destructuring loop variables", ""
				    "Separate variables with comma and close with ')'");
			}

			if (expect(token, Lexer::TokenType::RPAREN)) {
				break;
			}
			if (!expect(token, Lexer::TokenType::COMMA)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Expected ',' or ')' after destructuring loop variable", ""
				    "Separate variables with comma: for ((a, b, c) in ...)");
			}
			if (!nextTokenSameLine(&token, context.tokens, i, token->line)) {
				--i;
				throw ParserError(
				    *token,
				    "Expected variable name after comma in destructuring loop variables");
			}
		}

		auto elementDecl = context.makeDeclarationNode(
		    in_data, firstLine,
		    context.createLexerStringIfNotExists(".loop_item"), ".loop_item",
		    nullptr, true,
		    context.currentFunctionId == context.mainFunctionId &&
		        !context.currentClosureNode,
		    true, true, true, 0, firstLine, 0);
		elementDecl->classId = Autolang::DefaultClass::nullClassId;
		declaration = context.varPool.push(firstLine, elementDecl, false, false);
		declaration->col = 0;
		declaration->endCol = 0;
	} else {
		if (expect(token, Lexer::TokenType::VAR) ||
		    expect(token, Lexer::TokenType::VAL)) {
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(
				    firstLine,
				    "Expected identifier after 'var'/'val' in for statement");
			}
		}
		if (!expect(token, Lexer::TokenType::IDENTIFIER) &&
		    !expect(token, Lexer::TokenType::TO)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected identifier as loop variable in for statement", "Loop "
			    "variable name must be a valid identifier");
		}
		auto baseName = token->indexData;
		const auto &name = context.lexerString[token->indexData];
		// Kieu bien lap chua biet luc parse: khai bao nullable de cac tham chieu trong than vong lap
		// (chep co nullable luc parse) khong bi coi la khong null; ForNode::optimize gan co that truoc khi optimize than
		auto declarationNode = context.makeDeclarationNode(
		    in_data, token->line, baseName, name, nullptr, true,
		    context.currentFunctionId == context.mainFunctionId &&
		        !context.currentClosureNode,
		    true, true, true, token->col, token->endLine,
		    ExprNode::tokenLastCol(*token));
		declarationNode->classId = Autolang::DefaultClass::nullClassId;
		declaration =
		    context.varPool.push(firstLine, declarationNode, false, false);
		declaration->col = 0;
		declaration->endCol = 0;

		if (nextToken(&token, context.tokens, i)) {
			if (expect(token, Lexer::TokenType::COMMA)) {
				if (!nextToken(&token, context.tokens, i) ||
				    (!expect(token, Lexer::TokenType::IDENTIFIER) &&
				     !expect(token, Lexer::TokenType::TO))) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected identifier as second loop variable in for statement", ""
					    "Provide a value variable name after comma: for (key, value in map)");
				}
				auto baseNameVal = token->indexData;
				const auto &nameVal = context.lexerString[token->indexData];
				auto declarationValNode = context.makeDeclarationNode(
				    in_data, token->line, baseNameVal, nameVal, nullptr, true,
				    context.currentFunctionId == context.mainFunctionId &&
				        !context.currentClosureNode,
				    true, true, true, token->col, token->endLine,
				    ExprNode::tokenLastCol(*token));
				declarationValNode->classId = Autolang::DefaultClass::nullClassId;
				declarationValue =
				    context.varPool.push(token->line, declarationValNode, false, false);
				declarationValue->col = 0;
				declarationValue->endCol = 0;
			} else {
				--i;
			}
		}
	}
	if (!nextToken(&token, context.tokens, i) ||
	    !expect(token, Lexer::TokenType::IN_)) {
		--i;
		throw ParserError(
		    context.tokens[i].line,
		    "Expected 'in' after loop variable in for statement", "Use the "
		    "'in' keyword between loop variable and iterable: for (x in items)");
	}
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(
		    context.tokens[i].line,
		    "Expected iterable expression after 'in' in for statement", ""
		    "Provide an array, range, or iterable object after 'in'");
	}
	std::optional<ParserContext::NoTrailingClosureScope> noTrailingClosure;
	if (!hasOuterParen) noTrailingClosure.emplace(context);
	HasClassIdNode *data = loadExpression(in_data, 0, i);
	noTrailingClosure.reset();
	if (nextTokenSameLine(&token, context.tokens, i, firstLine)) {
		if (expect(token, Lexer::TokenType::IDENTIFIER) &&
		    token->indexData == lexerIdstep) {
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(context.tokens[i].line, "Expected step expression after 'step'");
			}
			HasClassIdNode *stepExpr = loadExpression(in_data, 0, i);
			uint32_t dataStartLine = data ? data->line : firstLine;
			uint32_t dataStartCol = data ? data->col : 1;
			data = context.callNodePool.push(
			    dataStartLine, i, data->classId, data, lexerIdstep,
			    std::vector<HasClassIdNode *>{stepExpr}, false,
			    data->isNullable(), false);
			data->col = dataStartCol;
			if (i < context.tokens.size()) {
				data->setEndFromToken(context.tokens[i]);
			}
		} else {
			--i;
		}
	}
	VarNode *iteratorNode = nullptr;
	VarNode *collectionNode = nullptr;
	{
		// Ranges use the iterator slot for their fixed upper bound.
		auto declarationNode = context.makeDeclarationNode(
		    in_data, token->line,
		    context.createLexerStringIfNotExists(".iterator"), ".iterator",
		    nullptr, true,
		    context.currentFunctionId == context.mainFunctionId &&
		        !context.currentClosureNode,
		    false, true, true, 0, token->line, 0);
		declarationNode->classId = Autolang::DefaultClass::intClassId;
		iteratorNode =
		    context.varPool.push(firstLine, declarationNode, false, false);
		iteratorNode->col = 0;
		iteratorNode->endCol = 0;
		if (data->kind != NodeType::VAR && data->kind != NodeType::RANGE) {
			auto collectionDecl = context.makeDeclarationNode(
			    in_data, token->line,
			    context.createLexerStringIfNotExists(".collection"), ".collection",
			    nullptr, true,
			    context.currentFunctionId == context.mainFunctionId &&
			        !context.currentClosureNode,
			    false, false, true, 0, token->line, 0);
			collectionDecl->classId = Autolang::DefaultClass::nullClassId;
			collectionNode =
			    context.varPool.push(firstLine, collectionDecl, false, false);
			collectionNode->col = 0;
			collectionNode->endCol = 0;
		}
	}
	if (hasOuterParen) {
		if (!nextToken(&token, context.tokens, i) ||
		    !expect(token, Lexer::TokenType::RPAREN)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected closing ')' after for condition", "Close the for "
			    "header with ')' after the iterable expression");
		}
	}
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(
		    context.tokens[i].line,
		    "Expected body after for statement", "Provide a loop body "
		    "enclosed in '{ ... }' after for (...)");
	}
	// File-level iteration variables have global storage, but their value
	// belongs to the iteration in which a closure is created.
	declaration->declaration->isLoopBinding = true;
	if (declarationValue) declarationValue->declaration->isLoopBinding = true;
	for (auto *target : destructureTargets)
		if (target) target->isLoopBinding = true;
	auto node =
	    context.forPool.push(firstLine, declaration, data, iteratorNode, declarationValue, collectionNode, destructureTargets);
	loadBody<false>(in_data, node->body.nodes, i, false, &node->body);
	node->endLine = node->body.endLine;
	node->endCol = node->body.endCol;
	context.popScope(in_data);
	return node;
	//}
}

} // namespace Autolang

#endif