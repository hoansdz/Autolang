#ifndef NODE_OPTIMIZE_CPP
#define NODE_OPTIMIZE_CPP

#include "frontend/parser/node/NodeOptimize.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/GenericData.hpp"
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/NameSuggestions.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/CreateNode.hpp"

namespace Autolang {

// Names visible where an unresolved name was written
static NameSuggestions suggestVisibleNames(in_func, const UnknowNode &node) {
	NameSuggestions suggestions{std::string(context.lexerString[node.nameId])};
	auto addScopes = [&](const Scopes &scopes, bool isMain) {
		for (const auto &scope : scopes.scopes) {
			for (const auto &pair : scope) {
				// Top-level variables cannot be used before their declaration
				if (!pair.second || (isMain && node.contextCallFuncId == context.mainFunctionId &&
				                     pair.second->tokenIndex > node.tokenIndex)) {
					continue;
				}
				suggestions.add(context.lexerString[pair.first]);
			}
		}
	};
	if (!node.forceGlobal) {
		for (auto *closure : context.closureScopes) {
			addScopes(closure->scopes, false);
		}
		auto funcInfo = context.functionInfo[node.contextCallFuncId];
		if (funcInfo && node.contextCallFuncId != context.mainFunctionId) {
			addScopes(funcInfo->scopes, false);
		}
		if (node.contextCallClassId) {
			if (auto classInfo = context.classInfo[*node.contextCallClassId]) {
				for (auto *decl : classInfo->member) {
					if (decl && !node.justFindStaticMember) suggestions.add(decl->name);
				}
				for (const auto &pair : classInfo->staticMember) {
					if (pair.second) suggestions.add(pair.second->name);
				}
			}
		}
		for (const auto &pair : context.defaultClassMap) {
			suggestions.add(context.lexerString[pair.first]);
		}
	}
	addScopes(context.getMainFunctionInfo(in_data)->scopes, true);
	for (const auto &pair : context.globalFunction) {
		suggestions.add(context.lexerString[pair.first], true);
	}
	for (const auto &pair : context.constValue) {
		suggestions.add(context.lexerString[pair.first]);
	}
	return suggestions;
}

ExprNode *UnknowNode::resolve(in_func) {
	if (forceGlobal) {
		{
			auto globalNode = context.getMainFunctionInfo(in_data)->findDeclaration(
			    in_data, line, nameId);
			if (globalNode) {
				if (contextCallFuncId != context.mainFunctionId ||
				    !globalNode->declaration ||
				    globalNode->declaration->tokenIndex <= tokenIndex) {
					if (static_cast<AccessNode *>(globalNode)->nullable)
						static_cast<AccessNode *>(globalNode)->nullable = nullable;
					globalNode->copySpanFrom(this);
					ExprNode::deleteNode(this);
					return globalNode;
				}
			}
		}

		{
			std::vector<FunctionId> *funcs[1];
			auto it = context.globalFunction.find(nameId);
			if (it != context.globalFunction.end()) {
				funcs[0] = &it->second;
				auto res = context.functionAccessPool.push(line, nullptr, nameId, 1,
				                                           nullptr, funcs);
				res->copySpanFrom(this);
				return res;
			}
		}

		{
			auto it = context.constValue.find(nameId);
			if (it != context.constValue.end()) {
				auto res = context.constValuePool.push(line, it->second->obj, it->second->id);
				res->copySpanFrom(this);
				return res;
			}
		}

		throwError("Cannot find global variable or function '" +
		           std::string(context.lexerString[nameId]) +
		           "'", "Check symbol spelling or verify whether it is declared in global scope.", "",
		           suggestVisibleNames(in_data, *this).details());
	}

	{
		auto it = context.defaultClassMap.find(nameId);
		if (it != context.defaultClassMap.end()) {
			auto result = context.classAccessPool.push(
			    line, it->second, this->explicitNullable,
			    nameId == lexerIdUnit && !this->explicitNullable);
			result->copySpanFrom(this);
			return result;
		}
	}

	{
		auto it = context.typealiasMap.find(nameId);
		if (it != context.typealiasMap.end()) {
			TypealiasData *typealiasData = it->second;
			if (!typealiasData || !typealiasData->classDeclaration) {
				throwError(
				    "Cannot resolve typealias '" +
				        std::string(context.lexerString[nameId]) + "'",
				    "Ensure the typealias target is defined and valid.");
			}
			if (typealiasData->genericData != nullptr) {
				throwError(
				    "Typealias '" + std::string(context.lexerString[nameId]) +
				        "' expects " +
				        std::to_string(
				            typealiasData->genericData->genericDeclarations.size()) +
				        " type argument but 0 were given",
				    "Provide required generic type arguments '<...>' for the typealias.");
			}
			if (!typealiasData->classDeclaration->classId.has_value()) {
				if (typealiasData->state == TypealiasState::TAS_UNVISITED) {
					struct TypealiasVisitGuard {
						TypealiasData *data;
						bool committed = false;
						explicit TypealiasVisitGuard(TypealiasData *d) : data(d) {
							data->state = TypealiasState::TAS_VISITING;
						}
						~TypealiasVisitGuard() {
							data->state = committed ? TypealiasState::TAS_VISITED
							                        : TypealiasState::TAS_UNVISITED;
						}
					} visitGuard(typealiasData);
					typealiasData->classDeclaration->template load<true>(in_data);
					visitGuard.committed = true;
				}
			}
			if (!typealiasData->classDeclaration->classId.has_value() ||
			    *typealiasData->classDeclaration->classId >= compile.classes.size() ||
			    !compile.classes[*typealiasData->classDeclaration->classId]) {
				throwError(
				    "Cannot resolve typealias '" +
				        std::string(context.lexerString[nameId]) + "'",
				    "Ensure the target type of the typealias is defined and valid.");
			}
			auto result = context.classAccessPool.push(
			    line, *typealiasData->classDeclaration->classId, this->explicitNullable);
			result->copySpanFrom(this);
			return result;
		}
	}

	{
		auto it = context.classAliasMap.find(context.lexerString[nameId]);
		if (it != context.classAliasMap.end()) {
			auto result = context.classAccessPool.push(line, it->second, this->explicitNullable);
			result->copySpanFrom(this);
			return result;
		}
	}

	if (contextCallClassId) {
		auto *clazz = compile.classes[*contextCallClassId];
		auto *classInfo = context.classInfo[*contextCallClassId];

		{
			auto correctNode = classInfo->findDeclaration(in_data, line, nameId,
			                                              justFindStaticMember);
			if (correctNode) {
				// if (justFindStatic &&
				//     contextCallFuncId != context.mainFunctionId) {
				// 	if (correctNode->declaration->accessModifier ==)
				// }
				if (static_cast<AccessNode *>(correctNode)->nullable)
					static_cast<AccessNode *>(correctNode)->nullable = nullable;
				correctNode->copySpanFrom(this);
				ExprNode::deleteNode(this);
				return correctNode;
			}
		}

		{
			auto it = classInfo->constValue.find(nameId);
			if (it != classInfo->constValue.end()) {
				auto *srcConst = it->second;
				auto *res = context.constValuePool.push(line, srcConst->obj, srcConst->id);
				res->classId = srcConst->classId;
				res->copySpanFrom(this);
				return res;
			}
		}

		{
			uint32_t count = 0;
			std::vector<FunctionId> *funcs[2];

			HasClassIdNode *caller = nullptr;

			{
				auto it = classInfo->allFunction.find(nameId);
				if (it != classInfo->allFunction.end()) {
					funcs[count++] = &it->second;
					caller = context.varPool.push(
					    line, classInfo->declarationThis, false, false);
					caller->col = 0;
					caller->endCol = 0;
				}
			}

			{
				auto it = context.globalFunction.find(nameId);
				if (it != context.globalFunction.end()) {
					funcs[count++] = &it->second;
				}
			}

			if (count) {
				auto res = context.functionAccessPool.push(line, caller, nameId,
				                                           count, nullptr, funcs);
				res->copySpanFrom(this);
				return res;
			}
		}

		{
			auto globalNode = context.getMainFunctionInfo(in_data)->findDeclaration(
			    in_data, line, nameId);
			if (globalNode) {
				if (contextCallFuncId != context.mainFunctionId ||
				    !globalNode->declaration ||
				    globalNode->declaration->tokenIndex <= tokenIndex) {
					if (static_cast<AccessNode *>(globalNode)->nullable)
						static_cast<AccessNode *>(globalNode)->nullable = nullable;
					globalNode->copySpanFrom(this);
					ExprNode::deleteNode(this);
					return globalNode;
				}
			}
		}
	} else {
		{
			std::vector<FunctionId> *funcs[1];
			auto it = context.globalFunction.find(nameId);
			if (it != context.globalFunction.end()) {
				funcs[0] = &it->second;
				auto res = context.functionAccessPool.push(line, nullptr, nameId, 1,
				                                           nullptr, funcs);
				res->copySpanFrom(this);
				return res;
			}
		}

		{
			auto it = context.constValue.find(nameId);
			if (it != context.constValue.end()) {
				auto res = context.constValuePool.push(line, it->second->obj, it->second->id);
				res->copySpanFrom(this);
				return res;
			}
		}

		{
			auto globalNode = context.getMainFunctionInfo(in_data)->findDeclaration(
			    in_data, line, nameId);
			if (globalNode) {
				if (contextCallFuncId != context.mainFunctionId ||
				    !globalNode->declaration ||
				    globalNode->declaration->tokenIndex <= tokenIndex) {
					if (static_cast<AccessNode *>(globalNode)->nullable)
						static_cast<AccessNode *>(globalNode)->nullable = nullable;
					globalNode->copySpanFrom(this);
					ExprNode::deleteNode(this);
					return globalNode;
				}
			}
		}
	}
	{
		auto funcInfo = context.functionInfo[contextCallFuncId];
		if (funcInfo) {
			auto varNode = funcInfo->findDeclaration(in_data, line, nameId, justFindStaticMember);
			if (varNode) {
				if (contextCallFuncId == context.mainFunctionId &&
				    varNode->declaration &&
				    varNode->declaration->tokenIndex > tokenIndex) {
					// Forward reference in top-level main function is not allowed
				} else {
					if (static_cast<AccessNode *>(varNode)->nullable)
						static_cast<AccessNode *>(varNode)->nullable = nullable;
					varNode->copySpanFrom(this);
					ExprNode::deleteNode(this);
					return varNode;
				}
			}
		}
	}
	if (autoDeclare) {
		std::string_view name = context.lexerString[nameId];
		bool isGlobal = (contextCallFuncId == context.mainFunctionId && !context.currentClassId);
		auto func = isGlobal ? context.getMainFunction(in_data) : context.getCurrentFunction(in_data);
		auto funcInfo = isGlobal ? context.getMainFunctionInfo(in_data) : context.getCurrentFunctionInfo(in_data);
		if (func && funcInfo && funcInfo->declaration < func->maxDeclaration) {
			funcInfo->declaration = func->maxDeclaration;
		}
		auto declNode = context.makeDeclarationNode(
		    in_data, line, nameId, name, nullptr, /*isVal=*/false,
		    isGlobal, /*nullable=*/true, /*addToScope=*/true, /*loadId=*/true);
		declNode->copySpanFrom(this);
		declNode->tokenIndex = tokenIndex;
		declNode->mustInferenceNullable = true;
		auto varNode = context.varPool.push(line, declNode, true, true);
		varNode->isInitDeclaration = true;
		varNode->copySpanFrom(this);
		ExprNode::deleteNode(this);
		return varNode;
	}
	uint32_t errLine = (tokenIndex < context.tokens.size()) ? context.tokens[tokenIndex].line : line;
	uint32_t errCol = (tokenIndex < context.tokens.size()) ? context.tokens[tokenIndex].col : (col ? col : 1);
	uint32_t errEndLine = (tokenIndex < context.tokens.size()) ? context.tokens[tokenIndex].endLine : (endLine ? endLine : errLine);
	uint32_t errEndCol = (tokenIndex < context.tokens.size()) ? context.tokens[tokenIndex].endCol : (endCol ? endCol : errCol + 1);
	ParserContext::mode = mode;
	ParserError error(errLine, errCol, errEndLine, errEndCol,
	    "Cannot find variable or symbol '" + std::string(context.lexerString[nameId]) + "'",
	    "Check symbol spelling, ensure it is in scope or declared before usage.",
	    "UNRESOLVED_NAME");
	error.details = suggestVisibleNames(in_data, *this).details();
	throw error;
}

ExprNode *UnknowNode::copy(in_func) {

	{
		auto funcInfo = context.functionInfo[contextCallFuncId];
		auto genericDeclaration = funcInfo->findGenericDeclaration(nameId);
		if (genericDeclaration) {
			auto res = context.classAccessPool.push(line,
			                                        genericDeclaration->classId);
			res->copySpanFrom(this);
			return res;
		}
	}
	if (contextCallClassId) {
		switch (nameId) {
			case lexerId__CLASS__: {
				auto res = context.constValuePool.push(
				    line, context.getCurrentClass(in_data)->getName(compile));
				res->copySpanFrom(this);
				return res;
			}
		}
		auto classInfo = context.classInfo[*contextCallClassId];
		auto genericDeclaration = classInfo->findGenericDeclaration(nameId);
		if (genericDeclaration) {
			auto res = context.classAccessPool.push(line,
			                                        genericDeclaration->classId);
			res->copySpanFrom(this);
			return res;
		}
	}
	auto newNode = context.unknowNodePool.push(line, tokenIndex, context.currentClassId,
	                                           contextCallFuncId, nameId, nullable,
	                                           justFindStaticMember, forceGlobal);
	newNode->copySpanFrom(this);
	newNode->autoDeclare = autoDeclare;
	return newNode;
}

void UnknowNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	throwError("Cannot generate bytecode for unresolved 'UnknownNode'", "Ensure all symbols and variables are properly declared and resolved during static analysis before bytecode compilation.");
}

void ClassAccessNode::throwCannotUseAsValue(in_func) {
	std::string className = (classId < compile.classes.size() && compile.classes[classId])
	                            ? compile.classes[classId]->getName(compile)
	                            : "Unknown";
	throwError("Class '" + className + "' cannot be used as a value",
	           "Instantiate the class (e.g. '" + className + "(...)') or access a static member (e.g. '" + className + ".member').");
}

ExprNode *ClassAccessNode::optimize(in_func) {
	if (isUnit) {
		return this;
	}
	throwCannotUseAsValue(in_data);
}

bool WhileNode::isEndless() const {
	return !hasBreak && condition && condition->kind == NodeType::CONST_VAL &&
	       static_cast<ConstValueNode *>(condition)->obj == DefaultClass::trueObject;
}

ExprNode *WhileNode::resolve(in_func) {
	condition = static_cast<HasClassIdNode *>(condition->resolve(in_data));
	for (auto &cast : trueCasts) cast.apply();
	body.resolve(in_data);
	step.resolve(in_data);
	for (auto &cast : trueCasts) cast.restore();
	return this;
}

ExprNode *WhileNode::optimize(in_func) {
	condition = static_cast<HasClassIdNode *>(condition->optimize(in_data));
	switch (condition->classId) {
		case Autolang::DefaultClass::intClassId: {
			auto zeroNode =
			    context.constValuePool.push(condition->line, (int64_t)0);
			zeroNode->col = 0;
			zeroNode->endCol = 0;
			auto binaryNode = context.binaryNodePool.push(
			    condition->line, 0, context.currentClassId,
			    Lexer::TokenType::NOTEQ, condition, zeroNode);
			binaryNode->col = 0;
			binaryNode->endCol = 0;
			auto resolved = binaryNode->resolve(in_data);
			condition =
			    static_cast<HasClassIdNode *>(resolved->optimize(in_data));
			condition->col = 0;
			condition->endCol = 0;
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			auto zeroNode =
			    context.constValuePool.push(condition->line, (double)0.0);
			zeroNode->col = 0;
			zeroNode->endCol = 0;
			auto binaryNode = context.binaryNodePool.push(
			    condition->line, 0, context.currentClassId,
			    Lexer::TokenType::NOTEQ, condition, zeroNode);
			binaryNode->col = 0;
			binaryNode->endCol = 0;
			auto resolved = binaryNode->resolve(in_data);
			condition =
			    static_cast<HasClassIdNode *>(resolved->optimize(in_data));
			condition->col = 0;
			condition->endCol = 0;
			break;
		}
		default:
			break;
	}
	if (condition->classId != Autolang::DefaultClass::boolClassId)
		throwError("Cannot use expression of type '" +
		           condition->getClassName(in_data) +
		           "' as a condition, expected 'Bool'", "Ensure the loop condition evaluates to a 'Bool' value.", "",
		    DiagnosticDetails::typeMismatch("Bool",
		                                    condition->getClassName(in_data)));
	mergeSafeAccessCasts(in_data, condition, &trueCasts, nullptr);
	for (auto &cast : trueCasts) cast.apply();
	{
		// The last statement of a loop body is not the value of the closure or
		// branch around the loop
		ParserContext::SaveMustReturnValueNode mustReturnGuard(context);
		body.optimize(in_data);
		step.optimize(in_data);
	}
	for (auto &cast : trueCasts) cast.restore();
	return this;
}

ExprNode *WhileNode::copy(in_func) {
	auto newNode = context.whilePool.push(line);
	newNode->copySpanFrom(this);
	newNode->condition =
	    static_cast<HasClassIdNode *>(condition->copy(in_data));
	newNode->hasBreak = hasBreak;
	newNode->trueCasts = trueCasts;
	newNode->falseCasts = falseCasts;
	for (auto &cast : newNode->trueCasts) cast.reflect(in_data);
	for (auto &cast : newNode->falseCasts) cast.reflect(in_data);
	newNode->body.nodes.reserve(body.nodes.size());
	for (auto node : body.nodes) {
		newNode->body.nodes.push_back(node->copy(in_data));
	}
	for (auto node : step.nodes) {
		newNode->step.nodes.push_back(node->copy(in_data));
	}
	return newNode;
}

ExprNode *ReturnNode::resolve(in_func) {
	if (loaded) {
		return this;
	}
	if (value) {
		auto func = compile.functions[funcId];
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
		if (func->returnId == DefaultClass::voidClassId) {
			return this;
		}
		if (func->returnId == DefaultClass::nullClassId) {
			return this;
		}
		if (value->classId == func->returnId) {
			return this;
		}
		if (value->classId == DefaultClass::nullClassId) {
			return this;
		}
		// value = context.castPool.push(value, func->returnId);
		// auto castNode = context.castPool.push(value, func->returnId);
		// value = static_cast<HasClassIdNode *>(castNode->resolve(in_data));
	}
	return this;
}

ExprNode *ReturnNode::optimize(in_func) {
	if (loaded) {
		return this;
	}
	if (context.currentClosureNode && context.currentClosureNode->funcId) {
		funcId = *context.currentClosureNode->funcId;
		if (context.currentClosureNode->inferReturn) {
			if (value) {
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
			}
			context.currentClosureNode->inferredReturns.push_back(this);
			loaded = true;
			return this;
		}
	}
	auto func = compile.functions[funcId];
	auto funcInfo = context.functionInfo[funcId];
	if (funcInfo->returnClass && func->returnId == DefaultClass::nullClassId) {
		if (!funcInfo->returnClass->classId) {
			funcInfo->returnClass->template load<true>(in_data);
		}
		if (funcInfo->returnClass->classId) {
			func->returnId = *funcInfo->returnClass->classId;
		}
	}
	// std::cerr<<"Loading "<<func->getName(compile)<<"\n";
	if (value) {
		if (func->returnId == DefaultClass::voidClassId && throwErrIfVoid) {
			throwError("Cannot return a value from function returning Void", "Remove the return value or change the function return type from Void to match the returned expression.");
		}
		switch (value->kind) {
			case NodeType::CREATE_SET: {
				if (func->returnId == DefaultClass::nullClassId) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					func->returnId = value->classId;
					return this;
				}
				if (value->classDeclaration) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					break;
				}
				if (value->classId == DefaultClass::nullClassId) {
					if (compile.classes[func->returnId]->genericBaseClassId ==
					    DefaultClass::mapClassId) {
						value = context.createMapPool.push(
						    value->line, nullptr,
						    std::vector<std::pair<HasClassIdNode *,
						                          HasClassIdNode *>>{});
						value->classId = func->returnId;
					} else if (compile.classes[func->returnId]->genericBaseClassId ==
					           DefaultClass::setClassId) {
						value->classId = func->returnId;
					} else if (canImplicitConvert(in_data, func->returnId, value)) {
						auto converted = tryImplicitConversion(in_data, func->returnId, value, line);
						if (converted) {
							value = converted;
							return this;
						}
					}
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					break;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::CREATE_MAP:
			case NodeType::CREATE_ARRAY: {
				if (func->returnId == DefaultClass::nullClassId) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					func->returnId = value->classId;
					return this;
				}
				if (value->classDeclaration) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					break;
				}
				if (value->classId == DefaultClass::nullClassId) {
					ClassId expectedBase = (value->kind == NodeType::CREATE_ARRAY) ? DefaultClass::arrayClassId : DefaultClass::mapClassId;
					if (compile.classes[func->returnId]->genericBaseClassId == expectedBase) {
						value->classId = func->returnId;
					} else if (canImplicitConvert(in_data, func->returnId, value)) {
						auto converted = tryImplicitConversion(in_data, func->returnId, value, line);
						if (converted) {
							value = converted;
							return this;
						}
					}
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					break;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::FUNCTION_ACCESS: {
				if (func->returnId == DefaultClass::functionClassId && funcInfo->returnClass != nullptr) {
					value->classDeclaration = funcInfo->returnClass;
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					return this;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::CREATE_CLOSURE: {
				auto n = static_cast<CreateClosureNode *>(value);
				if (n->mustInfer &&
				    func->returnId == DefaultClass::functionClassId &&
				    funcInfo->returnClass != nullptr) {
					n->inferFrom(in_data, funcInfo->returnClass);
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					return this;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::IF: {
				auto n = static_cast<IfNode *>(value);
				if (func->returnId == DefaultClass::nullClassId) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					func->returnId = value->classId;
					if (n->nullable) {
						func->functionFlags |=
						    FunctionFlags::FUNC_RETURN_NULLABLE;
					}
					return this;
				}
				if (func->returnId != DefaultClass::anyClassId) {
					value->classId = func->returnId;
				}
				n->nullable =
				    func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE;

				if (func->returnId == DefaultClass::functionClassId) {
					n->classDeclaration = funcInfo->returnClass;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::WHEN: {
				auto n = static_cast<WhenNode *>(value);
				if (func->returnId == DefaultClass::nullClassId) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					func->returnId = value->classId;
					if (n->nullable) {
						func->functionFlags |=
						    FunctionFlags::FUNC_RETURN_NULLABLE;
					}
					return this;
				}
				if (func->returnId != DefaultClass::anyClassId) {
					value->classId = func->returnId;
				}
				n->nullable =
				    func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE;
				if (func->returnId == DefaultClass::functionClassId) {
					n->classDeclaration = funcInfo->returnClass;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::TRY_CATCH: {
				auto n = static_cast<TryCatchNode *>(value);
				if (func->returnId == DefaultClass::nullClassId) {
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					func->returnId = value->classId;
					if (n->nullable) {
						func->functionFlags |=
						    FunctionFlags::FUNC_RETURN_NULLABLE;
					}
					return this;
				}
				if (func->returnId != DefaultClass::anyClassId && func->returnId != DefaultClass::voidClassId) {
					value->classId = func->returnId;
				}
				n->nullable =
				    func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE;
				if (func->returnId == DefaultClass::functionClassId) {
					n->classDeclaration = funcInfo->returnClass;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			case NodeType::NULL_COALESCING: {
				if (value->classId == DefaultClass::nullClassId &&
				    func->returnId != DefaultClass::nullClassId &&
				    func->returnId != DefaultClass::anyClassId &&
				    func->returnId != DefaultClass::voidClassId) {
					value->classId = func->returnId;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
			// case NodeType::VAR:
			// case NodeType::GET_PROP: {
			// 	auto node = static_cast<AccessNode *>(value);
			// 	node->cloneable = true;
			// }
			default: {
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				break;
			}
		}
		// Marks auto
		switch (func->returnId) {
			case DefaultClass::anyClassId: {
				if (value->classId == DefaultClass::voidClassId &&
				    !value->isNeverReturns()) {
					throwError("Cannot cast Void to Any",
					           "Ensure returned expression type matches or can be cast to the declared function return type.", "",
					    DiagnosticDetails::typeMismatch("Any",
					                                    "Void"));
				}
				return this;
			}
			case DefaultClass::nullClassId: {
				// std::cerr << "Loaded " << func->getName(compile) << "\n";
				switch (value->classId) {
					case DefaultClass::nullClassId: {
						throwError("Cannot infer return type for function '" +
						           func->getName(compile) +
						           "' "
						           "because its body is a null literal.", "Explicitly specify the return type for function or return a concrete non-null expression.");
					}
					case DefaultClass::functionClassId: {
						funcInfo->returnClass = value->classDeclaration;
						break;
					}
				}
				func->returnId = value->classId;
				if (value->isNullable()) {
					func->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
				}
				break;
			}
		}
		if (value->classId == Autolang::DefaultClass::nullClassId) {
		}
		if (!(func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE)) {
			if (value->classId == Autolang::DefaultClass::nullClassId) {
				throwError("Cannot return null because function return type is non-nullable", "Mark the function return type as nullable (e.g. Type?) or return a valid non-null object.");
			}
			if (value->isNullable()) {
				throwError("Cannot return nullable variable because function return type is non-nullable", "Mark the function return type as nullable (e.g. Type?) or handle/unwrap the nullable value before returning.");
			}
		} else if (value->classId == Autolang::DefaultClass::nullClassId) {
			return this;
		}
		if (value->classId == func->returnId ||
		    compile.classes[value->classId]->inheritance.get(func->returnId)) {
			if (func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE)
				acceptNull(value);
			return this;
		}
		if (value->classId == DefaultClass::intClassId &&
		    func->returnId == DefaultClass::floatClassId) {
			auto castNode = context.castPool.push(value, func->returnId);
			value = static_cast<HasClassIdNode *>(castNode->resolve(in_data));
			if (value != castNode) {
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
			}
			return this;
		}
		if (funcInfo->inferenceNode != this &&
		    value->classId == DefaultClass::floatClassId &&
		    func->returnId == DefaultClass::intClassId) {
			auto castNode = context.castPool.push(value, func->returnId);
			value = static_cast<HasClassIdNode *>(castNode->resolve(in_data));
			if (value != castNode) {
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
			}
			return this;
		}
		auto converted = tryImplicitConversion(in_data, func->returnId, value, line);
		if (converted) {
			value = converted;
			return this;
		}
		throwError("Cannot cast " +
		           compile.classes[value->classId]->getName(compile) + " to " +
		           compile.classes[func->returnId]->getName(compile) +
		           "", "Ensure returned expression type matches or can be cast to the declared function return type.", "",
		    DiagnosticDetails::typeMismatch(compile.classes[func->returnId]->getName(compile),
		                                    compile.classes[value->classId]->getName(compile)));
	}
	if (func->returnId != Autolang::DefaultClass::voidClassId) {
		throwError("Function with non-Void return type must return a value", "Ensure all execution paths return a value matching the function return type, or change return type to Void.");
	}
	return this;
}

ExprNode *ReturnNode::copy(in_func) {
	auto newNode = context.returnPool.push(
	    line, context.currentFunctionId,
	    value ? static_cast<HasClassIdNode *>(value->copy(in_data)) : nullptr);
	newNode->copySpanFrom(this);
	return newNode;
}

} // namespace Autolang

#endif
