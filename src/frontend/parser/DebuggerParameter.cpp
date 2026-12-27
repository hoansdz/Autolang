#ifndef DEBUGGER_PARAMETER_CPP
#define DEBUGGER_PARAMETER_CPP

#include "frontend/ACompiler.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

static void parseLambdaDestructurePattern(
    in_func, size_t &i, DeclarationNode *sourceNode,
    std::vector<DestructurePatternItem> &destructurePatterns) {
	size_t myIndex = destructurePatterns.size();
	destructurePatterns.push_back(DestructurePatternItem{sourceNode, {}});

	SmallVector<DeclarationNode *, 8> targets;
	Lexer::Token *token = nullptr;
	while (true) {
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(context.tokens[i].line,
			                  "Expected parameter name or ')' in destructuring parameter");
		}
		if (expect(token, Lexer::TokenType::RPAREN)) {
			break;
		}
		if (expect(token, Lexer::TokenType::LPAREN)) {
			std::string subName = "__destruct_sub_" + std::to_string(token->line) + "_" + std::to_string(i);
			LexerStringId subNameId = context.createLexerStringIfNotExists(subName);
			auto *subTemp = context.makeDeclarationNode(
			    in_data, token->line, subNameId, context.lexerString[subNameId],
			    nullptr, true, false, true, false, false, 0, token->line, 0);
			subTemp->tokenIndex = i;
			subTemp->classId = DefaultClass::nullClassId;
			subTemp->mustInferenceNullable = true;
			targets.push_back(subTemp);
			parseLambdaDestructurePattern(in_data, i, subTemp, destructurePatterns);
		} else if (expect(token, Lexer::TokenType::IDENTIFIER) || expect(token, Lexer::TokenType::TO)) {
			if (token->indexData == lexerIdunderscore) {
				targets.push_back(nullptr);
			} else {
				std::string message = context.checkValidDeclarationName(token->indexData);
				if (!message.empty()) {
					throw ParserError(*token, message);
				}
				auto *targetNode = context.makeDeclarationNode(
				    in_data, token->line, token->indexData, context.lexerString[token->indexData],
				    nullptr, true, false, true, false, false,
				    token->col, token->endLine, ExprNode::tokenLastCol(*token));
				targetNode->tokenIndex = i;
				targetNode->classId = DefaultClass::nullClassId;
				targetNode->mustInferenceNullable = true;
				targets.push_back(targetNode);
			}
		} else {
			--i;
			throw ParserError(context.tokens[i].line,
			                  "Expected parameter name or '_' in destructuring parameter", "Provide a parameter name or '_' to ignore");
		}

		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(context.tokens[i].line,
			                  "Expected ',' or ')' in destructuring parameter");
		}
		if (expect(token, Lexer::TokenType::RPAREN)) {
			break;
		}
		if (!expect(token, Lexer::TokenType::COMMA)) {
			--i;
			throw ParserError(context.tokens[i].line,
			                  "Expected ',' or ')' in destructuring parameter");
		}
	}

	destructurePatterns[myIndex].targets = std::move(targets);
}

template <Lexer::TokenType closeBracket, bool mustHaveColon,
          bool allowDefaultValue>
Parameter *loadListDeclaration(in_func, size_t &i, bool allowVar) {
	Lexer::Token *token = &context.tokens[i];
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(context.tokens[i].line,
		                  "Bug: Lexer did not ensure a closing bracket");
	}
	auto parameter = context.parameterPool.push();
	switch (token->type) {
		case closeBracket: {
			parameter->defaultValuePos = 0;
			return parameter;
		}
		case Lexer::TokenType::VAR:
		case Lexer::TokenType::VAL: {
			if (!allowVar)
				throw ParserError(
				    *token,
				    token->toString(context) +
				        " can't be allowed here", "Do not use 'var' or "
				        "'val' keywords in function parameters unless in "
				        "constructor");
		}
		case Lexer::TokenType::IDENTIFIER:
		case Lexer::TokenType::TO: {
			--i;
			break;
		}
		case Lexer::TokenType::LPAREN: {
			if constexpr (closeBracket == Lexer::TokenType::MINUS_GT) {
				--i;
				break;
			}
			[[fallthrough]];
		}
		default:
			throw ParserError(
			    token ? *token : Lexer::Token{},
			    "Expected parameter name but not found", "Provide a "
			    "parameter name identifier");
	}
	bool addedDefaultValue = false;
	while (nextToken(&token, context.tokens, i)) {
		if constexpr (closeBracket == Lexer::TokenType::MINUS_GT) {
			if (expect(token, Lexer::TokenType::LPAREN)) {
				std::string paramName = "__param_destruct_" + std::to_string(token->line) + "_" + std::to_string(parameter->parameters.size());
				LexerStringId paramNameId = context.createLexerStringIfNotExists(paramName);
				auto *paramNode = context.makeDeclarationNode(
				    in_data, token->line, paramNameId, context.lexerString[paramNameId],
				    nullptr, true, false, false, false, false, 0, token->line, 0);
				paramNode->tokenIndex = i;
				paramNode->classId = DefaultClass::nullClassId;
				paramNode->mustInferenceNullable = true;
				parameter->parameters.push_back(paramNode);

				parseLambdaDestructurePattern(in_data, i, paramNode, parameter->destructurePatterns);

				if (!nextToken(&token, context.tokens, i)) {
					--i;
					break;
				}
				switch (token->type) {
					using namespace Lexer;
					case closeBracket: {
						if (!addedDefaultValue) {
							parameter->defaultValuePos = parameter->parameters.size();
						}
						return parameter;
					}
					case TokenType::COMMA: {
						continue;
					}
					default: {
						throw ParserError(
						    *token,
						    "Unexpected token '" + token->toString(context) +
						        "'", "Expected ',' or '->' after destructuring parameter");
					}
				}
			}
		}
		bool isVal = true;
		if (allowVar) {
			if (!expect(token, Lexer::TokenType::VAR) &&
			    !expect(token, Lexer::TokenType::VAL)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Expected var or val but not found", "Primary "
				    "constructor parameters must specify 'var' or 'val'");
			}
			isVal = token->type == Lexer::TokenType::VAL;
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Expected parameter name but not found", "Provide an "
				    "identifier for parameter name after 'var'/'val'");
			}
		}
		if (!expect(token, Lexer::TokenType::IDENTIFIER) &&
		    !expect(token, Lexer::TokenType::TO)) {
			throw ParserError(
			    *token,
			    "Expected identifier but not found", "Parameter name "
			    "must be a valid identifier");
		}
		Lexer::Token *nameToken = token;
		LexerStringId baseName = token->indexData;
		const auto &name = context.lexerString[token->indexData];
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected ':' after parameter name but not found", "Add "
			    "':' after parameter name to declare parameter type");
		}
		Autolang::ClassDeclaration *classDeclaration = nullptr;
		if (!expect(token, Lexer::TokenType::COLON)) {
			if constexpr (mustHaveColon) {
				throw ParserError(
				    *token,
				    "Expected ':' after parameter name but not found", ""
				    "Parameter type annotation requires ':'");
			}
		} else {
			classDeclaration =
			    loadClassDeclaration(in_data, i, token->line, false,
			                         closeBracket != Lexer::TokenType::MINUS_GT);
			if (!classDeclaration->isGenerics(in_data)) {
				context.allClassDeclarations.push_back(classDeclaration);
			}
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				break;
			}
		}
		// if (classDeclaration) {
		// 	std::cerr << name << ": " <<
		// classDeclaration->getName<true>(in_data) << "\n";
		// }
		auto node = context.makeDeclarationNode(
		    in_data, nameToken->line, baseName, name, classDeclaration, isVal,
		    false, classDeclaration ? classDeclaration->nullable : false, false,
		    false, nameToken->col, nameToken->endLine,
		    ExprNode::tokenLastCol(*nameToken));
		parameter->parameters.push_back(node);
		if (expect(token, Lexer::TokenType::EQUAL)) {
			if constexpr (!allowDefaultValue) {
				throw ParserError(
				    *token,
				    "Unexpected default value", "Default parameter values "
				    "are not allowed in this declaration");
			}
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(
				    context.tokens[i].line,
				    "Expected value after '=' but not found", "Provide a "
				    "default value expression after '='");
			}
			if (!addedDefaultValue) {
				addedDefaultValue = true;
				parameter->defaultValuePos = parameter->parameters.size() - 1;
			}
			auto value = loadExpression(in_data, 0, i);
			parameter->parameterDefaultValues.push_back(value);
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				break;
			}
		} else if (addedDefaultValue) {
			throw ParserError(
			    *token,
			    "Parameter with default value cannot precede parameter "
			    "without default value", "Place all parameters with "
			    "default values at the end of parameter list");
		}
		switch (token->type) {
			using namespace Lexer;
			case closeBracket: {
				if (!addedDefaultValue) {
					parameter->defaultValuePos = parameter->parameters.size();
				}
				return parameter;
			}
			case TokenType::COMMA: {
				// "(a: Int, b: Int,)": a comma may follow the last parameter
				if constexpr (closeBracket == TokenType::RPAREN) {
					if (i + 1 < context.tokens.size() &&
					    context.tokens[i + 1].type == closeBracket) {
						++i;
						if (!addedDefaultValue) {
							parameter->defaultValuePos = parameter->parameters.size();
						}
						return parameter;
					}
				}
				break;
			}
			default: {
				throw ParserError(
				    *token,
				    "Unexpected token '" + token->toString(context) +
				        "'", "Expected ',' or closing bracket in parameter "
				        "list");
			}
		}
	}
	--i;
	throw ParserError(context.tokens[i].line,
	                  "Bug: Lexer did not ensure a closing bracket");
}

template Parameter *
loadListDeclaration<Lexer::TokenType::RPAREN, true, true>(in_func, size_t &i,
                                                          bool allowVar);
template Parameter *
loadListDeclaration<Autolang::Lexer::OR, false, false>(in_func, size_t &i,
                                                       bool allowVar);
template Parameter *
loadListDeclaration<Lexer::TokenType::MINUS_GT, false, false>(in_func, size_t &i,
                                                              bool allowVar);

} // namespace Autolang

#endif
