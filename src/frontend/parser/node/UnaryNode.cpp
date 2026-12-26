#ifndef UNARY_NODE_CPP
#define UNARY_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"
#include <memory>

namespace Autolang {

ExprNode *UnaryNode::resolve(in_func) {
	// if (value->kind == NodeType::UNARY)
	// {
	// 	auto node = static_cast<UnaryNode *>(value);
	// 	if (node->op != op) {
	// 		return nullptr;
	// 	}
	// 	value = node->value;
	// 	node->value = nullptr;
	// 	ExprNode::deleteNode(node);
	// }
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	switch (value->kind) {
		case NodeType::CONST_VAL: {
			auto value = static_cast<ConstValueNode *>(this->value);
			switch (op) {
				using namespace Autolang;
				case Lexer::TokenType::PLUS: {
					switch (value->classId) {
						case Autolang::DefaultClass::intClassId: {
							return this;
						}
						case Autolang::DefaultClass::floatClassId: {
							auto res = context.constValuePool.push(
							    value->line, static_cast<int64_t>(value->f));
							res->copySpanFrom(this);
							return res;
						}
						case Autolang::DefaultClass::boolClassId: {
							auto res = context.constValuePool.push(
							    value->line,
							    static_cast<int64_t>(value->obj->b));
							res->copySpanFrom(this);
							return res;
						}
						default:
							break;
					}
					break;
				}
				case Lexer::TokenType::MINUS: {
					switch (value->classId) {
						case Autolang::DefaultClass::intClassId: {
							auto res = context.constValuePool.push(value->line,
							                                       -value->i);
							res->copySpanFrom(this);
							return res;
						}
						case Autolang::DefaultClass::floatClassId: {
							auto res = context.constValuePool.push(value->line,
							                                       -value->f);
							res->copySpanFrom(this);
							return res;
						}
						case Autolang::DefaultClass::boolClassId: {
							auto res = context.constValuePool.push(
							    value->line,
							    -static_cast<int64_t>(value->obj->b));
							res->copySpanFrom(this);
							return res;
						}
						default:
							break;
					}
					break;
				}
				case Lexer::TokenType::NOT: {
					if (value->classId == Autolang::DefaultClass::boolClassId) {
						auto res = context.constValuePool.push(value->line,
						                                       !value->obj->b);
						res->copySpanFrom(this);
						return res;
					}
					// if (value->classId ==
					// Autolang::DefaultClass::nullClassId)
					// {
					// 	value->classId = Autolang::DefaultClass::boolClassId;
					// 	value->obj = ObjectManager::create(true);
					// 	value->id = context.getBoolConstValuePosition(true);
					// 	return value;
					// }
					break;
				}
				case Lexer::TokenType::PLUS_PLUS: {
					throwError(
					    "Cannot use pre-increment operator '++' for constant "
					    "type '" +
					    compile.classes[value->classId]->getName(compile) +
					    "'", "Pre-increment operator '++' can only be "
					    "applied to non-constant numeric types.");
				}
				case Lexer::TokenType::MINUS_MINUS: {
					throwError(
					    "Cannot use pre-decrement operator '--' for constant "
					    "type '" +
					    compile.classes[value->classId]->getName(compile) +
					    "'", "Pre-decrement operator '--' can only be "
					    "applied to non-constant numeric types.");
				}
				default:
					break;
			}
			throwError("Cannot find unary operator '" +
			           Lexer::Token(0, op).toString(context) + "' for type '" +
			           compile.classes[value->classId]->getName(compile) +
			           "'", "Unary operator '" +
			           Lexer::Token(0, op).toString(context) +
			           "' is only supported on compatible numeric or boolean "
			           "constant types.");
		}
		case NodeType::CAST: {
			switch (op) {
				using namespace Autolang;
				case Lexer::TokenType::PLUS: {
					switch (value->classId) {
						case Autolang::DefaultClass::intClassId:
						case Autolang::DefaultClass::floatClassId: {
							auto result = value;
							value = nullptr;
							ExprNode::deleteNode(this);
							return result;
						}
						case Autolang::DefaultClass::boolClassId: {
							value->classId = Autolang::DefaultClass::intClassId;
							auto result = value;
							value = nullptr;
							ExprNode::deleteNode(this);
							return result;
						}
						default:
							break;
					}
					break;
				}
				case Lexer::TokenType::MINUS: {
					switch (value->classId) {
						case Autolang::DefaultClass::intClassId:
						case Autolang::DefaultClass::floatClassId:
						case Autolang::DefaultClass::boolClassId: {
							return this;
						}
						default:
							break;
					}
					break;
				}
				case Lexer::TokenType::NOT: {
					if (value->classId == Autolang::DefaultClass::boolClassId) {
						return this;
					}
					break;
				}
				default:
					break;
			}
			throwError("Cannot find unary operator '" +
			           Lexer::Token(0, op).toString(context) +
			           "' for cast type '" +
			           compile.classes[value->classId]->getName(compile) +
			           "'", "Ensure the expression can be evaluated with "
			           "unary operator '" +
			           Lexer::Token(0, op).toString(context) + "'.");
		}
		default: {
			break;
		}
	}
	return this;
}

ExprNode *UnaryNode::optimize(in_func) {
	if (indexedLowering) {
		return this;
	}
	if ((op == Lexer::TokenType::PLUS_PLUS ||
	     op == Lexer::TokenType::MINUS_MINUS) &&
	    value->kind == NodeType::CALL &&
	    static_cast<CallNode *>(value)->nameId == lexerIdLRBRACKET &&
	    static_cast<CallNode *>(value)->caller != nullptr) {
		return optimizeIndexedIncDec(in_data);
	}
	switch (value->kind) {
		case NodeType::CONST_VAL: {
			static_cast<ConstValueNode *>(value)->isLoadPrimary =
			    op != Lexer::TokenType::PLUS;
			break;
		}
		case NodeType::CLASS_ACCESS: {
			throwError("Expected value expression for operator '" +
			           Lexer::Token(0, op).toString(context) +
			           "'", "A class reference cannot be used as an "
			           "operand. Provide an instance or value expression.");
		}
		case NodeType::VAR:
		case NodeType::GET_PROP: {
			static_cast<AccessNode *>(value)->cloneable = false;
			break;
		}
		default: {
			break;
		}
	}
	value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	if (value->isNullable()) {
		throwError("Operator '" + Lexer::Token(0, op).toString(context) +
		           "' cannot be applied to nullable operand of type '" +
		           compile.classes[value->classId]->getName(compile) +
		           "?'", "Unwrap the nullable value using '!' or perform a "
		           "null check before applying unary operator '" +
		           Lexer::Token(0, op).toString(context) + "'.");
	}
	switch (op) {
		case Lexer::TokenType::PLUS: {
			switch (value->classId) {
				case DefaultClass::intClassId:
				case DefaultClass::boolClassId: {
					classId = DefaultClass::intClassId;
					return this;
				}
				case DefaultClass::floatClassId: {
					classId = DefaultClass::floatClassId;
					return this;
				}
				default: {
					auto callerClassInfo = context.classInfo[value->classId];
					if (callerClassInfo &&
					    callerClassInfo->allFunction.find(lexerIdunaryPlus) !=
					        callerClassInfo->allFunction.end()) {
						auto *callNode = context.callNodePool.push(
						    line, 0, value->classId, value, lexerIdunaryPlus,
						    std::vector<HasClassIdNode *>{}, false,
						    value->isNullable(), false);
						callNode->copySpanFrom(this);
						value = nullptr;
						callNode->resolve(in_data);
						auto res = callNode->optimize(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					throwError(
					    "Cannot convert type '" +
					    compile.classes[value->classId]->getName(compile) +
					    "' to numeric type", "Unary '+' operator requires "
					    "operand of type Int, Float, or Bool, or an 'operator fun unaryPlus()' method.");
				}
			}
		}
		case Lexer::TokenType::MINUS: {
			switch (value->classId) {
				case DefaultClass::intClassId:
				case DefaultClass::boolClassId: {
					classId = DefaultClass::intClassId;
					return this;
				}
				case DefaultClass::floatClassId: {
					classId = DefaultClass::floatClassId;
					return this;
				}
				default: {
					auto callerClassInfo = context.classInfo[value->classId];
					if (callerClassInfo &&
					    callerClassInfo->allFunction.find(lexerIdunaryMinus) !=
					        callerClassInfo->allFunction.end()) {
						auto *callNode = context.callNodePool.push(
						    line, 0, value->classId, value, lexerIdunaryMinus,
						    std::vector<HasClassIdNode *>{}, false,
						    value->isNullable(), false);
						callNode->copySpanFrom(this);
						value = nullptr;
						callNode->resolve(in_data);
						auto res = callNode->optimize(in_data);
						if (res) res->copySpanFrom(this);
						return res;
					}
					throwError(
					    "Cannot convert type '" +
					    compile.classes[value->classId]->getName(compile) +
					    "' to numeric type", "Unary '-' operator requires "
					    "operand of type Int, Float, or Bool, or an 'operator fun unaryMinus()' method.");
				}
			}
		}
		case Lexer::TokenType::NOT: {
			if (value->classId == DefaultClass::boolClassId) {
				classId = DefaultClass::boolClassId;
				return this;
			}
			auto callerClassInfo = context.classInfo[value->classId];
			if (callerClassInfo &&
			    callerClassInfo->allFunction.find(lexerIdnot) !=
			        callerClassInfo->allFunction.end()) {
				auto *callNode = context.callNodePool.push(
				    line, 0, value->classId, value, lexerIdnot,
				    std::vector<HasClassIdNode *>{}, false,
				    value->isNullable(), false);
				callNode->copySpanFrom(this);
				value = nullptr;
				callNode->resolve(in_data);
				auto res = callNode->optimize(in_data);
				if (res) res->copySpanFrom(this);
				return res;
			}
			throwError("Cannot convert type '" +
			           compile.classes[value->classId]->getName(compile) +
			           "' to Bool", "Logical NOT '!' operator requires a "
			           "Bool operand, or an 'operator fun not()' method.");
		}
		case Lexer::TokenType::PLUS_PLUS: {
			switch (value->classId) {
				case DefaultClass::charClassId: {
					classId = DefaultClass::charClassId;
					return this;
				}
				case DefaultClass::intClassId: {
					classId = DefaultClass::intClassId;
					return this;
				}
				case DefaultClass::floatClassId: {
					classId = DefaultClass::floatClassId;
					return this;
				}
				default:
					throwError("Operator '++' cannot be applied to type '" +
					           value->getClassName(in_data) +
					           "'", "Pre-increment operator '++' is only "
					           "supported for Int, Float, and Bool types.");
			}
		}
		case Lexer::TokenType::MINUS_MINUS: {
			switch (value->classId) {
				case DefaultClass::charClassId: {
					classId = DefaultClass::charClassId;
					return this;
				}
				case DefaultClass::intClassId: {
					classId = DefaultClass::intClassId;
					return this;
				}
				case DefaultClass::floatClassId: {
					classId = DefaultClass::floatClassId;
					return this;
				}
				default:
					throwError("Operator '--' cannot be applied to type '" +
					           value->getClassName(in_data) +
					           "'", "Pre-decrement operator '--' is only "
					           "supported for Int, Float, and Bool types.");
			}
		}
		default: {
			classId = value->classId;
			return this;
		}
	}
	return this;
}

ExprNode *UnaryNode::copy(in_func) {
	auto newNode = context.unaryNodePool.push(
	    line, op, static_cast<HasClassIdNode *>(value->copy(in_data)), isLeft);
	newNode->copySpanFrom(this);
	return newNode;
}

template <Opcode normal, Opcode local, Opcode global, Opcode local_member,
          Opcode global_member>
void UnaryNode::putOptimizedBytecodes(in_func,
                                      std::vector<uint8_t> &bytecodes) {
	switch (cannotReadInPlace(value) ? NodeType::UNKNOW : value->kind) {
		case NodeType::VAR: {
			auto node = static_cast<VarNode *>(value);
			if (node->declaration->isCapturedByClosure && !node->declaration->isGlobal) {
				value->putBytecodes(in_data, bytecodes);
				bytecodes.emplace_back(normal);
				return;
			}
			if (node->declaration->isGlobal) {
				bytecodes.emplace_back(global);
				put_opcode_u32(bytecodes, node->declaration->id);
			} else {
				bytecodes.emplace_back(local);
				put_opcode_u32(bytecodes, node->declaration->id);
			}
			return;
		}
		case NodeType::GET_PROP: {
			auto node = static_cast<GetPropNode *>(value);
			if (node->declaration->isGlobal) {
				bytecodes.emplace_back(global);
				put_opcode_u32(bytecodes, node->declaration->id);
			} else {
				if (node->caller->kind != NodeType::VAR) {
					value->putBytecodes(in_data, bytecodes);
					bytecodes.emplace_back(normal);
					return;
				}
				auto caller = static_cast<VarNode *>(node->caller);
				if (caller->declaration->isGlobal) {
					bytecodes.emplace_back(global_member);
					put_opcode_u32(bytecodes, caller->declaration->id);
					put_opcode_u32(bytecodes, node->declaration->id);
				} else {
					bytecodes.emplace_back(local_member);
					put_opcode_u32(bytecodes, caller->declaration->id);
					put_opcode_u32(bytecodes, node->declaration->id);
				}
			}
			return;
		}
		default: {
			value->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(normal);
			return;
		}
	}
}

ExprNode *UnaryNode::optimizeIndexedIncDec(in_func) {
	auto *indexCall = static_cast<CallNode *>(value);

	auto isSimple = [](HasClassIdNode *node) -> bool {
		if (!node)
			return false;
		switch (node->kind) {
			case NodeType::VAR:
			case NodeType::CONST_VAL:
				return true;
			default:
				return false;
		}
	};

	auto cloneSimple = [&](HasClassIdNode *node) -> HasClassIdNode * {
		switch (node->kind) {
			case NodeType::VAR: {
				auto *varNode = static_cast<VarNode *>(node);
				auto *newNode = context.varPool.push(
				    varNode->line, varNode->declaration, false, varNode->nullable);
				newNode->copySpanFrom(varNode);
				newNode->classId = varNode->classId;
				newNode->cloneable = varNode->cloneable;
				newNode->isForceNonNull = varNode->isForceNonNull;
				return newNode;
			}
			default:
				return static_cast<HasClassIdNode *>(node->copy(in_data));
		}
	};

	auto makeTempDecl = [&](const char *prefix) -> DeclarationNode * {
		bool isGlobal = !context.currentClosureNode &&
		                context.currentFunctionId == context.mainFunctionId &&
		                !context.currentClassId;
		std::string tempName = std::string(prefix) + std::to_string(++context.tempVariableCount);
		auto *decl = context.makeDeclarationNode(
		    in_data, line, context.createLexerStringIfNotExists(tempName),
		    tempName, nullptr, false, isGlobal, false, false, false);
		decl->mustInferenceNullable = true;
		if (context.currentClosureNode) {
			decl->id = context.currentClosureNode->maxDeclaration++;
			if (decl->id >= context.currentClosureNode->declarationCount) {
				context.currentClosureNode->declarationCount = decl->id + 1;
			}
			decl->isGlobal = false;
		} else {
			Function *targetFunc = nullptr;
			FunctionInfo *targetFuncInfo = nullptr;
			if (isGlobal) {
				targetFunc = context.getMainFunction(in_data);
				targetFuncInfo = context.getMainFunctionInfo(in_data);
			} else if (context.currentFunctionId == context.mainFunctionId &&
			           context.currentClassId) {
				auto *ci = context.classInfo[*context.currentClassId];
				if (ci && ci->primaryConstructor) {
					targetFunc = compile.functions[ci->primaryConstructor->funcId];
					targetFuncInfo = context.functionInfo[ci->primaryConstructor->funcId];
				} else {
					targetFunc = context.getCurrentFunction(in_data);
					targetFuncInfo = context.getCurrentFunctionInfo(in_data);
				}
			} else {
				targetFunc = context.getCurrentFunction(in_data);
				targetFuncInfo = context.getCurrentFunctionInfo(in_data);
			}
			decl->id = targetFunc->maxDeclaration++;
			if (targetFuncInfo &&
			    targetFunc->maxDeclaration > targetFuncInfo->declaration) {
				targetFuncInfo->declaration = targetFunc->maxDeclaration;
			}
			decl->isGlobal = isGlobal;
		}
		return decl;
	};

	auto lowering = std::make_unique<IndexedIncDecLowering>();

	bool isCallerSimple =
	    (indexCall->caller != nullptr && indexCall->caller->kind == NodeType::VAR);
	bool areArgsSimple = true;
	for (auto *arg : indexCall->arguments) {
		if (!isSimple(arg)) {
			areArgsSimple = false;
			break;
		}
	}

	HasClassIdNode *getCaller = nullptr;
	HasClassIdNode *setCaller = nullptr;
	std::vector<HasClassIdNode *> getArgs;
	std::vector<HasClassIdNode *> setArgs;
	getArgs.reserve(indexCall->arguments.size());
	setArgs.reserve(indexCall->arguments.size() + 1);

	if (isCallerSimple && areArgsSimple) {
		getCaller = cloneSimple(indexCall->caller);
		setCaller = cloneSimple(indexCall->caller);
		for (auto *arg : indexCall->arguments) {
			getArgs.push_back(cloneSimple(arg));
			setArgs.push_back(cloneSimple(arg));
		}
	} else {
		auto *targetDecl = makeTempDecl(".incdec_target_");
		auto *targetAssignVar = context.varPool.push(line, targetDecl, true, false);
		auto *targetSet = context.setValuePool.push(
		    line, targetAssignVar, indexCall->caller, false, Lexer::TokenType::EQUAL);
		targetSet->copySpanFrom(indexCall->caller);
		lowering->setupStatements.push_back(targetSet->optimize(in_data));
		getCaller = context.varPool.push(line, targetDecl, false, false);
		setCaller = context.varPool.push(line, targetDecl, false, false);

		for (auto *arg : indexCall->arguments) {
			if (arg->kind == NodeType::CONST_VAL) {
				getArgs.push_back(static_cast<HasClassIdNode *>(arg->copy(in_data)));
				setArgs.push_back(static_cast<HasClassIdNode *>(arg->copy(in_data)));
			} else {
				auto *argDecl = makeTempDecl(".incdec_idx_");
				auto *argAssignVar = context.varPool.push(line, argDecl, true, false);
				auto *argSet = context.setValuePool.push(
				    line, argAssignVar, arg, false, Lexer::TokenType::EQUAL);
				argSet->copySpanFrom(arg);
				lowering->setupStatements.push_back(argSet->optimize(in_data));
				getArgs.push_back(context.varPool.push(line, argDecl, false, false));
				setArgs.push_back(context.varPool.push(line, argDecl, false, false));
			}
		}
	}

	auto *getCall = context.callNodePool.push(
	    indexCall->line, indexCall->tokenIndex, indexCall->contextCallClassId,
	    getCaller, lexerIdLRBRACKET, std::move(getArgs),
	    indexCall->justFindStatic, indexCall->nullable, indexCall->accessNullable);
	getCall->isForceNonNull = indexCall->isForceNonNull;
	getCall->copySpanFrom(indexCall);
	auto *optimizedGet = static_cast<HasClassIdNode *>(getCall->optimize(in_data));
	value = optimizedGet;

	if (optimizedGet->isNullable()) {
		throwError("Operator '" + Lexer::Token(0, op).toString(context) +
		           "' cannot be applied to nullable operand of type '" +
		           compile.classes[optimizedGet->classId]->getName(compile) +
		           "?'", "Unwrap the nullable value using '!' or perform a "
		           "null check before applying unary operator '" +
		           Lexer::Token(0, op).toString(context) + "'.");
	}

	switch (optimizedGet->classId) {
		case DefaultClass::charClassId:
		case DefaultClass::intClassId:
		case DefaultClass::floatClassId:
			break;
		default:
			if (op == Lexer::TokenType::PLUS_PLUS) {
				throwError("Operator '++' cannot be applied to type '" +
				           optimizedGet->getClassName(in_data) +
				           "'", "Increment operator '++' is only "
				           "supported for Int, Float, and Char types.");
			}
			throwError("Operator '--' cannot be applied to type '" +
			           optimizedGet->getClassName(in_data) +
			           "'", "Decrement operator '--' is only "
			           "supported for Int, Float, and Char types.");
	}

	classId = optimizedGet->classId;

	auto *valDecl = makeTempDecl(".incdec_val_");
	auto *valAssignVar = context.varPool.push(line, valDecl, true, false);
	auto *storeOld = context.setValuePool.push(
	    line, valAssignVar, optimizedGet, false, Lexer::TokenType::EQUAL);
	storeOld->copySpanFrom(this);
	lowering->storeOldStmt = storeOld->optimize(in_data);

	auto *ptrVar = context.varPool.push(line, valDecl, false, false);
	ptrVar = static_cast<VarNode *>(ptrVar->optimize(in_data));
	ptrVar->cloneable = false;
	ptrVar->isGetPointer = true;
	lowering->ptrVar = ptrVar;

	auto *setValVar = context.varPool.push(line, valDecl, false, false);
	setArgs.push_back(setValVar);
	auto *setCall = context.callNodePool.push(
	    indexCall->line, indexCall->tokenIndex, indexCall->contextCallClassId,
	    setCaller, lexerIdset, std::move(setArgs), indexCall->justFindStatic,
	    false, false);
	setCall->copySpanFrom(this);
	lowering->setCall = static_cast<HasClassIdNode *>(setCall->optimize(in_data));

	if (isLeft) {
		auto *resVar = context.varPool.push(line, valDecl, false, false);
		resVar = static_cast<VarNode *>(resVar->optimize(in_data));
		resVar->cloneable = true;
		lowering->resultVar = resVar;
	}

	indexedLowering = lowering.release();
	return this;
}

void UnaryNode::emitIndexedIncDec(in_func, std::vector<uint8_t> &bytecodes,
                                  bool needValue) {
	loadOpcodeLine(in_data, bytecodes);
	for (auto *stmt : indexedLowering->setupStatements) {
		stmt->putBytecodes(in_data, bytecodes);
	}
	indexedLowering->storeOldStmt->putBytecodes(in_data, bytecodes);

	bool isInc = (op == Lexer::TokenType::PLUS_PLUS);
	if (needValue && !isLeft) {
		indexedLowering->ptrVar->putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(isInc ? Opcode::VALUE_PLUS_PLUS
		                             : Opcode::VALUE_MINUS_MINUS);
		indexedLowering->setCall->putBytecodes(in_data, bytecodes);
		if (indexedLowering->setCall->classId != DefaultClass::voidClassId) {
			bytecodes.emplace_back(Opcode::POP);
		}
	} else {
		indexedLowering->ptrVar->putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(isInc ? Opcode::PLUS_PLUS_VALUE
		                             : Opcode::MINUS_MINUS_VALUE);
		bytecodes.emplace_back(Opcode::POP);
		indexedLowering->setCall->putBytecodes(in_data, bytecodes);
		if (indexedLowering->setCall->classId != DefaultClass::voidClassId) {
			bytecodes.emplace_back(Opcode::POP);
		}
		if (needValue) {
			indexedLowering->resultVar->putBytecodes(in_data, bytecodes);
		}
	}
}

void UnaryNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	if (indexedLowering) {
		emitIndexedIncDec(in_data, bytecodes, true);
		return;
	}
	loadOpcodeLine(in_data, bytecodes);
	switch (op) {
		case Lexer::TokenType::PLUS: {
			value->putBytecodes(in_data, bytecodes);
			if (value->kind == NodeType::CONST_VAL) {
				return;
			}
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId: {
					bytecodes.emplace_back(Opcode::TO_INT);
					return;
				}
				case Autolang::DefaultClass::floatClassId: {
					bytecodes.emplace_back(Opcode::TO_FLOAT);
					return;
				}
				case Autolang::DefaultClass::boolClassId: {
					bytecodes.emplace_back(Opcode::TO_INT);
					return;
				}
				default:
					break;
			}
			break;
		}
		case Lexer::TokenType::MINUS: {
			putOptimizedBytecodes<Opcode::NEGATIVE, Opcode::NEGATIVE_LOCAL,
			                      Opcode::NEGATIVE_GLOBAL,
			                      Opcode::NEGATIVE_LOCAL_MEMBER,
			                      Opcode::NEGATIVE_GLOBAL_MEMBER>(in_data,
			                                                      bytecodes);
			break;
		}
		case Lexer::TokenType::NOT: {
			putOptimizedBytecodes<Opcode::NOT, Opcode::NOT_LOCAL,
			                      Opcode::NOT_GLOBAL, Opcode::NOT_LOCAL_MEMBER,
			                      Opcode::NOT_GLOBAL_MEMBER>(in_data,
			                                                 bytecodes);
			break;
		}
		case Lexer::TokenType::PLUS_PLUS: {
			if (value->kind == NodeType::VAR ||
			    value->kind == NodeType::GET_PROP) {
				static_cast<AccessNode *>(value)->isGetPointer = true;
			}
			value->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(isLeft ? Opcode::PLUS_PLUS_VALUE
			                              : Opcode::VALUE_PLUS_PLUS);
			break;
		}
		case Lexer::TokenType::MINUS_MINUS: {
			if (value->kind == NodeType::VAR ||
			    value->kind == NodeType::GET_PROP) {
				static_cast<AccessNode *>(value)->isGetPointer = true;
			}
			value->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(isLeft ? Opcode::MINUS_MINUS_VALUE
			                              : Opcode::VALUE_MINUS_MINUS);
			break;
		}
		default: {
			break;
		}
	}
}

UnaryNode::~UnaryNode() {
	delete indexedLowering;
	deleteNode(value);
}

} // namespace Autolang

#endif