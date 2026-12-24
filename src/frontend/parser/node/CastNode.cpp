#ifndef CAST_NODE_CPP
#define CAST_NODE_CPP

#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/CreateNode.hpp"
#include "frontend/parser/node/NodePutBytecode.hpp"

namespace Autolang {

ExprNode *CastNode::resolve(in_func) {
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	if (value->classId == classId) {
		switch (classId) {
			case Autolang::DefaultClass::intClassId:
			case Autolang::DefaultClass::charClassId:
			case Autolang::DefaultClass::floatClassId: {
				break;
			}
			default: {
				auto result = value;
				value = nullptr;
				ExprNode::deleteNode(this);
				return result;
			}
		}
	}
	if (classId == DefaultClass::anyClassId) {
		return this;
	}
	try {
		switch (value->kind) {
			case NodeType::CONST_VAL: {
				auto node = static_cast<ConstValueNode *>(value);
				switch (classId) {
					case Autolang::DefaultClass::intClassId: {
						auto result = toInt(in_data, node);
						if (result) result->copySpanFrom(this->col > 0 ? static_cast<const ExprNode *>(this) : node);
						value = nullptr;
						ExprNode::deleteNode(this);
						return result;
					}
					case Autolang::DefaultClass::floatClassId: {
						auto result = toFloat(in_data, node);
						if (result) result->copySpanFrom(this->col > 0 ? static_cast<const ExprNode *>(this) : node);
						value = nullptr;
						ExprNode::deleteNode(this);
						return result;
					}
					case Autolang::DefaultClass::boolClassId: {
						auto result = toBool(in_data, node);
						if (result) result->copySpanFrom(this->col > 0 ? static_cast<const ExprNode *>(this) : node);
						value = nullptr;
						ExprNode::deleteNode(this);
						return result;
					}
					case Autolang::DefaultClass::charClassId: {
						if (node->classId == Autolang::DefaultClass::intClassId) {
							auto result = context.constValuePool.push(
							    node->line, static_cast<char32_t>(node->i));
							result->copySpanFrom(this->col > 0 ? static_cast<const ExprNode *>(this) : node);
							value = nullptr;
							ExprNode::deleteNode(this);
							return result;
						}
						break;
					}
					default:
						break;
				}
				throw std::runtime_error("");
			}
			case NodeType::CAST: {
				if (value->classId == classId) {
					auto result = value;
					value = nullptr;
					ExprNode::deleteNode(this);
					return result;
				}
				break;
			}
			default:
				break;
		}
	} catch (const std::runtime_error &err) {
		goto errCast;
	}
	return this;
errCast:;
	throwError("Cannot cast " + compile.classes[value->classId]->getName(compile) + " to " +
	           compile.classes[classId]->getName(compile) +
	           "", "Ensure the expression can be cast to the target type or use safe cast 'as?'.", "",
	    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
	                                    compile.classes[value->classId]->getName(compile)));
}

ExprNode *CastNode::optimize(in_func) {
	value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	if (value->classId == classId) {
		return this;
	}
	if (classId == DefaultClass::anyClassId) {
		return this;
	}
	switch (classId) {
		case Autolang::DefaultClass::intClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::floatClassId: {
					return this;
				}
				case Autolang::DefaultClass::boolClassId: {
					return this;
				}
				default: {
					goto errCast;
				}
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::floatClassId:
				case Autolang::DefaultClass::boolClassId: {
					return this;
				}
				default: {
					throwError("Cannot cast " +
					           compile.classes[value->classId]->getName(compile) + " to " +
					           compile.classes[classId]->getName(compile) +
					           "", "Only numeric or boolean types can be converted to Float.", "",
					    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
					                                    compile.classes[value->classId]->getName(compile)));
				}
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::floatClassId: {
					throwError(
					    "Type Error: Cannot cast Int/Float to Bool. Use "
					    "explicit comparison like 'value != 0' instead."
					    "", "Replace direct boolean cast with an explicit comparison expression.");
				}
				case Autolang::DefaultClass::boolClassId: {
					return this;
				}
				default: {
					throwError("Cannot cast " +
					           compile.classes[value->classId]->getName(compile) + " to " +
					           compile.classes[classId]->getName(compile) +
					           "", "Only compatible types can be converted to Bool.", "",
					    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
					                                    compile.classes[value->classId]->getName(compile)));
				}
			}
			break;
		}
		case Autolang::DefaultClass::charClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::charClassId: {
					return this;
				}
				default: {
					goto errCast;
				}
			}
			break;
		}
		default:
			// Extended class
			if (compile.classes[classId]->inheritance.get(value->classId) ||
			    compile.classes[value->classId]->inheritance.get(classId)) {
				return this;
			}
			throwError("Cannot cast " + compile.classes[value->classId]->getName(compile) +
			           " to " + compile.classes[classId]->getName(compile) +
			           "", "Class casting requires an inheritance hierarchy relationship between source and target classes.", "",
			    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
			                                    compile.classes[value->classId]->getName(compile)));
	}
errCast:;
	throwError("Cannot cast " + compile.classes[value->classId]->getName(compile) + " to " +
	           compile.classes[classId]->getName(compile) +
	           "", "Ensure source type is compatible with target cast type.", "",
	    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
	                                    compile.classes[value->classId]->getName(compile)));
}

void CastNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	value->putBytecodes(in_data, bytecodes);
	switch (classId) {
		case Autolang::DefaultClass::intClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId: {
					bytecodes.emplace_back(Opcode::TO_INT);
					return;
				}
				case Autolang::DefaultClass::floatClassId: {
					bytecodes.emplace_back(Opcode::FLOAT_TO_INT);
					return;
				}
				case Autolang::DefaultClass::boolClassId: {
					bytecodes.emplace_back(Opcode::BOOL_TO_INT);
					return;
				}
				default: {
					throwError("Internal Compiler Error: Unsupported source type for Int cast", "The source expression type cannot be converted to Int.");
				}
			}
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId: {
					bytecodes.emplace_back(Opcode::INT_TO_FLOAT);
					return;
				}
				case Autolang::DefaultClass::floatClassId: {
					bytecodes.emplace_back(Opcode::TO_FLOAT);
					return;
				}
				case Autolang::DefaultClass::boolClassId: {
					bytecodes.emplace_back(Opcode::BOOL_TO_FLOAT);
					return;
				}
				default: {
					throwError("Internal Compiler Error: Unsupported source type for Float cast", "The source expression type cannot be converted to Float.");
				}
			}
		}
		case Autolang::DefaultClass::charClassId: {
			switch (value->classId) {
				case Autolang::DefaultClass::intClassId:
				case Autolang::DefaultClass::charClassId: {
					bytecodes.emplace_back(Opcode::TO_CHAR);
					return;
				}
				default: {
					throwError("Internal Compiler Error: Unsupported source type for Char cast", "The source expression type cannot be converted to Char.");
				}
			}
		}
		default:
			// Extended class
			return;
	}
}

ExprNode *CastNode::copy(in_func) {
	auto newNode = context.castPool.push(
	    static_cast<HasClassIdNode *>(value->copy(in_data)), classId);
	newNode->copySpanFrom(this);
	return newNode;
}

CastNode::~CastNode() { deleteNode(value); }

ExprNode *RuntimeCastNode::resolve(in_func) {
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	return this;
}

ExprNode *RuntimeCastNode::optimize(in_func) {
	value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	if (value->classId >= compile.classes.size() || !compile.classes[value->classId] ||
	    classId >= compile.classes.size() || !compile.classes[classId]) {
		throwError("Cannot resolve type for runtime cast",
		           "Ensure both source and target types are valid classes.");
	}
	if (value->classId == classId ||
	    compile.classes[value->classId]->inheritance.get(classId)) {
		return this;
	}
	if (classId == DefaultClass::anyClassId ||
	    value->classId == DefaultClass::anyClassId ||
	    compile.classes[classId]->inheritance.get(value->classId)) {
		return this;
	}
	if (value->classId == DefaultClass::nullClassId && (isSafeCast || isTargetNullable || nullable)) {
		return this;
	}
	throwError("Cannot cast " + compile.classes[value->classId]->getName(compile) + " to " +
	           compile.classes[classId]->getName(compile) +
	           ": no inheritance relationship", "Runtime cast 'as' requires source and target types to share an inheritance relationship.", "",
	    DiagnosticDetails::typeMismatch(compile.classes[classId]->getName(compile),
	                                    compile.classes[value->classId]->getName(compile)));
}

void RuntimeCastNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	value->putBytecodes(in_data, bytecodes);
	if (value->classId >= compile.classes.size() || !compile.classes[value->classId] ||
	    classId >= compile.classes.size() || !compile.classes[classId]) {
		throwError("Cannot resolve type for runtime cast",
		           "Ensure both source and target types are valid classes.");
	}
	if (value->classId == classId ||
	    compile.classes[value->classId]->inheritance.get(classId) ||
	    classId == DefaultClass::anyClassId ||
	    (value->classId == DefaultClass::nullClassId && (isSafeCast || isTargetNullable || nullable))) {
		return;
	}
	if (isSafeCast) {
		bytecodes.emplace_back(Opcode::SAFE_CAST);
	} else if (isTargetNullable || nullable) {
		bytecodes.emplace_back(Opcode::UNSAFE_CAST_NULLABLE);
	} else {
		bytecodes.emplace_back(Opcode::UNSAFE_CAST);
	}
	put_opcode_u32(bytecodes, classId);
}

ExprNode *RuntimeCastNode::copy(in_func) {
	auto newNode = context.runtimeCastPool.push(
	    static_cast<HasClassIdNode *>(value->copy(in_data)), classId, isSafeCast, isTargetNullable);
	newNode->copySpanFrom(this);
	return newNode;
}

RuntimeCastNode::~RuntimeCastNode() { deleteNode(value); }

} // namespace Autolang
#endif