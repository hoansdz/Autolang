#ifndef UNARY_NODE_CPP
#define UNARY_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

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
	switch (value->kind) {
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

void UnaryNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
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

UnaryNode::~UnaryNode() { deleteNode(value); }

} // namespace Autolang

#endif