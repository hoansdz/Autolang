#ifndef DEBUGGER_FUNCTION_CPP
#define DEBUGGER_FUNCTION_CPP

#include "frontend/ACompiler.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/FunctionFlags.hpp"

namespace Autolang {

static inline bool isSingleParamOperator(LexerStringId nameId) {
	switch (nameId) {
		case lexerIdcontains:
		case lexerIdplus:
		case lexerIdminus:
		case lexerIdtimes:
		case lexerIddiv:
		case lexerIdrem:
		case lexerIdcompareTo:
			return true;
		default:
			return false;
	}
}

static inline bool isSupportedOperatorName(LexerStringId nameId) {
	switch (nameId) {
		case lexerIdget:
		case lexerIdset:
		case lexerIdcontains:
		case lexerIdplus:
		case lexerIdminus:
		case lexerIdtimes:
		case lexerIddiv:
		case lexerIdrem:
		case lexerIdcompareTo:
		case lexerIdunaryMinus:
		case lexerIdunaryPlus:
		case lexerIdnot:
			return true;
		default:
			return false;
	}
}

static void checkGenericFunctionDuplicate(in_func, CreateFuncNode *node,
                                          LexerStringId nameId, uint32_t line) {
	auto it = context.genericFunctionMap.find(nameId);
	if (it == context.genericFunctionMap.end())
		return;
	auto currentFuncInfo = context.functionInfo[node->id];
	if (!currentFuncInfo || !context.preloadGenericData)
		return;
	size_t genericCount =
	    context.preloadGenericData->genericDeclarations.size();
	size_t paramCount = node->parameter->parameters.size();

	for (auto existingNode : it->second) {
		auto existingFuncInfo = context.functionInfo[existingNode->id];
		if (!existingFuncInfo || !existingFuncInfo->genericData)
			continue;
		if (existingFuncInfo->genericData->genericDeclarations.size() !=
		    genericCount)
			continue;
		if (existingNode->parameter->parameters.size() != paramCount)
			continue;

		bool match = true;
		for (size_t p = 0; p < paramCount; ++p) {
			auto p1 = node->parameter->parameters[p];
			auto p2 = existingNode->parameter->parameters[p];
			if (p1->nullable != p2->nullable) {
				match = false;
				break;
			}
			if (p1->classDeclaration && p2->classDeclaration) {
				if (p1->classDeclaration->baseClassLexerStringId !=
				    p2->classDeclaration->baseClassLexerStringId) {
					match = false;
					break;
				}
			} else if (p1->classDeclaration != p2->classDeclaration) {
				match = false;
				break;
			} else if (p1->classId != p2->classId) {
				match = false;
				break;
			}
		}

		if (match) {
			std::string prevPath =
			    existingNode->mode ? existingNode->mode->path : "unknown";
			throw ParserError(
			    line,
			    "Redefined function: " + currentFuncInfo->toString(in_data) +
			        "", "Previously defined at " + prevPath + ":" +
			        std::to_string(existingFuncInfo->line) +
			        ". Ensure the function signature is unique or remove the "
			        "duplicate definition");
		}
	}
}

static void registerExtensionToGenericClass(in_func, ClassId targetClassId,
                                            CreateFuncNode *node) {
	auto extClassInfo = context.classInfo[targetClassId];
	if (!extClassInfo || !extClassInfo->genericData)
		return;
	if (context.undoLog && context.undoLog->active) {
		context.undoLog->recordClassCreateFuncNodesTouch(targetClassId, extClassInfo->createFunctionNodes.size());
	}
	extClassInfo->createFunctionNodes.push_back(node);

	for (size_t cid = 0; cid < compile.classes.size(); ++cid) {
		auto clazz = compile.classes[cid];
		if (!clazz || clazz->genericBaseClassId != targetClassId)
			continue;
		auto subClassInfo = context.classInfo[cid];
		if (!subClassInfo)
			continue;
		auto paramCopy = node->parameter->copy(in_data);
		if (!paramCopy->parameters.empty() &&
		    paramCopy->parameters[0]->baseName == lexerIdthis) {
			paramCopy->parameters[0]->classId = cid;
		}
		auto newCreateFuncNode = context.newFunctions.push(
		    node->line, node->tokenIndex, cid, node->nameId,
		    nullptr, paramCopy, node->functionFlags & ~FunctionFlags::FUNC_SKIP_LOAD);
		newCreateFuncNode->mode = node->mode;
		if (node->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
			newCreateFuncNode->pushNativeFunction(
			    in_data, compile.functions[node->id]->native);
			compile.functions[newCreateFuncNode->id]->nativeNameStringOffset =
			    compile.functions[node->id]->nativeNameStringOffset;
		} else {
			newCreateFuncNode->pushFunction(in_data);
		}
		auto newFunc = compile.functions[newCreateFuncNode->id];
		auto newFuncInfo = context.functionInfo[newCreateFuncNode->id];
		auto funcInfo = context.functionInfo[node->id];
		newFunc->returnId = compile.functions[node->id]->returnId;
		if (node->classDeclaration) {
			if (!node->classDeclaration->classId) {
				node->classDeclaration->template load<true>(in_data);
				if (node->classDeclaration->classId) {
					newFunc->returnId = *node->classDeclaration->classId;
					node->classDeclaration->classId = std::nullopt;
				}
			} else {
				newFunc->returnId = *node->classDeclaration->classId;
			}
			if (node->classDeclaration) {
				newFuncInfo->returnClass =
				    node->classDeclaration->copy(in_data);
			}
		}
		auto lastCurrentFunctionId = context.currentFunctionId;
		auto lastCurrentClassId = context.currentClassId;
		context.gotoFunction(newCreateFuncNode->id);
		context.currentClassId = cid;
		newFuncInfo->body.nodes.reserve(funcInfo->body.nodes.size());
		for (auto &[declarationNode, value] : funcInfo->reflectDeclarationMap) {
			value =
			    static_cast<DeclarationNode *>(declarationNode->copy(in_data));
		}
		for (auto *bodyNode : funcInfo->body.nodes) {
			newFuncInfo->body.nodes.push_back(bodyNode->copy(in_data));
		}
		if (funcInfo->inferenceNode && !node->classDeclaration) {
			newFuncInfo->inferenceNode =
			    static_cast<ReturnNode *>(newFuncInfo->body.nodes[0]);
			newFuncInfo->inferenceNode->loaded = false;
			newFunc->returnId = DefaultClass::nullClassId;
			context.mustInferenceFunctionType.push_back(newFunc->id);
		}
		context.gotoFunction(lastCurrentFunctionId);
		context.currentClassId = lastCurrentClassId;
	}
}

CreateFuncNode *loadFunc(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	Lexer::Token funToken = *token;
	uint32_t firstLine = token->line;
	uint32_t tokenIndex = i;

	uint32_t functionFlags = 0;
	if (context.annotationFlags & AnnotationFlags::AN_NO_CONSTRUCTOR) {
		throw ParserError(firstLine,
		                  "@no_constructor is only supported on classes", ""
		                  "Remove @no_constructor from function declaration");
	}
	if (context.annotationFlags & AnnotationFlags::AN_NATIVE_DATA) {
		throw ParserError(firstLine,
		                  "@native_data is only supported on classes", ""
		                  "Remove @native_data from function declaration");
	}
	if (context.annotationFlags & AnnotationFlags::AN_NO_EXTENDS) {
		throw ParserError(firstLine,
		                  "@no_extends is only supported on classes", ""
		                  "Remove @no_extends from function declaration");
	}
	if (context.annotationFlags & AnnotationFlags::AN_JSON) {
		throw ParserError(firstLine,
		                  "@json is only supported on classes", ""
		                  "Remove @json from function declaration");
	}
	if (context.annotationFlags & AnnotationFlags::AN_NATIVE) {
		functionFlags |= FunctionFlags::FUNC_HAS_BODY;
		functionFlags |= FunctionFlags::FUNC_IS_NATIVE;
	}
	if (context.annotationFlags & AnnotationFlags::AN_OVERRIDE) {
		functionFlags |= FunctionFlags::FUNC_OVERRIDE;
	}
	if (context.annotationFlags & AnnotationFlags::AN_NO_OVERRIDE) {
		functionFlags |= FunctionFlags::FUNC_NO_OVERRIDE;
	}
	if (context.annotationFlags & AnnotationFlags::AN_OPERATOR) {
		functionFlags |= FunctionFlags::FUNC_IS_OPERATOR;
	}
	if (context.annotationFlags & AnnotationFlags::AN_IMPLICIT) {
		functionFlags |= FunctionFlags::FUNC_IS_IMPLICIT;
		context.annotationFlags &= ~AnnotationFlags::AN_IMPLICIT;
	}
	if (context.annotationFlags & AnnotationFlags::AN_WAIT_INPUT) {
		throw ParserError(firstLine,
		                  "@wait_input is currently not supported", ""
		                  "Remove @wait_input annotation");
	}
	std::string currentDescription;
	if (context.annotationFlags & AnnotationFlags::AN_DESCRIPTION) {
		auto &descToken =
		    context.annotationMetadata[AnnotationMetadataIndex::AMI_DESCRIPTION];
		currentDescription = std::string(context.lexerString[descToken.indexData]);
		context.annotationFlags &= ~AnnotationFlags::AN_DESCRIPTION;
	}
	bool hasStaticFlag = (context.modifierflags & ModifierFlags::MF_STATIC);
	if (!context.currentClassId || hasStaticFlag) {
		functionFlags |= FunctionFlags::FUNC_IS_STATIC;
		context.modifierflags &= ~ModifierFlags::MF_STATIC;
	}
	Lexer::TokenType accessModifier = getAndEnsureOneAccessModifier(in_data, i);
	switch (accessModifier) {
		case Lexer::TokenType::PUBLIC: {
			functionFlags |= FunctionFlags::FUNC_PUBLIC;
			break;
		}
		case Lexer::TokenType::PRIVATE: {
			functionFlags |= FunctionFlags::FUNC_PRIVATE;
			break;
		}
		case Lexer::TokenType::PROTECTED: {
			functionFlags |= FunctionFlags::FUNC_PROTECTED;
			break;
		}
		default:
			break;
	}
	// Generic parameters (Kotlin-style: fun <T> foo()) or Name
	context.preloadGenericData = nullptr;
	if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected name after 'fun' but not found", "Provide a valid "
		    "identifier for function name, e.g. 'fun foo()'");
	}
	if (expect(token, Lexer::TokenType::LT)) {
		functionFlags |= FunctionFlags::FUNC_SKIP_LOAD;
		context.preloadGenericData = loadGenericParameters(in_data, i);
		context.isInGeneric = false;
		if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
			--i;
			throw ParserError(
			    firstLine,
			    "Expected function name after generic parameters", ""
			    "Provide a function name, e.g. 'fun <T> foo()'");
		}
	}
	if (!expect(token, Lexer::TokenType::IDENTIFIER) &&
	    !expect(token, Lexer::TokenType::TO) &&
	    !expect(token, Lexer::TokenType::NOT)) {
		--i;
		throw ParserError(
		    firstLine,
		    "Expected name after 'fun' but not found", "Provide a valid "
		    "identifier for function name, e.g. 'fun foo()'");
	}
	std::optional<ClassId> initialClassId = context.currentClassId;
	std::optional<LexerStringId> classNameId;
	std::optional<ClassId> specializedExtensionClassId;
	LexerStringId nameId = (token->type == Lexer::TokenType::NOT) ? lexerIdnot : token->indexData;
	Lexer::Token nameToken = *token;
	if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
		--i;
		throw ParserError(firstLine,
		                  "Expected '(' after function name but not "
		                  "found", "Add '(' to start parameter list");
	}
	bool isNullableReceiver = false;
	if (token->type == Lexer::TokenType::LT) {
		auto classIt = compile.classMap.find(std::string(context.lexerString[nameId]));
		if (classIt != compile.classMap.end() &&
		    context.classInfo[classIt->second]->genericData != nullptr) {
			if (!context.preloadGenericData) {
				std::vector<ClassDeclaration *> inputVecs;
				bool isGen = false;
				loadListGenericDeclarationType(in_data, i, firstLine, false, inputVecs, isGen);
				if (!isGen) {
					auto targetClassDecl = context.classDeclarationAllocator.push();
					targetClassDecl->baseClassLexerStringId = nameId;
					targetClassDecl->inputClassId = std::move(inputVecs);
					targetClassDecl->line = firstLine;
					targetClassDecl->isGeneric = false;
					targetClassDecl->template load<true>(in_data);
					if (targetClassDecl->classId) {
						specializedExtensionClassId = *targetClassDecl->classId;
					}
				} else {
					auto genericData = context.genericDataPool.push();
					for (auto *cd : inputVecs) {
						auto genDecl = context.genericDeclarationNodePool.push(
						    firstLine, cd->baseClassLexerStringId);
						genericData->genericDeclarations.push_back(genDecl);
					}
					context.preloadGenericData = genericData;
					context.isInGeneric = false;
				}
			} else {
				int ltDepth = 1;
				while (ltDepth > 0 &&
				       nextTokenSameLine(&token, context.tokens, i, firstLine)) {
					if (token->type == Lexer::TokenType::LT) {
						++ltDepth;
					} else if (token->type == Lexer::TokenType::GT) {
						--ltDepth;
					}
				}
			}
			if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
				--i;
				throw ParserError(
				    firstLine,
				    "Expected '.' after generic class name in extension "
				    "declaration", "Use syntax 'ClassName<...>.methodName()'");
			}
		}
	}
	if (token->type == Lexer::TokenType::QMARK_DOT) {
		isNullableReceiver = true;
	} else if (token->type == Lexer::TokenType::QMARK) {
		if (nextTokenSameLine(&token, context.tokens, i, firstLine) &&
		    token->type == Lexer::TokenType::DOT) {
			isNullableReceiver = true;
		} else {
			--i;
		}
	}
	if (token->type != Lexer::TokenType::DOT && !isNullableReceiver && context.currentClassId &&
	    !hasStaticFlag) {
		auto clazz = context.getCurrentClass(in_data);
		if (!(clazz->classFlags & ClassFlags::CLASS_NO_CONSTRUCTOR) &&
		    context.lexerString[nameId] == clazz->getName(compile)) {
			auto classInfo = context.getCurrentClassInfo(in_data);
			if (classInfo->primaryConstructor) {
				throw ParserError(
				    firstLine,
				    "Cannot declare constructor in a data class", ""
				    "Data classes use primary constructor header 'class "
				    "Name(...)'");
			}
			if (functionFlags & FunctionFlags::FUNC_OVERRIDE) {
				throw ParserError(
				    firstLine,
				    "@override is only supported on functions", ""
				    "Remove @override from constructor declaration");
			}
			if (functionFlags & FunctionFlags::FUNC_NO_OVERRIDE) {
				throw ParserError(
				    firstLine,
				    "@no_override is only supported on functions", ""
				    "Remove @no_override from constructor declaration");
			}
			if (functionFlags & FunctionFlags::FUNC_IS_OPERATOR) {
				throw ParserError(
				    firstLine,
				    "@operator is not supported on constructors", ""
				    "Remove @operator from constructor declaration");
			}
			if ((clazz->classFlags & ClassFlags::CLASS_NATIVE_DATA) &&
			    !(functionFlags & FunctionFlags::FUNC_IS_NATIVE)) {
				throw ParserError(
				    firstLine,
				    "Class " + clazz->getName(compile) +
				        " is marked @native_data, so the constructor must be "
				        "native", "Add @native(\"name\") to constructor");
			}
			loadConstructorBody(in_data, i, firstLine, functionFlags, clazz,
			                    classInfo);
			return nullptr;
		}
	}
	if (token->type == Lexer::TokenType::DOT || isNullableReceiver) {
		if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
			--i;
			throw ParserError(
			    firstLine, "Expected function name after class name: '" +
			                   std::string(context.lexerString[nameId]) +
			                   "' but not found", "Specify member function "
			                   "name after dot, e.g. 'Class.foo()'");
		}
		switch (token->type) {
			case Lexer::TokenType::LT: {
				throw ParserError(
				    firstLine,
				    "Generic class extension hasn't supported yet", ""
				    "Remove generic type arguments from class extension");
			}
			case Lexer::TokenType::NOT:
			case Lexer::TokenType::TO:
			case Lexer::TokenType::IDENTIFIER: {
				classNameId = nameId;
				nameId = (token->type == Lexer::TokenType::NOT) ? lexerIdnot : token->indexData;
				nameToken = *token;
				if (isNullableReceiver) {
					functionFlags |= FunctionFlags::FUNC_NULLABLE_RECEIVER;
				}
				if (!hasStaticFlag) {
					functionFlags |= FunctionFlags::FUNC_UNUSABLE;
					functionFlags &= ~FunctionFlags::FUNC_IS_STATIC;
				}
				if (context.currentClassId) {
					auto itCurrent =
					    compile.classMap.find(std::string(context.lexerString[*classNameId]));
					if (itCurrent != compile.classMap.end() &&
					    itCurrent->second == *context.currentClassId) {
						functionFlags &= ~FunctionFlags::FUNC_UNUSABLE;
					} else {
						throw ParserError(
						    *token,
						    "Error: Extension function are not "
						    "allowed inside class", "Declare extension "
						    "function at file scope outside class");
					}
				}
				if (context.currentFunctionId != context.mainFunctionId) {
					throw ParserError(
					    *token,
					    "Error: Extension function are not "
					    "allowed inside function", "Declare extension "
					    "function at file scope outside function");
				}
				if (context.currentClosureNode) {
					throw ParserError(
					    *token,
					    "Error: Extension function are not "
					    "allowed inside closure", "Declare extension "
					    "function at file scope outside closure");
				}
				if (specializedExtensionClassId) {
					context.currentClassId = specializedExtensionClassId;
				} else {
					auto it =
					    compile.classMap.find(std::string(context.lexerString[*classNameId]));
					if (it == compile.classMap.end()) {
						throw ParserError(firstLine,
						                  "Cannot find class name: '" +
						                      std::string(context.lexerString[*classNameId]) +
						                      "'. Extension must be declared after "
						                      "class", "Ensure target class is "
						                      "declared before creating extension");
					}
					context.currentClassId = it->second;
					auto extClassInfo = context.classInfo[it->second];
					if (extClassInfo && extClassInfo->genericData) {
						if (context.preloadGenericData) {
							for (size_t g = 0;
							     g < context.preloadGenericData->genericDeclarations.size();
							     ++g) {
								auto srcDecl =
								    context.preloadGenericData->genericDeclarations[g];
								GenericDeclarationNode *targetDecl = nullptr;
								targetDecl = extClassInfo->findGenericDeclaration(
								    srcDecl->nameId);
								if (!targetDecl &&
								    g < extClassInfo->genericData
								            ->genericDeclarations.size()) {
									targetDecl = extClassInfo->genericData
									                 ->genericDeclarations[g];
								}
								if (targetDecl) {
									for (auto *cd : srcDecl->allClassDeclarations) {
										if (context.undoLog && context.undoLog->active) {
											context.undoLog->recordGenericDeclAllDeclsTouch(targetDecl, targetDecl->allClassDeclarations.size());
										}
										targetDecl->allClassDeclarations.push_back(cd);
									}
									for (auto *cn : srcDecl->allCallNodes) {
										if (context.undoLog && context.undoLog->active) {
											context.undoLog->recordGenericDeclAllCallsTouch(targetDecl, targetDecl->allCallNodes.size());
										}
										targetDecl->allCallNodes.push_back(cn);
									}
								}
							}
							context.preloadGenericData = nullptr;
						}
					}
				}
				if (!nextTokenSameLine(&token, context.tokens, i, firstLine)) {
					--i;
					throw ParserError(
					    firstLine,
					    "Expected '(' after function name but not found", ""
					    "Add '(' to start parameter list");
				}
				break;
			}
			default: {
				throw ParserError(firstLine,
				                  "Expected function name after class name: '" +
				                      std::string(context.lexerString[*classNameId]) +
				                      "' but not found", "Specify member "
				                      "function name after dot");
			}
		}
	}
	if (!context.currentClassId && context.modifierflags) {
		switch (accessModifier) {
			case Lexer::TokenType::PUBLIC: {
				throw ParserError(
				    *token,
				    "Error: 'public' can only be used for class members", ""
				    "Remove 'public' modifier from file-level function");
				break;
			}
			case Lexer::TokenType::PRIVATE: {
				throw ParserError(*token,
				                  "Error: 'private' can only be used for class "
				                  "members", "Remove 'private' modifier "
				                  "from file-level function");
				break;
			}
			case Lexer::TokenType::PROTECTED: {
				throw ParserError(*token,
				                  "Error: 'protected' can only be used for "
				                  "class members", "Remove 'protected' "
				                  "modifier from file-level function");
				break;
			}
			default:
				break;
		}
	}
	switch (nameId) {
		case lexerId__FILE__: {
			throw ParserError(nameToken, "__FILE__ is a magic const", ""
			                             "Choose a different function name");
		}
		case lexerId__LINE__: {
			throw ParserError(nameToken, "__LINE__ is a magic const", ""
			                             "Choose a different function name");
		}
		case lexerId__FUNC__: {
			throw ParserError(nameToken, "__FUNC__ is a magic const", ""
			                             "Choose a different function name");
		}
		case lexerId__CLASS__: {
			if (!context.currentClassId) {
				throw ParserError(
				    nameToken,
				    "Function name cannot be empty; __CLASS__ "
				    "must be used inside a class", "Use __CLASS__ only "
				    "within class method declarations");
			}
			auto clazz = context.getCurrentClass(in_data);
			auto classInfo = context.getCurrentClassInfo(in_data);
			if (!classInfo->genericData) {
				nameId = context.createLexerStringIfNotExists(
				    clazz->getName(compile));
				break;
			}
			nameId = lexerId__CLASS__;
			break;
		}
		case lexerIdsuper: {
			throw ParserError(nameToken, "'super' is a reserved keyword", ""
			                             "Choose a different function name");
		}
		default: {
			break;
		}
	}

	if (functionFlags & FunctionFlags::FUNC_IS_OPERATOR) {
		if (!isSupportedOperatorName(nameId)) {
			throw ParserError(
			    nameToken,
			    "'" + std::string(context.lexerString[nameId]) +
			        "' is not a supported operator function name", "Supported operator "
			        "function names are 'get', 'set', 'contains', 'plus', 'minus', 'times', 'div', 'rem', 'compareTo', 'unaryMinus', 'unaryPlus', 'not'");
		}
	}

	if (!context.preloadGenericData && expect(token, Lexer::TokenType::LT)) {
		functionFlags |= FunctionFlags::FUNC_SKIP_LOAD;
		context.preloadGenericData = loadGenericParameters(in_data, i);
		context.isInGeneric = false;
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(context.tokens[i].line,
			                  "Generics function must have body", ""
			                  "Provide function body or implementation");
		}
	}

	// Arguments
	if (!expect(token, Lexer::TokenType::LPAREN)) {
		throw ParserError(firstLine,
		                  "Expected '(' but '" +
		                      context.tokens[i].toString(context) +
		                      "' found", "Ensure function parameters are "
		                      "enclosed in '(' and ')'");
	}
	auto parameter = loadListDeclaration(in_data, i);
	if (functionFlags & FunctionFlags::FUNC_IS_OPERATOR) {
		size_t paramCount = parameter->parameters.size();
		switch (nameId) {
			case lexerIdget:
				if (paramCount < 1) {
					throw ParserError(
					    nameToken,
					    "Operator 'get' requires at least 1 parameter", ""
					    "Define 'get' with at least 1 index parameter, e.g. '@operator fun get(index: Int)'");
				}
				break;
			case lexerIdset:
				if (paramCount < 2) {
					throw ParserError(
					    nameToken,
					    "Operator 'set' requires at least 2 parameters", ""
					    "Define 'set' with index and value parameters, e.g. '@operator fun set(index: Int, value: T)'");
				}
				break;
			case lexerIdunaryMinus:
			case lexerIdunaryPlus:
			case lexerIdnot:
				if (paramCount != 0) {
					throw ParserError(
					    nameToken,
					    "Operator '" + std::string(context.lexerString[nameId]) + "' requires 0 parameters", ""
					    "Define '" + std::string(context.lexerString[nameId]) + "' without parameters, e.g. '@operator fun " +
					    std::string(context.lexerString[nameId]) + "(): T'");
				}
				break;
			default:
				if (isSingleParamOperator(nameId) && paramCount != 1) {
					throw ParserError(
					    nameToken,
					    "Operator '" + std::string(context.lexerString[nameId]) + "' requires exactly 1 parameter", ""
					    "Define '" + std::string(context.lexerString[nameId]) + "' with 1 parameter, e.g. '@operator fun " +
					    std::string(context.lexerString[nameId]) + "(other: T)'");
				}
				break;
		}
	}
	if (functionFlags & FunctionFlags::FUNC_IS_IMPLICIT) {
		if (parameter->defaultValuePos > 1) {
			throw ParserError(
			    nameToken,
			    "Implicit function must have at most 1 required parameter", ""
			    "Provide default values for additional parameters or declare function with at most 1 parameter");
		}
	}
	if (!parameter->parameterDefaultValues.empty() &&
	    !context.preloadGenericData) {
		if (context.currentClassId) {
			auto classInfo = context.classInfo[*context.currentClassId];
			if (!classInfo->genericData) {
				context.defaultValueParameter.push_back(parameter);
			}
		} else {
			context.defaultValueParameter.push_back(parameter);
		}
	}
	ClassDeclaration *classDeclaration = nullptr;
	// Return class name
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		if (functionFlags & FunctionFlags::FUNC_IS_NATIVE)
			goto createFunc;
		throw ParserError(firstLine,
		                  "Expected body but not found", "Provide function "
		                  "body '{ ... }' or '@native' annotation");
	}
	if (token->type == Lexer::TokenType::COLON) {
		classDeclaration = loadClassDeclaration(in_data, i, token->line, true);
		if (!classDeclaration->isGenerics(in_data)) {
			context.allClassDeclarations.push_back(classDeclaration);
		}
		if (classDeclaration->nullable) {
			functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
		}
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			if (functionFlags & FunctionFlags::FUNC_IS_NATIVE)
				goto createFunc;
			throw ParserError(firstLine,
			                  "Expected body but not found", "Provide "
			                  "function body '{ ... }' or '=' expression");
		}
	}

	switch (token->type) {
		case Lexer::TokenType::LBRACE: {
			if (functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
				--i;
				throw ParserError(
				    firstLine,
				    "@native function must not have a body", "End native "
				    "function header without '{ ... }' body");
			}
			break;
		}
		case Lexer::TokenType::EQUAL: {
			if (functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
				--i;
				throw ParserError(
				    firstLine,
				    "@native function must not have a body", "End native "
				    "function header without '=' expression");
			}
			if (!nextToken(&token, context.tokens, i)) {
				throw ParserError(
				    firstLine, "Expected value after '=' but not found", ""
				               "Provide an expression after '='");
			}
			if (!(functionFlags & FunctionFlags::FUNC_IS_STATIC) &&
			    context.currentClassId) {
				parameter->parameters.insert(
				    parameter->parameters.begin(),
				    context.getCurrentClassInfo(in_data)->declarationThis);
				parameter->defaultValuePos += 1;
			}
			CreateFuncNode *node = context.newFunctions.push(
			    firstLine, tokenIndex, context.currentClassId, nameId,
			    classDeclaration, std::move(parameter), functionFlags);
			node->pushFunction(in_data);
			auto func = compile.functions[node->id];
			auto funcInfo = context.functionInfo[node->id];
			if (context.preloadGenericData) {
				if (context.currentClassId) {
					auto currentClassInfo = context.getCurrentClassInfo(in_data);
					if (context.undoLog && context.undoLog->active) {
						context.undoLog->recordClassGenericFuncTouch(*context.currentClassId, nameId);
					}
					currentClassInfo->genericFunctionMap[nameId].push_back(node);
					funcInfo->genericData = context.preloadGenericData;
				} else {
					checkGenericFunctionDuplicate(in_data, node, nameId, firstLine);
					if (context.undoLog && context.undoLog->active) {
						context.undoLog->recordGenericFuncTouch(nameId);
					}
					context.genericFunctionMap[nameId].push_back(node);
					funcInfo->genericData = context.preloadGenericData;
				}
			}
			func->returnId = DefaultClass::nullClassId;
			context.gotoFunction(node->id);
			auto &scope = funcInfo->scopes.back();

			for (size_t i = 0; i < node->parameter->parameters.size(); ++i) {
				auto *param = node->parameter->parameters[i];
				param->id = i;
				scope[param->baseName] = param;
			}

			const size_t bodyTokenIndex = i;
			auto returnNode =
			    context.returnPool.push(firstLine, context.currentFunctionId,
			                            loadExpression(in_data, 0, i));
			funcInfo->body.nodes.push_back(returnNode);
			funcInfo->inferenceNode = returnNode;
			if (i < context.tokens.size()) {
				funcInfo->body.setSpan(context.tokens[bodyTokenIndex], context.tokens[i]);
				node->endLine = funcInfo->body.endLine;
				node->endCol = funcInfo->body.endCol;
			}
			if (context.currentClassId) {
				auto classInfo = context.getCurrentClassInfo(in_data);
				if (!classInfo->genericData) {
					context.mustInferenceFunctionType.push_back(node->id);
				} else {
					returnNode->loaded = true;
				}
			} else if (!context.preloadGenericData) {
				context.mustInferenceFunctionType.push_back(node->id);
			}
			context.gotoFunction(context.mainFunctionId);
			context.preloadGenericData = nullptr;
			if (context.isInGeneric)
				context.isInGeneric = false;
			if (classNameId) {
				if (!initialClassId.has_value() && context.currentClassId) {
					if (!specializedExtensionClassId) {
						registerExtensionToGenericClass(in_data, *context.currentClassId, node);
					}
					context.currentClassId = std::nullopt;
				} else {
					context.currentClassId = initialClassId;
				}
			}
			return node;
		}
		default: {
			--i;
			if (!(functionFlags & FunctionFlags::FUNC_IS_NATIVE)) {
				throw ParserError(firstLine,
				                  "Expected body but not found", "Provide "
				                  "function body '{ ... }' or '=' expression");
			}
			break;
		}
	}

createFunc:;
	// Add this
	if (!(functionFlags & FunctionFlags::FUNC_IS_STATIC) &&
	    context.currentClassId) {
		parameter->parameters.insert(
		    parameter->parameters.begin(),
		    context.getCurrentClassInfo(in_data)->declarationThis);
		parameter->defaultValuePos += 1;
	}

	CreateFuncNode *node = context.newFunctions.push(
	    firstLine, tokenIndex, context.currentClassId, nameId, classDeclaration,
	    parameter, functionFlags);
	node->col = context.tokens[tokenIndex].col;
	node->description = std::move(currentDescription);
	if (functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		auto &token =
		    context.annotationMetadata[AnnotationMetadataIndex::AMI_NATIVE];
		const auto &name = context.lexerString[token.indexData];
		auto *native = context.mode->findNativeFunction(std::string(name));
		if (!native) {
			throw ParserError(nameToken,
			                  std::string("Native function name '") + std::string(name) +
			                      "' could not be found", "Register native "
			                      "function binding in host environment");
		}
		node->pushNativeFunction(in_data, native);
		auto func = compile.functions[node->id];
		if (!name.empty()) {
			func->nativeNameStringOffset =
			    compile.stringArena.push_back(std::string(name));
		}
		auto funcInfo = context.functionInfo[node->id];
		if (context.preloadGenericData) {
			if (context.currentClassId) {
				auto currentClassInfo = context.getCurrentClassInfo(in_data);
				if (context.undoLog && context.undoLog->active) {
					context.undoLog->recordClassGenericFuncTouch(*context.currentClassId, nameId);
				}
				currentClassInfo->genericFunctionMap[nameId].push_back(node);
				funcInfo->genericData = context.preloadGenericData;
				context.preloadGenericData = nullptr;
			} else {
				checkGenericFunctionDuplicate(in_data, node, nameId, firstLine);
				if (context.undoLog && context.undoLog->active) {
					context.undoLog->recordGenericFuncTouch(nameId);
				}
				context.genericFunctionMap[nameId].push_back(node);
				funcInfo->genericData = context.preloadGenericData;
				context.preloadGenericData = nullptr;
			}
		}
		// auto func = compile.functions[node->id];
		// context.gotoFunction(node->id);
		// for (size_t i = 1; i < node->parameter->parameters.size(); ++i) {
		// 	auto *param = node->parameter->parameters[i];
		// 	param->id = i;
		// }
		// context.gotoFunction(context.mainFunctionId);
		if (context.isInGeneric)
			context.isInGeneric = false;
		if (classNameId) {
			if (!initialClassId.has_value() && context.currentClassId) {
				if (!specializedExtensionClassId) {
					registerExtensionToGenericClass(in_data, *context.currentClassId, node);
				}
				context.currentClassId = std::nullopt;
			} else {
				context.currentClassId = initialClassId;
			}
		}
		return node;
	} else {
		node->pushFunction(in_data);
	}
	// compile.funcMap[compile.functions[node->id].name]->push_back(node->id);
	auto func = compile.functions[node->id];
	auto funcInfo = context.functionInfo[node->id];
	if (!classDeclaration) {
		func->returnId = DefaultClass::voidClassId;
	}
	if (context.preloadGenericData) {
		if (context.currentClassId) {
			auto currentClassInfo = context.getCurrentClassInfo(in_data);
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordClassGenericFuncTouch(*context.currentClassId, nameId);
			}
			currentClassInfo->genericFunctionMap[nameId].push_back(node);
			funcInfo->genericData = context.preloadGenericData;
		} else {
			checkGenericFunctionDuplicate(in_data, node, nameId, firstLine);
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordGenericFuncTouch(nameId);
			}
			context.genericFunctionMap[nameId].push_back(node);
			funcInfo->genericData = context.preloadGenericData;
		}
	}
	// std::cerr<<"Created "<<name+"()"<<" ->
	// "<<compile.classes[func->returnId]->getName(compile)<<"\n";
	context.gotoFunction(node->id);
	auto &scope = funcInfo->scopes.back();
	for (size_t i = 0; i < node->parameter->parameters.size(); ++i) {
		auto *param = node->parameter->parameters[i];
		param->id = i;
		scope[param->baseName] = param;
	}
	try {
		context.justFindStaticMember =
		    (func->functionFlags & FunctionFlags::FUNC_IS_STATIC);
		bool finished = loadBody<false>(in_data, funcInfo->body.nodes, i, true, &funcInfo->body);
		node->endLine = funcInfo->body.endLine;
		node->endCol = funcInfo->body.endCol;
		context.justFindStaticMember = false;
		context.gotoFunction(context.mainFunctionId);
		context.preloadGenericData = nullptr;
		if (context.isInGeneric)
			context.isInGeneric = false;
		if (finished && classDeclaration &&
		    classDeclaration->baseClassLexerStringId != lexerIdVoid &&
		    classDeclaration->baseClassLexerStringId != lexerIdUnit) {
			auto checkHasReturn = [](auto &self, ExprNode *exprNode) -> bool {
				if (!exprNode)
					return false;
				if (exprNode->kind == NodeType::RET ||
				    exprNode->kind == NodeType::THROW)
					return true;
				if (exprNode->kind == NodeType::WHEN)
					return self(self, static_cast<WhenNode *>(exprNode)->ifNode);
				if (exprNode->kind == NodeType::BLOCK) {
					for (auto child : static_cast<BlockNode *>(exprNode)->nodes) {
						if (self(self, child))
							return true;
					}
					return false;
				}
				// Every branch must return, so an "else" is needed
				if (exprNode->kind == NodeType::IF) {
					auto ifNode = static_cast<IfNode *>(exprNode);
					return ifNode->ifFalse && self(self, &ifNode->ifTrue) &&
					       self(self, ifNode->ifFalse);
				}
				if (exprNode->kind == NodeType::TRY_CATCH) {
					auto tc = static_cast<TryCatchNode *>(exprNode);
					for (auto child : tc->body.nodes) {
						if (self(self, child))
							return true;
					}
					if (tc->hasCatch) {
						for (auto &clause : tc->catchClauses) {
							for (auto child : clause.body.nodes) {
								if (self(self, child))
									return true;
							}
						}
					}
					if (tc->hasFinally) {
						for (auto child : tc->finallyBody.nodes) {
							if (self(self, child))
								return true;
						}
					}
				}
				return false;
			};
			bool hasReturn = false;
			if (!funcInfo->body.nodes.empty()) {
				auto *last = funcInfo->body.nodes.back();
				if (last && last->kind == NodeType::WHILE) {
					hasReturn = static_cast<WhileNode *>(last)->isEndless();
				}
			}
			for (size_t i = funcInfo->body.nodes.size(); i-- > 0;) {
				if (checkHasReturn(checkHasReturn, funcInfo->body.nodes[i])) {
					hasReturn = true;
					break;
				}
			}
			if (!hasReturn) {
				context.deferredMissingReturnErrors.push_back(
				    {node->mode,
				     ParserError(funToken,
				                 "Function " + func->getName(compile) +
				                     " is missing a return statement", ""
				                     "Return a value of type '" +
				                     classDeclaration->getName(in_data) + "'")});
			}
		}
	} catch (ParserError &err) {
		locateParserError(context.tokens, err, i);
		context.gotoFunction(context.mainFunctionId);
		context.preloadGenericData = nullptr;
		if (context.isInGeneric)
			context.isInGeneric = false;
		if (classNameId) {
			context.currentClassId = initialClassId;
		}
		throw err;
	}

	if (classNameId) {
		if (!initialClassId.has_value() && context.currentClassId) {
			if (!specializedExtensionClassId) {
				registerExtensionToGenericClass(in_data, *context.currentClassId, node);
			}
			context.currentClassId = std::nullopt;
		} else {
			context.currentClassId = initialClassId;
		}
	}
	return node;
}

template <bool hasParams> CreateClosureNode *loadClosure(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	Lexer::Token startTok = *token;
	uint32_t firstLine = token->line;
	if (!nextToken(&token, context.tokens, i)) {
		--i;
		throw ParserError(firstLine, "Expected body but not found", ""
		                             "Provide closure body inside '{ ... }'");
	}
	Autolang::Parameter *parameter;
	auto classDeclaration = context.classDeclarationAllocator.push();
	classDeclaration->classId = DefaultClass::functionClassId;
	classDeclaration->baseClassLexerStringId = lexerIdFunction;
	classDeclaration->nullable = false;
	bool loadedLBrace = true;
	bool canImplicitIt = false;
	if constexpr (hasParams) {
		switch (token->type) {
		case Lexer::TokenType::OR: {
			parameter = loadListDeclaration<Autolang::Lexer::OR, false, false>(
			    in_data, i, false);
			classDeclaration->inputClassId.reserve(
			    parameter->parameters.size() + 1);
			classDeclaration->inputClassId.push_back(nullptr);
			classDeclaration->line = firstLine;
			// if (!isGeneric) {
			// 	context.allClassDeclarations.push_back(classDeclaration);
			// }
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(firstLine,
				                  "Expected body but not found", "Provide "
				                  "closure body inside '{ ... }'");
			}
			if (!expect(token, Lexer::TokenType::MINUS_GT)) {
				--i;
				goto createClosure;
			}
			loadedLBrace = false;
			if (!nextToken(&token, context.tokens, i) ||
			    !expect(token, Lexer::TokenType::LBRACE)) {
				--i;
				throw ParserError(firstLine,
				                  "Expected body but not found", "Provide "
				                  "closure body inside '{ ... }'");
			}
			break;
		}
		case Lexer::TokenType::MINUS_GT: {
			parameter = context.parameterPool.push();
			classDeclaration->inputClassId.push_back(nullptr);
			classDeclaration->line = firstLine;
			loadedLBrace = true;
			goto createClosure;
		}
		case Lexer::TokenType::OR_OR: {
			parameter = context.parameterPool.push();
			classDeclaration->inputClassId.push_back(nullptr);
			classDeclaration->line = firstLine;
			if (!nextToken(&token, context.tokens, i)) {
				--i;
				throw ParserError(firstLine,
				                  "Expected body but not found", "Provide "
				                  "closure body inside '{ ... }'");
			}
			if (!expect(token, Lexer::TokenType::MINUS_GT)) {
				--i;
				goto createClosure;
			}
			loadedLBrace = false;
			if (!nextToken(&token, context.tokens, i) ||
			    !expect(token, Lexer::TokenType::LBRACE)) {
				--i;
				throw ParserError(firstLine,
				                  "Expected body but not found", "Provide "
				                  "closure body inside '{ ... }'");
			}
			break;
		}
		default: {
			if (hasArrowAtCurrentBraceLevel(context.tokens, i)) {
				--i;
				parameter = loadListDeclaration<Lexer::TokenType::MINUS_GT, false, false>(
				    in_data, i, false);
				classDeclaration->inputClassId.reserve(
				    parameter->parameters.size() + 1);
				classDeclaration->inputClassId.push_back(nullptr);
				classDeclaration->line = firstLine;
				loadedLBrace = true;
				goto createClosure;
			} else {
				--i;
				parameter = context.parameterPool.push();
				classDeclaration->inputClassId.push_back(nullptr);
				if (hasItIdentifierAtCurrentBraceLevel(context, context.tokens, i)) {
					LexerStringId itNameId = context.createLexerStringIfNotExists("it");
					const auto &itName = context.lexerString[itNameId];
					auto itDeclaration = context.makeDeclarationNode(
					    in_data, firstLine, itNameId, itName, nullptr, true,
					    false, false, false, false, 0, firstLine, 0);
					parameter->parameters.push_back(itDeclaration);
				} else {
					canImplicitIt = true;
				}
				classDeclaration->line = firstLine;
				loadedLBrace = true;
				goto createClosure;
			}
		}
		}
	} else {
		parameter = context.parameterPool.push();
		classDeclaration->inputClassId.push_back(nullptr);
		classDeclaration->line = firstLine;
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(firstLine,
			                  "Expected body but not found", "Provide "
			                  "closure body inside '{ ... }'");
		}
		if (!expect(token, Lexer::TokenType::MINUS_GT)) {
			--i;
			goto createClosure;
		}
		loadedLBrace = false;
		if (!nextToken(&token, context.tokens, i) ||
		    !expect(token, Lexer::TokenType::LBRACE)) {
			--i;
			throw ParserError(firstLine,
			                  "Expected body but not found", "Provide "
			                  "closure body inside '{ ... }'");
		}
	}
createClosure:;
	auto createClosureNode =
	    context.createClosurePool.push(firstLine, parameter);
	createClosureNode->classDeclaration = classDeclaration;
	createClosureNode->canImplicitIt = canImplicitIt;

	for (auto declaration : parameter->parameters) {
		classDeclaration->inputClassId.push_back(declaration->classDeclaration);
		auto &scope = createClosureNode->scopes.back();
		scope[declaration->baseName] = declaration;
		if (!classDeclaration->isGeneric) {
			if (!declaration->classDeclaration) {
				// Reads parsed before inference must consult the final parameter
				// type. A smart cast in the body can still narrow individual reads.
				declaration->nullable = true;
				if (!createClosureNode->mustInfer) {
					createClosureNode->mustInfer = true;
				}
				continue;
			}
			classDeclaration->isGeneric =
			    declaration->classDeclaration->isGeneric;
		}
	}

	if (context.currentClassId) {
		auto classInfo = context.classInfo[*context.currentClassId];
		if (!classInfo->genericData) {
			context.allClosureNode.push_back(createClosureNode);
		}
	} else {
		auto funcInfo = context.getCurrentFunctionInfo(in_data);
		if (!funcInfo->genericData) {
			context.allClosureNode.push_back(createClosureNode);
		}
	}

	for (auto &item : parameter->destructurePatterns) {
		for (auto *target : item.targets) {
			if (target) {
				target->id = createClosureNode->declarationCount++;
				if (createClosureNode->declarationCount > createClosureNode->maxDeclaration) {
					createClosureNode->maxDeclaration = createClosureNode->declarationCount;
				}
				createClosureNode->newDeclaration.push_back(target);
				auto &scope = createClosureNode->scopes.back();
				scope[target->baseName] = target;
			}
		}
	}

	for (auto &item : parameter->destructurePatterns) {
		auto *varSource = context.varPool.push(firstLine, item.source, false, false);
		auto *destructNode = context.destructurePool.push(firstLine, varSource, item.targets);
		createClosureNode->body.nodes.push_back(destructNode);
	}

	auto lastCurrentClosureNode = context.currentClosureNode;
	context.currentClosureNode = createClosureNode;
	context.closureScopes.push_back(createClosureNode);
	if (loadedLBrace) {
		loadBody<true>(in_data, createClosureNode->body.nodes, i, false, &createClosureNode->body);
	} else {
		loadBody<false>(in_data, createClosureNode->body.nodes, i, false, &createClosureNode->body);
		nextToken(&token, context.tokens, i);
	}
	if (i < context.tokens.size()) {
		createClosureNode->setSpan(startTok, context.tokens[i]);
	} else {
		createClosureNode->endLine = createClosureNode->body.endLine;
		createClosureNode->endCol = createClosureNode->body.endCol;
	}
	context.currentClosureNode = lastCurrentClosureNode;
	context.closureScopes.pop_back();
	return createClosureNode;
}

ReturnNode *loadReturn(in_func, size_t &i) {
	Lexer::Token *token = &context.tokens[i];
	Lexer::Token startTok = *token;
	uint32_t firstLine = token->line;
	auto func = context.getCurrentFunction(in_data);
	if (context.currentClassId &&
	    context.currentFunctionId == context.mainFunctionId &&
	    !context.currentClosureNode) {
		throw ParserError(
		    firstLine,
		    "'return' cannot be used directly in class body", "Place "
		    "'return' inside a method body");
	}

	if (!nextTokenSameLine(&token, context.tokens, i, token->line) ||
	    token->type == Lexer::TokenType::SEMI_COLON ||
	    token->type == Lexer::TokenType::RBRACE) {
		--i;
		if (context.currentClassId) {
			auto declarartionThis =
			    context.getCurrentClassInfo(in_data)->declarationThis;
			HasClassIdNode *value = nullptr;
			if (func->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR) {
				auto v = context.varPool.push(firstLine, declarartionThis, false, false);
				v->col = 0;
				v->endCol = 0;
				value = v;
			}
			auto retNode = context.returnPool.push(firstLine, context.currentFunctionId,
			                                       value);
			if (i < context.tokens.size()) retNode->setSpan(startTok, context.tokens[i]);
			return retNode;
		}
		auto retNode = context.returnPool.push(firstLine, context.currentFunctionId,
		                                       nullptr);
		if (i < context.tokens.size()) retNode->setSpan(startTok, context.tokens[i]);
		return retNode;
	}
	if (func->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR)
		throw ParserError(*token,
		                  "Cannot return value in constructor", "Use empty "
		                  "'return' without a return value in constructor");
	if (!context.currentClosureNode &&
	    context.currentFunctionId == context.mainFunctionId) {
		throw ParserError(
		    *token,
		    "Cannot return value from top-level script", "Use empty "
		    "'return' without a return value");
	}
	auto retNode = context.returnPool.push(firstLine, context.currentFunctionId,
	                                       loadExpression(in_data, 0, i));
	if (i < context.tokens.size()) retNode->setSpan(startTok, context.tokens[i]);
	return retNode;
}

template CreateClosureNode *loadClosure<false>(in_func, size_t &i);
template CreateClosureNode *loadClosure<true>(in_func, size_t &i);

} // namespace Autolang

#endif