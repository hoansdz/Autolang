#ifndef BINARY_NODE_CPP
#define BINARY_NODE_CPP

#include "Node.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/Node.hpp"
#include "shared/ClassFlags.hpp"
#include <iostream>

namespace Autolang {

#define optimizeNode(token, func)                                              \
	case Lexer::TokenType::token:                                              \
		return func(l, r);

// The operand an error about null should point at
ExprNode *BinaryNode::nullableOperand() {
	ExprNode *operand = left->isNullable() ? left : right;
	return operand->col ? operand : this;
}

ExprNode *BinaryNode::leftOpRight(in_func, ConstValueNode *l,
                                  ConstValueNode *r) {
	switch (op) {
		using namespace Autolang;
		case Lexer::TokenType::PLUS:
			return plus(in_data, l, r);
		case Lexer::TokenType::MINUS:
			return minus(in_data, l, r);
		case Lexer::TokenType::STAR:
			return mul(in_data, l, r);
		case Lexer::TokenType::SLASH:
			return divide(in_data, l, r);
		case Lexer::TokenType::PERCENT:
			return mod(in_data, l, r);

		case Lexer::TokenType::AND:
			return bitwise_and(in_data, l, r);
		case Lexer::TokenType::OR:
			return bitwise_or(in_data, l, r);

		case Lexer::TokenType::EQEQ:
			return op_eqeq(in_data, l, r);
		case Lexer::TokenType::NOTEQ:
			return op_not_eq(in_data, l, r);

		case Lexer::TokenType::LTE:
			return op_less_than_eq(in_data, l, r);
		case Lexer::TokenType::GTE:
			return op_greater_than_eq(in_data, l, r);
		case Lexer::TokenType::LT:
			return op_less_than(in_data, l, r);
		case Lexer::TokenType::GT:
			return op_greater_than(in_data, l, r);
		case Lexer::TokenType::NOTEQEQ:
		case Lexer::TokenType::EQEQEQ: {
			const bool result = op == Lexer::TokenType::EQEQEQ;
			switch (l->classId) {
				case Autolang::DefaultClass::boolClassId: {
					switch (r->classId) {
						case Autolang::DefaultClass::boolClassId: {
							const bool equal = (l->obj->b == r->obj->b);
							return context.constValuePool.push(
							    line, result ? equal : !equal);
						}
						case Autolang::DefaultClass::nullClassId:
							return context.constValuePool.push(line, !result);
						default:
							break;
					}
					break;
				}
				case Autolang::DefaultClass::nullClassId: {
					switch (r->classId) {
						case Autolang::DefaultClass::nullClassId:
							return context.constValuePool.push(line, result);
						case Autolang::DefaultClass::boolClassId:
							return context.constValuePool.push(line, !result);
						default:
							break;
					}
					break;
				}
			}
			throwError(
			    "Cannot use operator '" +
			        Lexer::Token(0, op).toString(context) + "' between " +
			        compile.classes[l->classId]->getName(compile) +
			        " and " +
			        compile.classes[r->classId]->getName(compile),
			    "Both operands must have compatible types for constant folding.");
		}
		case Lexer::TokenType::AND_AND:
		case Lexer::TokenType::OR_OR: {
			if (l->classId != Autolang::DefaultClass::boolClassId ||
			    r->classId != Autolang::DefaultClass::boolClassId) {
				throwError(
				    "Cannot use '" +
				        Lexer::Token(0, op).toString(context) + "' between " +
				        compile.classes[l->classId]->getName(compile) +
				        " and " +
				        compile.classes[r->classId]->getName(compile),
				    "Ensure both operand types support operator '" +
				        Lexer::Token(0, op).toString(context) +
				        "' or provide a valid type conversion.");
			}
			return context.constValuePool.push(
			    line,
			    (op == Lexer::TokenType::AND_AND)
			        ? (l->obj->b && r->obj->b)
			        : (l->obj->b || r->obj->b));
		}
		default:
			throwError(
			    "Cannot use operator '" +
			        Lexer::Token(0, op).toString(context) + "' between " +
			        compile.classes[l->classId]->getName(compile) +
			        " and " +
			        compile.classes[r->classId]->getName(compile),
			    "Both operands must have compatible types for constant folding.");
	}
}

ExprNode *BinaryNode::resolve(in_func) {
	left = static_cast<HasClassIdNode *>(left->resolve(in_data));
	switch (op) {
		case Lexer::TokenType::AND_AND:
		case Lexer::TokenType::AND: {
			SmallVector<SmartCastInfo, 2> trueCasts, dummy;
			extractSmartCasts(in_data, left, trueCasts, dummy);
			for (auto &cast : trueCasts) cast.apply();
			right = static_cast<HasClassIdNode *>(right->resolve(in_data));
			for (auto &cast : trueCasts) cast.restore();
			break;
		}
		case Lexer::TokenType::OR_OR:
		case Lexer::TokenType::OR: {
			SmallVector<SmartCastInfo, 2> dummy, falseCasts;
			extractSmartCasts(in_data, left, dummy, falseCasts);
			for (auto &cast : falseCasts) cast.apply();
			right = static_cast<HasClassIdNode *>(right->resolve(in_data));
			for (auto &cast : falseCasts) cast.restore();
			break;
		}
		default:
			right = static_cast<HasClassIdNode *>(right->resolve(in_data));
			break;
	}
	switch (op) {
		case Lexer::TokenType::IN_:
		case Lexer::TokenType::NOT_IN: {
			switch (right->kind) {
				case NodeType::RANGE: {
					if (left->kind == NodeType::CLASS_ACCESS) {
						throwError("Expected value but class name found", ""
						           "The left operand of '" +
						           Lexer::Token(0, op).toString(context) +
						           "' must be a value or variable, not a class type.");
					}
					break;
				}
				case NodeType::CLASS_ACCESS: {
					throwError("Expected value but class name found", "The "
					           "right operand of '" +
					           Lexer::Token(0, op).toString(context) +
					           "' with Range must be a value or range expression, not a class type.");
				}
				default: {
					auto *result = context.callNodePool.push(
					    line, tokenIndex, contextCallClassId, right,
					    lexerIdcontains, std::vector<HasClassIdNode *>{left},
					    context.justFindStatic, true, false);
					result->copySpanFrom(this);
					left = nullptr;
					right = nullptr;
					if (op == Lexer::TokenType::NOT_IN) {
						auto un = context.unaryNodePool.push(
						    line, Lexer::TokenType::NOT, result, true);
						un->copySpanFrom(this);
						return un;
					}
					return result;
				}
			}
			classId = DefaultClass::boolClassId;
			break;
		}
		case Lexer::TokenType::SAFE_CAST:
		case Lexer::TokenType::UNSAFE_CAST: {
			if (left->kind == CLASS_ACCESS) {
				throwError("Left operand of 'as' must be a value", ""
				           "Provide an instance or expression on the left side "
				           "of 'as' (e.g. value as Type).");
			}
			if (right->kind != CLASS_ACCESS) {
				throwError("Right operand of 'as' must be a class name", ""
				           "Provide a valid class name on the right side of "
				           "'as' (e.g. value as Type).");
			}
			if (right->classId >= compile.classes.size() || !compile.classes[right->classId]) {
				throwError("Right operand of 'as' is not a valid resolved class",
				           "Provide a concrete class name on the right side of 'as'.");
			}
			bool isSafeCast = (op == Lexer::TokenType::SAFE_CAST);
			bool isTargetNullable = isSafeCast || right->isNullable();
			uint32_t tLine = right->line;
			uint32_t tCol = right->col;
			uint32_t tEndLine = right->endLine;
			uint32_t tEndCol = right->endCol;
			auto result = context.runtimeCastPool.push(
			    left, right->classId, isSafeCast, isTargetNullable);
			result->targetLine = tLine;
			result->targetCol = tCol;
			result->targetEndLine = tEndLine;
			result->targetEndCol = tEndCol;
			result->copySpanFrom(this);
			left = nullptr;
			ExprNode::deleteNode(this);
			auto res = result->resolve(in_data);
			if (res) {
				res->copySpanFrom(result);
				if (res->kind == NodeType::RUNTIME_CAST) {
					auto *rc = static_cast<RuntimeCastNode *>(res);
					rc->targetLine = tLine;
					rc->targetCol = tCol;
					rc->targetEndLine = tEndLine;
					rc->targetEndCol = tEndCol;
				}
			}
			return res;
		}
		default:
			break;
	}
	ConstValueNode *l;
	switch (left->kind) {
		case NodeType::CONST_VAL:
			l = static_cast<ConstValueNode *>(left);
			break;
		default:
			return this;
	}
	ConstValueNode *r;
	switch (right->kind) {
		case NodeType::CONST_VAL:
			r = static_cast<ConstValueNode *>(right);
			break;
		default:
			return this;
	}
	try {
		auto value = leftOpRight(in_data, l, r);
		if (value) value->copySpanFrom(this);
		left = nullptr;
		right = nullptr;
		// ExprNode::deleteNode(l);
		// ExprNode::deleteNode(r);
		// ExprNode::deleteNode(this);
		return value;
	} catch (const std::runtime_error &err) {
		// throwError("Cannot use " + Lexer::Token(0, op).toString(context) +
		//            " operator with " +
		//            compile.classes[l->classId]->getName(compile) + " and " +
		//            compile.classes[r->classId]->getName(compile));
		throw ParserError(*this, err.what());
	}
}

static void acceptNullOperand(HasClassIdNode *node) {
	if (node->kind == NodeType::VAR)
		static_cast<VarNode *>(node)->skipNullCheck = true;
}

// value.toString() inside a text: a null value gives "null"
static HasClassIdNode *nullableText(in_func, CallNode *callNode) {
	bool mayBeNull = acceptNull(callNode->caller);
	if (!mayBeNull && !callNode->caller->isNullable())
		return callNode;
	callNode->accessNullable = true;
	auto text = context.optionalAccessNodePool.push(callNode->line, callNode);
	text->copySpanFrom(callNode->caller);
	text->classId = DefaultClass::stringClassId;
	return text;
}

ExprNode *BinaryNode::optimize(in_func) {
	left = static_cast<HasClassIdNode *>(left->optimize(in_data));
	switch (op) {
		case Lexer::TokenType::AND_AND:
		case Lexer::TokenType::AND: {
			SmallVector<SmartCastInfo, 2> trueCasts, dummy;
			extractSmartCasts(in_data, left, trueCasts, dummy, true);
			for (auto &cast : trueCasts) cast.apply();
			right = static_cast<HasClassIdNode *>(right->optimize(in_data));
			for (auto &cast : trueCasts) cast.restore();
			break;
		}
		case Lexer::TokenType::OR_OR:
		case Lexer::TokenType::OR: {
			SmallVector<SmartCastInfo, 2> dummy, falseCasts;
			extractSmartCasts(in_data, left, dummy, falseCasts, true);
			for (auto &cast : falseCasts) cast.apply();
			right = static_cast<HasClassIdNode *>(right->optimize(in_data));
			for (auto &cast : falseCasts) cast.restore();
			break;
		}
		default:
			if (!((op == Lexer::TokenType::IS || op == Lexer::TokenType::NOT_IS) &&
			      right->kind == NodeType::CLASS_ACCESS)) {
				right = static_cast<HasClassIdNode *>(right->optimize(in_data));
			}
			break;
	}
	switch (op) {
		case Lexer::TokenType::IS:
		case Lexer::TokenType::NOT_IS:
		case Lexer::TokenType::EQEQEQ:
		case Lexer::TokenType::NOTEQEQ:
		case Lexer::TokenType::EQEQ:
		case Lexer::TokenType::NOTEQ:
			acceptNullOperand(left);
			acceptNullOperand(right);
			break;
		default:
			break;
	}
	switch (left->kind) {
		case NodeType::CONST_VAL:
			static_cast<ConstValueNode *>(left)->isLoadPrimary = true;
			break;
		case NodeType::VAR:
		case NodeType::GET_PROP:
			static_cast<AccessNode *>(left)->cloneable = false;
			break;
		default:
			break;
	}
	switch (right->kind) {
		case NodeType::CONST_VAL:
			static_cast<ConstValueNode *>(right)->isLoadPrimary = true;
			break;
		case NodeType::VAR:
		case NodeType::GET_PROP:
			static_cast<AccessNode *>(right)->cloneable = false;
			break;
		default:
			break;
	}
	switch (op) {
		case Lexer::TokenType::IS:
		case Lexer::TokenType::NOT_IS: {
			if (left->kind == CLASS_ACCESS) {
				throwError("Left operand of '" +
				           Lexer::Token(0, op).toString(context) +
				           "' must be a value", "Provide an instance or "
				           "variable on the left side of '" +
				           Lexer::Token(0, op).toString(context) + "' (e.g. obj " +
				           Lexer::Token(0, op).toString(context) + " ClassName).");
			}
			if (right->kind != CLASS_ACCESS) {
				throwError("Right operand of '" +
				           Lexer::Token(0, op).toString(context) +
				           "' must be a class name", "Provide a valid class "
				           "name on the right side of '" +
				           Lexer::Token(0, op).toString(context) + "' (e.g. obj " +
				           Lexer::Token(0, op).toString(context) + " ClassName).");
			}
			if (right->classId >= compile.classes.size() || !compile.classes[right->classId]) {
				throwError("Right operand of '" +
				           Lexer::Token(0, op).toString(context) +
				           "' is not a valid resolved class",
				           "Provide a concrete class name on the right side of '" +
				           Lexer::Token(0, op).toString(context) + "'.");
			}
			classId = DefaultClass::boolClassId;
			return this;
		}
		case Lexer::TokenType::IN_:
		case Lexer::TokenType::NOT_IN: {
			if (right->isNullable() ||
			    (left->isNullable() && right->kind != NodeType::RANGE)) {
				nullableOperand()->throwError(
				    "Cannot use operator '" +
				    Lexer::Token(0, op).toString(context) +
				    "' with nullable value: " + left->getClassName(in_data) +
				    " " + Lexer::Token(0, op).toString(context) + " " +
				    right->getClassName(in_data) +
				    "", "Ensure both operands are non-nullable using '!!' "
				    "or check for null before using '" +
				    Lexer::Token(0, op).toString(context) + "'.");
			}
			if (right->kind == NodeType::RANGE &&
			    left->classId != DefaultClass::intClassId &&
			    left->classId != DefaultClass::anyClassId) {
				throwError("Type mismatch: expected 'Int' but '" +
				           left->getClassName(in_data) +
				           "' found", "Range membership checks require an "
				           "integer index value on the left side.", "",
				    DiagnosticDetails::typeMismatch("Int",
				                                    left->getClassName(in_data)));
			}

			classId = DefaultClass::boolClassId;
			return this;
		}
		case Lexer::TokenType::PLUS: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Operator '+' requires value operands, not "
				           "class names.");
			}

			switch (left->classId) {
				case Autolang::DefaultClass::boolClassId: {
					if (right->classId != Autolang::DefaultClass::stringClassId) {
						left = context.castPool.push(
						    left, Autolang::DefaultClass::intClassId);
					}
					break;
				}
				case Autolang::DefaultClass::stringClassId: {
					switch (right->classId) {
						case DefaultClass::intClassId:
						case DefaultClass::floatClassId:
						case DefaultClass::boolClassId:
						case DefaultClass::stringClassId:
						case DefaultClass::nullClassId: {
							break;
						}
						default: {
							auto classInfo = context.classInfo[right->classId];
							auto it =
							    classInfo->allFunction.find(lexerIdtoString);
							if (it == classInfo->allFunction.end()) {
								break;
							}
							auto &vec = it->second;
							for (auto funcId : vec) {
								auto func = compile.functions[funcId];
								if (func->argSize !=
								        (!(func->functionFlags &
								           FunctionFlags::FUNC_IS_STATIC)) ||
								    func->returnId !=
								        DefaultClass::stringClassId ||
								    !(func->functionFlags &
								      FunctionFlags::FUNC_PUBLIC))
									continue;
								auto callNode = context.callNodePool.push(
								    right->line, tokenIndex, std::nullopt,
								    right, lexerIdtoString,
								    std::vector<HasClassIdNode *>{}, false,
								    right->isNullable(), false);
								callNode->funcId = funcId;
								callNode->classId = DefaultClass::stringClassId;
								right = nullableText(in_data, callNode);
								break;
							}
							break;
						}
					}
					break;
				}
			}
			// std::cerr<<compile.classes[left->classId]->getName(compile)<<'\n';

			switch (right->classId) {
				case Autolang::DefaultClass::boolClassId: {
					right = context.castPool.push(
					    right, Autolang::DefaultClass::intClassId);
					break;
				}
				case Autolang::DefaultClass::stringClassId: {
					switch (left->classId) {
						case DefaultClass::intClassId:
						case DefaultClass::floatClassId:
						case DefaultClass::boolClassId:
						case DefaultClass::stringClassId:
						case DefaultClass::nullClassId: {
							break;
						}
						default: {
							auto classInfo = context.classInfo[left->classId];
							if (classInfo && classInfo->allFunction.find(lexerIdplus) == classInfo->allFunction.end()) {
								auto it =
								    classInfo->allFunction.find(lexerIdtoString);
								if (it != classInfo->allFunction.end()) {
									auto &vec = it->second;
									for (auto funcId : vec) {
										auto func = compile.functions[funcId];
										if (func->argSize !=
										        (!(func->functionFlags &
										           FunctionFlags::FUNC_IS_STATIC)) ||
										    func->returnId !=
										        DefaultClass::stringClassId ||
										    !(func->functionFlags &
										      FunctionFlags::FUNC_PUBLIC))
											continue;
										auto callNode = context.callNodePool.push(
										    left->line, tokenIndex, std::nullopt, left,
										    lexerIdtoString,
										    std::vector<HasClassIdNode *>{}, false,
										    left->isNullable(), false);
										callNode->funcId = funcId;
										callNode->classId = DefaultClass::stringClassId;
										left = nullableText(in_data, callNode);
										break;
									}
								}
							}
							break;
						}
					}
					break;
				}
			}

			if (left->classId == DefaultClass::stringClassId) {
				acceptNull(left);
				acceptNull(right);
			} else if (right->classId == DefaultClass::stringClassId) {
				switch (left->classId) {
					case DefaultClass::intClassId:
					case DefaultClass::floatClassId:
					case DefaultClass::boolClassId:
						acceptNull(left);
						acceptNull(right);
						break;
					default:
						break;
				}
			}
			if (left->classId != DefaultClass::stringClassId &&
			    right->classId != DefaultClass::stringClassId) {
				if (left->isNullable() || right->isNullable()) {
					nullableOperand()->throwError(
					    "Cannot use operator '" +
					    Lexer::Token(0, op).toString(context) +
					    "' with nullable value: " + left->getClassName(in_data) +
					    " " + Lexer::Token(0, op).toString(context) + " " +
					    right->getClassName(in_data) +
					    "", "Perform a null check or unwrap nullable value "
					    "with '!!' before adding.");
				}
			}
			break;
		}
		case Lexer::TokenType::MINUS:
		case Lexer::TokenType::STAR:
		case Lexer::TokenType::SLASH: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Arithmetic operators require value "
				           "operands, not class names.");
			}
			if (left->classId == Autolang::DefaultClass::boolClassId) {
				left = context.castPool.push(
				    left, Autolang::DefaultClass::intClassId);
				break;
			}
			// std::cerr<<compile.classes[left->classId]->getName(compile)<<'\n';

			if (right->classId == Autolang::DefaultClass::boolClassId) {
				right = context.castPool.push(
				    right, Autolang::DefaultClass::intClassId);
			}
			if (left->isNullable() || right->isNullable()) {
				nullableOperand()->throwError(
				    "Cannot use operator '" +
				    Lexer::Token(0, op).toString(context) +
				    "' with nullable value: " + left->getClassName(in_data) +
				    " " + Lexer::Token(0, op).toString(context) + " " +
				    right->getClassName(in_data) +
				    "", "Perform a null check or unwrap nullable value "
				    "with '!!' before arithmetic operations.");
			}
			break;
		}
		case Lexer::TokenType::EQEQ: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Equality operator '==' requires value "
				           "operands, not class names.");
			}
			classId = Autolang::DefaultClass::boolClassId;
			if (left->classId == Autolang::DefaultClass::nullClassId ||
			    right->classId == Autolang::DefaultClass::nullClassId) {
				op = Lexer::TokenType::EQEQEQ;
				return this;
			}
			if (left->classId == right->classId &&
			    compile.classes[left->classId]->classFlags &
			        ClassFlags::CLASS_IS_ENUM) {
				op = Lexer::TokenType::EQEQEQ;
				return this;
			}
			if (left->classId == DefaultClass::anyClassId ||
			    right->classId == DefaultClass::anyClassId) {
				return this;
			}
			break;
		}
		case Lexer::TokenType::NOTEQ: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Inequality operator '!=' requires value "
				           "operands, not class names.");
			}
			classId = Autolang::DefaultClass::boolClassId;
			if (left->classId == Autolang::DefaultClass::nullClassId ||
			    right->classId == Autolang::DefaultClass::nullClassId) {
				op = Lexer::TokenType::NOTEQEQ;
				return this;
			}
			if (left->classId == right->classId &&
			    compile.classes[left->classId]->classFlags &
			        ClassFlags::CLASS_IS_ENUM) {
				op = Lexer::TokenType::NOTEQEQ;
				return this;
			}
			if (left->classId == DefaultClass::anyClassId ||
			    right->classId == DefaultClass::anyClassId) {
				return this;
			}
			break;
		}
		case Lexer::TokenType::NOTEQEQ:
		case Lexer::TokenType::EQEQEQ: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Identity comparison operator requires "
				           "value operands, not class names.");
			}
			classId = DefaultClass::boolClassId;
			return this;
		}
		default: {
			if (left->kind == NodeType::CLASS_ACCESS ||
			    right->kind == NodeType::CLASS_ACCESS) {
				throwError("Expected value operand when using operator '" +
				           Lexer::Token(0, op).toString(context) +
				           "'", "Binary operators require value operands, "
				           "not class names.");
			}
			if (left->isNullable() || right->isNullable())
				nullableOperand()->throwError(
				    "Cannot use operator '" +
				    Lexer::Token(0, op).toString(context) +
				    "' with nullable value: " + left->getClassName(in_data) +
				    " " + Lexer::Token(0, op).toString(context) + " " +
				    right->getClassName(in_data) +
				    "", "Ensure operands are non-null before performing "
				    "binary operations.");
			break;
		}
	}
	if (context.getTypeResult(left->classId, right->classId,
	                          static_cast<uint8_t>(op), classId))
		return this;

	LexerStringId opMethodId = 0;
	bool isComparisonOp = false;
	switch (op) {
		case Lexer::TokenType::PLUS:
			opMethodId = lexerIdplus;
			break;
		case Lexer::TokenType::MINUS:
			opMethodId = lexerIdminus;
			break;
		case Lexer::TokenType::STAR:
			opMethodId = lexerIdtimes;
			break;
		case Lexer::TokenType::SLASH:
			opMethodId = lexerIddiv;
			break;
		case Lexer::TokenType::PERCENT:
			opMethodId = lexerIdrem;
			break;
		case Lexer::TokenType::LT:
		case Lexer::TokenType::LTE:
		case Lexer::TokenType::GT:
		case Lexer::TokenType::GTE:
			opMethodId = lexerIdcompareTo;
			isComparisonOp = true;
			break;
		default:
			break;
	}

	if (opMethodId != 0 && left->classId != DefaultClass::stringClassId) {
		auto callerClassInfo = context.classInfo[left->classId];
		bool hasOpMethod = false;
		if (callerClassInfo) {
			if (callerClassInfo->allFunction.find(opMethodId) !=
			    callerClassInfo->allFunction.end()) {
				hasOpMethod = true;
			} else {
				auto callerClass = compile.classes[left->classId];
				if (callerClass && callerClass->genericBaseClassId != 0 &&
				    callerClass->genericBaseClassId != DefaultClass::nullClassId) {
					auto baseClassInfo =
					    context.classInfo[callerClass->genericBaseClassId];
					if (baseClassInfo &&
					    baseClassInfo->allFunction.find(opMethodId) !=
					        baseClassInfo->allFunction.end()) {
						hasOpMethod = true;
					}
				}
			}
		}
		if (hasOpMethod) {
			// The left operand is the receiver of the call
			if (left->kind == NodeType::VAR)
				static_cast<VarNode *>(left)->skipNullCheck = false;
			auto *callNode = context.callNodePool.push(
			    line, tokenIndex, left->classId, left, opMethodId,
			    std::vector<HasClassIdNode *>{right}, false,
			    left->isNullable(), false);
			callNode->copySpanFrom(this);
			// Chỉ giải phóng left/right sau khi resolve thành công: nếu resolve ném lỗi
			// (ví dụ không khớp overload) mà đã gán nullptr thì lần resolve lại sau đó
			// (ví dụ inferGlobalType) sẽ dereference con trỏ null và gây crash.
			callNode->resolve(in_data);
			auto optimizedCall = static_cast<HasClassIdNode *>(callNode->optimize(in_data));
			left = nullptr;
			right = nullptr;
			if (optimizedCall) optimizedCall->copySpanFrom(this);
			if (!isComparisonOp) {
				return optimizedCall;
			}
			auto zeroConst = context.constValuePool.push(line, (int64_t)0);
			zeroConst->col = 0;
			zeroConst->endCol = 0;
			auto cmpNode = context.binaryNodePool.push(
			    line, tokenIndex, context.currentClassId, op, optimizedCall, zeroConst);
			cmpNode->copySpanFrom(this);
			cmpNode->resolve(in_data);
			auto res = cmpNode->optimize(in_data);
			if (res) res->copySpanFrom(this);
			return res;
		}
	}

	if (op == Lexer::TokenType::PLUS &&
	    (left->classId == DefaultClass::stringClassId ||
	     right->classId == DefaultClass::stringClassId)) {
		classId = DefaultClass::stringClassId;
		return this;
	}

	if (op == Lexer::TokenType::STAR &&
	    ((left->classId == DefaultClass::stringClassId && right->classId == DefaultClass::intClassId) ||
	     (left->classId == DefaultClass::intClassId && right->classId == DefaultClass::stringClassId))) {
		classId = DefaultClass::stringClassId;
		return this;
	}

	if (left->classId == DefaultClass::anyClassId ||
	    right->classId == DefaultClass::anyClassId) {
		switch (op) {
			case Lexer::TokenType::PLUS:
			case Lexer::TokenType::MINUS:
			case Lexer::TokenType::STAR:
			case Lexer::TokenType::SLASH:
			case Lexer::TokenType::PERCENT: {
				if (left->classId == DefaultClass::stringClassId ||
				    right->classId == DefaultClass::stringClassId) {
					classId = DefaultClass::stringClassId;
				} else if (left->classId == DefaultClass::floatClassId ||
				           right->classId == DefaultClass::floatClassId) {
					classId = DefaultClass::floatClassId;
				} else {
					classId = DefaultClass::anyClassId;
				}
				return this;
			}
			case Lexer::TokenType::LT:
			case Lexer::TokenType::LTE:
			case Lexer::TokenType::GT:
			case Lexer::TokenType::GTE:
			case Lexer::TokenType::EQEQ:
			case Lexer::TokenType::NOTEQ:
			case Lexer::TokenType::EQEQEQ:
			case Lexer::TokenType::NOTEQEQ: {
				classId = DefaultClass::boolClassId;
				return this;
			}
			case Lexer::TokenType::AND_AND:
			case Lexer::TokenType::OR_OR: {
				classId = DefaultClass::boolClassId;
				return this;
			}
			default:
				break;
		}
	}

	throwError(std::string("Cannot use '") +
	           Lexer::Token(0, op).toString(context) + "' between " +
	           compile.classes[left->classId]->getName(compile) + " and " +
	           compile.classes[right->classId]->getName(compile) +
	           "", "Ensure both operand types support operator '" +
	           Lexer::Token(0, op).toString(context) +
	           "' or provide a valid type conversion.");
	return this;
}

bool BinaryNode::putOptimizedBytecode(in_func, std::vector<uint8_t> &bytecodes,
                                      Lexer::TokenType op, HasClassIdNode *left,
                                      HasClassIdNode *right) {
	switch (op) {
		case Lexer::TokenType::IS:
			left->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::IS);
			put_opcode_u32(bytecodes, right->classId);
			return true;
		case Lexer::TokenType::NOT_IS:
			left->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::NOT_IS);
			put_opcode_u32(bytecodes, right->classId);
			return true;
		default:
			break;
	}
	auto it = context.operatorTable.find(op);
	if (it == context.operatorTable.end())
		return false;
	if ((left->kind == NodeType::VAR &&
	     static_cast<VarNode *>(left)->declaration->isCapturedByClosure &&
	     !static_cast<VarNode *>(left)->declaration->isGlobal) ||
	    (right->kind == NodeType::VAR &&
	     static_cast<VarNode *>(right)->declaration->isCapturedByClosure &&
	     !static_cast<VarNode *>(right)->declaration->isGlobal)) {
		return false;
	}
	if (cannotReadInPlace(left) || cannotReadInPlace(right)) {
		return false;
	}
	OperatorId operatorId = it->second;
	switch (left->kind) {
		case NodeType::VAR: {
			auto leftNode = static_cast<VarNode *>(left);
			if (leftNode->isForceNonNull || leftNode->isGetPointer) {
				return false;
			}
			switch (right->kind) {
				case NodeType::VAR: {
					auto rightNode = static_cast<VarNode *>(right);
					if (rightNode->isForceNonNull) {
						return false;
					}
					if (leftNode->declaration->isGlobal) {
						bytecodes.emplace_back(rightNode->declaration->isGlobal
						                           ? Opcode::GLOBAL_CAL_GLOBAL
						                           : Opcode::GLOBAL_CAL_LOCAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					bytecodes.emplace_back(rightNode->declaration->isGlobal
					                           ? Opcode::LOCAL_CAL_GLOBAL
					                           : Opcode::LOCAL_CAL_LOCAL);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				case NodeType::CONST_VAL: {
					auto rightNode = static_cast<ConstValueNode *>(right);
					bytecodes.emplace_back(leftNode->declaration->isGlobal
					                           ? Opcode::GLOBAL_CAL_CONST
					                           : Opcode::LOCAL_CAL_CONST);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, rightNode->id);
					return true;
				}
				case NodeType::GET_PROP: {
					auto rightNode = static_cast<GetPropNode *>(right);
					if (rightNode->isForceNonNull ||
					    rightNode->caller->kind != NodeType::VAR ||
					    rightNode->accessNullable ||
					    rightNode->declaration->isLateInit ||
					    static_cast<VarNode *>(rightNode->caller)
					        ->isForceNonNull) {
						return false;
					}
					if (rightNode->isStatic) {
						rightNode->caller->putBytecodesIfMustBeCalled(
						    in_data, bytecodes);
						bytecodes.emplace_back(leftNode->declaration->isGlobal
						                           ? Opcode::GLOBAL_CAL_GLOBAL
						                           : Opcode::LOCAL_CAL_GLOBAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					auto caller = static_cast<VarNode *>(rightNode->caller);
					if (leftNode->declaration->isGlobal) {
						bytecodes.emplace_back(
						    caller->declaration->isGlobal
						        ? Opcode::GLOBAL_CAL_GLOBAL_MEMBER
						        : Opcode::GLOBAL_CAL_LOCAL_MEMBER);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, caller->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					bytecodes.emplace_back(
					    caller->declaration->isGlobal
					        ? Opcode::LOCAL_CAL_GLOBAL_MEMBER
					        : Opcode::LOCAL_CAL_LOCAL_MEMBER);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, caller->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				default:
					break;
			}
			break;
		}
		case NodeType::CONST_VAL: {
			auto leftNode = static_cast<ConstValueNode *>(left);
			switch (right->kind) {
				case NodeType::VAR: {
					auto rightNode = static_cast<VarNode *>(right);
					if (rightNode->isForceNonNull) {
						return false;
					}
					bytecodes.emplace_back(rightNode->declaration->isGlobal
					                           ? Opcode::CONST_CAL_GLOBAL
					                           : Opcode::CONST_CAL_LOCAL);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftNode->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				case NodeType::GET_PROP: {
					auto rightNode = static_cast<GetPropNode *>(right);
					if (rightNode->isForceNonNull ||
					    rightNode->caller->kind != NodeType::VAR ||
					    rightNode->accessNullable ||
					    rightNode->declaration->isLateInit ||
					    static_cast<VarNode *>(rightNode->caller)
					        ->isForceNonNull) {
						return false;
					}
					if (rightNode->isStatic) {
						rightNode->caller->putBytecodesIfMustBeCalled(
						    in_data, bytecodes);
						bytecodes.emplace_back(CONST_CAL_GLOBAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					auto caller = static_cast<VarNode *>(rightNode->caller);
					bytecodes.emplace_back(
					    caller->declaration->isGlobal
					        ? Opcode::CONST_CAL_GLOBAL_MEMBER
					        : Opcode::CONST_CAL_LOCAL_MEMBER);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftNode->id);
					put_opcode_u32(bytecodes, caller->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				default:
					break;
			}
			break;
		}
		case NodeType::GET_PROP: {
			auto leftNode = static_cast<GetPropNode *>(left);
			if (leftNode->declaration->isLateInit || leftNode->accessNullable ||
			    leftNode->isForceNonNull || leftNode->isGetPointer ||
			    (leftNode->caller->isNullableNode() &&
			     static_cast<NullableNode *>(leftNode->caller)
			         ->isForceNonNull)) {
				return false;
			}
			if (leftNode->isStatic) {
				leftNode->caller->putBytecodesIfMustBeCalled(in_data,
				                                             bytecodes);
				switch (right->kind) {
					case NodeType::VAR: {
						auto rightNode = static_cast<VarNode *>(right);
						if (rightNode->isForceNonNull) {
							return false;
						}
						bytecodes.emplace_back(rightNode->declaration->isGlobal
						                           ? Opcode::GLOBAL_CAL_GLOBAL
						                           : Opcode::GLOBAL_CAL_LOCAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					case NodeType::CONST_VAL: {
						auto rightNode = static_cast<ConstValueNode *>(right);
						bytecodes.emplace_back(Opcode::GLOBAL_CAL_CONST);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->id);
						return true;
					}
					case NodeType::GET_PROP: {
						auto rightNode = static_cast<GetPropNode *>(right);
						if (rightNode->isForceNonNull ||
						    rightNode->caller->kind != NodeType::VAR ||
						    rightNode->accessNullable ||
						    rightNode->declaration->isLateInit ||
						    static_cast<VarNode *>(rightNode->caller)
						        ->isForceNonNull) {
							return false;
						}
						if (rightNode->isStatic) {
							rightNode->caller->putBytecodesIfMustBeCalled(
							    in_data, bytecodes);
							bytecodes.emplace_back(Opcode::GLOBAL_CAL_GLOBAL);
							bytecodes.emplace_back(operatorId);
							put_opcode_u32(bytecodes,
							               leftNode->declaration->id);
							put_opcode_u32(bytecodes,
							               rightNode->declaration->id);
							return true;
						}
						auto caller = static_cast<VarNode *>(rightNode->caller);
						bytecodes.emplace_back(
						    caller->declaration->isGlobal
						        ? Opcode::GLOBAL_CAL_GLOBAL_MEMBER
						        : Opcode::GLOBAL_CAL_LOCAL_MEMBER);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, caller->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					default:
						break;
				}
				return false;
			}
			if (leftNode->caller->kind != NodeType::VAR) {
				return false;
			}
			auto leftCaller = static_cast<VarNode *>(leftNode->caller);
			switch (right->kind) {
				case NodeType::VAR: {
					auto rightNode = static_cast<VarNode *>(right);
					if (rightNode->isForceNonNull) {
						return false;
					}
					if (leftCaller->declaration->isGlobal) {
						bytecodes.emplace_back(
						    rightNode->declaration->isGlobal
						        ? Opcode::GLOBAL_MEMBER_CAL_GLOBAL
						        : Opcode::GLOBAL_MEMBER_CAL_LOCAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftCaller->declaration->id);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					bytecodes.emplace_back(
					    rightNode->declaration->isGlobal
					        ? Opcode::LOCAL_MEMBER_CAL_GLOBAL
					        : Opcode::LOCAL_MEMBER_CAL_LOCAL);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftCaller->declaration->id);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				case NodeType::CONST_VAL: {
					auto rightNode = static_cast<ConstValueNode *>(right);
					bytecodes.emplace_back(
					    leftCaller->declaration->isGlobal
					        ? Opcode::GLOBAL_MEMBER_CAL_CONST
					        : Opcode::LOCAL_MEMBER_CAL_CONST);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftCaller->declaration->id);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, rightNode->id);
					return true;
				}
				case NodeType::GET_PROP: {
					auto rightNode = static_cast<GetPropNode *>(right);
					if (rightNode->isForceNonNull ||
					    rightNode->caller->kind != NodeType::VAR ||
					    rightNode->declaration->isLateInit ||
					    static_cast<VarNode *>(rightNode->caller)
					        ->isForceNonNull) {
						return false;
					}
					if (rightNode->isStatic) {
						rightNode->caller->putBytecodesIfMustBeCalled(
						    in_data, bytecodes);
						bytecodes.emplace_back(
						    leftCaller->declaration->isGlobal
						        ? Opcode::GLOBAL_MEMBER_CAL_GLOBAL
						        : Opcode::LOCAL_MEMBER_CAL_GLOBAL);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftCaller->declaration->id);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					auto caller = static_cast<VarNode *>(rightNode->caller);
					if (leftCaller->declaration->isGlobal) {
						bytecodes.emplace_back(
						    caller->declaration->isGlobal
						        ? Opcode::GLOBAL_MEMBER_CAL_GLOBAL_MEMBER
						        : Opcode::GLOBAL_MEMBER_CAL_LOCAL_MEMBER);
						bytecodes.emplace_back(operatorId);
						put_opcode_u32(bytecodes, leftCaller->declaration->id);
						put_opcode_u32(bytecodes, leftNode->declaration->id);
						put_opcode_u32(bytecodes, caller->declaration->id);
						put_opcode_u32(bytecodes, rightNode->declaration->id);
						return true;
					}
					bytecodes.emplace_back(
					    caller->declaration->isGlobal
					        ? Opcode::LOCAL_MEMBER_CAL_GLOBAL_MEMBER
					        : Opcode::LOCAL_MEMBER_CAL_LOCAL_MEMBER);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, leftCaller->declaration->id);
					put_opcode_u32(bytecodes, leftNode->declaration->id);
					put_opcode_u32(bytecodes, caller->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					return true;
				}
				default:
					break;
			}
			return false;
		}
		default:
			break;
	}
	return false;
}

void BinaryNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	optimized = putOptimizedBytecode(in_data, bytecodes, op, left, right);
	if (optimized) {
		return;
	}
	if ((left->classId == DefaultClass::nullClassId ||
	     right->classId == DefaultClass::nullClassId) &&
	    !(op == Lexer::TokenType::PLUS &&
	      (left->classId == DefaultClass::stringClassId ||
	       right->classId == DefaultClass::stringClassId))) {
		if (left->classId != DefaultClass::nullClassId) {
			left->putBytecodes(in_data, bytecodes);
		} else {
			right->putBytecodes(in_data, bytecodes);
		}
		switch (op) {
			case Lexer::TokenType::EQEQEQ:
				bytecodes.emplace_back(Autolang::Opcode::IS_NULL);
				return;
			case Lexer::TokenType::NOTEQEQ:
				bytecodes.emplace_back(Autolang::Opcode::IS_NON_NULL);
				return;
			default: {
				throwError("Cannot use operator '" +
				           Lexer::Token(0, op).toString(context) + "' with '" +
				           compile.classes[left->classId]->getName(compile) +
				           "' and '" +
				           compile.classes[right->classId]->getName(compile) +
				           "'", "Cannot perform this operation directly "
				           "with 'null'. Use identity comparison (=== or !==) "
				           "or null-coalescing (?:).");
			}
		}
		return;
	}
	switch (op) {
		case Lexer::TokenType::AND_AND: {
			left->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::JUMP_IF_FALSE_NO_POP);
			BytecodePos jumpOffset =
			    bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			right->putBytecodes(in_data, bytecodes);
			rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
			                   jumpOffset,
			                   bytecodes.size() - context.currentBytecodePos);
			return;
		}
		case Lexer::TokenType::OR_OR: {
			left->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::JUMP_IF_TRUE_NO_POP);
			BytecodePos jumpOffset =
			    bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			right->putBytecodes(in_data, bytecodes);
			rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
			                   jumpOffset,
			                   bytecodes.size() - context.currentBytecodePos);
			return;
		}
		default:
			break;
	}
	left->putBytecodes(in_data, bytecodes);
	if (right->kind == NodeType::RANGE &&
	    (op == Lexer::TokenType::IN_ || op == Lexer::TokenType::NOT_IN)) {
		auto rangeNode = static_cast<RangeNode *>(right);
		rangeNode->from->putBytecodes(in_data, bytecodes);
		rangeNode->to->putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(op == Lexer::TokenType::IN_ ? Opcode::IN_RANGE
		                                                   : Opcode::NOT_IN_RANGE);
		bytecodes.emplace_back(rangeNode->lessThan);
		return;
	}
	right->putBytecodes(in_data, bytecodes);
	switch (op) {
		case Lexer::TokenType::IN_: {
			throwError("Operator 'in' is currently only supported for "
			           "Range types", "Check if the right operand "
			           "is a valid range (e.g. start..end).");
		}
		case Lexer::TokenType::NOT_IN: {
			throwError("Operator '!in' is currently only supported for "
			           "Range types", "Check if the right operand "
			           "is a valid range (e.g. start..end).");
		}
		case Lexer::TokenType::PLUS: {
			// switch (left->classId) {
			// 	case DefaultClass::intClassId: {
			// 		switch (right->classId) {
			// 			case DefaultClass::intClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::I_CAL_I);
			// 				return;
			// 			}
			// 			case DefaultClass::floatClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::I_CAL_F);
			// 				return;
			// 			}
			// 		}
			// 		break;
			// 	}
			// 	case DefaultClass::floatClassId: {
			// 		switch (right->classId) {
			// 			case DefaultClass::intClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::F_CAL_I);
			// 				return;
			// 			}
			// 			case DefaultClass::floatClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::F_CAL_F);
			// 				return;
			// 			}
			// 		}
			// 		break;
			// 	}
			// }
			bytecodes.emplace_back(Autolang::Opcode::PLUS);
			return;
		}
		case Lexer::TokenType::MINUS: {
			// switch (left->classId) {
			// 	case DefaultClass::intClassId: {
			// 		switch (right->classId) {
			// 			case DefaultClass::intClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::I_MINUS_I);
			// 				return;
			// 			}
			// 			case DefaultClass::floatClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::I_MINUS_F);
			// 				return;
			// 			}
			// 		}
			// 		break;
			// 	}
			// 	case DefaultClass::floatClassId: {
			// 		switch (right->classId) {
			// 			case DefaultClass::intClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::F_MINUS_I);
			// 				return;
			// 			}
			// 			case DefaultClass::floatClassId: {
			// 				bytecodes.emplace_back(Autolang::Opcode::F_MINUS_F);
			// 				return;
			// 			}
			// 		}
			// 		break;
			// 	}
			// }
			bytecodes.emplace_back(Autolang::Opcode::MINUS);
			return;
		}
		case Lexer::TokenType::STAR:
			bytecodes.emplace_back(Autolang::Opcode::MUL);
			return;
		case Lexer::TokenType::SLASH:
			bytecodes.emplace_back(Autolang::Opcode::DIVIDE);
			return;
		case Lexer::TokenType::PERCENT:
			bytecodes.emplace_back(Autolang::Opcode::MOD);
			return;
		case Lexer::TokenType::AND:
			bytecodes.emplace_back(Autolang::Opcode::BITWISE_AND);
			return;
		case Lexer::TokenType::OR:
			bytecodes.emplace_back(Autolang::Opcode::BITWISE_OR);
			return;
		case Lexer::TokenType::NOTEQEQ:
			bytecodes.emplace_back(Autolang::Opcode::NOTEQ_POINTER);
			return;
		case Lexer::TokenType::EQEQEQ:
			bytecodes.emplace_back(Autolang::Opcode::EQUAL_POINTER);
			return;
		case Lexer::TokenType::NOTEQ:
			bytecodes.emplace_back(Autolang::Opcode::NOTEQ_VALUE);
			return;
		case Lexer::TokenType::EQEQ:
			bytecodes.emplace_back(Autolang::Opcode::EQUAL_VALUE);
			return;
		case Lexer::TokenType::LT:
			bytecodes.emplace_back(Autolang::Opcode::LESS_THAN);
			return;
		case Lexer::TokenType::GT:
			bytecodes.emplace_back(Autolang::Opcode::GREATER_THAN);
			return;
		case Lexer::TokenType::GTE:
			bytecodes.emplace_back(Autolang::Opcode::GREATER_THAN_EQ);
			return;
		case Lexer::TokenType::LTE:
			bytecodes.emplace_back(Autolang::Opcode::LESS_THAN_EQ);
			return;
		default:
			// std::cerr<<this<<'\n';
			throwError(std::string("Cannot find operator '") +
			           Lexer::Token(0, op).toString(context) +
			           "'", "The binary operator is unsupported or missing "
			           "bytecode implementation.");
	}
}

ExprNode *BinaryNode::copy(in_func) {
	auto newNode = context.binaryNodePool.push(
	    line, tokenIndex, contextCallClassId, op,
	    static_cast<HasClassIdNode *>(left->copy(in_data)),
	    static_cast<HasClassIdNode *>(right->copy(in_data)));
	newNode->copySpanFrom(this);
	return newNode;
}

} // namespace Autolang

#endif