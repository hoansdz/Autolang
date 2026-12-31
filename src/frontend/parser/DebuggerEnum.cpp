#ifndef DEBUGGER_ENUM_CPP
#define DEBUGGER_ENUM_CPP

#include "Debugger.hpp"
#include "frontend/ACompiler.hpp"
#include "shared/ClassFlags.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

inline void loadEnumBody(in_func, size_t &i, CreateClassNode *node,
                         uint32_t firstLine, AClass *lastClass) {
	Lexer::Token *token = &context.tokens[i];
	auto *classInfo = context.getCurrentClassInfo(in_data);
	while (true) {
		if (!nextToken(&token, context.tokens, i)) {
			throw ParserError(
			    firstLine,
			    "Bug: Lexer did not ensure a closing bracket", ""
			    "Ensure the enum body is properly enclosed with '}'");
		}
	initial:;
		switch (token->type) {
			case Lexer::TokenType::SEMI_COLON: {
				loadBody<true>(in_data, node->body.nodes, i, false);
				context.gotoClass(lastClass);
				return;
			}
			case Lexer::TokenType::IDENTIFIER: {
			loadValue:;
				auto &name = context.lexerString[token->indexData];
				// auto classDeclaration =
				//     context.classDeclarationAllocator.push();
				// classDeclaration->classId = node->classId;
				// classDeclaration->nullable = false;
				// classDeclaration->line = token->line;
				// auto declarationNode = context.makeDeclarationNode(
				//     in_data, token->line, false, name, classDeclaration,
				//     true, true, false, false);
				// declarationNode->accessModifier = Lexer::TokenType::PUBLIC;
				// declarationNode->mustInferenceNullable = false;
				auto it = classInfo->constValue.find(token->indexData);
				if (it != classInfo->constValue.end()) {
					throw ParserError(
					    *token,
					    "Duplicate value " + std::string(context.lexerString[token->indexData]) +
					        "", "Ensure each enum member name is unique");
				}
				Offset id = compile.registerEnumConstPool(node->classId);
				classInfo->constValue[token->indexData] =
				    context.constValuePool.push(token->line,
				                                compile.constPool[id], id);
				auto *enumClass = compile.classes[node->classId];
				if (enumClass) {
					enumClass->enumEntries.emplace_back(
					    compile.stringArena.allocateView(name), id);
				}
				if (!nextToken(&token, context.tokens, i)) {
					throw ParserError(
					    firstLine,
					    "Bug: Lexer did not ensure a closing bracket", ""
					    "Ensure the enum body is properly enclosed with '}'");
				}
				switch (token->type) {
					case Lexer::TokenType::COMMA: {
						if (!nextToken(&token, context.tokens, i) ||
						    !expect(token, Lexer::TokenType::IDENTIFIER)) {
							throw ParserError(
							    firstLine,
							    "Expected value name but not found", "Provide "
							    "an identifier for the enum member after ','");
						}
						goto loadValue;
					}
					case Lexer::TokenType::SEMI_COLON: {
						goto initial;
					}
					case Lexer::TokenType::RBRACE: {
						context.gotoClass(lastClass);
						return;
					}
					default: {
						throw ParserError(
						    *token,
						    "Expected value but '" + token->toString(context) +
						        "' found", "Provide an enum member name or "
						        "closing bracket '}'");
					}
				}
				break;
			}
			case Lexer::TokenType::RBRACE: {
				context.gotoClass(lastClass);
				return;
			}
			default: {
				throw ParserError(
				    *token,
				    "Expected value but '" + token->toString(context) +
				        "' found", "Provide an enum member name or "
				        "closing bracket '}'");
			}
		}
	}
}

void loadEnum(in_func, size_t &i) {
	ensureNoKeyword(in_data, i);
	ensureNoAnnotations(in_data, i);
	Lexer::Token *token = &context.tokens[i];
	uint32_t firstLine = token->line;

	uint32_t classFlags = ClassFlags::CLASS_IS_ENUM |
	                      ClassFlags::CLASS_NO_EXTENDS |
	                      ClassFlags::CLASS_NO_CONSTRUCTOR;

	// Name
	if (!nextTokenSameLine(&token, context.tokens, i, firstLine) ||
	    !expect(token, Lexer::TokenType::IDENTIFIER)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected name but not found", "Provide an identifier for the "
		    "enum name after 'enum'");
	}
	LexerStringId nameId = token->indexData;
	Lexer::Token nameToken = *token;
	std::string_view name = context.lexerString[nameId];

	if (nameId == lexerIdUnit) {
		throw ParserError(nameToken, "Enum name 'Unit' is reserved",
		                  "'Unit' is a built-in type alias for Void and cannot be used as an enum name.");
	}

	auto it = context.defaultClassMap.find(nameId);
	if (it != context.defaultClassMap.end()) {
		std::string hint = "Use a unique enum/class name";
		if (it->second < context.classInfo.size()) {
			auto prevClassInfo = context.classInfo[it->second];
			if (prevClassInfo && prevClassInfo->mode) {
				hint = "Previously defined at " + prevClassInfo->mode->path +
				       ":" + std::to_string(prevClassInfo->line) + ". " + hint;
			}
		}
		throw ParserError(
		    nameToken,
		    "Class " + std::string(name) + " already exists", hint);
	}

	auto node = context.newClasses.push(firstLine, nameId,
	                                    classFlags); // NewClasses managed
	node->nameLine = token->line;
	node->nameCol = token->col;
	node->nameEndLine = token->endLine ? token->endLine : token->line;
	node->nameEndCol = token->endCol ? token->endCol : (token->col + static_cast<uint32_t>(name.size()));
	node->pushClass(in_data);
	auto lastClass = context.getCurrentClass(in_data);
	auto clazz = compile.classes[node->classId];
	context.gotoClass(clazz);
	auto declarationThis = context.declarationNodePool.push(
	    firstLine, context.currentClassId, lexerIdthis, "this", nullptr, true,
	    false, false);
	declarationThis->classId = node->classId;
	//'this' is always input at first position
	declarationThis->id = 0;
	auto classInfo = context.getCurrentClassInfo(in_data);
	classInfo->declarationThis = declarationThis;

	if (!nextToken(&token, context.tokens, i)) {
		--i;
		context.newDefaultClassesMap[node->classId] = node;
		context.gotoClass(lastClass);
		return;
	}
	if (expect(token, Lexer::TokenType::LT)) {
		throw ParserError(
		    firstLine,
		    "Enum doesn't support generics", "Remove type parameter "
		    "declaration '<...>' from enum");
	} else {
		context.newDefaultClassesMap[node->classId] = node;
	}

	if (expect(token, Lexer::TokenType::EXTENDS)) {
		throw ParserError(
		    firstLine,
		    "Enum doesn't support extends", "Enums cannot inherit from "
		    "other classes; remove 'extends'");
	}
	// std::cerr<<"Clazz: "<<clazz->getName(compile)<<" "<<declarationThis->id<<"\n";
	// Has PrimaryConstructor
	//  bool hasPrimaryConstructor = false;
	if (expect(token, Lexer::TokenType::LPAREN)) {
		throw ParserError(
		    firstLine,
		    "Enum doesn't support primary constructor", "Remove constructor "
		    "parameters '(...)' from enum definition");
	}

	if (expect(token, Lexer::TokenType::LBRACE)) {
		loadEnumBody(in_data, i, node, firstLine, lastClass);
		context.gotoClass(lastClass);
	} else {
		context.gotoClass(lastClass);
		--i;
	}
}

} // namespace Autolang

#endif