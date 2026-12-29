#ifndef DEBUGGER_WHEN_CPP
#define DEBUGGER_WHEN_CPP

#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

static bool isBooleanBinaryCondition(HasClassIdNode *node) {
	if (!node || node->kind != NodeType::BINARY) {
		return false;
	}
	auto *bin = static_cast<BinaryNode *>(node);
	switch (bin->op) {
		case Lexer::TokenType::IS:
		case Lexer::TokenType::NOT_IS:
		case Lexer::TokenType::IN_:
		case Lexer::TokenType::NOT_IN:
		case Lexer::TokenType::EQEQ:
		case Lexer::TokenType::NOTEQ:
		case Lexer::TokenType::EQEQEQ:
		case Lexer::TokenType::NOTEQEQ:
		case Lexer::TokenType::LTE:
		case Lexer::TokenType::GTE:
		case Lexer::TokenType::LT:
		case Lexer::TokenType::GT:
		case Lexer::TokenType::OR_OR:
		case Lexer::TokenType::AND_AND:
			return true;
		default:
			return false;
	}
}

HasClassIdNode *loadWhenExpression(in_func, size_t &i, HasClassIdNode *value) {
	Lexer::Token *token = &context.tokens[i];
	uint32_t firstLine = token->line;
	uint32_t tokenIndex = i;
	switch (token->type) {
		case Lexer::TokenType::IN_:
		case Lexer::TokenType::NOT_IN:
		case Lexer::TokenType::IS:
		case Lexer::TokenType::NOT_IS: {
			if (!value) {
				throw ParserError(
				    *token,
				    "Cannot use 'is', '!is', 'in', '!in' because 'when' has no value", "Provide "
				    "a target expression in when header: when (x) { ... }");
			}
			auto op = token->type;
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Bug: Lexer did not ensure a closing bracket", "Ensure the "
				    "when block is properly closed with '}'");
			}
			auto right = loadExpression(in_data, 0, i);
			auto bin = context.binaryNodePool.push(token->line, tokenIndex,
			                                       context.currentClassId, op,
			                                       value, right);
			bin->col = 0;
			bin->endCol = 0;
			return bin;
		}
		default: {
			auto condition = loadExpression(in_data, 0, i);
			if (!value || isBooleanBinaryCondition(condition)) {
				return condition;
			}
			auto bin = context.binaryNodePool.push(
			    token->line, tokenIndex, context.currentClassId,
			    Lexer::TokenType::EQEQ, value, condition);
			bin->col = 0;
			bin->endCol = 0;
			return bin;
		}
	}
}

HasClassIdNode *loadWhenCondition(in_func, size_t &i, HasClassIdNode *value) {
	Lexer::Token *token = &context.tokens[i];
	uint32_t tokenIndex = i;
	auto left = loadWhenExpression(in_data, i, value);
	while (nextToken(&token, context.tokens, i)) {
		switch (token->type) {
			case Lexer::TokenType::COMMA: {
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Bug: Lexer did not ensure a closing bracket", ""
					    "Provide a condition after ',' in when branch");
				}
				auto right = loadWhenExpression(in_data, i, value);
				left = context.binaryNodePool.push(
				    token->line, tokenIndex, context.currentClassId,
				    Lexer::TokenType::OR_OR, left, right);
				left->col = 0;
				left->endCol = 0;
				break;
			}
			case Lexer::TokenType::MINUS_GT: {
				// --i;
				return left;
			}
			default: {
				throw ParserError(
				    *token,
				    "Expected 'when' condition but '" + token->toString(context) +
				        "' found", "Specify a valid branch condition followed by "
				        "'->'");
			}
		}
	}
	--i;
	throw ParserError(
	    context.tokens[i].line,
	    "Bug: Lexer did not ensure a closing bracket", "Ensure the when "
	    "expression block is closed with '}'");
}

HasClassIdNode *loadWhen(in_func, size_t &i, bool mustReturnValue) {
	Lexer::Token *token = &context.tokens[i];
	Lexer::Token startTok = *token;
	uint32_t firstLine = token->line;
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected '(' after when but not found", "Open the when "
		    "expression or block with '(' or '{'");
	}
	HasClassIdNode *value = nullptr;
	if (expect(token, Lexer::TokenType::LPAREN)) {
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Expected expression after 'when' but not found", "Provide "
			    "a value expression inside when (...)");
		}
		value = loadExpression(in_data, 0, i);
		if (!nextToken(&token, context.tokens, i) ||
		    !expect(token, Lexer::TokenType::RPAREN)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Expected ')' after 'when' but not found", "Close the when "
			    "expression header with ')'");
		}
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Expected body to open with '{' after 'when' but not found", ""
			    "Open the when body with '{' after when (...)");
		}
	} else if (!expect(token, Lexer::TokenType::LBRACE)) {
		{
			ParserContext::NoTrailingClosureScope noTrailingClosure(context);
			value = loadExpression(in_data, 0, i);
		}
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Expected body to open with '{' after 'when' but not found", ""
			    "Open the when body with '{' after when expression");
		}
	}
	if (!expect(token, Lexer::TokenType::LBRACE)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected body to open with '{' after 'when' but not found", ""
		    "Open the when body with '{'");
	}
	DeclarationNode *subject = nullptr;
	SetNode *initializer = nullptr;
	if (value) {
		subject = context.makeDeclarationNode(
		    in_data, firstLine, context.createLexerStringIfNotExists(".when"), ".when",
		    nullptr, true, context.currentFunctionId == context.mainFunctionId &&
		                       !context.currentClosureNode, true, false, true);
		auto *store = context.varPool.push(firstLine, subject, true, true);
		store->isInitDeclaration = true;
		initializer = context.setValuePool.push(firstLine, store, value, false);
		subject->initNode = initializer;
	}
	IfNode *mainIfNode = nullptr;
	IfNode *currentIfNode = nullptr;
	bool loadedElse = false;
	while (true) {
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Bug: Lexer did not ensure a closing bracket", "Ensure the "
			    "when body is properly closed with '}'");
		}
		switch (token->type) {
			case Lexer::TokenType::RBRACE: {
				if (!loadedElse && mustReturnValue) {
					throw ParserError(
					    startTok,
					    "When expression requires an else branch to produce a "
					    "value", "Add an 'else -> ...' branch to handle "
					    "unmatched cases when evaluated as an expression");
				}
				auto whenNode = context.whenNodePool.push(firstLine, initializer, mainIfNode);
				whenNode->setSpan(startTok, *token);
				// A branch after the first lives in the previous branch's
				// `ifFalse` block; that block and its IfNode run to the closing
				// '}' so position lookups (scopeAt, completions) can find it;
				// the `else` body (col set by loadBody) ends the chain
				for (IfNode *link = mainIfNode; link; ) {
					link->endLine = token->line;
					link->endCol = ExprNode::tokenLastCol(*token);
					BlockNode *next = link->ifFalse;
					if (!next || next->col != 0 || next->nodes.size() != 1 ||
					    next->nodes[0]->kind != NodeType::IF)
						break;
					next->endLine = token->line;
					next->endCol = ExprNode::tokenLastCol(*token);
					link = static_cast<IfNode *>(next->nodes[0]);
				}
				return whenNode;
			}
			case Lexer::TokenType::ELSE: {
				if (loadedElse) {
					throw ParserError(
					    *token,
					    "Duplicate 'else' branch", "'when' statement can "
					    "only have one 'else ->' branch");
				}
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected '->' after condition but not found", ""
					    "Separate branch condition and action with '->'");
				}
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected body but not found", "Provide an action "
					    "expression or block after '->'");
				}
				loadedElse = true;
				if (currentIfNode == nullptr) {
					IfNode *ifNode = context.ifPool.push(token->line, false);
					ifNode->col = 0;
					ifNode->endCol = 0;
					currentIfNode = ifNode;
					mainIfNode = ifNode;
					ifNode->condition =
					    context.constValuePool.push(token->line, true);
					ifNode->condition->col = 0;
					ifNode->condition->endCol = 0;
					loadBody<false>(in_data, ifNode->ifTrue.nodes, i, true, &ifNode->ifTrue);
					break;
				}
				currentIfNode->ifFalse =
				    context.blockNodePool.push(token->line);
				loadBody<false>(in_data, currentIfNode->ifFalse->nodes, i,
				                true, currentIfNode->ifFalse);
				break;
			}
			default: {
				if (loadedElse) {
					throw ParserError(
					    *token,
					    "'else' must be the last branch in 'when'", "Move "
					    "'else ->' branch to the very end of the when block");
				}
				auto condition = loadWhenCondition(in_data, i, value);
				if (!nextToken(&token, context.tokens, i)) {
					--i;
					throw ParserError(
					    context.tokens[i].line,
					    "Expected body but not found", "Provide an action "
					    "expression or block after '->' in when branch");
				}
				token = &context.tokens[i];
				IfNode *ifNode =
				    context.ifPool.push(token->line, mustReturnValue);
				ifNode->col = 0;
				ifNode->endCol = 0;
				ifNode->condition = condition;
				if (currentIfNode == nullptr) {
					mainIfNode = ifNode;
					currentIfNode = ifNode;
				} else {
					currentIfNode->ifFalse =
					    context.blockNodePool.push(token->line);
					currentIfNode->ifFalse->nodes.push_back(ifNode);
					currentIfNode = ifNode;
				}
				extractSmartCasts(in_data, ifNode->condition, ifNode->trueCasts, ifNode->falseCasts);
				// Extract casts against the source variable before replacing the
				// generated comparisons (including comma-separated alternatives).
				auto bindSubject = [&](auto &bind, HasClassIdNode *node) -> void {
					if (!subject || node->kind != NodeType::BINARY) return;
					auto *bin = static_cast<BinaryNode *>(node);
					if (bin->left == value) {
						bin->left = context.varPool.push(firstLine, subject, false, true);
					} else if (bin->op == Lexer::TokenType::OR_OR) {
						bind(bind, bin->left);
						bind(bind, bin->right);
					}
				};
				bindSubject(bindSubject, condition);
				for (auto &cast : ifNode->trueCasts) cast.apply();
				loadBody<false>(in_data, ifNode->ifTrue.nodes, i, true, &ifNode->ifTrue);
				for (auto &cast : ifNode->trueCasts) cast.restore();
				if (alwaysExits(&ifNode->ifTrue)) ifNode->trueBranchReturns = true;
				break;
			}
		}
	}
}

} // namespace Autolang

#endif