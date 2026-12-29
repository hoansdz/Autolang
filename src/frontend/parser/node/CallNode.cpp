#ifndef CALL_NODE_CPP
#define CALL_NODE_CPP

#include "Node.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ClassInfo.hpp"
#include "frontend/parser/GenericData.hpp"
#include "shared/ClassFlags.hpp"
#include "frontend/parser/NameSuggestions.hpp"

namespace Autolang {

static ClassDeclaration *buildClassDeclarationFromClassId(in_func, ClassId classId, uint32_t line);

static ClassDeclaration *substituteClassDeclaration(in_func, ClassDeclaration *decl,
                                                    const HashMap<LexerStringId, ClassDeclaration *> &bindings) {
	if (!decl) return nullptr;
	auto it = bindings.find(decl->baseClassLexerStringId);
	if (it != bindings.end()) {
		auto *sub = it->second;
		if (decl->nullable && !sub->nullable) {
			auto *clone = context.classDeclarationAllocator.push();
			*clone = *sub;
			clone->nullable = true;
			return clone;
		}
		return sub;
	}
	if (decl->inputClassId.empty()) {
		return decl;
	}
	bool changed = false;
	std::vector<ClassDeclaration *> newArgs;
	newArgs.reserve(decl->inputClassId.size());
	for (auto *arg : decl->inputClassId) {
		auto *newArg = substituteClassDeclaration(in_data, arg, bindings);
		if (newArg != arg) changed = true;
		newArgs.push_back(newArg);
	}
	if (!changed) return decl;
	auto *newDecl = context.classDeclarationAllocator.push();
	*newDecl = *decl;
	newDecl->inputClassId = std::move(newArgs);
	return newDecl;
}

static bool matchAndBindType(in_func, ClassDeclaration *paramDecl, HasClassIdNode *argNode,
                             ClassDeclaration *argDecl,
                             HashMap<LexerStringId, ClassDeclaration *> &bindings,
                             GenericData *genericData) {
	if (!paramDecl) return true;

	bool isGenericParam = paramDecl->isGenericDeclaration ||
	                      (genericData && genericData->findDeclaration(paramDecl->baseClassLexerStringId) != nullptr);

	if (isGenericParam) {
		ClassDeclaration *concreteDecl = argDecl;
		if (!concreteDecl && argNode) {
			if (argNode->classId == DefaultClass::nullClassId && argNode->kind != NodeType::CREATE_CLOSURE) {
				argNode = static_cast<HasClassIdNode *>(argNode->optimize(in_data));
			}
			if (argNode->classDeclaration) {
				if (argNode->kind == NodeType::CREATE_CLOSURE) {
					if (!hasUnresolvedGenericDecl(argNode->classDeclaration)) {
						bool allResolved = true;
						for (auto *pDecl : argNode->classDeclaration->inputClassId) {
							if (!pDecl || !pDecl->classId.has_value() || *pDecl->classId == DefaultClass::nullClassId) {
								allResolved = false;
								break;
							}
						}
						if (allResolved) {
							concreteDecl = argNode->classDeclaration;
						}
					}
				} else {
					concreteDecl = argNode->classDeclaration;
				}
			} else if (argNode->classId != DefaultClass::nullClassId) {
				concreteDecl = buildClassDeclarationFromClassId(in_data, argNode->classId, argNode->line);
			}
		}
		if (!concreteDecl) {
			if (argNode && argNode->classId == DefaultClass::nullClassId && paramDecl->nullable) {
				return true;
			}
			return false;
		}

		if (genericData) {
			auto genDecl = genericData->findDeclaration(paramDecl->baseClassLexerStringId);
			if (genDecl && genDecl->condition.has_value()) {
				auto boundDecl = genDecl->condition->classDeclaration;
				if (boundDecl) {
					if (!boundDecl->classId.has_value()) {
						boundDecl->template load<false>(in_data);
					}
					if (boundDecl->classId.has_value() && concreteDecl->classId.has_value()) {
						ClassId boundId = *boundDecl->classId;
						ClassId actualId = *concreteDecl->classId;
						if (actualId != boundId && !compile.classes[actualId]->inheritance.get(boundId)) {
							return false;
						}
					}
				}
			}
		}

		auto it = bindings.find(paramDecl->baseClassLexerStringId);
		if (it != bindings.end()) {
			if (it->second->classId.has_value() && concreteDecl->classId.has_value()) {
				ClassId prevId = *it->second->classId;
				ClassId currId = *concreteDecl->classId;
				if (prevId == currId) {
					return true;
				}
				if (compile.classes[currId]->inheritance.get(prevId)) {
					return true;
				}
				if (compile.classes[prevId]->inheritance.get(currId)) {
					it->second = concreteDecl;
					return true;
				}
				ClassId commonId = ExprNode::getCommonSuperType(in_data, prevId, currId);
				it->second = ExprNode::getOrCreateClassDeclaration(in_data, commonId, concreteDecl->line, false);
				return true;
			}
			return true;
		} else {
			bindings[paramDecl->baseClassLexerStringId] = concreteDecl;
			return true;
		}
	}

	if (!paramDecl->inputClassId.empty()) {
		ClassDeclaration *effectiveParamDecl = paramDecl;
		if (!bindings.empty()) {
			effectiveParamDecl = substituteClassDeclaration(in_data, paramDecl, bindings);
		}
		if (argNode && argNode->kind == NodeType::CREATE_CLOSURE) {
			auto *closure = static_cast<CreateClosureNode *>(argNode);
			closure->tryInferReturnType(in_data, effectiveParamDecl);
		}

		const std::vector<ClassDeclaration *> *argArgs = nullptr;
		std::vector<ClassDeclaration *> fallbackArgs;

		if (argDecl && !argDecl->inputClassId.empty()) {
			argArgs = &argDecl->inputClassId;
		} else if (argNode && argNode->classDeclaration && !argNode->classDeclaration->inputClassId.empty()) {
			argArgs = &argNode->classDeclaration->inputClassId;
		} else {
			ClassId actualClassId = argDecl && argDecl->classId.has_value() ? *argDecl->classId : (argNode ? argNode->classId : DefaultClass::nullClassId);
			if (actualClassId != DefaultClass::nullClassId && actualClassId < context.classInfo.size()) {
				auto actualInfo = context.classInfo[actualClassId];
				if (actualInfo && !actualInfo->genericTypeId.empty()) {
					fallbackArgs.assign(actualInfo->genericTypeId.begin(), actualInfo->genericTypeId.end());
					argArgs = &fallbackArgs;
				}
			}
		}

		if (argArgs && argArgs->size() == effectiveParamDecl->inputClassId.size()) {
			for (size_t k = 0; k < effectiveParamDecl->inputClassId.size(); ++k) {
				if (!matchAndBindType(in_data, effectiveParamDecl->inputClassId[k], nullptr, (*argArgs)[k], bindings, genericData)) {
					return false;
				}
			}
			return true;
		} else if (argNode && argNode->kind == NodeType::CREATE_CLOSURE && effectiveParamDecl->inputClassId.size() == 2) {
			auto closure = static_cast<CreateClosureNode *>(argNode);
			if (closure->canImplicitIt && closure->parameter->parameters.size() == closure->objects.size() && argArgs && argArgs->size() == 1) {
				if (matchAndBindType(in_data, effectiveParamDecl->inputClassId[0], nullptr, (*argArgs)[0], bindings, genericData)) {
					return true;
				}
			}
		}
	}

	return true;
}

static ClassDeclaration *buildClassDeclarationFromClassId(in_func, ClassId classId, uint32_t line) {
	auto decl = ExprNode::getOrCreateClassDeclaration(in_data, classId, line, false);
	if (classId < compile.classes.size() && compile.classes[classId]) {
		auto clazz = compile.classes[classId];
		if (clazz->genericType.size > 0) {
			decl->isGeneric = true;
			if (clazz->genericBaseClassId != 0 && clazz->genericBaseClassId < compile.classes.size()) {
				decl->baseClassLexerStringId = context.createLexerStringIfNotExists(
				    compile.classes[clazz->genericBaseClassId]->getName(compile));
			}
			decl->inputClassId.reserve(clazz->genericType.size);
			for (size_t i = 0; i < clazz->genericType.size; ++i) {
				ClassId subId = compile.allGenericType[clazz->genericType.offset + i];
				decl->inputClassId.push_back(buildClassDeclarationFromClassId(in_data, subId, line));
			}
		}
	}
	return decl;
}

static ClassDeclaration *tryInferGenericArguments(in_func, GenericData *genericData,
                                                  Parameter *parameter,
                                                  const SmallVector<HasClassIdNode *, 4> &arguments,
                                                  size_t skip, LexerStringId baseNameId,
                                                  HasClassIdNode *caller = nullptr,
                                                  ClassId callerClassId = DefaultClass::nullClassId,
                                                  bool *hasUninferrableTypeParam = nullptr) {
	if (!genericData || !parameter) return nullptr;
	size_t numArgs = arguments.size();
	size_t numParams = parameter->parameters.size();
	if (numArgs + skip > numParams) return nullptr;
	if (numArgs + skip < parameter->defaultValuePos) return nullptr;

	HashMap<LexerStringId, ClassDeclaration *> bindings;

	ClassId resolvedCallerClassId = caller ? caller->classId : callerClassId;
	if (resolvedCallerClassId != DefaultClass::nullClassId && resolvedCallerClassId < context.classInfo.size()) {
		auto callerClassInfo = context.classInfo[resolvedCallerClassId];
		auto callerClass = (resolvedCallerClassId < compile.classes.size()) ? compile.classes[resolvedCallerClassId] : nullptr;
		if (callerClass && callerClass->genericBaseClassId != 0 && callerClass->genericBaseClassId < context.classInfo.size()) {
			auto baseClassInfo = context.classInfo[callerClass->genericBaseClassId];
			if (baseClassInfo && baseClassInfo->genericData && callerClassInfo) {
				for (size_t ci = 0; ci < baseClassInfo->genericData->genericDeclarations.size() &&
				                    ci < callerClassInfo->genericTypeId.size(); ++ci) {
					auto *classGenDecl = baseClassInfo->genericData->genericDeclarations[ci];
					auto *typeDecl = callerClassInfo->genericTypeId[ci];
					if (classGenDecl && typeDecl) {
						bindings[classGenDecl->nameId] = typeDecl;
					}
				}
			}
		}
	}

	for (size_t j = 0; j < numArgs; ++j) {
		auto paramNode = parameter->parameters[j + skip];
		auto argNode = arguments[j];
		if (!matchAndBindType(in_data, paramNode->classDeclaration, argNode, nullptr, bindings, genericData)) {
			return nullptr;
		}
	}

	if (resolvedCallerClassId != DefaultClass::nullClassId && resolvedCallerClassId < compile.classes.size()) {
		auto callerClass = compile.classes[resolvedCallerClassId];
		if (callerClass && callerClass->genericType.size > 0) {
			ClassId elemClassId = compile.allGenericType[callerClass->genericType.offset];
			if (elemClassId < compile.classes.size()) {
				auto elemClass = compile.classes[elemClassId];
				if (elemClass && elemClass->genericType.size == genericData->genericDeclarations.size()) {
					for (size_t k = 0; k < genericData->genericDeclarations.size(); ++k) {
						auto *genDecl = genericData->genericDeclarations[k];
						if (bindings.find(genDecl->nameId) == bindings.end()) {
							ClassId typeArgId = compile.allGenericType[elemClass->genericType.offset + k];
							uint32_t line = caller ? caller->line : 0;
							bindings[genDecl->nameId] = buildClassDeclarationFromClassId(in_data, typeArgId, line);
						}
					}
				}
			}
		}
	}

	for (auto *genDecl : genericData->genericDeclarations) {
		if (bindings.find(genDecl->nameId) == bindings.end()) {
			if (hasUninferrableTypeParam) {
				*hasUninferrableTypeParam = true;
			}
			return nullptr;
		}
	}

	auto inferredClassDecl = context.classDeclarationAllocator.push();
	inferredClassDecl->baseClassLexerStringId = baseNameId;
	inferredClassDecl->isGeneric = true;
	inferredClassDecl->isGenericDeclaration = false;
	inferredClassDecl->inputClassId.reserve(genericData->genericDeclarations.size());
	for (auto *genDecl : genericData->genericDeclarations) {
		auto *boundType = bindings[genDecl->nameId];
		if (!boundType->classId.has_value()) {
			boundType->template load<false>(in_data);
			if (!boundType->classId.has_value()) {
				boundType->template load<true>(in_data);
			}
		}
		inferredClassDecl->inputClassId.push_back(boundType);
	}
	return inferredClassDecl;
}

// A function declared by the script (in a file, the current class or one of its
// parents) hides the built-in form of the same name, such as `run { }`
static bool isDeclaredFunction(in_func, std::optional<ClassId> classId,
                               LexerStringId nameId) {
	if (context.globalFunction.find(nameId) != context.globalFunction.end() ||
	    context.genericFunctionMap.find(nameId) !=
	        context.genericFunctionMap.end()) {
		return true;
	}
	while (classId) {
		auto classInfo = context.classInfo[*classId];
		if (classInfo &&
		    (classInfo->allFunction.find(nameId) !=
		         classInfo->allFunction.end() ||
		     classInfo->genericFunctionMap.find(nameId) !=
		         classInfo->genericFunctionMap.end())) {
			return true;
		}
		auto parentId = compile.classes[*classId]->parentId;
		if (!parentId || parentId == *classId) break;
		classId = parentId;
	}
	return false;
}

ExprNode *CallNode::resolve(in_func) {
	for (auto &argument : arguments) {
		argument = static_cast<HasClassIdNode *>(argument->resolve(in_data));
	}
	if (funcObject) {
		funcObject =
		    static_cast<HasClassIdNode *>(funcObject->resolve(in_data));
	}
	if (caller) {
		caller = static_cast<HasClassIdNode *>(caller->resolve(in_data));
	} else {
		LexerStringId checkNameId = nameId;
		if (inputGenericArguments && !caller) {
			checkNameId = inputGenericArguments->baseClassLexerStringId;
		}
		switch (checkNameId) {
			case lexerIdrun: {
				if (funcObject) break;
				if (isDeclaredFunction(in_data, contextCallClassId, checkNameId)) break;
				if (arguments.size() != 1) {
					throwError(
					    "Invalid call: run expects 1 argument (closure), but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Use run { ... }");
				}
				funcObject = arguments[0];
				arguments.clear();
				nameId = 0;
				return this->resolve(in_data);
			}
			case lexerIdwith: {
				if (funcObject) break;
				if (isDeclaredFunction(in_data, contextCallClassId, checkNameId)) break;
				if (arguments.size() != 2) {
					throwError(
					    "Invalid call: with expects 2 arguments (receiver, closure), but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Use with(receiver) { ... }");
				}
				caller = static_cast<HasClassIdNode *>(arguments[0]);
				nameId = lexerIdlet;
				auto closure = arguments[1];
				arguments.clear();
				arguments.push_back(closure);
				return this->resolve(in_data);
			}
			case lexerIdInt: {
				if (arguments.size() != 1) {
					throwError(
					    "Invalid call: Int expects 1 "
					    "argument, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Pass exactly one argument to "
					    "convert to Int (e.g., Int(value)).");
				}
				auto result = context.castPool.push(arguments[0],
				                                    DefaultClass::intClassId);
				result->copySpanFrom(this);
				arguments.clear();
				return result;
			}
			case lexerIdChar: {
				if (arguments.size() != 1) {
					throwError(
					    "Invalid call: Char expects 1 "
					    "argument, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Pass exactly one argument to "
					    "convert to Char (e.g., Char(value)).");
				}
				auto result = context.castPool.push(arguments[0],
				                                    DefaultClass::charClassId);
				result->copySpanFrom(this);
				arguments.clear();
				return result;
			}
			case lexerIdFloat: {
				if (arguments.size() != 1) {
					throwError(
					    "Invalid call: Float expects 1 "
					    "argument, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Pass exactly one argument to "
					    "convert to Float (e.g., Float(value)).");
				}
				auto result = context.castPool.push(arguments[0],
				                                    DefaultClass::floatClassId);
				result->copySpanFrom(this);
				arguments.clear();
				return result;
			}
			case lexerIdBool: {
				if (arguments.size() != 1) {
					throwError(
					    "Invalid call: Bool expects 1 "
					    "argument, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Pass exactly one argument to "
					    "convert to Bool (e.g., Bool(value)).");
				}
				auto result = context.castPool.push(arguments[0],
				                                    DefaultClass::boolClassId);
				result->copySpanFrom(this);
				arguments.clear();
				return result;
			}
			case lexerIdgetClassId: {
				if (arguments.size() != 1) {
					throwError("Invalid call: getClassId() expects 1 "
					           "argument, but " +
					           std::to_string(arguments.size()) +
					           " were provided", "Pass an object "
					           "expression to getClassId(obj).");
				}
				auto result = context.constValuePool.push(
				    line, static_cast<int64_t>(arguments[0]->classId));
				result->copySpanFrom(this);
				arguments.clear();
				return result;
			}
				// case lexerId__CLASS__:
				// case lexerId__FILE__:
				// case lexerId__FUNC__:
				// case lexerId__LINE__: {
				// 	throwError("Invalid call: " + context.lexerString[nameId] +
				// 	           " is magic const ");
				// }
			case lexerIdArray:
			case lexerIdarrayOf:
			case lexerIdlistOf:
			case lexerIdmutableListOf:
			case lexerIdarrayListOf:
			case lexerIdintArrayOf:
			case lexerIdfloatArrayOf:
			case lexerIddoubleArrayOf:
			case lexerIdbooleanArrayOf:
			case lexerIdstringArrayOf:
			case lexerIdlongArrayOf:
			case lexerIdbyteArrayOf:
			case lexerIdlistOfNotNull:
			case lexerIdarrayOfNotNull:
			case lexerIdmutableListOfNotNull:
			case lexerIdsetOfNotNull:
			case lexerIdmutableSetOfNotNull: {
				if (funcObject)
					break;
				if ((nameId == lexerIdemptyArray || nameId == lexerIdemptyList) && !arguments.empty()) {
					throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
					           " expects 0 arguments, but " +
					           std::to_string(arguments.size()) +
					           " were provided", 					           std::string(context.lexerString[nameId]) +
					           "() takes no arguments.");
				}
				std::vector<HasClassIdNode *> vals;
				vals.reserve(arguments.size());
				for (auto *arg : arguments) {
					vals.push_back(arg);
				}
				auto arrayNode = context.createArrayPool.push(
				    line, inputGenericArguments, std::move(vals));
				arrayNode->copySpanFrom(this);
				arguments.clear();
				auto resolvedArray = arrayNode->resolve(in_data);
				if (resolvedArray) resolvedArray->copySpanFrom(this);
				switch (nameId) {
					case lexerIdlistOfNotNull:
					case lexerIdarrayOfNotNull:
					case lexerIdmutableListOfNotNull: {
						if (static_cast<CreateArrayNode *>(resolvedArray)->values.empty() &&
						    !inputGenericArguments) {
							return resolvedArray;
						}
						auto filterCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(resolvedArray),
						    context.createLexerStringIfNotExists("filterNotNull"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						filterCall->copySpanFrom(this);
						auto res = filterCall->resolve(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					case lexerIdsetOfNotNull:
					case lexerIdmutableSetOfNotNull: {
						if (static_cast<CreateArrayNode *>(resolvedArray)->values.empty() &&
						    !inputGenericArguments) {
							auto setNode = context.createSetPool.push(
							    line, nullptr, std::vector<HasClassIdNode *>());
							setNode->copySpanFrom(this);
							auto res = setNode->resolve(in_data);
							if (res) res->copySpanFrom(this);
							return res;
						}
						auto filterCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(resolvedArray),
						    context.createLexerStringIfNotExists("filterNotNull"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						filterCall->copySpanFrom(this);
						auto resolvedFilter = filterCall->resolve(in_data);
						auto toSetCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(resolvedFilter),
						    context.createLexerStringIfNotExists("toSet"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						toSetCall->copySpanFrom(this);
						auto res = toSetCall->resolve(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					default:
						break;
				}
				return resolvedArray;
			}
			case lexerIdemptyArray:
			case lexerIdemptyList: {
				if (funcObject)
					break;
				if (!arguments.empty()) {
					throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
					           " expects 0 arguments, but " +
					           std::to_string(arguments.size()) +
					           " were provided", 					           std::string(context.lexerString[nameId]) +
					           "() takes no arguments.");
				}
				auto arrayNode = context.createArrayPool.push(
				    line, inputGenericArguments, std::vector<HasClassIdNode *>());
				arrayNode->copySpanFrom(this);
				auto res = arrayNode->resolve(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdSet:
			case lexerIdsetOf:
			case lexerIdmutableSetOf:
			case lexerIdhashSetOf:
			case lexerIdlinkedSetOf: {
				if (funcObject)
					break;
				if (nameId == lexerIdemptySet && !arguments.empty()) {
					throwError(
					    "Invalid call: emptySet expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptySet() takes no arguments.");
				}
				std::vector<HasClassIdNode *> vals;
				vals.reserve(arguments.size());
				for (auto *arg : arguments) {
					vals.push_back(arg);
				}
				auto setNode =
				    context.createSetPool.push(line, inputGenericArguments, std::move(vals));
				setNode->copySpanFrom(this);
				arguments.clear();
				auto res = setNode->resolve(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdemptySet: {
				if (funcObject)
					break;
				if (!arguments.empty()) {
					throwError(
					    "Invalid call: emptySet expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptySet() takes no arguments.");
				}
				auto setNode = context.createSetPool.push(
				    line, inputGenericArguments, std::vector<HasClassIdNode *>());
				setNode->copySpanFrom(this);
				auto res = setNode->resolve(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdemptyMap: {
				if (funcObject)
					break;
				if (!arguments.empty()) {
					throwError(
					    "Invalid call: emptyMap expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptyMap() takes no arguments.");
				}
				auto mapNode = context.createMapPool.push(
				    line, inputGenericArguments,
				    std::vector<
				        std::pair<HasClassIdNode *, HasClassIdNode *>>());
				mapNode->copySpanFrom(this);
				auto res = mapNode->resolve(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdpairOf: {
				if (funcObject)
					break;
				if (arguments.size() != 2) {
					throwError(
					    "Invalid call: pairOf expects 2 arguments (first, second), but " +
					    std::to_string(arguments.size()) +
					    " were provided", "Use pairOf(first, second) or 'first to second'.");
				}
				auto pairNode = context.pairPool.push(line, arguments[0], arguments[1]);
				pairNode->copySpanFrom(this);
				arguments.clear();
				auto res = pairNode->resolve(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdMap:
			case lexerIdmapOf:
			case lexerIdmutableMapOf:
			case lexerIdhashMapOf:
			case lexerIdlinkedMapOf: {
				if (funcObject)
					break;
				if (nameId == lexerIdemptyMap && !arguments.empty()) {
					throwError(
					    "Invalid call: emptyMap expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptyMap() takes no arguments.");
				}
				if (arguments.empty()) {
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments,
					    std::vector<
					        std::pair<HasClassIdNode *, HasClassIdNode *>>());
					mapNode->copySpanFrom(this);
					auto res = mapNode->resolve(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				if (arguments.size() == 1 &&
				    arguments[0]->kind == NodeType::CREATE_MAP) {
					auto res = arguments[0];
					res->copySpanFrom(this);
					arguments.clear();
					return res;
				}
				bool allPairs = true;
				for (auto *arg : arguments) {
					if (arg->kind != NodeType::PAIR) {
						allPairs = false;
						break;
					}
				}
				if (allPairs) {
					std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>> entries;
					entries.reserve(arguments.size());
					for (auto *arg : arguments) {
						auto *p = static_cast<PairNode *>(arg);
						entries.emplace_back(p->first, p->second);
					}
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments, std::move(entries));
					mapNode->copySpanFrom(this);
					arguments.clear();
					auto res = mapNode->resolve(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				if (arguments.size() % 2 == 0) {
					std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>> entries;
					entries.reserve(arguments.size() / 2);
					for (size_t i = 0; i < arguments.size(); i += 2) {
						entries.emplace_back(arguments[i], arguments[i + 1]);
					}
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments, std::move(entries));
					mapNode->copySpanFrom(this);
					arguments.clear();
					auto res = mapNode->resolve(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				throwError(
				    "Invalid call: mapOf expects key-value pairs (using 'to' or pairOf), or an even number of arguments (key, value, ...), but " +
				    std::to_string(arguments.size()) + " arguments were provided", "Use mapOf(k1 to v1, k2 to v2) or mapOf(k1, v1, k2, v2).");
			}
		}
	}
	return this;
}

void CallNode::throwNameError(std::string message, std::string code, DiagnosticDetails details) {
	if (nameCol == 0) {
		throwError(std::move(message), "", std::move(code), std::move(details));
	}
	ParserContext::mode = mode;
	ParserError error(nameLine, nameCol, nameEndLine, nameEndCol,
	                  std::move(message), "", std::move(code));
	error.details = std::move(details);
	throw error;
}

ExprNode *CallNode::optimize(in_func) {
	bool cannotInferFunc = false;
	bool cannotInferMemberFunc = false;
	if (optimized) {
		return this;
	}
	optimized = true;
	ParserContext::SuperArgumentScope superArgument(
	    context, isSuper ? contextCallClassId : context.superArgumentOf);
	AClass *clazz =
	    contextCallClassId ? compile.classes[*contextCallClassId] : nullptr;
	std::string funcName;
	ClassId callerCanCallId; // never be used if is static
	uint8_t count = 0;
	std::vector<FunctionId> *funcVec[2] = {nullptr, nullptr};

	if (nameId == lexerIdLRBRACKET)
		nameId = lexerIdget;

	if (!caller && !funcObject) {
		LexerStringId checkNameId = nameId;
		if (inputGenericArguments) {
			checkNameId = inputGenericArguments->baseClassLexerStringId;
		}
		switch (checkNameId) {
			case lexerIdArray:
			case lexerIdarrayOf:
			case lexerIdlistOf:
			case lexerIdmutableListOf:
			case lexerIdarrayListOf:
			case lexerIdintArrayOf:
			case lexerIdfloatArrayOf:
			case lexerIddoubleArrayOf:
			case lexerIdbooleanArrayOf:
			case lexerIdstringArrayOf:
			case lexerIdlongArrayOf:
			case lexerIdbyteArrayOf:
			case lexerIdlistOfNotNull:
			case lexerIdarrayOfNotNull:
			case lexerIdmutableListOfNotNull:
			case lexerIdsetOfNotNull:
			case lexerIdmutableSetOfNotNull: {
				if ((nameId == lexerIdemptyArray || nameId == lexerIdemptyList) && !arguments.empty()) {
					throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
					           " expects 0 arguments, but " +
					           std::to_string(arguments.size()) +
					           " were provided", 					           std::string(context.lexerString[nameId]) +
					           "() takes no arguments.");
				}
				std::vector<HasClassIdNode *> vals;
				vals.reserve(arguments.size());
				for (auto *arg : arguments) {
					vals.push_back(arg);
				}
				auto arrayNode = context.createArrayPool.push(
				    line, inputGenericArguments, std::move(vals));
				arrayNode->copySpanFrom(this);
				arguments.clear();
				if (!inputGenericArguments && arrayNode->values.empty() &&
				    this->classId != DefaultClass::nullClassId &&
				    this->classId < compile.classes.size() && compile.classes[this->classId]) {
					ClassId expectedBase = compile.classes[this->classId]->genericBaseClassId;
					if (checkNameId == lexerIdsetOfNotNull ||
					    checkNameId == lexerIdmutableSetOfNotNull) {
						if (expectedBase == DefaultClass::setClassId) {
							auto setNode = context.createSetPool.push(
							    line, nullptr, std::vector<HasClassIdNode *>());
							setNode->copySpanFrom(this);
							setNode->classId = this->classId;
							auto res = setNode->optimize(in_data);
							if (res) res->copySpanFrom(this);
							return res;
						}
					} else if (expectedBase == DefaultClass::arrayClassId) {
						arrayNode->classId = this->classId;
					}
				}
				auto resolvedArray = arrayNode->resolve(in_data);
				if (resolvedArray) resolvedArray->copySpanFrom(this);
				switch (checkNameId) {
					case lexerIdlistOfNotNull:
					case lexerIdarrayOfNotNull:
					case lexerIdmutableListOfNotNull: {
						if (static_cast<CreateArrayNode *>(resolvedArray)->values.empty() &&
						    !inputGenericArguments) {
							auto res = resolvedArray->optimize(in_data);
							if (res) res->copySpanFrom(this);
							return res;
						}
						auto filterCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(resolvedArray),
						    context.createLexerStringIfNotExists("filterNotNull"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						filterCall->copySpanFrom(this);
						auto res = filterCall->optimize(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					case lexerIdsetOfNotNull:
					case lexerIdmutableSetOfNotNull: {
						if (static_cast<CreateArrayNode *>(resolvedArray)->values.empty() &&
						    !inputGenericArguments) {
							auto setNode = context.createSetPool.push(
							    line, nullptr, std::vector<HasClassIdNode *>());
							setNode->copySpanFrom(this);
							auto res = setNode->optimize(in_data);
							if (res) res->copySpanFrom(this);
							return res;
						}
						auto filterCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(resolvedArray),
						    context.createLexerStringIfNotExists("filterNotNull"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						filterCall->copySpanFrom(this);
						auto toSetCall = context.callNodePool.push(
						    line, tokenIndex, context.currentClassId,
						    static_cast<HasClassIdNode *>(filterCall),
						    context.createLexerStringIfNotExists("toSet"),
						    std::vector<HasClassIdNode *>{}, false, false, false);
						toSetCall->copySpanFrom(this);
						auto res = toSetCall->optimize(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					default:
						break;
				}
				auto res = resolvedArray->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdemptyArray:
			case lexerIdemptyList: {
				if (!arguments.empty()) {
					throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
					           " expects 0 arguments, but " +
					           std::to_string(arguments.size()) +
					           " were provided", 					           std::string(context.lexerString[nameId]) +
					           "() takes no arguments.");
				}
				auto arrayNode = context.createArrayPool.push(
				    line, inputGenericArguments, std::vector<HasClassIdNode *>());
				arrayNode->copySpanFrom(this);
				if (!inputGenericArguments &&
				    this->classId != DefaultClass::nullClassId &&
				    this->classId < compile.classes.size() && compile.classes[this->classId] &&
				    compile.classes[this->classId]->genericBaseClassId == DefaultClass::arrayClassId) {
					arrayNode->classId = this->classId;
				}
				auto res = arrayNode->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdSet:
			case lexerIdsetOf:
			case lexerIdmutableSetOf:
			case lexerIdhashSetOf:
			case lexerIdlinkedSetOf: {
				if (nameId == lexerIdemptySet && !arguments.empty()) {
					throwError(
					    "Invalid call: emptySet expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptySet() takes no arguments.");
				}
				std::vector<HasClassIdNode *> vals;
				vals.reserve(arguments.size());
				for (auto *arg : arguments) {
					vals.push_back(arg);
				}
				auto setNode =
				    context.createSetPool.push(line, inputGenericArguments, std::move(vals));
				setNode->copySpanFrom(this);
				arguments.clear();
				if (!inputGenericArguments && setNode->values.empty() &&
				    this->classId != DefaultClass::nullClassId &&
				    this->classId < compile.classes.size() && compile.classes[this->classId] &&
				    compile.classes[this->classId]->genericBaseClassId == DefaultClass::setClassId) {
					setNode->classId = this->classId;
				}
				auto res = setNode->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdemptySet: {
				if (!arguments.empty()) {
					throwError(
					    "Invalid call: emptySet expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptySet() takes no arguments.");
				}
				auto setNode = context.createSetPool.push(
				    line, inputGenericArguments, std::vector<HasClassIdNode *>());
				setNode->copySpanFrom(this);
				if (!inputGenericArguments &&
				    this->classId != DefaultClass::nullClassId &&
				    this->classId < compile.classes.size() && compile.classes[this->classId] &&
				    compile.classes[this->classId]->genericBaseClassId == DefaultClass::setClassId) {
					setNode->classId = this->classId;
				}
				auto res = setNode->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdemptyMap: {
				if (!arguments.empty()) {
					throwError(
					    "Invalid call: emptyMap expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptyMap() takes no arguments.");
				}
				auto mapNode = context.createMapPool.push(
				    line, inputGenericArguments,
				    std::vector<
				        std::pair<HasClassIdNode *, HasClassIdNode *>>());
				mapNode->copySpanFrom(this);
				if (!inputGenericArguments &&
				    this->classId != DefaultClass::nullClassId &&
				    this->classId < compile.classes.size() && compile.classes[this->classId] &&
				    compile.classes[this->classId]->genericBaseClassId == DefaultClass::mapClassId) {
					mapNode->classId = this->classId;
				}
				auto res = mapNode->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			case lexerIdMap:
			case lexerIdmapOf:
			case lexerIdmutableMapOf:
			case lexerIdhashMapOf:
			case lexerIdlinkedMapOf: {
				if (nameId == lexerIdemptyMap && !arguments.empty()) {
					throwError(
					    "Invalid call: emptyMap expects 0 arguments, but " +
					    std::to_string(arguments.size()) +
					    " were provided", "emptyMap() takes no arguments.");
				}
				if (arguments.empty()) {
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments,
					    std::vector<
					        std::pair<HasClassIdNode *, HasClassIdNode *>>());
					mapNode->copySpanFrom(this);
					if (!inputGenericArguments &&
					    this->classId != DefaultClass::nullClassId &&
					    this->classId < compile.classes.size() && compile.classes[this->classId] &&
					    compile.classes[this->classId]->genericBaseClassId == DefaultClass::mapClassId) {
						mapNode->classId = this->classId;
					}
					auto res = mapNode->optimize(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				if (arguments.size() == 1 &&
				    arguments[0]->kind == NodeType::CREATE_MAP) {
					auto res = arguments[0];
					arguments.clear();
					auto optRes = res->optimize(in_data);
					if (optRes) optRes->copySpanFrom(this);
					return optRes;
				}
				bool allPairs = true;
				for (auto *arg : arguments) {
					if (arg->kind != NodeType::PAIR) {
						allPairs = false;
						break;
					}
				}
				if (allPairs) {
					std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>> entries;
					entries.reserve(arguments.size());
					for (auto *arg : arguments) {
						auto *pairNode = static_cast<PairNode *>(arg);
						entries.emplace_back(pairNode->first, pairNode->second);
					}
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments, std::move(entries));
					mapNode->copySpanFrom(this);
					arguments.clear();
					auto res = mapNode->optimize(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				if (arguments.size() % 2 == 0) {
					std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>>
					    entries;
					entries.reserve(arguments.size() / 2);
					for (size_t k = 0; k < arguments.size(); k += 2) {
						entries.emplace_back(arguments[k], arguments[k + 1]);
					}
					auto mapNode = context.createMapPool.push(
					    line, inputGenericArguments, std::move(entries));
					mapNode->copySpanFrom(this);
					arguments.clear();
					auto res = mapNode->optimize(in_data);
					if (res) res->copySpanFrom(this);
					return res;
				}
				throwError(
				    "Invalid call: " + std::string(context.lexerString[nameId]) +
				    " expects Pair arguments (e.g., key to value), an even number of arguments (key, value pairs), or "
				    "a single Map, but " +
				    std::to_string(arguments.size()) +
				    " arguments were provided", "Pass Pair arguments "
				    "(e.g., " +
				    std::string(context.lexerString[nameId]) +
				    "(k1 to v1, k2 to v2)), key-value pairs (" +
				    std::string(context.lexerString[nameId]) +
				    "(k1, v1, k2, v2)) or a map literal.");
			}
			default:
				break;
		}
	}

	bool mustInferenceGenericType = false;

	for (int i = 0; i < arguments.size(); ++i) {
		auto argument = arguments[i];
		switch (argument->kind) {
			case NodeType::CLASS_ACCESS: {
				argument->optimize(in_data);
				if (argument->classId == Autolang::DefaultClass::voidClassId) {
					throwError("Cannot input Void value at parameter " +
					           std::to_string(i + 1) +
					           "", "Parameter expects a value-returning "
					           "expression, not a function that returns Void.");
				}
				break;
			}
			case NodeType::CALL: {
				auto callNode = static_cast<CallNode *>(argument);
				auto rootCall = callNode;
				while (rootCall->caller && rootCall->caller->kind == NodeType::CALL) {
					rootCall = static_cast<CallNode *>(rootCall->caller);
				}
				if (caller && !rootCall->inputGenericArguments &&
				    context.genericFunctionMap.find(rootCall->nameId) != context.genericFunctionMap.end()) {
					break;
				}
				argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
				arguments[i] = argument;
				if (argument->classId == Autolang::DefaultClass::voidClassId &&
				    !argument->isNeverReturns()) {
					throwError("Cannot input Void value at parameter " +
					           std::to_string(i + 1) +
					           "", "Parameter expects a value-returning "
					           "expression, not a function that returns Void.");
				}
				break;
			}
			case NodeType::CREATE_ARRAY:
			case NodeType::CREATE_MAP:
			case NodeType::CREATE_SET: {
				if (argument->classDeclaration) {
					argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
					arguments[i] = argument;
				} else {
					mustInferenceGenericType = true;
				}
				break;
			}
			case NodeType::CREATE_CLOSURE:
			case NodeType::FUNCTION_ACCESS: {
				break;
			}
			default: {
				argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
				arguments[i] = argument;
				if (argument->classId == Autolang::DefaultClass::voidClassId &&
				    !argument->isNeverReturns()) {
					throwError("Cannot input Void value at parameter " +
					           std::to_string(i + 1) +
					           "", "Parameter expects a value-returning "
					           "expression, not a function that returns Void.");
				}
				break;
			}
		}
	}

	std::string name(context.lexerString[nameId]);

	bool mustCheckNullableDot = false;
	if (caller) {
		// Caller.funcName() => Class.funcName()
		if (caller->kind != NodeType::CLASS_ACCESS) {
			caller = static_cast<HasClassIdNode *>(caller->optimize(in_data));
		}
		if (caller->isNullable() && caller->kind != NodeType::CLASS_ACCESS) {
			if (!accessNullable) {
				mustCheckNullableDot = true;
			}
		} else {
			if (accessNullable) {
				warning(
				    in_data,
				    "You should use '.' with non null value instead of '?.'");
				accessNullable = false;
				castAccess = isDeclaredNullableVar(caller);
			}
		}

		switch (caller->kind) {
			case NodeType::VAR: {
				auto node = static_cast<VarNode *>(caller);
				node->isStore = false;
				node->classId = node->declaration->classId;
				if (node->declaration->classDeclaration) {
					node->classDeclaration = node->declaration->classDeclaration;
				}
				break;
			}
			case NodeType::GET_PROP:
				break;
			case NodeType::CLASS_ACCESS:
				justFindStatic = true;
				break;
			default:
				break;
		}

		ClassDeclaration *callerDecl = caller->classDeclaration;
		if (!callerDecl && caller->kind == NodeType::VAR && static_cast<VarNode *>(caller)->declaration) {
			callerDecl = static_cast<VarNode *>(caller)->declaration->classDeclaration;
		}

		if (callerDecl && !callerDecl->inputClassId.empty()) {
			for (size_t a = 0; a < arguments.size(); ++a) {
				if (arguments[a]->kind == NodeType::CALL) {
					auto callNode = static_cast<CallNode *>(arguments[a]);
					auto rootCall = callNode;
					while (rootCall->caller && rootCall->caller->kind == NodeType::CALL) {
						rootCall = static_cast<CallNode *>(rootCall->caller);
					}
					auto git = context.genericFunctionMap.find(rootCall->nameId);
					if (git != context.genericFunctionMap.end() && !git->second.empty() &&
					    !rootCall->inputGenericArguments) {
						auto inferredDecl = context.classDeclarationAllocator.push();
						inferredDecl->baseClassLexerStringId = rootCall->nameId;
						inferredDecl->isGeneric = true;
						inferredDecl->isGenericDeclaration = false;
						inferredDecl->inputClassId.push_back(callerDecl->inputClassId[0]);
						std::string specializedName = inferredDecl->getName(in_data);
						LexerStringId specializedNameId = context.createLexerStringIfNotExists(specializedName);
						loadFunctionGenerics(in_data, specializedName, inferredDecl);
						rootCall->inputGenericArguments = inferredDecl;
						rootCall->nameId = specializedNameId;
						arguments[a] = static_cast<HasClassIdNode *>(callNode->optimize(in_data));
					}
				}
			}
		}

		// A member function of the receiver that accepts the arguments hides the
		// built-in scope function that has the same name
		auto isHiddenByMember = [&]() -> bool {
			if (caller->classId >= compile.classes.size() ||
			    !compile.classes[caller->classId]) {
				return false;
			}
			auto &members = compile.classes[caller->classId]->funcMap;
			auto it = members.find(context.lexerString[nameId]);
			if (it == members.end()) {
				return false;
			}
			for (auto id : it->second) {
				auto member = compile.functions[id];
				size_t skip =
				    (member->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0
				                                                            : 1;
				if (member->argSize != arguments.size() + skip) {
					continue;
				}
				if (arguments.size() == 1 &&
				    arguments[0]->kind == NodeType::CREATE_CLOSURE &&
				    member->args[skip] != DefaultClass::functionClassId) {
					continue;
				}
				return true;
			}
			return false;
		};
		if ((nameId == lexerIdlet || nameId == lexerIdalso || nameId == lexerIdapply ||
		     nameId == lexerIdtakeIf || nameId == lexerIdtakeUnless ||
		     (nameId == lexerIdrun && !arguments.empty())) &&
		    !isHiddenByMember()) {
			if (caller->kind == NodeType::CLASS_ACCESS) {
				static_cast<ClassAccessNode *>(caller)->throwCannotUseAsValue(in_data);
			}
			if (arguments.size() != 1) {
				throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
				           " expects 1 argument (closure), but " +
				           std::to_string(arguments.size()) + " were provided", "Use obj." +
				           std::string(context.lexerString[nameId]) + " { ... }");
			}
			auto arg = arguments[0];
			if (arg->kind == NodeType::CREATE_CLOSURE) {
				auto closureNode = static_cast<CreateClosureNode *>(arg);
				// Captured variables are stored in front of the written parameter,
				// so only the function type tells how many were written
				if (closureNode->classDeclaration->inputClassId.size() == 2 &&
				    !closureNode->parameter->parameters.empty()) {
					auto paramDecl = context.classDeclarationAllocator.push();
					if (caller->classDeclaration) {
						*paramDecl = *caller->classDeclaration;
					} else {
						paramDecl->classId = caller->classId;
						paramDecl->baseClassLexerStringId =
						    context.createLexerStringIfNotExists(
						        compile.classes[caller->classId]->getName(compile));
					}
					// A smart cast receiver keeps its declared nullable type; the
					// closure still only runs with the non null value
					if (accessNullable || !caller->isNullable()) {
						paramDecl->nullable = false;
					}
					closureNode->classDeclaration->inputClassId[1] = paramDecl;
					auto currentParam = closureNode->parameter->parameters.back();
					currentParam->classDeclaration = paramDecl;
					currentParam->classId = *paramDecl->classId;
					currentParam->nullable = paramDecl->nullable;
					closureNode->mustInfer = false;
				}
			}
			funcObject = static_cast<HasClassIdNode *>(arg->optimize(in_data));
			arguments.clear();
			if (!funcObject || funcObject->classId != DefaultClass::functionClassId) {
				std::string actualType = (funcObject && funcObject->classId < compile.classes.size() && compile.classes[funcObject->classId])
				                             ? compile.classes[funcObject->classId]->getName(compile)
				                             : "non-function";
				throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
				           " expects a function or lambda argument, but received " + actualType,
				           "Pass a lambda or function (e.g., obj." +
				           std::string(context.lexerString[nameId]) + " { ... })");
			}
			if (funcObject->isNullable()) {
				throwError("Cannot call nullable function object in " +
				           std::string(context.lexerString[nameId]),
				           "Perform a null check or use safe navigation '?.' before calling");
			}
			if (nameId == lexerIdtakeIf || nameId == lexerIdtakeUnless) {
				if (funcObject->classDeclaration &&
				    !funcObject->classDeclaration->inputClassId.empty() &&
				    funcObject->classDeclaration->inputClassId[0] &&
				    funcObject->classDeclaration->inputClassId[0]->classId) {
					ClassId retClassId = *funcObject->classDeclaration->inputClassId[0]->classId;
					if (retClassId != DefaultClass::boolClassId) {
						std::string retType = (retClassId < compile.classes.size() && compile.classes[retClassId])
						                          ? compile.classes[retClassId]->getName(compile)
						                          : "unknown";
						throwError("Invalid call: " + std::string(context.lexerString[nameId]) +
						           " predicate must return Bool, but returned " + retType,
						           "Ensure the predicate expression evaluates to a Boolean condition");
					}
				}
			}
			if (nameId == lexerIdalso || nameId == lexerIdapply) {
				classId = caller->classId;
				classDeclaration = caller->classDeclaration;
				nullable = caller->isNullable() || accessNullable;
			} else if (nameId == lexerIdtakeIf || nameId == lexerIdtakeUnless) {
				classId = caller->classId;
				classDeclaration = caller->classDeclaration;
				nullable = true;
			} else if (funcObject->classDeclaration &&
			           !funcObject->classDeclaration->inputClassId.empty() &&
			           funcObject->classDeclaration->inputClassId[0] &&
			           funcObject->classDeclaration->inputClassId[0]->classId) {
				classId = *funcObject->classDeclaration->inputClassId[0]->classId;
				classDeclaration = funcObject->classDeclaration->inputClassId[0];
				nullable = classDeclaration->nullable || accessNullable;
			} else {
				classId = funcObject->classId;
				classDeclaration = funcObject->classDeclaration;
				nullable = funcObject->isNullable() || accessNullable;
			}
			return this;
		}

		auto callerClassInfo = context.classInfo[caller->classId];
		{
			auto it = callerClassInfo->allFunction.find(nameId);
			if (inputGenericArguments) {
				LexerStringId baseNameId = inputGenericArguments->baseClassLexerStringId;
				auto git = callerClassInfo->genericFunctionMap.find(baseNameId);
				if (git != callerClassInfo->genericFunctionMap.end() ||
				    it == callerClassInfo->allFunction.end()) {
					loadMemberFunctionGenerics(
					    in_data, caller->classId, name, inputGenericArguments,
					    baseNameId);
					it = callerClassInfo->allFunction.find(nameId);
				}
			} else {
				std::vector<CreateFuncNode *> *candidates = nullptr;
				auto git = callerClassInfo->genericFunctionMap.find(nameId);
				if (git != callerClassInfo->genericFunctionMap.end()) {
					candidates = &git->second;
				} else {
					auto callerClass = compile.classes[caller->classId];
					if (callerClass && callerClass->genericBaseClassId != 0) {
						auto baseClassInfo = context.classInfo[callerClass->genericBaseClassId];
						auto baseGit = baseClassInfo->genericFunctionMap.find(nameId);
						if (baseGit != baseClassInfo->genericFunctionMap.end()) {
							candidates = &baseGit->second;
						}
					}
				}
				if (candidates && !candidates->empty()) {
					bool shouldInfer = (it == callerClassInfo->allFunction.end());
					if (!shouldInfer) {
						shouldInfer = true;
						for (auto fid : it->second) {
							auto fInfo = context.functionInfo[fid];
							if (!fInfo->genericData) {
								auto fn = compile.functions[fid];
								size_t skip = (fn->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0 : 1;
								if (arguments.size() + skip >= fInfo->parameter->defaultValuePos &&
								    arguments.size() + skip <= fInfo->parameter->parameters.size()) {
									bool argsMatch = true;
									for (size_t j = 0; j < arguments.size(); ++j) {
										uint32_t expected = fn->args[j + skip];
										uint32_t actual = arguments[j]->classId;
										if (expected != actual && expected != DefaultClass::anyClassId &&
										    !compile.classes[actual]->inheritance.get(expected)) {
											argsMatch = false;
											break;
										}
									}
									if (argsMatch) {
										shouldInfer = false;
										break;
									}
								}
							}
						}
					}
					if (shouldInfer) {
						for (auto &arg : arguments) {
							if (arg && arg->kind != NodeType::CREATE_CLOSURE) {
								if (arg->classId == DefaultClass::nullClassId || !arg->classDeclaration) {
									arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
								}
								if (arg && !arg->classDeclaration && arg->kind == NodeType::FUNCTION_ACCESS) {
									arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
								}
							}
						}
						for (auto *candidateNode : *candidates) {
							auto candidateInfo = context.functionInfo[candidateNode->id];
							if (candidateInfo->genericData) {
								size_t skip = (candidateNode->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0 : 1;
								auto inferredDecl = tryInferGenericArguments(
								    in_data, candidateInfo->genericData,
								    candidateNode->parameter, arguments, skip, nameId, caller, caller->classId, &cannotInferMemberFunc);
								if (inferredDecl) {
									std::string specializedName = inferredDecl->getName(in_data);
									LexerStringId specializedNameId = context.createLexerStringIfNotExists(specializedName);
									loadMemberFunctionGenerics(
									    in_data, caller->classId, specializedName, inferredDecl, nameId);
									inputGenericArguments = inferredDecl;
									name = specializedName;
									nameId = specializedNameId;
									it = callerClassInfo->allFunction.find(specializedNameId);
									break;
								}
							}
						}
					}
				}
			}
			if (it != callerClassInfo->allFunction.end()) {
				funcVec[count++] = &it->second;
				callerCanCallId = caller->classId;
			} else {
				auto member = callerClassInfo->findAllMember(
				    in_data, line, nameId, justFindStatic);
				if (member) {
					if (arguments.empty() &&
					    member->classId != DefaultClass::functionClassId) {
						auto getPropNode = context.getPropPool.push(
						    line, member, contextCallClassId, caller, nameId,
						    false, nullable, accessNullable);
						getPropNode->castAccess = castAccess;
						return getPropNode->optimize(in_data);
					}
					if (accessNullable && caller->isNullable()) {
						throwError("Cannot call function field '" +
						               std::string(name) +
						               "' with '?.'",
						           "Check that the object is not null, "
						           "then call it with '.'.",
						           "NULLABLE_NOT_CHECKED");
					}
					// The field belongs to the caller, which is not an argument
					auto getPropNode = context.getPropPool.push(
					    line, member, contextCallClassId, caller, nameId, true,
					    true, false);
					getPropNode->copySpanFrom(this);
					getPropNode->memberLine = nameLine;
					getPropNode->memberCol = nameCol;
					getPropNode->memberEndLine = nameEndLine;
					getPropNode->memberEndCol = nameEndCol;
					funcObject = getPropNode;
					caller = nullptr;
					matchFunction(in_data, mustInferenceGenericType);
					return this;
				}
			}
			funcName = name;
		}

		// {
		// 	auto it = compile.funcMap.find(funcName);
		// 	if (it != compile.funcMap.end()) {
		// 		funcVec[count++] = &it->second;
		// 	}
		// }

	} else {
		// Check if constructor or callable function object
		if (funcObject) {
			auto optFuncObj = static_cast<HasClassIdNode *>(funcObject->optimize(in_data));
			if (optFuncObj->classId == DefaultClass::functionClassId) {
				funcObject = optFuncObj;
				matchFunction(in_data, mustInferenceGenericType);
				return this;
			}
			bool hasFunctionWithName = (context.globalFunction.find(nameId) != context.globalFunction.end());
			if (!hasFunctionWithName && contextCallClassId) {
				auto callerClassInfo = context.classInfo[*contextCallClassId];
				if (callerClassInfo && callerClassInfo->allFunction.find(nameId) != callerClassInfo->allFunction.end()) {
					hasFunctionWithName = true;
				}
			}
			if (hasFunctionWithName) {
				funcObject = nullptr;
			} else {
				funcObject = optFuncObj;
				matchFunction(in_data, mustInferenceGenericType);
				return this;
			}
		}

		{
			auto it = context.defaultClassMap.find(nameId);
			if (it == context.defaultClassMap.end()) {
				funcName = name;
				if (contextCallClassId) {
					auto callerClassInfo =
					    context.classInfo[*contextCallClassId];
					auto it = callerClassInfo->allFunction.find(nameId);
					if (inputGenericArguments) {
						LexerStringId baseNameId = inputGenericArguments->baseClassLexerStringId;
						bool foundGenericMember = false;
						auto git = callerClassInfo->genericFunctionMap.find(baseNameId);
						if (git != callerClassInfo->genericFunctionMap.end()) {
							foundGenericMember = true;
						} else {
							auto callerClass = compile.classes[*contextCallClassId];
							if (callerClass && callerClass->genericBaseClassId != 0) {
								auto baseClassInfo = context.classInfo[callerClass->genericBaseClassId];
								if (baseClassInfo->genericFunctionMap.find(baseNameId) != baseClassInfo->genericFunctionMap.end()) {
									foundGenericMember = true;
								}
							}
						}
						if (foundGenericMember) {
							loadMemberFunctionGenerics(
							    in_data, *contextCallClassId, name,
							    inputGenericArguments,
							    baseNameId);
							it = callerClassInfo->allFunction.find(nameId);
						}
					} else {
						auto git = callerClassInfo->genericFunctionMap.find(nameId);
						if (git != callerClassInfo->genericFunctionMap.end() && !git->second.empty()) {
							bool shouldInfer = (it == callerClassInfo->allFunction.end());
							if (!shouldInfer) {
								shouldInfer = true;
								for (auto fid : it->second) {
									if (!context.functionInfo[fid]->genericData) {
										shouldInfer = false;
										break;
									}
								}
							}
							if (shouldInfer) {
								for (auto &arg : arguments) {
									if (arg && arg->kind != NodeType::CREATE_CLOSURE) {
										if (arg->classId == DefaultClass::nullClassId || !arg->classDeclaration) {
											arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
										}
										if (arg && !arg->classDeclaration && arg->kind == NodeType::FUNCTION_ACCESS) {
											arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
										}
									}
								}
								for (auto *candidateNode : git->second) {
									auto candidateInfo = context.functionInfo[candidateNode->id];
									if (candidateInfo->genericData) {
										size_t skip = (candidateNode->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0 : 1;
										auto inferredDecl = tryInferGenericArguments(
										    in_data, candidateInfo->genericData,
										    candidateNode->parameter, arguments, skip, nameId, caller, *contextCallClassId);
										if (inferredDecl) {
											std::string specializedName = inferredDecl->getName(in_data);
											LexerStringId specializedNameId = context.createLexerStringIfNotExists(specializedName);
											loadMemberFunctionGenerics(
											    in_data, *contextCallClassId, specializedName, inferredDecl, nameId);
											inputGenericArguments = inferredDecl;
											name = specializedName;
											nameId = specializedNameId;
											it = callerClassInfo->allFunction.find(specializedNameId);
											break;
										}
									}
								}
							}
						}
					}
					if (it != callerClassInfo->allFunction.end()) {
						funcVec[count++] = &it->second;
						callerCanCallId = *contextCallClassId;
					}
				}
				// allowPrefix = clazz != nullptr;
			} else {
				// Return Id in putbytecode
				auto classInfo = context.classInfo[it->second];
				if (!classInfo->genericData) {
					funcName = compile.classes[it->second]->getName(compile) +
					           '.' + name;
					caller = context.classAccessPool.push(line, it->second);
				} else {
					if (!inputGenericArguments) {
						ClassDeclaration *inferredDecl = nullptr;
						bool cannotInferClass = false;
						for (auto &arg : arguments) {
							if (arg && arg->kind != NodeType::CREATE_CLOSURE) {
								if (arg->classId == DefaultClass::nullClassId || !arg->classDeclaration) {
									arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
								}
								if (arg && !arg->classDeclaration && arg->kind == NodeType::FUNCTION_ACCESS) {
									arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
								}
							}
						}
						if (classInfo->primaryConstructor) {
							inferredDecl = tryInferGenericArguments(
							    in_data, classInfo->genericData,
							    classInfo->primaryConstructor->parameter,
							    arguments, 1, nameId, nullptr, DefaultClass::nullClassId, &cannotInferClass);
						}
						if (!inferredDecl) {
							for (auto *ctor : classInfo->secondaryConstructor) {
								inferredDecl = tryInferGenericArguments(
								    in_data, classInfo->genericData,
								    ctor->parameter, arguments, 1, nameId, nullptr, DefaultClass::nullClassId, &cannotInferClass);
								if (inferredDecl) break;
							}
						}
						if (inferredDecl) {
							std::string specializedName = inferredDecl->getName(in_data);
							ClassId specializedClassId = loadClassGenerics<false>(
							    in_data, specializedName, inferredDecl);
							inputGenericArguments = inferredDecl;
							caller = context.classAccessPool.push(line, specializedClassId);
							funcName = compile.classes[specializedClassId]->getName(compile) +
							           '.' + compile.classes[specializedClassId]->getName(compile);
						} else {
							if (cannotInferClass) {
								throwError("Cannot infer type argument for generic class '" + std::string(name) + "'",
								           "Specify type arguments explicitly, e.g. " + std::string(name) + "<Type>(...)",
								           "CANNOT_INFER_TYPE_PARAM");
							}
							funcName = name;
						}
					} else {
						funcName = name;
					}
				}
			}
		}

		{
			if (inputGenericArguments && !caller) {
				LexerStringId baseNameId = inputGenericArguments->baseClassLexerStringId;
				auto git = context.genericFunctionMap.find(baseNameId);
				if (git != context.genericFunctionMap.end() && !git->second.empty()) {
					loadFunctionGenerics(in_data, name, inputGenericArguments);
					funcName = name;
				}
			}
			auto git = context.genericFunctionMap.find(nameId);
			if (!inputGenericArguments && !caller && git != context.genericFunctionMap.end() && !git->second.empty()) {
				auto fit = compile.funcMap.find(funcName);
				bool shouldInfer = (fit == compile.funcMap.end());
				if (!shouldInfer) {
					shouldInfer = true;
					for (auto fid : fit->second) {
						auto fInfo = context.functionInfo[fid];
						if (!fInfo->genericData) {
							auto fn = compile.functions[fid];
							size_t skip = (fn->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0 : 1;
							if (arguments.size() + skip >= fInfo->parameter->defaultValuePos &&
							    arguments.size() + skip <= fInfo->parameter->parameters.size()) {
								bool argsMatch = true;
								for (size_t j = 0; j < arguments.size(); ++j) {
									uint32_t expected = fn->args[j + skip];
									uint32_t actual = arguments[j]->classId;
									if (expected != actual && expected != DefaultClass::anyClassId &&
									    !compile.classes[actual]->inheritance.get(expected)) {
										argsMatch = false;
										break;
									}
								}
								if (argsMatch) {
									shouldInfer = false;
									break;
								}
							}
						}
					}
				}
				if (shouldInfer) {
					for (auto &arg : arguments) {
						if (arg && arg->kind != NodeType::CREATE_CLOSURE) {
							if (arg->classId == DefaultClass::nullClassId || !arg->classDeclaration) {
								arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
							}
							if (arg && !arg->classDeclaration && arg->kind == NodeType::FUNCTION_ACCESS) {
								arg = static_cast<HasClassIdNode *>(arg->optimize(in_data));
							}
						}
					}
					for (auto *candidateNode : git->second) {
						auto candidateInfo = context.functionInfo[candidateNode->id];
						if (candidateInfo->genericData) {
							size_t skip = (candidateNode->functionFlags & FunctionFlags::FUNC_IS_STATIC) ? 0 :
							              (candidateNode->contextCallClassId.has_value() ? 1 : 0);
							auto inferredDecl = tryInferGenericArguments(
							    in_data, candidateInfo->genericData,
							    candidateNode->parameter, arguments, skip, nameId, nullptr, DefaultClass::nullClassId, &cannotInferFunc);
							if (inferredDecl) {
								std::string specializedName = inferredDecl->getName(in_data);
								LexerStringId specializedNameId = context.createLexerStringIfNotExists(specializedName);
								loadFunctionGenerics(in_data, specializedName, inferredDecl);
								inputGenericArguments = inferredDecl;
								name = specializedName;
								nameId = specializedNameId;
								funcName = specializedName;
								break;
							}
						}
					}
				}
			}
			auto it = compile.funcMap.find(funcName);
			if (it != compile.funcMap.end()) {
				funcVec[count++] = &it->second;
			}
		}

		if (count == 0 && contextCallClassId) {
			auto classInfo = context.classInfo[*contextCallClassId];
			auto member =
			    classInfo->findAllMember(in_data, line, nameId, justFindStatic);
			if (member) {
				if (arguments.empty() &&
				    member->classId != DefaultClass::functionClassId) {
					if (member->isGlobal) {
						auto classAccess = context.classAccessPool.push(
						    line, *contextCallClassId);
						auto getPropNode = context.getPropPool.push(
						    line, member, contextCallClassId, classAccess,
						    nameId, false, nullable, false);
						return getPropNode->optimize(in_data);
					} else {
						auto thisVar = context.varPool.push(
						    line, classInfo->declarationThis, false, false);
						auto getPropNode = context.getPropPool.push(
						    line, member, contextCallClassId, thisVar, nameId,
						    false, nullable, false);
						return getPropNode->optimize(in_data);
					}
				}
				funcObject = context.getPropPool.push(
				    line, member, contextCallClassId,
				    context.varPool.push(line, classInfo->declarationThis,
				                         false, false),
				    nameId, true, true, false);
				matchFunction(in_data, mustInferenceGenericType);
				return this;
			}
		}
	}

	// Find
	// if (allowPrefix) {
	// 	auto it = compile.funcMap.find(clazz->getName(compile) + '.' +
	// funcName); 	if (it != compile.funcMap.end()) { 		funcVec[count++] =
	// &it->second;
	// 	}
	// }

	bool ambitiousCall = false;
	// uint8_t foundIndex;
	bool found = false;
	MatchOverload first;
	if (count > 0) {
		MatchOverload second;
		int i = 0;
		int j = 0;
		// Find first function
		for (; j < count; ++j) {
			if (!match(in_data, first, *funcVec[j], i,
			           mustInferenceGenericType)) {
				i = 0;
				continue;
			}
			found = true;
			// foundIndex = j;
			break;
		} // Find function
		for (; j < count; ++j) {
			std::vector<uint32_t> *vec = funcVec[j];
			while (match(in_data, second, *vec, i, mustInferenceGenericType)) {
				if (second.score < first.score)
					continue;
				if (second.score == first.score) {
					bool isFirstBuiltin = first.func && (first.func->functionFlags & FunctionFlags::FUNC_IS_BUILTIN) != 0;
					bool isSecondBuiltin = second.func && (second.func->functionFlags & FunctionFlags::FUNC_IS_BUILTIN) != 0;
					if (isFirstBuiltin && !isSecondBuiltin) {
						first = second;
						ambitiousCall = false;
					} else if (!isFirstBuiltin && isSecondBuiltin) {
						// Keep first (script/user candidate preferred over built-in)
					} else {
						ambitiousCall = true;
					}
					continue;
				}
				// foundIndex = j;
				ambitiousCall = false;
				first = second;
			}
			i = 0;
		}
	}
	if (!found) {
	notFound:;
		std::string currentFuncLog = funcName + "(";
		bool isFirst = true;
		for (auto argument : arguments) {
			if (isFirst)
				isFirst = false;
			else
				currentFuncLog += ", ";
			currentFuncLog +=
			    compile.classes[argument->classId]->getName(compile);
		}
		currentFuncLog += ")";

		std::string found;
		bool isFirst1 = true;
		for (int j = 0; j < count; ++j) {
			auto &vecs = *funcVec[j];
			if (vecs.empty()) {
				printDebug("Empty");
			}
			for (auto v : vecs) {
				auto func = compile.functions[v];
				auto funcInfo = context.functionInfo[v];
				// if (func->functionFlags & FunctionFlags::FUNC_UNUSABLE) {
				// 	continue;
				// }
				if (isFirst1) {
					isFirst1 = false;
				} else {
					found += "\n";
				}
				found += funcInfo->toString(in_data);
			}
		}

		std::string targetName(context.lexerString[nameId]);
		NameSuggestions suggestions(targetName);

		if (caller) {
			auto callerClassInfo = context.classInfo[caller->classId];
			// `Lớp.f()` only reaches static functions (see the check in the call
			// resolution below); a constructor is never reached through `.`
			bool staticAccess = caller->kind == NodeType::CLASS_ACCESS;
			if (callerClassInfo) {
				for (const auto &[fNameId, fIds] : callerClassInfo->allFunction) {
					if (fIds.empty())
						continue;
					auto *fn = compile.functions[fIds[0]];
					if (fn && (fn->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR))
						continue;
					if (fn && staticAccess &&
					    !(fn->functionFlags & FunctionFlags::FUNC_IS_STATIC))
						continue;
					std::string desc;
					auto fInfo = context.functionInfo[fIds[0]];
					if (fInfo)
						desc = fInfo->description;
					suggestions.add(context.lexerString[fNameId], true, desc);
				}
				for (auto *decl : callerClassInfo->member) {
					if (decl && !staticAccess)
						suggestions.add(decl->name);
				}
				for (const auto [_, declarationNode] :
				     callerClassInfo->staticMember) {
					if (declarationNode)
						suggestions.add(declarationNode->name);
				}
			}
		} else {
			for (const auto &pair : compile.funcMap) {
				std::string desc;
				if (!pair.second.empty()) {
					auto fInfo = context.functionInfo[pair.second[0]];
					if (fInfo)
						desc = fInfo->description;
				}
				suggestions.add(pair.first, true, desc);
			}
			if (contextCallClassId) {
				auto callerClassInfo = context.classInfo[*contextCallClassId];
				if (callerClassInfo) {
					for (const auto &[fNameId, fIds] :
					     callerClassInfo->allFunction) {
						std::string desc;
						if (!fIds.empty()) {
							auto fInfo = context.functionInfo[fIds[0]];
							if (fInfo)
								desc = fInfo->description;
						}
						suggestions.add(context.lexerString[fNameId], true, desc);
					}
					for (auto *decl : callerClassInfo->member) {
						if (decl)
							suggestions.add(decl->name);
					}
					for (const auto &pair : callerClassInfo->staticMember) {
						if (pair.second)
							suggestions.add(pair.second->name);
					}
				}
			}
		}

		std::string errorMsg;
		if (found.empty()) {
			if (caller) {
				errorMsg = "Cannot find function name '" + targetName +
				           "' in class '" +
				           compile.classes[caller->classId]->getName(compile) +
				           "'";
			} else {
				errorMsg = "Cannot find function name '" + targetName + "'";
			}
		} else {
			errorMsg = "Cannot find matching function overload for '" +
			           currentFuncLog + "'";
			if (caller) {
				errorMsg += " in class '" +
				            compile.classes[caller->classId]->getName(compile) +
				            "'";
			}
		}

		if (suggestions.hasBest()) {
			errorMsg += suggestions.didYouMean();
			if (!suggestions.description().empty()) {
				errorMsg += " (" + suggestions.description() + ")";
			}
		}

		if (!found.empty()) {
			errorMsg += "\nAvailable overloads:\n" + found;
			errorMsg += "\nHint: Verify argument types and count match one of "
			            "the available function overloads.";
		} else if (caller) {
			errorMsg += "\nHint: Check function name spelling or verify "
			            "whether it is declared in class '" +
			            compile.classes[caller->classId]->getName(compile) +
			            "'.";
		} else {
			errorMsg += "\nHint: Verify the function name is spelled correctly "
			            "and declared or imported in current scope.";
		}

		if (mustCheckNullableDot) {
			if (caller) {
				caller->throwError("You can't use '.' with nullable value, you must "
				           "use '?.'", "Use safe navigation operator '?.' "
				           "when accessing members of a nullable object.", "NULLABLE_NOT_CHECKED");
			} else {
				throwError("You can't use '.' with nullable value, you must "
				           "use '?.'", "Use safe navigation operator '?.' "
				           "when accessing members of a nullable object.", "NULLABLE_NOT_CHECKED");
			}
		}
		if (cannotInferFunc || cannotInferMemberFunc) {
			throwError("Cannot infer type argument for generic function '" + targetName + "'",
			           "Specify type arguments explicitly, e.g. " + targetName + "<Type>(...)",
			           "CANNOT_INFER_TYPE_PARAM");
		}
		// A name that exists but has no matching overload is not misspelled
		if (found.empty()) {
			throwNameError(std::move(errorMsg), "OVERLOAD_NOT_FOUND", suggestions.details());
		}
		throwError(errorMsg, "", "OVERLOAD_NOT_FOUND");
	}
	if (ambitiousCall) {
		std::string message = "Ambiguous Call : " + funcName;
		for (int j = 0; j < count; ++j) {
			auto &vecs = *funcVec[j];
			for (auto v : vecs) {
				auto func = compile.functions[v];
				auto funcInfo = context.functionInfo[v];
				if (func->functionFlags & FunctionFlags::FUNC_UNUSABLE) {
					continue;
				}
				message += "\n  Founded " + funcInfo->toString(in_data);
			}
		}

		throwError(message +
		           "", "Provide explicit type casts for arguments to "
		           "disambiguate the function overload.");
	}
	funcId = first.id;
	auto func = compile.functions[funcId];
	auto funcInfo = context.functionInfo[funcId];
	if (mustCheckNullableDot) {
		if (!(func->functionFlags & FunctionFlags::FUNC_NULLABLE_RECEIVER)) {
			if (caller) {
				caller->throwError("You can't use '.' with nullable value, you must "
				           "use '?.'", "Use safe navigation operator '?.' "
				           "when accessing members of a nullable object.", "NULLABLE_NOT_CHECKED");
			} else {
				throwError("You can't use '.' with nullable value, you must "
				           "use '?.'", "Use safe navigation operator '?.' "
				           "when accessing members of a nullable object.", "NULLABLE_NOT_CHECKED");
			}
		}
	}
	if (funcInfo->returnClass) {
		if (!funcInfo->returnClass->classId) {
			funcInfo->returnClass->template load<true>(in_data);
			if (funcInfo->returnClass->classId) {
				first.func->returnId = *funcInfo->returnClass->classId;
			}
		} else if (first.func->returnId == DefaultClass::nullClassId) {
			first.func->returnId = *funcInfo->returnClass->classId;
		}
	}
	classId = first.func->returnId;
	if (funcInfo->returnClass) {
		classDeclaration = funcInfo->returnClass;
		nullable = funcInfo->returnClass->nullable;
	} else {
		nullable = (classId == DefaultClass::nullClassId);
	}
	if (isForceNonNull) {
		nullable = false;
	}
	{
		bool hasNamed = false;
		for (auto name : argumentNames) {
			if (name != 0) {
				hasNamed = true;
				break;
			}
		}
		if (hasNamed) {
			int skip = !(func->functionFlags & FunctionFlags::FUNC_IS_STATIC);
			size_t totalParams = funcInfo->parameter->parameters.size();
			size_t userParamCount = totalParams - skip;
			std::vector<HasClassIdNode *> orderedArgs(userParamCount, nullptr);

			size_t posIdx = 0;
			while (posIdx < arguments.size() &&
			       (argumentNames.empty() || argumentNames[posIdx] == 0)) {
				orderedArgs[posIdx] = arguments[posIdx];
				posIdx++;
			}

			for (size_t a = posIdx; a < arguments.size(); ++a) {
				LexerStringId argNameId = argumentNames[a];
				const auto &argNameStr = context.lexerString[argNameId];
				int foundP = -1;
				for (size_t p = 0; p < userParamCount; ++p) {
					auto paramDecl = funcInfo->parameter->parameters[skip + p];
					if (paramDecl->baseName == argNameId ||
					    paramDecl->name == argNameStr) {
						foundP = static_cast<int>(p);
						break;
					}
				}
				if (foundP != -1) {
					orderedArgs[foundP] = arguments[a];
				}
			}

			for (size_t p = 0; p < userParamCount; ++p) {
				if (orderedArgs[p] == nullptr) {
					size_t targetIndex = skip + p;
					orderedArgs[p] = funcInfo->parameter->parameterDefaultValues
					    [targetIndex - funcInfo->parameter->defaultValuePos];
				}
			}

			arguments.clear();
			arguments.reserve(orderedArgs.size());
			for (auto *arg : orderedArgs) {
				arguments.push_back(arg);
			}
			argumentNames.clear();
		} else {
			int i = arguments.size() +
			        !(func->functionFlags & FunctionFlags::FUNC_IS_STATIC);
			for (; i < funcInfo->parameter->parameters.size(); ++i) {
				arguments.push_back(funcInfo->parameter->parameterDefaultValues
				                        [i - funcInfo->parameter->defaultValuePos]);
			}
			argumentNames.clear();
		}
	}

	// if (mustInferenceGenericType) {
	{
		int i = func->functionFlags & FunctionFlags::FUNC_IS_STATIC ? 0 : 1;
		for (auto &argument : arguments) {
			auto funcExpectClass = funcInfo->parameter->parameters[i];
			auto funcExpectClassId = func->args[i++];
			auto funcExpectClassInfo = context.classInfo[funcExpectClassId];
			auto genericBaseClassId =
			    compile.classes[funcExpectClassId]->genericBaseClassId;
			if (argument->isNullable() && !funcExpectClass->nullable) {
				if (mode->flags & LibraryFlags::ALLOW_NON_NULL_ASSERTION) {
					throwError(
					    "Error: Nullability mismatch at parameter " +
					    std::to_string(i) +
					    ": "
					    "expected non-null, but argument could be null"
					    "", "Use '!' to assert or '??' to fallback.");
				}
				throwError("Error: Nullability mismatch at parameter " +
				           std::to_string(i) +
				           ": "
				           "expected non-null, but argument could be null"
				           "", "Use '?\?' to provide a fallback value.");
			}
			switch (argument->classId) {
				case DefaultClass::intClassId: {
					if (funcExpectClassId == DefaultClass::floatClassId) {
						argument = static_cast<HasClassIdNode *>(
						    context.castPool
						        .push(argument, DefaultClass::floatClassId)
						        ->resolve(in_data));
						argument->optimize(in_data);
					}
					break;
				}
				case DefaultClass::functionClassId: {
					switch (argument->kind) {
						case NodeType::FUNCTION_ACCESS: {
							argument->classDeclaration =
							    funcExpectClass->classDeclaration;
							argument->optimize(in_data);
							break;
						}
						case NodeType::CREATE_CLOSURE: {
							auto node =
							    static_cast<CreateClosureNode *>(argument);
							node->inferFrom(in_data,
							                funcExpectClass->classDeclaration);
							argument->optimize(in_data);
							// 	break;
							// }
							// argument->optimize(in_data);
							// matchFunction(in_data,
							//               funcInputClass->classDeclaration,
							//               argument->classDeclaration);
							break;
						}
						default: {
							matchFunction(in_data,
							              funcExpectClass->classDeclaration,
							              argument->classDeclaration);
						}
					}
					break;
				}
				case DefaultClass::nullClassId: {
					switch (argument->kind) {
						case NodeType::CREATE_ARRAY: {
							if (genericBaseClassId == DefaultClass::arrayClassId) {
								argument->classId = funcExpectClassId;
								argument->optimize(in_data);
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
							if (converted) {
								argument = converted;
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							if (funcExpectClassId == DefaultClass::anyClassId ||
							    (argument->classId != DefaultClass::nullClassId &&
							     compile.classes[argument->classId]->inheritance.get(funcExpectClassId))) {
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							goto notFound;
						}
						case NodeType::CREATE_MAP: {
							if (genericBaseClassId == DefaultClass::mapClassId) {
								argument->classId = funcExpectClassId;
								argument->optimize(in_data);
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
							if (converted) {
								argument = converted;
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							if (funcExpectClassId == DefaultClass::anyClassId ||
							    (argument->classId != DefaultClass::nullClassId &&
							     compile.classes[argument->classId]->inheritance.get(funcExpectClassId))) {
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							goto notFound;
						}
						case NodeType::CREATE_SET: {
							if (genericBaseClassId == DefaultClass::setClassId) {
								argument->classId = funcExpectClassId;
								argument->optimize(in_data);
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							if (genericBaseClassId == DefaultClass::mapClassId) {
								argument = context.createMapPool.push(
								    argument->line, nullptr,
								    std::vector<
								        std::pair<HasClassIdNode *,
								                  HasClassIdNode *>>{});
								argument->classId = funcExpectClassId;
								argument->optimize(in_data);
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
							if (converted) {
								argument = converted;
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							if (funcExpectClassId == DefaultClass::anyClassId ||
							    (argument->classId != DefaultClass::nullClassId &&
							     compile.classes[argument->classId]->inheritance.get(funcExpectClassId))) {
								if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
								break;
							}
							goto notFound;
						}
						case NodeType::WHEN:
						case NodeType::IF: {
							auto n = static_cast<NullableNode *>(argument);
							argument->classId = funcExpectClassId;
							n->nullable = funcExpectClass->nullable;
							argument->optimize(in_data);
							if (first.errorNonNullIfMatchCount > 0) first.errorNonNullIfMatchCount--;
							break;
						}
						default:
							break;
					}
					break;
				}
				default:
					break;
			}
			if (argument->classId != funcExpectClassId &&
			    funcExpectClassId != DefaultClass::anyClassId &&
			    !compile.classes[argument->classId]->inheritance.get(funcExpectClassId)) {
				auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
				if (converted) {
					argument = converted;
				}
			}
		}
	}

	{
		size_t i = func->functionFlags & FunctionFlags::FUNC_IS_STATIC ? 0 : 1;
		for (auto argument : arguments) {
			if (funcInfo->parameter->parameters[i++]->nullable)
				acceptNull(argument);
		}
	}

	if (funcInfo->genericData) {
		throwError(
		    "Function " + funcName + " expects " +
		    std::to_string(funcInfo->genericData->genericDeclarations.size()) +
		    " type argument but 0 were given", "Provide type arguments "
		    "explicitly (e.g., func<Type>(...)).");
	}

	if (funcInfo->inferenceNode && !funcInfo->inferenceNode->loaded) {
		ParserContext::SuperArgumentScope otherFunction(context, std::nullopt);
		funcInfo->inferenceNode->resolve(in_data);
		funcInfo->inferenceNode =
		    static_cast<ReturnNode *>(funcInfo->inferenceNode->optimize(in_data));
		funcInfo->inferenceNode->loaded = true;
	}
	
	if (nullable) {
		nullable = func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE;
	}

	if (first.errorNonNullIfMatchCount) {
		throwError("Cannot pass null to non-null parameter in function '" +
		           funcName +
		           "'", "Provide a non-null argument or use '?\?' fallback "
		           "operator.");
	}
	if (!(func->functionFlags & FunctionFlags::FUNC_PUBLIC) &&
	    (!contextCallClassId || *contextCallClassId != funcInfo->clazz->id))
		throwError("Cannot access private function name '" + funcName +
		           "'", "Mark function as 'public' or call it within its "
		           "defining class.");
	// Add this
	if (!caller && !(func->functionFlags & FunctionFlags::FUNC_IS_STATIC)) {
		caller = context.varPool.push(
		    line, context.classInfo[callerCanCallId]->declarationThis, false,
		    false);
		if (isThisBeforeSuper(in_data, caller))
			throwThisBeforeSuper(in_data, this);
		caller = static_cast<HasClassIdNode *>(caller->optimize(in_data));
	}
	if ((func->functionFlags & FunctionFlags::FUNC_IS_STATIC) && caller) {
		switch (caller->kind) {
			case NodeType::VAR: {
				ClassId callerClassId = caller->classId;
				ExprNode::deleteNode(caller);
				caller = context.classAccessPool.push(line, callerClassId);
				break;
			}
			case NodeType::GET_PROP: {
				auto newCaller = static_cast<GetPropNode *>(caller)->caller;
				static_cast<GetPropNode *>(caller)->caller = nullptr;
				ExprNode::deleteNode(caller);
				caller = newCaller;
				break;
			}
			case NodeType::CALL: {
				auto newCaller = static_cast<CallNode *>(caller)->caller;
				static_cast<CallNode *>(caller)->caller = nullptr;
				ExprNode::deleteNode(caller);
				caller = newCaller;
				break;
			}
			default:
				break;
		}
	}
	if (caller && caller->kind == NodeType::CLASS_ACCESS &&
	    !(func->functionFlags & FunctionFlags::FUNC_IS_STATIC) &&
	    !(func->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR))
		throwError("Function '" + func->getName(compile) +
		           "' is not a static function", "Call this function on an "
		           "instance of the class, or mark the function as 'static'.");
	return this;
}

void CallNode::matchFunction(in_func, ClassDeclaration *detach,
                             ClassDeclaration *value) {
	detach->template load<true>(in_data);
	size_t size = detach->inputClassId.size();
	if (size == value->inputClassId.size()) {
		for (int i = 0; i < size; ++i) {
			// if (!detach->inputClassId[i]->classId) {
			// 	std::cerr << "WTF1\n";
			// }
			// if (!value->inputClassId[i]->classId) {
			// 	std::cerr << "WTF2\n";
			// }
			if (detach->inputClassId[i]->classId !=
			    value->inputClassId[i]->classId) {

				throwError("Type mismatch: expected '" +
				           detach->getName(in_data) + "' but found '" +
				           value->getName(in_data) +
				           "'", "Ensure closure parameters and return "
				           "types match the target signature.", "",
				    DiagnosticDetails::typeMismatch(detach->getName(in_data),
				                                    value->getName(in_data)));
			}
		}
		return;
	} else {
		throwError("Type mismatch: expected '" + detach->getName(in_data) +
		           "' but found '" + value->getName(in_data) +
		           "'", "Ensure closure parameter count matches the target "
		           "function signature.", "",
		    DiagnosticDetails::typeMismatch(detach->getName(in_data),
		                                    value->getName(in_data)));
	}
}

void CallNode::matchFunction(in_func, bool mustInferenceGenericType) {
	funcObject = static_cast<HasClassIdNode *>(funcObject->optimize(in_data));

	if (funcObject->classId != DefaultClass::functionClassId) {
		throwError(
		    "Cannot call non-function object", "Only instances of Function "
		    "type or callable objects can be called as functions.");
	}

	if (!funcObject->classDeclaration) {
		throwError("Bug: Class not ensure is Function", "Internal compiler "
		           "error - function object lacks Function class declaration.");
	}

	if (funcObject->isNullable()) {
		throwError(
		    "Cannot call nullable function object", "Perform a null check "
		    "or use safe navigation '?.' before calling a nullable function.");
	}

	auto &inputClass = funcObject->classDeclaration->inputClassId;

	if (!inputClass.empty() && inputClass[0] && inputClass[0]->classId.has_value()) {
		classId = *inputClass[0]->classId;
		if (classId == DefaultClass::functionClassId) {
			classDeclaration = inputClass[0];
		}
	} else {
		classId = DefaultClass::voidClassId;
		classDeclaration = nullptr;
	}
	nullable = funcObject->classDeclaration->nullable;

	size_t expectedArgs = inputClass.empty() ? 0 : inputClass.size() - 1;
	if (expectedArgs != arguments.size()) {
		throwError("Object " + std::string(context.lexerString[nameId]) + ": " +
		           funcObject->classDeclaration->getName(in_data) +
		           " expects " + std::to_string(expectedArgs) +
		           " argument but " + std::to_string(arguments.size()) +
		           " were given", "Check the number of arguments passed to "
		           "the function object.");
	}
	if (justFindStatic) {
		throwError("Cannot call non-static function from static context", ""
		           "Instantiate the class first or make the function static.");
	}
	int j = 0;
	for (; j < arguments.size(); ++j) {
		auto &argument = arguments[j];
		uint32_t inputClassId = argument->classId;
		auto funcExpectClass = inputClass[j + 1];
		uint32_t funcExpectClassId = *funcExpectClass->classId;
		if (argument->isNullable() && !funcExpectClass->nullable) {
			if (mode->flags & LibraryFlags::ALLOW_NON_NULL_ASSERTION) {
				throwError("Error: Nullability mismatch at parameter " +
				           std::to_string(j + 1) +
				           ": "
				           "expected non-null, but argument could be null"
				           "", "Use '!' to assert or '?\?' to fallback.");
			}
			throwError("Error: Nullability mismatch at parameter " +
			           std::to_string(j + 1) +
			           ": "
			           "expected non-null, but argument could be null"
			           "", "Use '?\?' to provide a fallback value.");
		}
		if (funcExpectClassId == inputClassId) {
			if (funcExpectClassId == DefaultClass::functionClassId) {
				switch (argument->kind) {
					case NodeType::FUNCTION_ACCESS: {
						argument->classDeclaration = inputClass[j + 1];
						argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
						break;
					}
					case NodeType::CREATE_CLOSURE: {
						auto node = static_cast<CreateClosureNode *>(argument);
						// if (node->mustInfer) {
						node->inferFrom(in_data, funcExpectClass);
						argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
						// 	break;
						// }
						// argument->optimize(in_data);
						// matchFunction(in_data, inputClass[j + 1],
						//               argument->classDeclaration);
						break;
					}
					default: {
						matchFunction(in_data, funcExpectClass,
						              argument->classDeclaration);
						break;
					}
				}
			}
			continue;
		}
		if (funcExpectClassId == DefaultClass::anyClassId) {
			continue;
		}
		switch (inputClassId) {
			case DefaultClass::nullClassId: {
				if (mustInferenceGenericType) {
					auto &argument = arguments[j];
					auto funcExpectClassInfo =
					    context.classInfo[funcExpectClassId];
					auto genericBaseClassId =
					    compile.classes[funcExpectClassId]->genericBaseClassId;
					switch (argument->kind) {
						case NodeType::CREATE_ARRAY: {
							if (genericBaseClassId !=
							    DefaultClass::arrayClassId) {
								auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
								if (converted) {
									argument = converted;
									break;
								}
								goto err;
							}
							argument->classId = funcExpectClassId;
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							break;
						}
						case NodeType::CREATE_MAP: {
							if (genericBaseClassId !=
							    DefaultClass::mapClassId) {
								auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
								if (converted) {
									argument = converted;
									break;
								}
								goto err;
							}
							argument->classId = funcExpectClassId;
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							break;
						}
						case NodeType::CREATE_SET: {
							if (genericBaseClassId !=
							    DefaultClass::setClassId) {
								if (genericBaseClassId ==
								    DefaultClass::mapClassId) {
									argument = context.createMapPool.push(
									    argument->line, nullptr,
									    std::vector<std::pair<HasClassIdNode *,
									                          HasClassIdNode *>>{});
								} else {
									auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
									if (converted) {
										argument = converted;
										break;
									}
									goto err;
								}
							}
							argument->classId = funcExpectClassId;
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							break;
						}
						case NodeType::WHEN:
						case NodeType::IF: {
							auto n = static_cast<NullableNode *>(argument);
							argument->classId = funcExpectClassId;
							n->nullable = funcExpectClass->nullable;
							argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
							break;
						}
						default:
							break;
					}
				}
				continue;
			}
			// Never functionClassId
			case DefaultClass::intClassId: {
				if (funcExpectClassId == Autolang::DefaultClass::floatClassId) {
					argument = static_cast<HasClassIdNode *>(
					    context.castPool
					        .push(argument, DefaultClass::floatClassId)
					        ->resolve(in_data));
					argument = static_cast<HasClassIdNode *>(argument->optimize(in_data));
					continue;
				}
				break;
			}
			default: {
				if (funcExpectClassId == DefaultClass::anyClassId ||
				    compile.classes[inputClassId]->inheritance.get(funcExpectClassId)) {
					continue;
				}
				break;
			}
		}
		// The types differ: convert the argument or reject the call
		auto converted = tryImplicitConversion(in_data, funcExpectClassId, argument, line);
		if (!converted) {
			goto err;
		}
		argument = converted;
	}

	for (size_t k = 0; k < arguments.size(); ++k) {
		if (inputClass[k + 1]->nullable)
			acceptNull(arguments[k]);
	}
	return;

err:;
	auto argument = arguments[j];
	switch (argument->kind) {
		case NodeType::CREATE_ARRAY: {
			argument->classId = DefaultClass::arrayClassId;
			break;
		}
		case NodeType::CREATE_SET: {
			argument->classId = DefaultClass::setClassId;
			break;
		}
		case NodeType::CREATE_MAP: {
			argument->classId = DefaultClass::mapClassId;
			break;
		}
		default:
			break;
	}
	auto argumentClassId = argument->classId;
	throwError("Object " + std::string(context.lexerString[nameId]) + ": At argument " +
	           std::to_string(j + 1) + " expected " +
	           compile.classes[*inputClass[j + 1]->classId]->getName(compile) +
	           " but " + compile.classes[argumentClassId]->getName(compile) +
	           " found", "Ensure argument type matches the expected "
	           "parameter type.", "",
	    DiagnosticDetails::typeMismatch(compile.classes[*inputClass[j + 1]->classId]->getName(compile),
	                                    compile.classes[argumentClassId]->getName(compile)));
}

bool CallNode::match(in_func, MatchOverload &match,
                     std::vector<FunctionId> &functions, int &i,
                     bool mustInferenceGenericType) {
	match.score = 0;
	bool hasNamed = false;
	for (auto name : argumentNames) {
		if (name != 0) {
			hasNamed = true;
			break;
		}
	}
	for (; i < functions.size(); ++i) {
		match.id = functions[i];
		match.func = compile.functions[match.id];
		auto funcInfo = context.functionInfo[match.id];
		bool skip = false;
		if (!(match.func->functionFlags & FunctionFlags::FUNC_IS_STATIC)) {
			if (justFindStatic)
				continue;
			skip = true;
		}
		if (match.func->functionFlags & FunctionFlags::FUNC_UNUSABLE &&
		    funcInfo->tokenIndex > tokenIndex) {
			continue;
		}
		if (funcInfo->genericData) {
			continue;
		}

		if (!hasNamed) {
			size_t argumentSize = arguments.size() + skip;
			if (argumentSize < funcInfo->parameter->defaultValuePos ||
			    argumentSize > funcInfo->parameter->parameters.size())
				continue;
			match.errorNonNullIfMatchCount = 0;
			// std::cerr << match.func->getName(compile) << " " << arguments.size()
			// << " "
			//           << argumentSize << " " << skip << " "
			//           << funcInfo->parameter->parameters.size() << " "
			//           << funcInfo->parameter->defaultValuePos << "\n";
			for (int j = 0; j < arguments.size(); ++j) {
				uint32_t inputClassId = arguments[j]->classId;
				uint32_t funcExpectClassId = match.func->args[j + skip];
				// printDebug(compile.classes[inputClassId]->getName(compile) + "
				// and " + compile.classes[funcExpectClassId]->getName(compile));

				if (funcExpectClassId == inputClassId) {
					if (funcExpectClassId == DefaultClass::functionClassId) {
						if (arguments[j]->kind != NodeType::FUNCTION_ACCESS) {
							// Function access expected context to know what
							// function auto funcInfo =
							// context.functionInfo[match.id]; std::cerr << j << " "
							//           << funcInfo->parameter->parameters[j +
							//           skip]
							//                  ->classDeclaration
							//           << " " << arguments[j]->getNodeType() <<
							//           "\n";
							auto expectedDecl = funcInfo->parameter->parameters[j + skip]
							                        ->classDeclaration;
							bool matched = expectedDecl->isMatch(
							    arguments[j]->classDeclaration);
							if (!matched && arguments[j]->kind == NodeType::CREATE_CLOSURE) {
								auto closure = static_cast<CreateClosureNode *>(arguments[j]);
								if (closure->canImplicitIt && closure->parameter->parameters.size() == closure->objects.size() &&
								    expectedDecl->inputClassId.size() == 2) {
									matched = true;
								}
							}
							if (!matched) {
								goto finished;
							}
						} else {
						}
					}
					match.score += 2;
					continue;
				}
				if (funcExpectClassId == DefaultClass::anyClassId) {
					++match.score;
					continue;
				}
				switch (inputClassId) {
					case DefaultClass::nullClassId: {
						if (mustInferenceGenericType) {
							auto argument = arguments[j];
							auto funcExpectClassInfo =
							    context.classInfo[funcExpectClassId];
							auto genericBaseClassId =
							    compile.classes[funcExpectClassId]
							        ->genericBaseClassId;
							switch (argument->kind) {
								case NodeType::CREATE_ARRAY: {
									if (genericBaseClassId !=
									    DefaultClass::arrayClassId) {
										if (canImplicitConvert(in_data, funcExpectClassId, argument)) {
											break;
										}
										goto finished;
									}
									auto createArr = static_cast<CreateArrayNode *>(argument);
									if (!createArr->values.empty() && createArr->values[0]) {
										ClassId firstElemClassId = createArr->values[0]->classId;
										auto expClass = compile.classes[funcExpectClassId];
										if (expClass && expClass->genericType.size > 0) {
											ClassId expectElemClassId = compile.allGenericType[expClass->genericType.offset];
											if (firstElemClassId == expectElemClassId) {
												match.score += 2;
											}
										}
									}
									break;
								}
								case NodeType::CREATE_MAP: {
									if (genericBaseClassId !=
									    DefaultClass::mapClassId) {
										if (canImplicitConvert(in_data, funcExpectClassId, argument)) {
											break;
										}
										goto finished;
									}
									break;
								}
								case NodeType::CREATE_SET: {
									if (genericBaseClassId !=
									    DefaultClass::setClassId) {
										if (genericBaseClassId ==
										    DefaultClass::mapClassId) {
											break;
										}
										if (canImplicitConvert(in_data, funcExpectClassId, argument)) {
											break;
										}
										goto finished;
									}
									break;
								}
								default:
									break;
							}
						}

						++match.score;
						match.errorNonNullIfMatchCount +=
						    !funcInfo->parameter->parameters[j + skip]->nullable;
						continue;
					}
					case DefaultClass::intClassId: {
						if (funcExpectClassId ==
						    Autolang::DefaultClass::floatClassId) {
							++match.score;
							continue;
						}
						break;
					}
					default: {
						if (funcExpectClassId == DefaultClass::anyClassId ||
						    compile.classes[inputClassId]->inheritance.get(funcExpectClassId)) {
							++match.score;
							continue;
						}
						break;
					}
				}
				if (canImplicitConvert(in_data, funcExpectClassId, arguments[j])) {
					++match.score;
					continue;
				}
				goto finished;
			}
			// Matched
			++i;
			return true;
		} else {
			size_t totalParams = funcInfo->parameter->parameters.size();
			size_t userParamCount = totalParams - skip;
			if (arguments.size() > userParamCount)
				continue;

			std::vector<HasClassIdNode *> paramAssigned(userParamCount, nullptr);
			bool matchFailed = false;

			size_t posIdx = 0;
			while (posIdx < arguments.size() &&
			       (argumentNames.empty() || argumentNames[posIdx] == 0)) {
				paramAssigned[posIdx] = arguments[posIdx];
				posIdx++;
			}

			for (size_t a = posIdx; a < arguments.size(); ++a) {
				LexerStringId argNameId = argumentNames[a];
				const auto &argNameStr = context.lexerString[argNameId];
				int foundP = -1;
				for (size_t p = 0; p < userParamCount; ++p) {
					auto paramDecl = funcInfo->parameter->parameters[skip + p];
					if (paramDecl->baseName == argNameId ||
					    paramDecl->name == argNameStr) {
						foundP = static_cast<int>(p);
						break;
					}
				}
				if (foundP == -1 || paramAssigned[foundP] != nullptr) {
					matchFailed = true;
					break;
				}
				paramAssigned[foundP] = arguments[a];
			}
			if (matchFailed)
				goto finished;

			for (size_t p = 0; p < userParamCount; ++p) {
				if (paramAssigned[p] == nullptr) {
					size_t targetIndex = skip + p;
					if (targetIndex < funcInfo->parameter->defaultValuePos) {
						matchFailed = true;
						break;
					}
				}
			}
			if (matchFailed)
				goto finished;

			match.errorNonNullIfMatchCount = 0;
			for (size_t p = 0; p < userParamCount; ++p) {
				if (paramAssigned[p] == nullptr)
					continue;
				auto argNode = paramAssigned[p];
				uint32_t inputClassId = argNode->classId;
				uint32_t funcExpectClassId = match.func->args[p + skip];

				if (funcExpectClassId == inputClassId) {
					if (funcExpectClassId == DefaultClass::functionClassId) {
						if (argNode->kind != NodeType::FUNCTION_ACCESS) {
							auto expectedDecl = funcInfo->parameter->parameters[p + skip]
							                        ->classDeclaration;
							bool matched = expectedDecl->isMatch(
							    argNode->classDeclaration);
							if (!matched && argNode->kind == NodeType::CREATE_CLOSURE) {
								auto closure = static_cast<CreateClosureNode *>(argNode);
								if (closure->canImplicitIt && closure->parameter->parameters.size() == closure->objects.size() &&
								    expectedDecl->inputClassId.size() == 2) {
									matched = true;
								}
							}
							if (!matched) {
								goto finished;
							}
						}
					}
					match.score += 2;
					continue;
				}
				if (funcExpectClassId == DefaultClass::anyClassId) {
					++match.score;
					continue;
				}
				switch (inputClassId) {
					case DefaultClass::nullClassId: {
						if (mustInferenceGenericType) {
							auto funcExpectClassInfo =
							    context.classInfo[funcExpectClassId];
							auto genericBaseClassId =
							    compile.classes[funcExpectClassId]
							        ->genericBaseClassId;
							switch (argNode->kind) {
								case NodeType::CREATE_ARRAY: {
									if (genericBaseClassId !=
									    DefaultClass::arrayClassId) {
										if (canImplicitConvert(in_data, funcExpectClassId, argNode)) {
											break;
										}
										goto finished;
									}
									break;
								}
								case NodeType::CREATE_MAP: {
									if (genericBaseClassId !=
									    DefaultClass::mapClassId) {
										if (canImplicitConvert(in_data, funcExpectClassId, argNode)) {
											break;
										}
										goto finished;
									}
									break;
								}
								case NodeType::CREATE_SET: {
									if (genericBaseClassId !=
									    DefaultClass::setClassId) {
										if (genericBaseClassId ==
										    DefaultClass::mapClassId) {
											break;
										}
										if (canImplicitConvert(in_data, funcExpectClassId, argNode)) {
											break;
										}
										goto finished;
									}
									break;
								}
								default:
									break;
							}
						}

						++match.score;
						match.errorNonNullIfMatchCount +=
						    !funcInfo->parameter->parameters[p + skip]->nullable;
						continue;
					}
					case DefaultClass::intClassId: {
						if (funcExpectClassId ==
						    Autolang::DefaultClass::floatClassId) {
							++match.score;
							continue;
						}
						break;
					}
					default: {
						if (funcExpectClassId == DefaultClass::anyClassId ||
						    compile.classes[inputClassId]->inheritance.get(funcExpectClassId)) {
							++match.score;
							continue;
						}
						break;
					}
				}
				if (canImplicitConvert(in_data, funcExpectClassId, argNode)) {
					++match.score;
					continue;
				}
				goto finished;
			}
			// Matched
			++i;
			return true;
		}
	finished:;
	}
	return false;
}

void CallNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	if (castAccess && caller && caller->kind == NodeType::VAR &&
	    context.jumpIfNullNode) {
		// The variable may be null again: '?.' decides, as without the cast
		accessNullable = true;
		static_cast<VarNode *>(caller)->skipNullCheck = true;
	}
	if (funcObject) {
		if (caller && caller->kind != NodeType::CLASS_ACCESS) {
			caller->putBytecodes(in_data, bytecodes);
			if (accessNullable) {
				assert(context.jumpIfNullNode != nullptr);
				bytecodes.emplace_back(context.jumpIfNullNode->returnNullIfNull
				                           ? Opcode::JUMP_AND_SET_IF_NULL
				                           : Opcode::JUMP_AND_DELETE_IF_NULL);
				jumpIfNullPos = bytecodes.size() - context.currentBytecodePos;
				put_opcode_u32(bytecodes, 0);
			}
			if (nameId == lexerIdalso || nameId == lexerIdapply || nameId == lexerIdtakeIf || nameId == lexerIdtakeUnless) {
				bytecodes.emplace_back(Opcode::DUP);
			}
		}
		for (auto argument : arguments) {
			argument->putBytecodes(in_data, bytecodes);
		}
		funcObject->putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(Opcode::CALL_FUNCTION_OBJECT);
		if (caller) {
			if (nameId == lexerIdalso || nameId == lexerIdapply) {
				bool isVoid = false;
				if (funcObject->classDeclaration && !funcObject->classDeclaration->inputClassId.empty() &&
				    funcObject->classDeclaration->inputClassId[0] &&
				    funcObject->classDeclaration->inputClassId[0]->classId) {
					isVoid = (*funcObject->classDeclaration->inputClassId[0]->classId == DefaultClass::voidClassId);
				} else {
					isVoid = (funcObject->classId == DefaultClass::voidClassId);
				}
				if (!isVoid) {
					bytecodes.emplace_back(Opcode::POP);
				}
			} else if (nameId == lexerIdtakeIf) {
				bytecodes.emplace_back(Opcode::TAKE_IF_CHECK);
			} else if (nameId == lexerIdtakeUnless) {
				bytecodes.emplace_back(Opcode::TAKE_UNLESS_CHECK);
			}
		}
		return;
	}

	auto *func = compile.functions[funcId];
	auto *funcInfo = context.functionInfo[funcId];

	if (func->functionFlags & FunctionFlags::FUNC_WAIT_INPUT) {
		bytecodes.emplace_back(Opcode::WAIT_INPUT);
	}
	if (caller && caller->kind != NodeType::CLASS_ACCESS) {
		caller->putBytecodes(in_data, bytecodes);
		if (accessNullable) {
			assert(context.jumpIfNullNode != nullptr);
			bytecodes.emplace_back(context.jumpIfNullNode->returnNullIfNull
			                           ? Opcode::JUMP_AND_SET_IF_NULL
			                           : Opcode::JUMP_AND_DELETE_IF_NULL);
			jumpIfNullPos = bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
		}
	}
	if (func->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR) {
		if (isSuper) {
			bytecodes.emplace_back(Opcode::LOAD_LOCAL);
			put_opcode_u32(bytecodes, 0);
		} else {
			if (contextCallClassId &&
			    compile.classes[*contextCallClassId]->classFlags &
			        ClassFlags::CLASS_NATIVE_DATA) {
				bytecodes.emplace_back(Opcode::CREATE_NATIVE_OBJECT);
				put_opcode_u32(bytecodes, classId);
			} else {
				bytecodes.emplace_back(Opcode::CREATE_OBJECT);
				put_opcode_u32(bytecodes, classId);
				put_opcode_u32(bytecodes,
				               compile.classes[classId]->memberMap.size());
			}
		}
	}
	for (auto &argument : arguments) {
		argument->putBytecodes(in_data, bytecodes);
	}
	if (func->functionFlags & FunctionFlags::FUNC_IS_VIRTUAL) {
		bool returnVoid =
		    func->returnId == DefaultClass::voidClassId ||
		    (func->functionFlags & FunctionFlags::FUNC_WAIT_INPUT);
		bytecodes.emplace_back(returnVoid ? Opcode::CALL_VTABLE_VOID_FUNCTION
		                                  : Opcode::CALL_VTABLE_FUNCTION);
		put_opcode_u32(bytecodes, funcInfo->virtualPosition);
		put_opcode_u32(bytecodes, func->argSize);
		// std::cerr<<"At "<<func->getName(compile)<<"\n";
		// std::cerr<<"Put "<<funcInfo->virtualPosition<<" &
		// "<<func->argSize<<"\n";
	} else {
		if (func->functionFlags & FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR) {
			bytecodes.emplace_back(Opcode::CALL_DATA_CONTRUCTOR);
		} else {
			bool returnVoid =
			    func->returnId == DefaultClass::voidClassId ||
			    (func->functionFlags & FunctionFlags::FUNC_WAIT_INPUT);
			bytecodes.emplace_back(returnVoid ? Opcode::CALL_VOID_FUNCTION
			                                  : Opcode::CALL_FUNCTION);
			// if (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
			// 	bytecodes.emplace_back(returnVoid
			// 	                           ? Opcode::CALL_VOID_NATIVE_FUNCTION
			// 	                           : Opcode::CALL_NATIVE_FUNCTION);
			// } else {
			// 	bytecodes.emplace_back(returnVoid ? Opcode::CALL_VOID_FUNCTION
			// 	                                  : Opcode::CALL_FUNCTION);
			// }
		}
		put_opcode_u32(bytecodes, funcId);
	}
	if (isForceNonNull) {
		bytecodes.push_back(Opcode::CHECK_FORCE_NON_NULL);
	}
	// put_opcode_u32(bytecodes, func->args.size);
	// std::cerr<<funcId<<'\n';
}

void CallNode::rewrite(in_func, uint8_t *bytecodes) {
	for (auto argument : arguments) {
		argument->rewrite(in_data, bytecodes);
	}
	if (funcObject) {
		funcObject->rewrite(in_data, bytecodes);
	}
	if (caller) {
		caller->rewrite(in_data, bytecodes);
		if (context.jumpIfNullNode && accessNullable) {
			rewrite_opcode_u32(bytecodes, jumpIfNullPos,
			                   context.jumpIfNullNode->jumpIfNullPos);
		}
	}
}

ExprNode *CallNode::copy(in_func) {
	HasClassIdNode *newCaller = nullptr;
	if (caller) {
		newCaller = static_cast<HasClassIdNode *>(caller->copy(in_data));
	}
	std::vector<HasClassIdNode *> newArguments;
	newArguments.reserve(arguments.size());
	for (auto *argument : arguments) {
		newArguments.push_back(
		    static_cast<HasClassIdNode *>(argument->copy(in_data)));
	}
	auto newNode = context.callNodePool.push(
	    line, tokenIndex, context.currentClassId, newCaller, nameId,
	    std::move(newArguments), justFindStatic, nullable, accessNullable);
	newNode->copySpanFrom(this);
	newNode->castAccess = castAccess;
	newNode->nameLine = nameLine;
	newNode->nameCol = nameCol;
	newNode->nameEndLine = nameEndLine;
	newNode->nameEndCol = nameEndCol;
	newNode->argumentNames = argumentNames;
	newNode->classId = classId;
	newNode->classDeclaration = classDeclaration;
	newNode->inputGenericArguments =
	    inputGenericArguments ? inputGenericArguments->copy(in_data, false) : nullptr;
	newNode->isForceNonNull = isForceNonNull;
	if (funcObject) {
		newNode->funcObject =
		    static_cast<HasClassIdNode *>(funcObject->copy(in_data));
	}
	return newNode;
}

CallNode::~CallNode() {
	deleteNode(caller);
	for (auto *argument : arguments) {
		deleteNode(argument);
	}
}

} // namespace Autolang

#endif