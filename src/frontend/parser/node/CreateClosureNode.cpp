#ifndef CREATE_CLOSURE_NODE_CPP
#define CREATE_CLOSURE_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *CreateClosureNode::resolve(in_func) {
	for (auto *&object : objects) {
		object = static_cast<HasClassIdNode *>(object->resolve(in_data));
	}
	return this;
}

ExprNode *CreateClosureNode::optimize(in_func) {
	if (funcId) {
		return this;
	}
	std::string name = "Closure@" + std::to_string(context.closureCount++);
	LexerStringId nameId = context.createLexerStringIfNotExists(name);
	CreateFuncNode *node = context.newFunctions.push(
	    line, 0, context.currentClassId, nameId, nullptr, parameter,
	    FUNC_IS_STATIC | FUNC_SKIP_LOAD | FUNC_PRIVATE);
	node->pushFunction<false>(in_data);
	funcId = node->id;
	auto func = compile.functions[*funcId];
	auto funcInfo = context.functionInfo[*funcId];
	funcInfo->body.nodes = std::move(body.nodes);
	funcInfo->body.line = line;
	if (mustInfer) {
		for (int i = 1; i < classDeclaration->inputClassId.size(); ++i) {
			if (classDeclaration->inputClassId[i])
				continue;
			// std::string message = "Closure (";
			// int j = parameter->parameters.size() + 1 -
			//         classDeclaration->inputClassId.size();
			// for (; j < parameter->parameters.size(); ++j) {
			// 	auto declaration = parameter->parameters[j];
			// 	message += declaration->getName(compile);
			// 	if (declaration->classDeclaration) {
			// 		message +=
			// 		    ": " + declaration->classDeclaration->getName(in_data);
			// 	}
			// 	if (j < parameter->parameters.size() - 1) {
			// 		message += ", \n";
			// 	} else {
			// 		message += ")";
			// 	}
			// }
			auto currentParameter =
			    parameter->parameters[parameter->parameters.size() + i -
			                          classDeclaration->inputClassId.size()];
			if (currentParameter) {
				currentParameter->throwError(std::string("Cannot infer type for parameter: '") +
				           std::string(currentParameter->name) +
				           "'\nNote: Inference failed because the closure lacks an "
				           "explicit "
				           "type and no expected context was found.", "Annotate parameter types explicitly (e.g. (x: Int) => ...) or pass/assign the closure to a typed target.", "CANNOT_INFER_TYPE_PARAM");
			} else {
				throwError(std::string("Cannot infer type for parameter\nNote: Inference failed because the closure lacks an explicit type and no expected context was found."), "Annotate parameter types explicitly (e.g. (x: Int) => ...) or pass/assign the closure to a typed target.", "CANNOT_INFER_TYPE_PARAM");
			}
		}
	}
	if (declarationThis) {
		// std::cerr << this << " " << name << "\n";
		parameter->parameters.insert(parameter->parameters.begin(),
		                             declarationThis);
		objects.insert(objects.begin(),
		               context.varPool.push(declarationThis->line,
		                                    declarationThis, false, false));
		++declarationCount;
	}
	funcInfo->declaration = declarationCount;
	{
		// Capturing 'this' is harmless, the body is checked where it uses it
		ParserContext::SuperArgumentScope capture(context, std::nullopt);
		for (auto &obj : objects) {
			obj = static_cast<HasClassIdNode *>(obj->optimize(in_data));
		}
	}
	auto lastMustReturnValueNode = context.mustReturnValueNode;
	context.mustReturnValueNode = this;
	delete[] func->args;
	func->args = parameter->parameters.empty() ? nullptr : new ClassId[parameter->parameters.size()];
	for (int i = 0; i < parameter->parameters.size(); ++i) {
		func->args[i] = parameter->parameters[i]->classId;
	}
	auto lastClosureNode = context.currentClosureNode;
	auto lastClassId = lastClosureNode ? context.currentClosureCurrentClassId : nullptr;
	auto lastNullable = lastClosureNode ? context.currentClosureNullable : nullptr;
	auto lastStatic = lastClosureNode ? context.currentClosureIsStatic : nullptr;
	context.currentClosureNode = this;
	if (!classDeclaration->inputClassId.empty() && classDeclaration->inputClassId[0] &&
	    classDeclaration->inputClassId[0]->classId) {
		func->returnId = *classDeclaration->inputClassId[0]->classId;
	} else {
		inferReturn = true;
	}
	funcInfo->body.resolve(in_data);
	funcInfo->body.optimize(in_data);
	context.currentClosureCurrentClassId = lastClassId;
	context.currentClosureNullable = lastNullable;
	context.currentClosureIsStatic = lastStatic;
	context.currentClosureNode = lastClosureNode;
	context.mustReturnValueNode = lastMustReturnValueNode;
	if (!classDeclaration->inputClassId.empty() && classDeclaration->inputClassId[0] &&
	    classDeclaration->inputClassId[0]->classId) {
		func->returnId = *classDeclaration->inputClassId[0]->classId;
	} else if (!funcInfo->body.nodes.empty()) {
		auto *lastNode = static_cast<HasClassIdNode *>(funcInfo->body.nodes.back());
		if (lastNode && lastNode->classId != DefaultClass::voidClassId) {
			func->returnId = lastNode->classId;
			if (classDeclaration->inputClassId.empty()) {
				classDeclaration->inputClassId.push_back(nullptr);
			}
			if (classDeclaration->inputClassId[0] == nullptr) {
				if (lastNode->classDeclaration) {
					classDeclaration->inputClassId[0] = lastNode->classDeclaration;
				} else {
					auto retDecl = context.classDeclarationAllocator.push();
					retDecl->classId = lastNode->classId;
					retDecl->nullable = lastNode->isNullable();
					retDecl->baseClassLexerStringId =
					    context.createLexerStringIfNotExists(
					        compile.classes[lastNode->classId]->getName(compile));
					classDeclaration->inputClassId[0] = retDecl;
				}
			}
		}
	}
	if (classDeclaration->inputClassId.empty()) {
		classDeclaration->inputClassId.push_back(nullptr);
	}
	if (classDeclaration->inputClassId[0] == nullptr) {
		auto retDecl = context.classDeclarationAllocator.push();
		retDecl->classId = DefaultClass::voidClassId;
		retDecl->nullable = false;
		retDecl->baseClassLexerStringId = lexerIdVoid;
		classDeclaration->inputClassId[0] = retDecl;
	}
	if (func->returnId != DefaultClass::voidClassId) {
	}
	// std::cerr<<funcId<<"\n";
	// std::cerr << classDeclaration->getName(in_data) << "\n";
	return this;
}

void CreateClosureNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	if (!funcId) {
		if (!context.suppressErrorOutput) {
			std::cerr << "Not found " << this << "\n";
		}
		return;
	}
	auto func = compile.functions[*funcId];
	func->argSize = parameter->parameters.size();
	auto funcInfo = context.functionInfo[*funcId];
	for (auto obj : objects) {
		switch (obj->kind) {
			case NodeType::VAR: {
				auto vn = static_cast<VarNode *>(obj);
				vn->isStore = false;
				vn->isCaptureRawBox = true;
				break;
			}
			case NodeType::GET_PROP: {
				static_cast<GetPropNode *>(obj)->isStore = false;
				break;
			}
			default:
				break;
		}
		obj->putBytecodes(in_data, bytecodes);
	}
	bytecodes.push_back(Opcode::CREATE_FUNCTION_OBJECT);
	put_opcode_u32(bytecodes, *funcId);
	put_opcode_u32(bytecodes, objects.size());
	uint32_t delta = objects.size();
	// std::cerr << "COUNT: " << func->argSize << " " << delta << "\n";
	maxDeclaration += delta;
	declarationCount += delta;
	func->maxDeclaration = maxDeclaration;
	for (auto declaration : newDeclaration) {
		// std::cerr << declaration->getName(compile) << " " << declaration->id
		// << "\n";
		declaration->id += delta;
	}
	std::vector<std::pair<DeclarationOffset, bool>> savedSlots;
	savedSlots.reserve(funcInfo->parameter->parameters.size());
	delete[] func->args;
	func->args = funcInfo->parameter->parameters.empty() ? nullptr : new ClassId[funcInfo->parameter->parameters.size()];
	func->argSize = funcInfo->parameter->parameters.size();
	for (int i = 0; i < funcInfo->parameter->parameters.size(); ++i) {
		auto declaration = funcInfo->parameter->parameters[i];
		savedSlots.emplace_back(declaration->id, declaration->isGlobal);
		// Captures are parameters inside the closure, even if the original
		// binding lives in the file-level frame.
		if (declaration->isLoopBinding) declaration->isGlobal = false;
		declaration->id = i;
		func->args[i] = declaration->classId;
	}
	auto lastMustReturnValueNode = context.mustReturnValueNode;
	context.mustReturnValueNode = this;
	auto lastCurrentBytecodePos = context.currentBytecodePos;
	auto lastCurrentAllOpcodeLine = context.currentAllOpcodeLine;
	context.currentBytecodePos = 0;
	context.currentOpcodeIndex = 0;
	context.currentAllOpcodeLine = &currentOpcodeLine;
	context.currentFunctionId = func->id;
	funcInfo->body.putBytecodes(in_data, currentBytecodes);
	context.currentBytecodePos = lastCurrentBytecodePos;
	context.mustReturnValueNode = lastMustReturnValueNode;
	context.currentAllOpcodeLine = lastCurrentAllOpcodeLine;
	for (int i = 0; i < funcInfo->parameter->parameters.size(); ++i) {
		auto declaration = funcInfo->parameter->parameters[i];
		declaration->id = savedSlots[i].first;
		declaration->isGlobal = savedSlots[i].second;
	}
	// A declaration that has no generic type is shared by every instance
	for (auto declaration : newDeclaration) {
		declaration->id -= delta;
	}
}

void CreateClosureNode::rewrite(in_func, uint8_t *bytecodes) {
	auto funcInfo = context.functionInfo[*funcId];
	for (auto obj : objects) {
		obj->rewrite(in_data, bytecodes);
	}
	funcInfo->body.rewrite(in_data, currentBytecodes.data());
}

void CreateClosureNode::inferFrom(in_func, ClassDeclaration *from) {
	if (!from) {
		return;
	}
	if (!from->classId || *from->classId != DefaultClass::functionClassId) {
		throwError("Cannot cast Function to '" + from->getName(in_data) +
		           "'", "Closures can only be assigned or cast to Function or compatible signature types.", "",
		    DiagnosticDetails::typeMismatch(from->getName(in_data),
		                                    "Function"));
	}
	if (canImplicitIt && parameter->parameters.size() == objects.size() &&
	    classDeclaration->inputClassId.size() == 1 && from->inputClassId.size() == 2) {
		for (auto decl : newDeclaration) {
			decl->id += 1;
		}
		LexerStringId itNameId = context.createLexerStringIfNotExists("it");
		const auto &itName = context.lexerString[itNameId];
		auto itDeclaration = context.makeDeclarationNode(
		    in_data, line, itNameId, itName, from->inputClassId[1], true,
		    false, !from->inputClassId[1] || from->inputClassId[1]->nullable, false, false);
		itDeclaration->id = 0;
		parameter->parameters.push_back(itDeclaration);
		classDeclaration->inputClassId.push_back(from->inputClassId[1]);
		auto &scope = scopes.back();
		scope[itNameId] = itDeclaration;
		declarationCount++;
		maxDeclaration++;
		parameterCountFirstTime++;
		canImplicitIt = false;
	}
	// if (canCast(classDeclaration))
	if (classDeclaration->inputClassId.size() != from->inputClassId.size()) {
		throwError("Closure expects " +
		           std::to_string(classDeclaration->inputClassId.size() - 1) +
		           " parameter(s) but " +
		           std::to_string(from->inputClassId.size() - 1) +
		           " were given", "Ensure the closure parameter count matches the target function signature.");
	}
	for (int i = 0; i < classDeclaration->inputClassId.size(); ++i) {
		auto fromClass = classDeclaration->inputClassId[i];
		auto toClass = from->inputClassId[i];
		if (toClass && !toClass->classId) {
			toClass->template load<true>(in_data);
		}
		if (fromClass && !fromClass->classId) {
			fromClass->template load<true>(in_data);
		}
		if (fromClass && toClass) {
			if (fromClass->classId && toClass->classId && *fromClass->classId == *toClass->classId) {
				if (i > 0 && fromClass->isGenericDeclaration && !toClass->isGenericDeclaration) {
					auto currentParameter =
					    parameter->parameters[parameter->parameters.size() + i -
					                          classDeclaration->inputClassId.size()];
					classDeclaration->inputClassId[i] = toClass;
					if (currentParameter) {
						currentParameter->classDeclaration = toClass;
					}
				}
				continue;
			}
			if (!fromClass->isSame(toClass)) {
				if (i == 0) {
					if (canCast(in_data, fromClass, toClass)) {
						classDeclaration->inputClassId[0] = toClass;
						continue;
					}
					throwError("Cannot cast '" + fromClass->getName(in_data) +
					           "' to '" + toClass->getName(in_data) +
					           "'", "The closure return type must be assignable or castable to the expected return type.", "",
					    DiagnosticDetails::typeMismatch(toClass->getName(in_data),
					                                    fromClass->getName(in_data)));
				}
				auto currentParameter =
				    parameter
				        ->parameters[parameter->parameters.size() + i -
 				                     classDeclaration->inputClassId.size()];
				throwError(std::string("Parameter '") + std::string(currentParameter->name) +
				           "' expected type '" + toClass->getName(in_data) +
				           "' but '" + fromClass->getName(in_data) +
				           "' found", "Align the parameter type in the closure with the expected parameter type of the target signature.", "",
				    DiagnosticDetails::typeMismatch(toClass->getName(in_data),
				                                    fromClass->getName(in_data)));
			}
			continue;
		}
		if (i == 0) {
			classDeclaration->inputClassId[0] = toClass;
			continue;
		}
		auto currentParameter =
		    parameter->parameters[parameter->parameters.size() + i -
		                          classDeclaration->inputClassId.size()];
		classDeclaration->inputClassId[i] = toClass;
		if (currentParameter) {
			currentParameter->classDeclaration = toClass;
			if (toClass && toClass->classId.has_value()) {
				currentParameter->classId = *toClass->classId;
			}
			if (toClass) {
				currentParameter->nullable = toClass->nullable;
			}
		}
	}
	mustInfer = false;
}

ExprNode *CreateClosureNode::copy(in_func) {
	std::vector<HasClassIdNode *> newObjects;
	newObjects.reserve(objects.size());
	for (auto object : objects) {
		newObjects.push_back(
		    static_cast<HasClassIdNode *>(object->copy(in_data)));
	}
	auto newParam = parameter->copy(in_data);
	// The copied body reads its declarations through reflectDeclarationMap, the
	// parameters (captured variables included) and the locals of the closure
	// must be those same declarations
	auto &reflectMap =
	    context.getCurrentFunctionInfo(in_data)->reflectDeclarationMap;
	auto reflect = [&](DeclarationNode *declaration,
	                   DeclarationNode *copied) -> DeclarationNode * {
		auto it = reflectMap.find(declaration);
		if (it != reflectMap.end() && it->second) {
			return it->second;
		}
		if (!copied || copied == declaration) {
			copied = static_cast<DeclarationNode *>(declaration->copy(in_data));
		}
		reflectMap[declaration] = copied;
		return copied;
	};
	for (size_t i = 0; i < parameter->parameters.size(); ++i) {
		newParam->parameters[i] =
		    reflect(parameter->parameters[i], newParam->parameters[i]);
	}
	auto *newNode =
	    context.createClosurePool.push(line, newParam);
	newNode->copySpanFrom(this);
	if (!classDeclaration->classId) {
		classDeclaration->template load<true>(in_data);
		if (!classDeclaration->classId) {
			throwError("Bug: Unresolved class " +
			           classDeclaration->getName(in_data) +
			           "", "Internal compiler error - class declaration was not resolved before node duplication.");
		}
	}
	newNode->objects = std::move(newObjects);
	newNode->classDeclaration = classDeclaration->copy(in_data);
	if (newParam->parameters.size() + 1 >= newNode->classDeclaration->inputClassId.size()) {
		size_t offset = newParam->parameters.size() + 1 - newNode->classDeclaration->inputClassId.size();
		for (size_t i = 1; i < newNode->classDeclaration->inputClassId.size(); ++i) {
			size_t p = offset + i - 1;
			if (p < newParam->parameters.size()) {
				newNode->classDeclaration->inputClassId[i] =
				    newParam->parameters[p]->classDeclaration;
			}
		}
	}
	newNode->scopes = scopes;
	if (!newNode->scopes.scopes.empty()) {
		for (auto *param : newParam->parameters) {
			newNode->scopes.back()[param->baseName] = param;
		}
	}
	newNode->declarationCount = declarationCount;
	newNode->maxDeclaration = maxDeclaration;
	newNode->newDeclaration.reserve(newDeclaration.size());
	for (auto *declaration : newDeclaration) {
		newNode->newDeclaration.push_back(reflect(declaration, nullptr));
	}
	newNode->parameterCountFirstTime = parameterCountFirstTime;
	newNode->canImplicitIt = canImplicitIt;
	if (declarationThis) {
		newNode->declarationThis =
		    static_cast<DeclarationNode *>(declarationThis->copy(in_data));
	}
	newNode->body.nodes.reserve(body.nodes.size());
	for (auto node : body.nodes) {
		newNode->body.nodes.push_back(
		    static_cast<HasClassIdNode *>(node->copy(in_data)));
	}
	context.allClosureNode.push_back(newNode);
	return newNode;
}

// Kieu con chua tham so generic chua gan (T cua ham chua suy duoc) thi chua the dung lam kieu cho 'it'
static bool containsUnboundGeneric(ClassDeclaration *decl) {
	if (!decl) return false;
	if (decl->isGenericDeclaration) return true;
	for (auto *sub : decl->inputClassId) {
		if (containsUnboundGeneric(sub)) return true;
	}
	return false;
}

bool CreateClosureNode::tryInferReturnType(in_func, ClassDeclaration *expectedFuncType) {
	if (!classDeclaration || classDeclaration->inputClassId.empty()) return false;
	if (classDeclaration->inputClassId[0] && classDeclaration->inputClassId[0]->classId.has_value() &&
	    *classDeclaration->inputClassId[0]->classId != DefaultClass::nullClassId) {
		return true;
	}
	if (canImplicitIt && parameter->parameters.size() == objects.size() &&
	    classDeclaration->inputClassId.size() == 1 && expectedFuncType && expectedFuncType->inputClassId.size() == 2 &&
	    !containsUnboundGeneric(expectedFuncType->inputClassId[1])) {
		for (auto decl : newDeclaration) {
			decl->id += 1;
		}
		LexerStringId itNameId = context.createLexerStringIfNotExists("it");
		const auto &itName = context.lexerString[itNameId];
		auto *paramType = expectedFuncType->inputClassId[1];
		if (paramType && !paramType->classId.has_value()) {
			paramType->template load<false>(in_data);
			if (!paramType->classId.has_value()) {
				paramType->template load<true>(in_data);
			}
		}
		auto itDeclaration = context.makeDeclarationNode(
		    in_data, line, itNameId, itName, paramType, true,
		    false, false, false, false);
		itDeclaration->id = 0;
		if (paramType && paramType->classId.has_value()) {
			itDeclaration->classId = *paramType->classId;
			itDeclaration->nullable = paramType->nullable;
		}
		parameter->parameters.push_back(itDeclaration);
		classDeclaration->inputClassId.push_back(paramType);
		auto &scope = scopes.back();
		scope[itNameId] = itDeclaration;
		declarationCount++;
		maxDeclaration++;
		parameterCountFirstTime++;
		canImplicitIt = false;
	}
	if (expectedFuncType && expectedFuncType->inputClassId.size() == classDeclaration->inputClassId.size()) {
		if (parameter->parameters.size() + 1 >= classDeclaration->inputClassId.size()) {
			size_t offset = parameter->parameters.size() + 1 - classDeclaration->inputClassId.size();
			for (size_t i = 1; i < classDeclaration->inputClassId.size(); ++i) {
				size_t paramIndex = offset + i - 1;
				if (paramIndex >= parameter->parameters.size()) break;
				auto *param = parameter->parameters[paramIndex];
				if (!param) continue;
				if (!param->classDeclaration || !param->classDeclaration->classId.has_value()) {
					auto *expectedParamType = expectedFuncType->inputClassId[i];
					if (expectedParamType) {
						if (!expectedParamType->classId.has_value()) {
							expectedParamType->template load<false>(in_data);
							if (!expectedParamType->classId.has_value()) {
								expectedParamType->template load<true>(in_data);
							}
						}
						if (expectedParamType->classId.has_value()) {
							param->classDeclaration = expectedParamType;
							param->classId = *expectedParamType->classId;
							param->nullable = expectedParamType->nullable;
							classDeclaration->inputClassId[i] = expectedParamType;
						}
					}
				}
			}
		}
	}
	for (size_t p = 0; p < parameter->parameters.size(); ++p) {
		auto *param = parameter->parameters[p];
		if (!param) return false;
		if (!param->classDeclaration) {
			if (param->classId != DefaultClass::nullClassId) {
				param->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, param->classId, param->line, param->nullable);
			} else {
				return false;
			}
		}
		if (!param->classDeclaration->classId.has_value()) {
			param->classDeclaration->template load<false>(in_data);
			if (!param->classDeclaration->classId.has_value()) {
				param->classDeclaration->template load<true>(in_data);
			}
			if (!param->classDeclaration->classId.has_value()) return false;
		}
		param->classId = *param->classDeclaration->classId;
	}
	mustInfer = false;
	this->optimize(in_data);
	return classDeclaration->inputClassId[0] && classDeclaration->inputClassId[0]->classId.has_value() &&
	       *classDeclaration->inputClassId[0]->classId != DefaultClass::nullClassId;
}

} // namespace Autolang

#endif
