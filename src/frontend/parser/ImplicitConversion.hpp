#ifndef IMPLICIT_CONVERSION_HPP
#define IMPLICIT_CONVERSION_HPP

#include "frontend/ACompiler.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/Node.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/FunctionFlags.hpp"

namespace Autolang {

inline bool canImplicitConvert(in_func, ClassId targetClassId, HasClassIdNode *value) {
	if (!value || (value->classId == DefaultClass::voidClassId && !value->isNeverReturns()) ||
	    targetClassId == DefaultClass::nullClassId ||
	    targetClassId == DefaultClass::voidClassId ||
	    targetClassId >= compile.classes.size() || !compile.classes[targetClassId]) {
		return false;
	}
	if (value->classId == targetClassId) {
		return true;
	}
	if (value->classId != DefaultClass::nullClassId &&
	    compile.classes[value->classId]->inheritance.get(targetClassId)) {
		return true;
	}

	auto targetClass = compile.classes[targetClassId];

	// @json class <-> Json bidirectional implicit conversion
	if (!value->isNullable()) {
		if (value->classId == DefaultClass::jsonClassId &&
		    (targetClass->classFlags & ClassFlags::CLASS_IS_JSON)) {
			auto itJsonToClass = context.lexerStringMap.find("jsonToClass");
			if (itJsonToClass != context.lexerStringMap.end()) {
				LexerStringId jsonToClassId = itJsonToClass->second;
				auto git = context.genericFunctionMap.find(jsonToClassId);
				if (git != context.genericFunctionMap.end() && !git->second.empty()) {
					return true;
				}
			}
		} else if (targetClassId == DefaultClass::jsonClassId &&
		           value->classId != DefaultClass::nullClassId &&
		           value->classId < compile.classes.size() &&
		           compile.classes[value->classId] &&
		           (compile.classes[value->classId]->classFlags & ClassFlags::CLASS_IS_JSON)) {
			auto jsonClassInfo = context.classInfo[DefaultClass::jsonClassId];
			auto itFromObj = context.lexerStringMap.find("fromObject");
			if (jsonClassInfo && itFromObj != context.lexerStringMap.end() &&
			    jsonClassInfo->staticFunc.find(itFromObj->second) != jsonClassInfo->staticFunc.end()) {
				return true;
			}
		}
	}

	auto itName = context.lexerStringMap.find(targetClass->getName(compile));
	if (itName == context.lexerStringMap.end()) {
		return false;
	}
	LexerStringId classNameId = itName->second;
	auto targetClassInfo = context.classInfo[targetClassId];
	if (!targetClassInfo) {
		return false;
	}

	auto itFuncs = targetClassInfo->allFunction.find(classNameId);
	if (itFuncs == targetClassInfo->allFunction.end()) {
		return false;
	}

	for (auto funcId : itFuncs->second) {
		auto func = compile.functions[funcId];
		if (!(func->functionFlags & FunctionFlags::FUNC_IS_IMPLICIT)) {
			continue;
		}
		if (func->functionFlags & FunctionFlags::FUNC_UNUSABLE) {
			continue;
		}
		auto funcInfo = context.functionInfo[funcId];
		if (!funcInfo || !funcInfo->parameter) {
			continue;
		}

		bool isStatic = (func->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0;
		size_t paramOffset = isStatic ? 0 : 1;
		size_t minArgSize = isStatic ? 1 : 2;

		// 1-arg match
		if (func->argSize >= minArgSize) {
			size_t requiredUserParams = (funcInfo->parameter->defaultValuePos > paramOffset)
			                                ? (funcInfo->parameter->defaultValuePos - paramOffset)
			                                : 0;
			if (requiredUserParams <= 1 && funcInfo->parameter->parameters.size() > paramOffset) {
				ClassId expectedClassId = func->args[paramOffset];
				auto paramDecl = funcInfo->parameter->parameters[paramOffset];
				if (value->isNullable() && !paramDecl->nullable) {
					continue;
				}
				if (expectedClassId == value->classId ||
				    expectedClassId == DefaultClass::anyClassId) {
					return true;
				}
				if (expectedClassId == DefaultClass::floatClassId &&
				    value->classId == DefaultClass::intClassId) {
					return true;
				}
				if (value->classId != DefaultClass::nullClassId &&
				    compile.classes[value->classId]->inheritance.get(expectedClassId)) {
					return true;
				}
				if (value->classId == DefaultClass::nullClassId) {
					auto expectedGenericBase =
					    compile.classes[expectedClassId]->genericBaseClassId;
					switch (expectedGenericBase) {
					case DefaultClass::mapClassId:
						if (value->kind == NodeType::CREATE_MAP ||
						    (value->kind == NodeType::CREATE_SET &&
						     static_cast<CreateSetNode *>(value)->values.empty())) {
							return true;
						}
						break;
					case DefaultClass::arrayClassId:
						if (value->kind == NodeType::CREATE_ARRAY) {
							return true;
						}
						break;
					case DefaultClass::setClassId:
						if (value->kind == NodeType::CREATE_SET) {
							return true;
						}
						break;
					default:
						break;
					}
				}
			}
		}

		// 0-arg match
		size_t zeroArgCount = isStatic ? 0 : 1;
		if (func->argSize == zeroArgCount) {
			if (value->kind == NodeType::CREATE_SET &&
			    static_cast<CreateSetNode *>(value)->values.empty()) {
				return true;
			}
			if (value->kind == NodeType::CREATE_MAP &&
			    static_cast<CreateMapNode *>(value)->values.empty()) {
				return true;
			}
			if (value->kind == NodeType::CREATE_ARRAY &&
			    static_cast<CreateArrayNode *>(value)->values.empty()) {
				return true;
			}
		}
	}

	return false;
}

inline HasClassIdNode *tryImplicitConversion(in_func, ClassId targetClassId,
                                             HasClassIdNode *value, uint32_t line,
                                             std::optional<ClassId> contextCallClassId = std::nullopt) {
	if (!value || (value->classId == DefaultClass::voidClassId && !value->isNeverReturns()) ||
	    targetClassId == DefaultClass::nullClassId ||
	    targetClassId == DefaultClass::voidClassId ||
	    targetClassId >= compile.classes.size() || !compile.classes[targetClassId]) {
		return nullptr;
	}
	if (value->classId == targetClassId) {
		return value;
	}
	if (value->classId != DefaultClass::nullClassId &&
	    compile.classes[value->classId]->inheritance.get(targetClassId)) {
		return value;
	}

	auto targetClass = compile.classes[targetClassId];

	// @json class <-> Json bidirectional implicit conversion
	if (!value->isNullable()) {
		if (value->classId == DefaultClass::jsonClassId &&
		    (targetClass->classFlags & ClassFlags::CLASS_IS_JSON)) {
			auto itJsonToClass = context.lexerStringMap.find("jsonToClass");
			auto itTargetName = context.lexerStringMap.find(targetClass->getName(compile));
			if (itJsonToClass != context.lexerStringMap.end() &&
			    itTargetName != context.lexerStringMap.end()) {
				LexerStringId jsonToClassId = itJsonToClass->second;
				auto git = context.genericFunctionMap.find(jsonToClassId);
				if (git != context.genericFunctionMap.end() && !git->second.empty()) {
					auto typeDecl = context.classDeclarationAllocator.push();
					typeDecl->mode = ParserContext::mode;
					typeDecl->line = line;
					typeDecl->baseClassLexerStringId = itTargetName->second;
					typeDecl->classId = targetClassId;
					typeDecl->isGeneric = false;
					typeDecl->isGenericDeclaration = false;
					typeDecl->nullable = false;

					auto inferredDecl = context.classDeclarationAllocator.push();
					inferredDecl->mode = ParserContext::mode;
					inferredDecl->line = line;
					inferredDecl->baseClassLexerStringId = jsonToClassId;
					inferredDecl->isGeneric = true;
					inferredDecl->isGenericDeclaration = false;
					inferredDecl->inputClassId.push_back(typeDecl);

					std::string specializedName = inferredDecl->getName(in_data);
					LexerStringId specializedNameId =
					    context.createLexerStringIfNotExists(specializedName);

					auto callNode = context.callNodePool.push(
					    line, 0, contextCallClassId, nullptr, specializedNameId,
					    std::vector<HasClassIdNode *>{value}, false, false, false);
					callNode->inputGenericArguments = inferredDecl;
					callNode->resolve(in_data);
					auto opt = callNode->optimize(in_data);
					return static_cast<HasClassIdNode *>(opt);
				}
			}
		} else if (targetClassId == DefaultClass::jsonClassId &&
		           value->classId != DefaultClass::nullClassId &&
		           value->classId < compile.classes.size() &&
		           compile.classes[value->classId] &&
		           (compile.classes[value->classId]->classFlags & ClassFlags::CLASS_IS_JSON)) {
			auto jsonClassInfo = context.classInfo[DefaultClass::jsonClassId];
			auto itFromObj = context.lexerStringMap.find("fromObject");
			if (jsonClassInfo && itFromObj != context.lexerStringMap.end() &&
			    jsonClassInfo->staticFunc.find(itFromObj->second) != jsonClassInfo->staticFunc.end()) {
				auto jsonClassAccess =
				    context.classAccessPool.push(line, DefaultClass::jsonClassId);
				auto callNode = context.callNodePool.push(
				    line, 0, contextCallClassId, jsonClassAccess, itFromObj->second,
				    std::vector<HasClassIdNode *>{value}, true, false, false);
				callNode->resolve(in_data);
				return static_cast<HasClassIdNode *>(callNode->optimize(in_data));
			}
		}
	}

	auto itName = context.lexerStringMap.find(targetClass->getName(compile));
	if (itName == context.lexerStringMap.end()) {
		return nullptr;
	}
	LexerStringId classNameId = itName->second;
	auto targetClassInfo = context.classInfo[targetClassId];
	if (!targetClassInfo) {
		return nullptr;
	}

	auto itFuncs = targetClassInfo->allFunction.find(classNameId);
	if (itFuncs == targetClassInfo->allFunction.end()) {
		return nullptr;
	}

	FunctionId bestFuncId = UINT32_MAX;
	bool isZeroArg = false;
	ClassId bestExpectedParamClassId = 0;

	for (auto funcId : itFuncs->second) {
		auto func = compile.functions[funcId];
		if (!(func->functionFlags & FunctionFlags::FUNC_IS_IMPLICIT)) {
			continue;
		}
		if (func->functionFlags & FunctionFlags::FUNC_UNUSABLE) {
			continue;
		}
		auto funcInfo = context.functionInfo[funcId];
		if (!funcInfo || !funcInfo->parameter) {
			continue;
		}

		bool isStatic = (func->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0;
		size_t paramOffset = isStatic ? 0 : 1;
		size_t minArgSize = isStatic ? 1 : 2;

		// 1-arg match
		if (func->argSize >= minArgSize) {
			size_t requiredUserParams = (funcInfo->parameter->defaultValuePos > paramOffset)
			                                ? (funcInfo->parameter->defaultValuePos - paramOffset)
			                                : 0;
			if (requiredUserParams <= 1 && funcInfo->parameter->parameters.size() > paramOffset) {
				ClassId expectedClassId = func->args[paramOffset];
				auto paramDecl = funcInfo->parameter->parameters[paramOffset];
				if (value->isNullable() && !paramDecl->nullable) {
					continue;
				}
				bool matched = false;
				if (expectedClassId == value->classId ||
				    expectedClassId == DefaultClass::anyClassId) {
					matched = true;
				} else if (expectedClassId == DefaultClass::floatClassId &&
				           value->classId == DefaultClass::intClassId) {
					matched = true;
				} else if (value->classId != DefaultClass::nullClassId &&
				           compile.classes[value->classId]->inheritance.get(expectedClassId)) {
					matched = true;
				} else if (value->classId == DefaultClass::nullClassId) {
					auto expectedGenericBase =
					    compile.classes[expectedClassId]->genericBaseClassId;
					switch (expectedGenericBase) {
					case DefaultClass::mapClassId:
						if (value->kind == NodeType::CREATE_MAP ||
						    (value->kind == NodeType::CREATE_SET &&
						     static_cast<CreateSetNode *>(value)->values.empty())) {
							matched = true;
						}
						break;
					case DefaultClass::arrayClassId:
						if (value->kind == NodeType::CREATE_ARRAY) {
							matched = true;
						}
						break;
					case DefaultClass::setClassId:
						if (value->kind == NodeType::CREATE_SET) {
							matched = true;
						}
						break;
					default:
						break;
					}
				}

				if (matched) {
					bestFuncId = funcId;
					isZeroArg = false;
					bestExpectedParamClassId = expectedClassId;
					break;
				}
			}
		}

		// 0-arg match
		size_t zeroArgCount = isStatic ? 0 : 1;
		if (func->argSize == zeroArgCount && bestFuncId == UINT32_MAX) {
			bool isEmptyColl = false;
			switch (value->kind) {
			case NodeType::CREATE_SET:
				isEmptyColl = static_cast<CreateSetNode *>(value)->values.empty();
				break;
			case NodeType::CREATE_MAP:
				isEmptyColl = static_cast<CreateMapNode *>(value)->values.empty();
				break;
			case NodeType::CREATE_ARRAY:
				isEmptyColl = static_cast<CreateArrayNode *>(value)->values.empty();
				break;
			default:
				break;
			}
			if (isEmptyColl) {
				bestFuncId = funcId;
				isZeroArg = true;
			}
		}
	}

	if (bestFuncId == UINT32_MAX) {
		return nullptr;
	}

	if (isZeroArg) {
		auto callNode = context.callNodePool.push(
		    line, 0, contextCallClassId, nullptr, classNameId,
		    std::vector<HasClassIdNode *>{}, false, false, false);
		callNode->resolve(in_data);
		auto opt = callNode->optimize(in_data);
		return static_cast<HasClassIdNode *>(opt);
	}

	HasClassIdNode *argValue = value;
	if (argValue->classId == DefaultClass::nullClassId) {
		auto expectedGenericBase =
		    compile.classes[bestExpectedParamClassId]->genericBaseClassId;
		if (argValue->kind == NodeType::CREATE_SET) {
			auto setNode = static_cast<CreateSetNode *>(argValue);
			if (setNode->values.empty() &&
			    expectedGenericBase == DefaultClass::mapClassId) {
				auto newMapNode = context.createMapPool.push(
				    argValue->line, nullptr,
				    std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>>{});
				newMapNode->classId = bestExpectedParamClassId;
				argValue = static_cast<HasClassIdNode *>(newMapNode->optimize(in_data));
			} else {
				argValue->classId = bestExpectedParamClassId;
				argValue = static_cast<HasClassIdNode *>(argValue->optimize(in_data));
			}
		} else {
			argValue->classId = bestExpectedParamClassId;
			argValue = static_cast<HasClassIdNode *>(argValue->optimize(in_data));
		}
	} else if (argValue->classId == DefaultClass::intClassId &&
	           bestExpectedParamClassId == DefaultClass::floatClassId) {
		argValue = static_cast<HasClassIdNode *>(
		    context.castPool.push(argValue, DefaultClass::floatClassId)->optimize(in_data));
	}

	auto callNode = context.callNodePool.push(
	    line, 0, contextCallClassId, nullptr, classNameId,
	    std::vector<HasClassIdNode *>{argValue}, false, false, false);
	callNode->resolve(in_data);
	auto opt = callNode->optimize(in_data);
	return static_cast<HasClassIdNode *>(opt);
}

} // namespace Autolang

#endif
