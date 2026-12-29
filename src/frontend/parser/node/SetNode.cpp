#ifndef SET_NODE_CPP
#define SET_NODE_CPP

#include "Node.hpp"
#include <exception>
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/DefaultClass.hpp"

namespace Autolang {

ExprNode *SetNode::resolve(in_func) {
	if (op == Lexer::TokenType::EQUAL && detach && detach->kind == NodeType::UNKNOW) {
		static_cast<UnknowNode *>(detach)->autoDeclare = true;
	}
	detach = static_cast<HasClassIdNode *>(detach->resolve(in_data));
	if (detach->kind == NodeType::VAR) {
		auto *target = static_cast<VarNode *>(detach);
		if (target->declaration && !target->isInitDeclaration)
			target->declaration->reassigned = true;
	}
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	if (detach->kind == NodeType::CALL) {
		auto result = static_cast<CallNode *>(detach);
		if (result->nameId != lexerIdLRBRACKET)
			return this;
		if (op == Lexer::TokenType::EQUAL) {
			result->nameId = lexerIdset;
			result->arguments.push_back(value);
			detach = nullptr;
			value = nullptr;
			return result;
		}

		Lexer::TokenType binaryOp;
		switch (op) {
			case Lexer::TokenType::PLUS_EQUAL:
				binaryOp = Lexer::TokenType::PLUS;
				break;
			case Lexer::TokenType::MINUS_EQUAL:
				binaryOp = Lexer::TokenType::MINUS;
				break;
			case Lexer::TokenType::STAR_EQUAL:
				binaryOp = Lexer::TokenType::STAR;
				break;
			case Lexer::TokenType::SLASH_EQUAL:
				binaryOp = Lexer::TokenType::SLASH;
				break;
			case Lexer::TokenType::PERCENT_EQUAL:
				binaryOp = Lexer::TokenType::PERCENT;
				break;
			default:
				throwError("Cannot perform read-modify-write operation on index "
				           "access with operator: " +
				           Lexer::Token(0, op).toString(context));
		}

		auto isSimple = [](HasClassIdNode *node) -> bool {
			if (!node) return false;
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
					auto varNode = static_cast<VarNode *>(node);
					auto newNode = context.varPool.push(
					    varNode->line, varNode->declaration, false, varNode->nullable);
					newNode->classId = varNode->classId;
					newNode->cloneable = varNode->cloneable;
					newNode->isForceNonNull = varNode->isForceNonNull;
					return newNode;
				}
				default:
					return static_cast<HasClassIdNode *>(node->copy(in_data));
			}
		};

		bool isCallerSimple = (result->caller != nullptr && result->caller->kind == NodeType::VAR);
		bool areArgsSimple = true;
		for (auto *arg : result->arguments) {
			if (!isSimple(arg)) {
				areArgsSimple = false;
				break;
			}
		}

		if (isCallerSimple && areArgsSimple) {
			std::vector<HasClassIdNode *> getArgs;
			getArgs.reserve(result->arguments.size());
			for (auto *arg : result->arguments) {
				getArgs.push_back(cloneSimple(arg));
			}
			auto getCaller = cloneSimple(result->caller);
			auto getCall = context.callNodePool.push(
			    line, result->tokenIndex, result->contextCallClassId,
			    getCaller, lexerIdLRBRACKET, std::move(getArgs),
			    result->justFindStatic, !result->isForceNonNull, false);
			getCall->isForceNonNull = result->isForceNonNull;
			auto binaryNode = context.binaryNodePool.push(
			    line, result->tokenIndex, result->contextCallClassId,
			    binaryOp, getCall, value);
			auto resolvedBinaryNode = static_cast<HasClassIdNode *>(binaryNode->resolve(in_data));
			result->nameId = lexerIdset;
			result->isForceNonNull = false;
			result->arguments.push_back(resolvedBinaryNode);
			detach = nullptr;
			value = nullptr;
			return result;
		}

		auto block = context.blockNodePool.push(line);
		bool isGlobal = context.currentFunctionId == context.mainFunctionId && !context.currentClassId;
		Function *func = isGlobal ? context.getMainFunction(in_data) : context.getCurrentFunction(in_data);
		auto assignTempId = [&](DeclarationNode *decl) {
			if (context.currentClosureNode) {
				decl->id = context.currentClosureNode->maxDeclaration++;
				context.currentClosureNode->declarationCount = context.currentClosureNode->maxDeclaration;
				decl->isGlobal = false;
				context.currentClosureNode->newDeclaration.push_back(decl);
			} else {
				decl->id = func->maxDeclaration++;
				decl->isGlobal = isGlobal;
			}
		};

		HasClassIdNode *getCaller = nullptr;
		if (!isCallerSimple) {
			std::string tempName = ".temp_target_" + std::to_string(++context.tempVariableCount);
			auto targetDecl = context.makeDeclarationNode(
			    in_data, line,
			    context.createLexerStringIfNotExists(tempName), tempName,
			    nullptr, false, isGlobal,
			    result->caller->isNullable(), false, false);
			assignTempId(targetDecl);
			auto targetVarForAssign = context.varPool.push(line, targetDecl, true, false);
			auto targetSet = context.setValuePool.push(
			    line, targetVarForAssign, result->caller, false, Lexer::TokenType::EQUAL);
			block->nodes.push_back(targetSet);

			result->caller = context.varPool.push(line, targetDecl, false, false);
			getCaller = context.varPool.push(line, targetDecl, false, false);
		} else {
			getCaller = cloneSimple(result->caller);
		}

		std::vector<HasClassIdNode *> getArgs;
		getArgs.reserve(result->arguments.size());
		for (size_t k = 0; k < result->arguments.size(); ++k) {
			auto *arg = result->arguments[k];
			if (!isSimple(arg)) {
				std::string tempName = ".temp_idx_" + std::to_string(++context.tempVariableCount);
				auto argDecl = context.makeDeclarationNode(
				    in_data, line,
				    context.createLexerStringIfNotExists(tempName), tempName,
				    nullptr, false, isGlobal,
				    arg->isNullable(), false, false);
				assignTempId(argDecl);
				auto argVarForAssign = context.varPool.push(line, argDecl, true, false);
				auto argSet = context.setValuePool.push(
				    line, argVarForAssign, arg, false, Lexer::TokenType::EQUAL);
				block->nodes.push_back(argSet);

				result->arguments[k] = context.varPool.push(line, argDecl, false, false);
				getArgs.push_back(context.varPool.push(line, argDecl, false, false));
			} else {
				getArgs.push_back(cloneSimple(arg));
			}
		}

		auto getCall = context.callNodePool.push(
		    line, result->tokenIndex, result->contextCallClassId,
		    getCaller, lexerIdLRBRACKET, std::move(getArgs),
		    result->justFindStatic, !result->isForceNonNull, false);
		getCall->isForceNonNull = result->isForceNonNull;
		auto binaryNode = context.binaryNodePool.push(
		    line, result->tokenIndex, result->contextCallClassId,
		    binaryOp, getCall, value);
		result->nameId = lexerIdset;
		result->isForceNonNull = false;
		result->arguments.push_back(binaryNode);
		block->nodes.push_back(result);
		detach = nullptr;
		value = nullptr;
		return block;
	}
	return this;
}

// Remembers whether the variable holds null after 'variable = value'
static void markNullReassign(in_func, HasClassIdNode *detach, bool isNullable) {
	if (detach->kind != NodeType::VAR)
		return;
	auto varNode = static_cast<VarNode *>(detach);
	auto declaration = varNode->declaration;
	if (!declaration || varNode->isInitDeclaration)
		return;
	declaration->nullReassigned = isNullable;
	if (!isNullable)
		return;
	declaration->assignedNullable = true;
	context.nullReassigned.push_back(declaration);
}

ExprNode *SetNode::optimize(in_func) {
	// Detach has nullClassId because it was not evaluated
	// A global declared by this very assignment must not infer its type from it
	// while it runs: that optimizes `value` twice, and the first pass can free
	// nodes the second one still uses (`val c = nope(1)` then `val n = c ?: 1`).
	// The type is set from `value` below.
	// If this assignment fails, drop the initializer like inferGlobalType does,
	// so later reads of the global do not run it again and repeat the error.
	struct SelfInitGuard {
		DeclarationNode *decl = nullptr;
		int pendingExceptions = std::uncaught_exceptions();
		~SelfInitGuard() {
			if (!decl) return;
			decl->isInferring = false;
			if (std::uncaught_exceptions() > pendingExceptions) decl->initNode = nullptr;
		}
	} selfInit;
	if (detach->kind == NodeType::VAR) {
		auto *target = static_cast<VarNode *>(detach);
		if (target->declaration && target->declaration->initNode == this &&
		    !target->declaration->isInferring) {
			selfInit.decl = target->declaration;
			selfInit.decl->isInferring = true;
		}
	}
	detach = static_cast<HasClassIdNode *>(detach->optimize(in_data));

	switch (value->classId) {
		case DefaultClass::nullClassId: {
			switch (value->kind) {
				case NodeType::CREATE_ARRAY: {
					auto createArrayNode =
					    static_cast<CreateArrayNode *>(value);
					if (!createArrayNode->classDeclaration) {
						auto clazz = compile.classes[detach->classId];
						if (clazz->genericBaseClassId ==
						    DefaultClass::arrayClassId) {
							createArrayNode->classId = detach->classId;
						} else if (canImplicitConvert(in_data, detach->classId, value)) {
							auto converted = tryImplicitConversion(in_data, detach->classId, value, line);
							if (converted) {
								value = converted;
								break;
							}
						}
					}
					break;
				}
				case NodeType::CREATE_SET: {
					auto createSetNode = static_cast<CreateSetNode *>(value);
					if (!createSetNode->classDeclaration) {
						auto clazz = compile.classes[detach->classId];
						if (clazz->genericBaseClassId ==
						    DefaultClass::setClassId) {
							createSetNode->classId = detach->classId;
						} else if (clazz->genericBaseClassId ==
						        DefaultClass::mapClassId &&
						    createSetNode->values.empty()) {
							auto newValue = context.createMapPool.push(
							    value->line, nullptr,
							    std::vector<std::pair<HasClassIdNode *,
							                          HasClassIdNode *>>());
							value = newValue;
							newValue->classId = detach->classId;
						} else if (canImplicitConvert(in_data, detach->classId, value)) {
							auto converted = tryImplicitConversion(in_data, detach->classId, value, line);
							if (converted) {
								value = converted;
								break;
							}
						}
					}
					break;
				}
				case NodeType::CREATE_MAP: {
					auto createMapNode = static_cast<CreateMapNode *>(value);
					if (!createMapNode->classDeclaration) {
						auto clazz = compile.classes[detach->classId];
						if (clazz->genericBaseClassId ==
						    DefaultClass::mapClassId) {
							createMapNode->classId = detach->classId;
						} else if (canImplicitConvert(in_data, detach->classId, value)) {
							auto converted = tryImplicitConversion(in_data, detach->classId, value, line);
							if (converted) {
								value = converted;
								break;
							}
						}
					}
					break;
				}
				case NodeType::IF: {
					auto ifNode = static_cast<IfNode *>(value);
					if (detach->classId != DefaultClass::anyClassId) {
						ifNode->classId = detach->classId;
					}
					ifNode->nullable = detach->isNullable();
					if (ifNode->classId == DefaultClass::functionClassId) {
						ifNode->classDeclaration = detach->classDeclaration;
					}
					break;
				}
				case NodeType::WHEN: {
					auto whenNode = static_cast<WhenNode *>(value);
					if (detach->classId != DefaultClass::anyClassId) {
						whenNode->classId = detach->classId;
					}
					whenNode->nullable = detach->isNullable();
					if (whenNode->classId == DefaultClass::functionClassId) {
						whenNode->classDeclaration = detach->classDeclaration;
					}
					break;
				}
				case NodeType::TRY_CATCH: {
					auto tcNode = static_cast<TryCatchNode *>(value);
					if (detach->classId != DefaultClass::anyClassId && detach->classId != DefaultClass::nullClassId && detach->classId != DefaultClass::voidClassId) {
						tcNode->classId = detach->classId;
					}
					tcNode->nullable = detach->isNullable();
					if (tcNode->classId == DefaultClass::functionClassId) {
						tcNode->classDeclaration = detach->classDeclaration;
					}
					break;
				}
				case NodeType::NULL_COALESCING: {
					if (detach->classId != DefaultClass::anyClassId &&
					    detach->classId != DefaultClass::nullClassId &&
					    detach->classId != DefaultClass::voidClassId) {
						value->classId = detach->classId;
					}
					break;
				}
				default:
					break;
			}
			break;
		}
		case DefaultClass::voidClassId: {
			if (value->kind == NodeType::TRY_CATCH) {
				auto tcNode = static_cast<TryCatchNode *>(value);
				if (tcNode->mustReturnValue) {
					if (detach->classId != DefaultClass::anyClassId && detach->classId != DefaultClass::nullClassId && detach->classId != DefaultClass::voidClassId) {
						tcNode->classId = detach->classId;
					}
					tcNode->nullable = detach->isNullable();
					if (tcNode->classId == DefaultClass::functionClassId) {
						tcNode->classDeclaration = detach->classDeclaration;
					}
				}
			}
			break;
		}
		case DefaultClass::functionClassId: {
			if (detach->classId != DefaultClass::nullClassId) {
				switch (value->kind) {
					case NodeType::FUNCTION_ACCESS: {
						auto n = static_cast<HasClassIdNode *>(value);
						n->classDeclaration = detach->classDeclaration;
						break;
					}
					case NodeType::CREATE_CLOSURE: {
						auto n = static_cast<CreateClosureNode *>(value);
						if (detach->classDeclaration) {
							n->inferFrom(in_data, detach->classDeclaration);
						}
						break;
					}
					default:
						break;
				}
			}
			break;
		}
	}

	value = static_cast<HasClassIdNode *>(value->optimize(in_data));

	if (justDetachStatic && !value->isStaticValue()) {
		throwError("Assigned value must be a static value", "Static "
		           "property assignment requires a static value expression.");
	}

	if (value->classId == DefaultClass::voidClassId) {
		throwError("Cannot assign expression of type 'Void'", "Expressions "
		           "returning Void do not produce a value and cannot be "
		           "assigned to variables.");
	}

	if (value->isNullable() && op != Lexer::TokenType::EQUAL) {
		if (!(detach->classId == Autolang::DefaultClass::stringClassId &&
		      op == Lexer::TokenType::PLUS_EQUAL)) {
			throwError("Cannot use operator '" +
			           Lexer::Token(0, op).toString(context) +
			           "' with nullable variables", "Compound assignment "
			           "operators cannot be used on nullable values. Unwrap the "
			           "value with '!' or perform a null check.");
		}
	}

	classId = value->classId;

	switch (detach->kind) {
		case NodeType::GET_PROP: {
			auto detachNode = static_cast<GetPropNode *>(detach);
			detachNode->isStore = true;
			detachNode->cloneable = false;
			bool isAllowedConstructorInit = false;
			if (context.currentFunctionId < compile.functions.size()) {
				auto currentFunc = compile.functions[context.currentFunctionId];
				if (currentFunc->functionFlags &
				    FunctionFlags::FUNC_IS_CONSTRUCTOR) {
					if (detachNode->caller &&
					    detachNode->caller->kind == NodeType::VAR) {
						auto varCaller =
						    static_cast<VarNode *>(detachNode->caller);
						if (varCaller->declaration &&
						    varCaller->declaration->baseName == lexerIdthis) {
							isAllowedConstructorInit = true;
						}
					}
				}
			}
			if (detachNode->isVal && !isAllowedConstructorInit) {
				if (detachNode->declaration && !detachNode->declaration->hasInitialValue) {
					detachNode->declaration->hasInitialValue = true;
					detachNode->isVal = false;
					detachNode->declaration->isVal = false;
				} else if (!context.strictMode) {
					detachNode->isVal = false;
					if (detachNode->declaration) {
						detachNode->declaration->isVal = false;
					}
					context.warning(
					    line,
					    std::string(context.lexerString[detachNode->nameId]) +
					        " was declared as 'val' but is reassigned; treating as 'var' because strictMode is disabled");
				} else {
					throwError(
					    "Cannot change " +
					    compile.classes[detachNode->caller->classId]->getName(
					        compile) +
					    "." + std::string(context.lexerString[detachNode->nameId]) +
					    " because it's val", "Properties declared with 'val' "
					    "are immutable and cannot be reassigned.");
				}
			}
			if (detach->classId == Autolang::DefaultClass::nullClassId) {
				if (detachNode->classId ==
				    Autolang::DefaultClass::nullClassId) {
					if (detachNode->declaration->classDeclaration) {
						detachNode->declaration->classDeclaration->template load<true>(in_data);
						if (detachNode->declaration->classDeclaration->classId) {
							detachNode->declaration->classId = *detachNode->declaration->classDeclaration->classId;
						}
					}
					if (detachNode->declaration->classId ==
					    Autolang::DefaultClass::nullClassId &&
					    (!detachNode->declaration->classDeclaration ||
					     !detachNode->declaration->classDeclaration->isGeneric)) {
						if (value->classId ==
						    Autolang::DefaultClass::nullClassId) {
							throwError(
							    "Ambiguous type inference for member "
							    "variable", "Provide an explicit type "
							    "annotation when declaring member variable "
							    "initialized with null.");
						}
						detachNode->declaration->classId = value->classId;
						if (value->classDeclaration) {
							detachNode->declaration->classDeclaration =
							    value->classDeclaration;
						}
						// Marked non null won't run example val a! = 1
						if (detachNode->declaration->mustInferenceNullable) {
							detachNode->declaration->nullable =
							    value->isNullable();
							detachNode->declaration->declaredNullable =
							    value->isNullable();
							detachNode->nullable =
							    detachNode->declaration->nullable;
						}
						detach->classId = value->classId;
						if (value->classDeclaration) {
							detach->classDeclaration = value->classDeclaration;
						}
					} else {
						detach->classId = detachNode->declaration->classId;
						if (op == Lexer::TokenType::EQUAL &&
						    value->classId != detach->classId &&
						    !compile.classes[value->classId]->inheritance.get(detach->classId)) {
							auto converted = tryImplicitConversion(in_data, detach->classId, value, line);
							if (converted) {
								value = converted;
							}
						}
					}
				}
			}
			// if (detachNode->declaration->accessModifier ==
			// Lexer::TokenType::PRIVATE) { 	if (detachNode->classId !=
			// detachNode->declaration->classId)
			// }
			// Nullable
			if (value->classId == Autolang::DefaultClass::nullClassId) {
				bool canAcceptNull = detachNode->declaration->declaredNullable ||
				                     detachNode->declaration->nullable ||
				                     (detachNode->declaration->classDeclaration && detachNode->declaration->classDeclaration->nullable);
				if (!canAcceptNull) {
					throwError(
					    std::string(detachNode->declaration->name) +
					    " cannot detach null value, you must declare " +
					    compile.classes[detachNode->declaration->classId]
					        ->getName(compile) +
					    "? to can detach null", "Declare member variable "
					    "as nullable type (" +
					    compile.classes[detachNode->declaration->classId]
					        ->getName(compile) +
					    "?) to allow null assignment.");
				}
				if (op != Lexer::TokenType::EQUAL) {
					throwError(std::string(detachNode->declaration->name) +
					           " cannot use operator " +
					           Lexer::Token(0, op).toString(context) +
					           " with null value", "Compound assignment "
					           "cannot be used when assigned value is null.");
				}
				detachNode->declaration->nullable = true;
				detachNode->nullable = true;
				return this;
			}
			auto clazz = compile.classes[detachNode->caller->classId];
			// clazz->memberId[detach->declaration->id] = value->classId;
			if (detachNode->declaration->classId == Autolang::DefaultClass::nullClassId) {
				detachNode->declaration->classId = value->classId;
				if (value->classId == DefaultClass::functionClassId) {
					detachNode->declaration->classDeclaration =
					    value->classDeclaration;
				}
			}
			break;
		}
		case NodeType::VAR: {
			auto node = static_cast<VarNode *>(detach);
			node->isStore = true;
			node->cloneable = false;
			if (detach->classId != Autolang::DefaultClass::nullClassId &&
			    detach->classId != node->declaration->classId) {
				detach->classId = node->declaration->classId;
			}
			if (detach->classId == Autolang::DefaultClass::nullClassId) {
				if (node->declaration->classId ==
				    Autolang::DefaultClass::nullClassId &&
				    (!node->declaration->classDeclaration ||
				     !node->declaration->classDeclaration->isGeneric)) {
					if (value->classId == Autolang::DefaultClass::nullClassId) {
						node->throwError(
						    std::string("Ambiguous type inference for variable '") +
						    std::string(node->declaration->name) +
						    "'", "Provide an explicit type annotation when "
						    "declaring variable initialized with null.", "CANNOT_INFER_TYPE_PARAM");
					}
					node->declaration->classId = value->classId;
					if (value->classDeclaration) {
						node->declaration->classDeclaration =
						    value->classDeclaration;
					} else if (value->classId != Autolang::DefaultClass::nullClassId) {
						node->declaration->classDeclaration =
						    ExprNode::getOrCreateClassDeclaration(in_data, value->classId, node->line, value->isNullable());
					}
					// Marked non null won't run example val a! = 1
					if (node->declaration->mustInferenceNullable) {
						node->declaration->nullable = value->isNullable();
						node->declaration->declaredNullable =
						    value->isNullable();
						node->nullable = node->declaration->nullable;
						// std::cerr << "Set " <<
						// node->declaration->getName(compile) << " is "
						//           << (detachNullable ? "nullable" :
						//           "non null")
						//           << "\n";
					}
					// if (value->classDeclaration) {
					// 	std::cerr
					// 	    << (std::string("SetNode: Declaration ") +
					// 	        node->declaration->getName(compile) + " is " +
					// 	        value->classDeclaration->getName<true>(in_data))
					// 	    << "\n";
					// } else {
					// 	std::cerr << (std::string("SetNode__: Declaration ") +
					// 	              node->declaration->getName(compile) + " is
					// " + compile.classes[value->classId]->getName(compile))
					// 	          << "\n";
					// 	//   value->getClassName(in_data))
					// }
				}
				detach->classId = value->classId;
				if (value->classDeclaration) {
					detach->classDeclaration = value->classDeclaration;
				}
			}
			// Nullable
			if (value->classId == Autolang::DefaultClass::nullClassId) {
				bool canAcceptNull = node->declaration->declaredNullable ||
				                     node->declaration->nullable ||
				                     detach->isNullable() ||
				                     (node->declaration->classDeclaration && node->declaration->classDeclaration->nullable);
				if (!canAcceptNull) {
					throwError(
					    std::string(node->declaration->name) +
					    " cannot detach null value, you must declare " +
					    compile.classes[node->declaration->classId]->getName(
					        compile) +
					    "? to can detach null", "Declare variable as "
					    "nullable type (" +
					    compile.classes[node->declaration->classId]->getName(
					        compile) +
					    "?) to allow null assignment.");
				}
				if (op != Lexer::TokenType::EQUAL) {
					throwError(std::string(node->declaration->name) +
					           " cannot use operator " +
					           Lexer::Token(0, op).toString(context) +
					           " with null value", "Compound assignment "
					           "cannot be used when assigned value is null.");
				}
				node->declaration->nullable = true;
				node->nullable = true;
				detach->setNullable(true);
				markNullReassign(in_data, detach, true);
				return this;
			}
			break;
		}
		default: {
			throwError("Invalid assignment target", "Assignment target "
			           "must be a variable, property, or index expression.");
		}
	}

	bool detachAllowsNullable = detach->isNullable();
	DeclarationNode *detachDecl = nullptr;
	if (detach->kind == NodeType::VAR || detach->kind == NodeType::GET_PROP) {
		detachDecl = static_cast<AccessNode *>(detach)->declaration;
		if (detachDecl) {
			if (detachDecl->declaredNullable ||
			    detachDecl->nullable ||
			    (detachDecl->classDeclaration && detachDecl->classDeclaration->nullable)) {
				detachAllowsNullable = true;
			}
		}
	}

	{
		auto value = this->value;
	changedValue:;
		switch (value->kind) {
			case NodeType::OPTIONAL_ACCESS: {
				if (static_cast<OptionalAccessNode *>(value)->isForceNonNull)
					break;
				value = static_cast<OptionalAccessNode *>(value)->value;
				goto changedValue;
			}
			case NodeType::CONST_VAL: {
				// Variables must always own their independent memory slot (clone instead of sharing constPool)
				// Never mark isLoadPrimary for assignment targets to prevent modifying const pool values.
				break;
			}
			case NodeType::VAR:
			case NodeType::GET_PROP: {
				auto node = static_cast<AccessNode *>(value);
				auto detachNode = static_cast<AccessNode *>(detach);
				if (!detachAllowsNullable && node->nullable) {
					if (!(detach->classId == Autolang::DefaultClass::stringClassId &&
					      op == Lexer::TokenType::PLUS_EQUAL)) {
						std::string detachName(detachNode->declaration->name);
						(value->col ? value : this)->throwError(std::string("Cannot assign nullable variable '") +
						           std::string(node->declaration->name) +
						           "' to non-null variable '" + detachName +
						           "'", "Use non-null assertion ('!') or check "
						           "nullability before assignment.");
					}
				}
				// if (detachNode->isVal && node->isVal) {
				// 	node->cloneable = false;
				// }
				break;
			}
			case NodeType::CALL: {
				if (!detachAllowsNullable &&
				    static_cast<CallNode *>(value)->nullable) {
					if (!(detach->classId == Autolang::DefaultClass::stringClassId &&
					      op == Lexer::TokenType::PLUS_EQUAL)) {
						std::string detachName;
						detachName =
						    static_cast<AccessNode *>(detach)->declaration->name;
						(value->col ? value : this)->throwError(
						    "Cannot assign nullable return value of '" +
						    std::string(context.lexerString[static_cast<CallNode *>(value)
						                            ->nameId]) +
						    "' to non-null variable '" + detachName +
						    "'", "Function return type is nullable. Unwrap "
						    "return value with '!' or declare variable as "
						    "nullable.");
					}
				}
				break;
			}
			default:
				break;
		}
	}

	if (detachAllowsNullable) {
		if (op != Lexer::TokenType::EQUAL) {
			throwError(
			    "Cannot use operator '" +
			    Lexer::Token(0, op).toString(context) +
			    "' with nullable value", "Cannot use compound assignment "
			    "operators on nullable target without prior null check.");
		}
	} else if (value->isNullable()) {
		if (!(detach->classId == Autolang::DefaultClass::stringClassId &&
		      op == Lexer::TokenType::PLUS_EQUAL)) {
			(value->col ? value : this)->throwError("Cannot assign nullable type '" +
			           compile.classes[value->classId]->getName(compile) +
			           "?' to non-null variable of type '" +
			           compile.classes[detach->classId]->getName(compile) +
			           "'", "Target variable is non-nullable. Unwrap assigned "
			           "value using '!' or declare target as nullable.");
		}
	}

	if (op == Lexer::TokenType::EQUAL) {
		bool valueNullable = value->isNullable();
		if (detachAllowsNullable && detachDecl && acceptNull(value))
			detachDecl->assignedNullable = true;
		markNullReassign(in_data, detach, valueNullable);
	} else if (detach->classId == DefaultClass::stringClassId &&
	           (value->classId == DefaultClass::stringClassId ||
	            value->classId == DefaultClass::intClassId ||
	            value->classId == DefaultClass::floatClassId)) {
		acceptNull(value);
	}

	if (detachDecl && value->isNullable()) {
		detachDecl->nullable = true;
		detach->setNullable(true);
		if (detach->kind == NodeType::VAR || detach->kind == NodeType::GET_PROP) {
			static_cast<AccessNode *>(detach)->nullable = true;
		}
	}

	if (detach->classId == value->classId) {
		if (op != Lexer::TokenType::EQUAL) {
			switch (detach->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::floatClassId:
					return this;
				default:
					if (detach->classId ==
					        Autolang::DefaultClass::stringClassId &&
					    op == Lexer::TokenType::PLUS_EQUAL)
						return this;
					if ((op == Lexer::TokenType::PLUS_EQUAL ||
					     op == Lexer::TokenType::MINUS_EQUAL) &&
					    (detach->classId == DefaultClass::arrayClassId ||
					     (compile.classes[detach->classId] &&
					      compile.classes[detach->classId]->genericBaseClassId ==
					          DefaultClass::arrayClassId)))
						return this;
					break;
			}
			throwError(
			    "Cannot use " + Lexer::Token(0, op).toString(context) +
			    " operator with " +
			    compile.classes[detach->classId]->getName(compile) + " and " +
			    compile.classes[value->classId]->getName(compile) +
			    "", "Operator '" + Lexer::Token(0, op).toString(context) +
			    "' is not supported for these operand types.");
		} else {
			if (detach->classId == DefaultClass::functionClassId &&
			    detach->classDeclaration != value->classDeclaration) {
				size_t size = detach->classDeclaration->inputClassId.size();
				if (size == value->classDeclaration->inputClassId.size()) {
					for (int i = 0; i < size; ++i) {
						if (detach->classDeclaration->inputClassId[i]
						        ->classId !=
						    value->classDeclaration->inputClassId[i]->classId) {
							throwError(
							    "Type mismatch: expected '" +
							    detach->classDeclaration->getName(in_data) +
							    "' but found '" +
							    value->classDeclaration->getName(in_data) +
							    "'", "Function signatures do not match "
							    "parameter types.", "",
							    DiagnosticDetails::typeMismatch(detach->classDeclaration->getName(in_data),
							                                    value->classDeclaration->getName(in_data)));
						}
					}
					return this;
				} else {
					throwError("Type mismatch: expected '" +
					           detach->classDeclaration->getName(in_data) +
					           "' but found '" +
					           value->classDeclaration->getName(in_data) +
					           "'", "Function signature argument count or "
					           "return type mismatch.", "",
					    DiagnosticDetails::typeMismatch(detach->classDeclaration->getName(in_data),
					                                    value->classDeclaration->getName(in_data)));
				}
			}
		}
		return this;
	}
	switch (detach->classId) {
		case Autolang::DefaultClass::charClassId: {
			if ((op == Lexer::TokenType::PLUS_EQUAL || op == Lexer::TokenType::MINUS_EQUAL) &&
			    value->classId == Autolang::DefaultClass::intClassId) {
				return this;
			}
			break;
		}
		case Autolang::DefaultClass::intClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::floatClassId: {
					if (!context.strictMode) {
						if (op == Lexer::TokenType::EQUAL) {
							if (value->kind == Autolang::NodeType::CONST_VAL) {
								value = toInt(in_data,
								              static_cast<ConstValueNode *>(value));
								value = static_cast<HasClassIdNode *>(value->optimize(in_data));
								return this;
							} else {
								value = context.castPool.push(
								    value, Autolang::DefaultClass::intClassId);
								return this;
							}
						} else {
							return this;
						}
					}
					throwError(
					    "Cannot cast 'Float' to 'Int'", "Implicit "
					    "truncation from "
					    "Float to Int is disallowed. Convert explicitly.", "",
					    DiagnosticDetails::typeMismatch("Int",
					                                    "Float"));
					break;
				}
				case Autolang::DefaultClass::boolClassId: {
					if (value->kind == Autolang::NodeType::CONST_VAL) {
						value = toInt(in_data,
						              static_cast<ConstValueNode *>(value));
						value = static_cast<HasClassIdNode *>(value->optimize(in_data));
						return this;
					} else {
						value = context.castPool.push(
						    value, Autolang::DefaultClass::intClassId);
						return this;
					}
					break;
				}
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			if (value->classId == Autolang::DefaultClass::floatClassId) {
				return this;
			}
			if (value->classId == Autolang::DefaultClass::intClassId ||
			    value->classId == Autolang::DefaultClass::boolClassId) {
				if (value->kind == Autolang::NodeType::CONST_VAL) {
					value =
					    toFloat(in_data, static_cast<ConstValueNode *>(value));
					value = static_cast<HasClassIdNode *>(value->optimize(in_data));
					return this;
				} else {
					value = context.castPool.push(
					    value, Autolang::DefaultClass::floatClassId);
					return this;
				}
			}
			break;
		}
		case Autolang::DefaultClass::anyClassId: {
			return this;
		}
		default:
			break;
	}
	if (detach->classId == Autolang::DefaultClass::stringClassId &&
	    (op == Lexer::TokenType::PLUS_EQUAL ||
	     (op == Lexer::TokenType::STAR_EQUAL && value->classId == Autolang::DefaultClass::intClassId))) {
		return this;
	}
	bool isDetachArray =
	    (detach->classId == DefaultClass::arrayClassId ||
	     (compile.classes[detach->classId] &&
	      compile.classes[detach->classId]->genericBaseClassId ==
	          DefaultClass::arrayClassId));
	if (isDetachArray && (op == Lexer::TokenType::PLUS_EQUAL ||
	                      op == Lexer::TokenType::MINUS_EQUAL)) {
		auto detachClassInfo = context.classInfo[detach->classId];
		if (detachClassInfo && !detachClassInfo->genericTypeId.empty()) {
			auto elemClassId = *detachClassInfo->genericTypeId[0]->classId;
			bool isValueArray =
			    (value->classId == DefaultClass::arrayClassId ||
			     (compile.classes[value->classId] &&
			      compile.classes[value->classId]->genericBaseClassId ==
			          DefaultClass::arrayClassId));
			if (isValueArray) {
				auto valueClassInfo = context.classInfo[value->classId];
				if (valueClassInfo && !valueClassInfo->genericTypeId.empty()) {
					auto valElemClassId = *valueClassInfo->genericTypeId[0]->classId;
					if (valElemClassId == elemClassId ||
					    compile.classes[valElemClassId]->inheritance.get(elemClassId) ||
					    elemClassId == DefaultClass::anyClassId) {
						return this;
					}
					throwError("Type mismatch: expected 'Array<" +
					           compile.classes[elemClassId]->getName(compile) +
					           ">' but found 'Array<" +
					           compile.classes[valElemClassId]->getName(compile) + ">'", "", "",
					    DiagnosticDetails::typeMismatch("Array<" + compile.classes[elemClassId]->getName(compile) + ">",
					                                    "Array<" + compile.classes[valElemClassId]->getName(compile) + ">"));
				}
				return this;
			}
			if (value->classId == elemClassId ||
			    compile.classes[value->classId]->inheritance.get(elemClassId) ||
			    elemClassId == DefaultClass::anyClassId) {
				return this;
			}
			if (elemClassId == DefaultClass::floatClassId &&
			    value->classId == DefaultClass::intClassId) {
				return this;
			}
			throwError("Type mismatch: expected '" +
			           compile.classes[elemClassId]->getName(compile) +
			           "' but found '" + value->getClassName(in_data) +
			           "'", "Cannot append element of different type to Array.", "",
			    DiagnosticDetails::typeMismatch(compile.classes[elemClassId]->getName(compile),
			                                    value->getClassName(in_data)));
		}
		return this;
	}
	if (detach->isNullable() && value->classId == DefaultClass::nullClassId) {
		return this;
	}
	if (detach->classId == DefaultClass::anyClassId ||
	    compile.classes[value->classId]->inheritance.get(detach->classId)) {
		return this;
	}
	switch (detach->kind) {
		case NodeType::VAR:
		case NodeType::GET_PROP:
		default:
			if (op == Lexer::TokenType::EQUAL) {
				auto converted = tryImplicitConversion(in_data, detach->classId, value, line);
				if (converted) {
					value = converted;
					return this;
				}
			}
			if (value) {
				value->throwError("Type mismatch: expected '" +
				           detach->getClassName(in_data) + "' but found '" +
				           value->getClassName(in_data) +
				           "'", "Assigned expression type does not match "
				           "target variable/property type.", "TYPE_MISMATCH",
				    DiagnosticDetails::typeMismatch(detach->getClassName(in_data),
				                                    value->getClassName(in_data)));
			} else {
				throwError("Type mismatch: expected '" +
				           detach->getClassName(in_data) + "'",
				           "Assigned expression type does not match target variable/property type.", "TYPE_MISMATCH",
				    DiagnosticDetails::typeMismatch(detach->getClassName(in_data),
				                                    ""));
			}
	}
	return this;
}

#define operator_plus_case(type, op)                                           \
	case Lexer::TokenType::type: {                                             \
		auto _node = static_cast<AccessNode *>(detach);                        \
		_node->isStore = false;                                                \
		_node->isGetPointer = true;                                            \
		_node->putBytecodes(in_data, bytecodes);                               \
		value->putBytecodes(in_data, bytecodes);                               \
		bytecodes.emplace_back(Opcode::op);                                    \
		return;                                                                \
	}

#define operator_equal_case(type, op)                                          \
	case Lexer::TokenType::type: {                                             \
		auto _node = static_cast<AccessNode *>(detach);                        \
		_node->isStore = false;                                                \
		_node->isGetPointer = true;                                            \
		_node->putBytecodes(in_data, bytecodes);                               \
		value->putBytecodes(in_data, bytecodes);                               \
		bytecodes.emplace_back(Opcode::op);                                    \
		return;                                                                \
	}

void SetNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	bool isDetachArray =
	    (detach->classId == DefaultClass::arrayClassId ||
	     (compile.classes[detach->classId] &&
	      compile.classes[detach->classId]->genericBaseClassId ==
	          DefaultClass::arrayClassId));
	if ((op == Lexer::TokenType::PLUS_EQUAL ||
	     op == Lexer::TokenType::MINUS_EQUAL ||
	     op == Lexer::TokenType::STAR_EQUAL) &&
	    (detach->classId == DefaultClass::stringClassId || isDetachArray)) {
		switch (detach->kind) {
			case NodeType::GET_PROP: {
				auto n = static_cast<GetPropNode *>(detach);
				n->isGetPointer = true;
				break;
			}
			case NodeType::VAR: {
				auto n = static_cast<VarNode *>(detach);
				n->isGetPointer = true;
				break;
			}
			default: {
				throwError("Invalid compound assignment operation");
			}
		}
	}
	if (detach->kind == NodeType::VAR) {
		auto varNode = static_cast<VarNode *>(detach);
		if (varNode->declaration->isCapturedByClosure && !varNode->declaration->isGlobal) {
			Opcode binOp;
			bool isCompound = true;
			switch (op) {
				case Lexer::TokenType::PLUS_EQUAL:
					binOp = Opcode::PLUS;
					break;
				case Lexer::TokenType::MINUS_EQUAL:
					binOp = Opcode::MINUS;
					break;
				case Lexer::TokenType::STAR_EQUAL:
					binOp = Opcode::MUL;
					break;
				case Lexer::TokenType::SLASH_EQUAL:
					binOp = Opcode::DIVIDE;
					break;
				case Lexer::TokenType::PERCENT_EQUAL:
					binOp = Opcode::MOD;
					break;
				default:
					isCompound = false;
					break;
			}
			if (isCompound) {
				varNode->isStore = false;
				varNode->isGetPointer = false;
				varNode->putBytecodes(in_data, bytecodes);
				value->putBytecodes(in_data, bytecodes);
				bytecodes.emplace_back(binOp);
				if (varNode->classId == Autolang::DefaultClass::intClassId &&
				    value->classId == Autolang::DefaultClass::floatClassId) {
					bytecodes.emplace_back(Opcode::FLOAT_TO_INT);
				}
				varNode->isStore = true;
				varNode->isGetPointer = false;
				varNode->putBytecodes(in_data, bytecodes);
				return;
			}
		}
	}
	if (BinaryNode::putOptimizedBytecode(in_data, bytecodes, op, detach,
	                                     value)) {
		return;
	}
	switch (op) {
		operator_plus_case(PLUS_EQUAL, PLUS_EQUAL);
		operator_equal_case(MINUS_EQUAL, MINUS_EQUAL);
		operator_equal_case(STAR_EQUAL, MUL_EQUAL);
		operator_equal_case(SLASH_EQUAL, DIVIDE_EQUAL);
		operator_equal_case(PERCENT_EQUAL, MOD_EQUAL);
		default: {
			break;
			// throwError("Unexpected op "+ Lexer::Token(0,
			// op).toString(context));
		}
	}
	switch (detach->kind) {
		case NodeType::VAR: {
			auto detachNode = static_cast<VarNode *>(detach);
			if (detachNode->declaration->isCapturedByClosure &&
			    !detachNode->declaration->isGlobal) {
				break;
			}
			switch (value->kind) {
				case NodeType::VAR: {
					auto valueNode = static_cast<VarNode *>(value);
					if (valueNode->needsNullCheck() || valueNode->isBoxed()) {
						break;
					}
					if (detachNode->declaration->isGlobal) {
						if (valueNode->cloneable) {
							bytecodes.emplace_back(
							    valueNode->declaration->isGlobal
							        ? Opcode::GLOBAL_STORE_GLOBAL_CLONE
							        : Opcode::GLOBAL_STORE_LOCAL_CLONE);
						} else {
							bytecodes.emplace_back(
							    valueNode->declaration->isGlobal
							        ? Opcode::GLOBAL_STORE_GLOBAL
							        : Opcode::GLOBAL_STORE_LOCAL);
						}
						put_opcode_u32(bytecodes, detachNode->declaration->id);
						put_opcode_u32(bytecodes, valueNode->declaration->id);
						return;
					}
					if (valueNode->cloneable) {
						bytecodes.emplace_back(
						    valueNode->declaration->isGlobal
						        ? Opcode::LOCAL_STORE_GLOBAL_CLONE
						        : Opcode::LOCAL_STORE_LOCAL_CLONE);
					} else {
						bytecodes.emplace_back(valueNode->declaration->isGlobal
						                           ? Opcode::LOCAL_STORE_GLOBAL
						                           : Opcode::LOCAL_STORE_LOCAL);
					}

					put_opcode_u32(bytecodes, detachNode->declaration->id);
					put_opcode_u32(bytecodes, valueNode->declaration->id);
					return;
				}
				case NodeType::CONST_VAL: {
					auto valueNode = static_cast<ConstValueNode *>(value);
					bytecodes.emplace_back(
					    detachNode->declaration->isGlobal
					        ? Opcode::GLOBAL_STORE_CONST_CLONE
					        : Opcode::LOCAL_STORE_CONST_CLONE);
					put_opcode_u32(bytecodes, detachNode->declaration->id);
					put_opcode_u32(bytecodes, valueNode->id);
					return;
				}
				default:
					break;
			}

			break;
		}
		default:
			break;
	}
	value->putBytecodes(in_data, bytecodes);
	detach->putBytecodes(in_data, bytecodes);
}

ExprNode *SetNode::copy(in_func) {
	auto newDetachNode = static_cast<HasClassIdNode *>(detach->copy(in_data));
	auto newValueNode = static_cast<HasClassIdNode *>(value->copy(in_data));
	auto newNode = context.setValuePool.push(line, newDetachNode, newValueNode,
	                                         justDetachStatic, op);
	newNode->copySpanFrom(this);
	return newNode;
}

SetNode::~SetNode() {
	deleteNode(detach);
	deleteNode(value);
}

} // namespace Autolang

#endif