#ifndef OPTIMIZE_NODE_CPP
#define OPTIMIZE_NODE_CPP

#include <charconv>
#include "shared/IntDivision.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/Node.hpp"
#include "frontend/parser/node/OptimizeNode.hpp"
#include "shared/AObject.hpp"
#include "shared/AString.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/CompiledProgram.hpp"

namespace Autolang {
ConstValueNode *toInt(in_func, ConstValueNode *value);
ConstValueNode *toFloat(in_func, ConstValueNode *value);
ConstValueNode *toBool(in_func, ConstValueNode *value);
ConstValueNode *toString(in_func, ConstValueNode *value);

static void prepareOperands(in_func, ConstValueNode *&left,
                            ConstValueNode *&right) {
	if (left->classId == Autolang::DefaultClass::boolClassId) {
		auto *operand = left;
		left = toInt(in_data, left);
		left->copySpanFrom(operand);
	}
	if (right->classId == Autolang::DefaultClass::boolClassId) {
		auto *operand = right;
		right = toInt(in_data, right);
		right->copySpanFrom(operand);
	}
}

inline void throwInvalidCompare(in_func, ConstValueNode *left,
                                ConstValueNode *right, const char *op) {
	throw ParserError(*left,
	                  std::string("Cannot apply operator '") + op +
	                      "' between '" + compile.classes[left->classId]->getName(compile) +
	                      "' and '" + compile.classes[right->classId]->getName(compile) +
	                      "'", "Ensure both operands are of compatible types for comparison.");
}

ConstValueNode *plus(in_func, ConstValueNode *left, ConstValueNode *right) {
	prepareOperands(in_data, left, right);

	switch (left->classId) {
		case Autolang::DefaultClass::charClassId: {
			switch (right->classId) {
				case Autolang::DefaultClass::charClassId:
					return context.constValuePool.push(
					    left->line,
					    AString::codePointToUtf8(static_cast<uint32_t>(left->chr)) +
					        AString::codePointToUtf8(static_cast<uint32_t>(right->chr)));
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<AChar>(left->chr + right->i));
				case Autolang::DefaultClass::stringClassId:
					return context.constValuePool.push(
					    left->line,
					    AString::codePointToUtf8(static_cast<uint32_t>(left->chr)) +
					        *static_cast<std::string *>(right->str));
				default:
					break;
			}
			break;
		}

		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i + right->i);
				case Autolang::DefaultClass::charClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<AChar>(left->i + right->chr));
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i + right->f);
				case Autolang::DefaultClass::stringClassId:
					return context.constValuePool.push(
					    left->line,
					    std::to_string(left->i) + *static_cast<std::string *>(right->str));
				default:
					break;
			}
			break;

		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f + right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f + right->f);
				case Autolang::DefaultClass::stringClassId:
					return context.constValuePool.push(
					    left->line,
					    std::to_string(left->f) + *static_cast<std::string *>(right->str));
				default:
					break;
			}
			break;

		case Autolang::DefaultClass::stringClassId: {
			std::string &strLeft = *static_cast<std::string *>(left->str);
			switch (right->classId) {
				case Autolang::DefaultClass::charClassId:
					return context.constValuePool.push(
					    left->line,
					    strLeft + AString::codePointToUtf8(static_cast<uint32_t>(right->chr)));
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(
					    left->line, strLeft + std::to_string(right->i));
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(
					    left->line, strLeft + std::to_string(right->f));
				case Autolang::DefaultClass::boolClassId:
					return context.constValuePool.push(
					    left->line, strLeft + (right->obj->b ? "true" : "false"));
				case Autolang::DefaultClass::stringClassId:
					return context.constValuePool.push(
					    left->line,
					    strLeft + *static_cast<std::string *>(right->str));
				case Autolang::DefaultClass::nullClassId:
					return context.constValuePool.push(
					    left->line, strLeft + "null");
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::nullClassId: {
			if (right->classId == Autolang::DefaultClass::stringClassId) {
				return context.constValuePool.push(
				    left->line,
				    "null" + *static_cast<std::string *>(right->str));
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			if (right->classId == Autolang::DefaultClass::stringClassId) {
				return context.constValuePool.push(
				    left->line,
				    (left->obj->b ? "true" : "false") + *static_cast<std::string *>(right->str));
			}
			break;
		}
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator + between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '+' must be numeric (Int, Float) or String types.");
}

ConstValueNode *minus(in_func, ConstValueNode *left, ConstValueNode *right) {
	prepareOperands(in_data, left, right);

	switch (left->classId) {
		case Autolang::DefaultClass::charClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::charClassId:
					return context.constValuePool.push(left->line,
					                                   static_cast<int64_t>(left->chr) - static_cast<int64_t>(right->chr));
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<AChar>(left->chr - right->i));
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i - right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i - right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f - right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f - right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator - between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '-' must be numeric types (Int or Float).");
}

ConstValueNode *mul(in_func, ConstValueNode *left, ConstValueNode *right) {
	prepareOperands(in_data, left, right);

	switch (left->classId) {
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i * right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i * right->f);
				case Autolang::DefaultClass::stringClassId: {
					std::string result = "";
					if (left->i > 0) {
						std::string &s = *static_cast<std::string *>(right->str);
						result.reserve(s.size() * left->i);
						for (int64_t k = 0; k < left->i; ++k) result += s;
					}
					return context.constValuePool.push(left->line, result);
				}
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f * right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f * right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::stringClassId:
			if (right->classId == Autolang::DefaultClass::intClassId) {
				std::string result = "";
				if (right->i > 0) {
					std::string &s = *static_cast<std::string *>(left->str);
					result.reserve(s.size() * right->i);
					for (int64_t k = 0; k < right->i; ++k) result += s;
				}
				return context.constValuePool.push(left->line, result);
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator * between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '*' must be numeric types (Int, Float) or String with Int.");
}

ConstValueNode *divide(in_func, ConstValueNode *left, ConstValueNode *right) {
	prepareOperands(in_data, left, right);

	if (right->classId == Autolang::DefaultClass::intClassId && right->i == 0) {
		throw ParserError(*right, "Division by zero", "Cannot divide a number by zero. Ensure the divisor expression evaluates to a non-zero value.");
	}
	if (right->classId == Autolang::DefaultClass::floatClassId &&
	    right->f == 0.0) {
		throw ParserError(*right, "Division by zero", "Cannot divide a number by zero. Ensure the divisor expression evaluates to a non-zero value.");
	}

	switch (left->classId) {
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   divideInt(left->i, right->i));
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i / right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f / right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f / right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator / between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '/' must be numeric types (Int or Float).");
}

ConstValueNode *mod(in_func, ConstValueNode *left, ConstValueNode *right) {
	if (right->classId == Autolang::DefaultClass::intClassId && right->i == 0) {
		throw ParserError(*right, "Modulo by zero", "Cannot compute modulo with zero divisor. Ensure the divisor expression evaluates to a non-zero value.");
	}
	if (right->classId == Autolang::DefaultClass::floatClassId &&
	    right->f == 0.0) {
		throw ParserError(*right, "Modulo by zero", "Cannot compute modulo with zero divisor. Ensure the divisor expression evaluates to a non-zero value.");
	}

	switch (left->classId) {
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   remainderInt(left->i, right->i));
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<double>(std::fmod(left->i, right->f)));
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<double>(std::fmod(left->f, right->i)));
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(
					    left->line,
					    static_cast<double>(std::fmod(left->f, right->f)));
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator % between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '%' must be numeric types (Int or Float).");
}

ConstValueNode *bitwise_and(in_func, ConstValueNode *left,
                            ConstValueNode *right) {
	if (left->classId == Autolang::DefaultClass::intClassId &&
	    right->classId == Autolang::DefaultClass::intClassId) {
		return context.constValuePool.push(left->line, left->i & right->i);
	}
	throw ParserError(*left, "Invalid types for operator & between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of bitwise '&' must be integer types (Int).");
}

ConstValueNode *bitwise_or(in_func, ConstValueNode *left,
                           ConstValueNode *right) {
	if (left->classId == Autolang::DefaultClass::intClassId &&
	    right->classId == Autolang::DefaultClass::intClassId) {
		return context.constValuePool.push(left->line, left->i | right->i);
	}
	throw ParserError(*left, "Invalid types for operator | between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of bitwise '|' must be integer types (Int).");
}

ConstValueNode *op_eqeq(in_func, ConstValueNode *left, ConstValueNode *right) {
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId: {
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr == right->chr);
			}
			throwInvalidCompare(in_data, left, right, "==");
		}
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i == right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i == right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f == right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f == right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::boolClassId: {
			if (right->classId == Autolang::DefaultClass::boolClassId) {
				return context.constValuePool.push(
				    left->line, left->obj->b == right->obj->b);
			}
			throwInvalidCompare(in_data, left, right, "==");
		}
		case Autolang::DefaultClass::stringClassId: {
			if (right->classId == Autolang::DefaultClass::stringClassId) {
				return context.constValuePool.push(
				    left->line, *static_cast<std::string *>(left->str) ==
				                    *static_cast<std::string *>(right->str));
			}
		}
		default:
			break;
	}

	if (left->classId == right->classId &&
	    compile.classes[left->classId]->classFlags &
	        ClassFlags::CLASS_IS_ENUM) {
		// So doi tuong enum (moi lan truy cap la mot ban sao nut mang cung obj)
		return context.constValuePool.push(left->line, left->obj == right->obj);
	}

	throw ParserError(*left, "Invalid types for operator == between '" +
	                                  compile.classes[left->classId]->getName(compile) +
	                                  "' and '" +
	                                  compile.classes[right->classId]->getName(compile) +
	                                  "'", "Ensure both operands of '==' have compatible types for comparison.");
}

ConstValueNode *op_not_eq(in_func, ConstValueNode *left,
                          ConstValueNode *right) {
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId: {
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr != right->chr);
			}
			throwInvalidCompare(in_data, left, right, "!=");
		}
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i != right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i != right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f != right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f != right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::boolClassId: {
			if (right->classId == Autolang::DefaultClass::boolClassId) {
				return context.constValuePool.push(
				    left->line, left->obj->b != right->obj->b);
			}
			throwInvalidCompare(in_data, left, right, "!=");
		}
		case Autolang::DefaultClass::stringClassId: {
			if (right->classId == Autolang::DefaultClass::stringClassId) {
				return context.constValuePool.push(
				    left->line, *static_cast<std::string *>(left->str) !=
				                    *static_cast<std::string *>(right->str));
			}
		}
		default:
			break;
	}

	if (left->classId == right->classId &&
	    compile.classes[left->classId]->classFlags &
	        ClassFlags::CLASS_IS_ENUM) {
		// So doi tuong enum (moi lan truy cap la mot ban sao nut mang cung obj)
		return context.constValuePool.push(left->line, left->obj != right->obj);
	}

	throw ParserError(*left, "Invalid types for operator != between '" +
	                                  compile.classes[left->classId]->getName(compile) +
	                                  "' and '" +
	                                  compile.classes[right->classId]->getName(compile) +
	                                  "'", "Ensure both operands of '!=' have compatible types for comparison.");
}

ConstValueNode *op_greater_than(in_func, ConstValueNode *left,
                                ConstValueNode *right) {
	prepareOperands(in_data, left, right);
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId:
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr > right->chr);
			}
			break;
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i > right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i > right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f > right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f > right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator > between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '>' must be numeric types (Int or Float).");
}

ConstValueNode *op_less_than(in_func, ConstValueNode *left,
                             ConstValueNode *right) {
	prepareOperands(in_data, left, right);
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId:
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr < right->chr);
			}
			break;
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i < right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i < right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f < right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f < right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator < between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '<' must be numeric types (Int or Float).");
}

ConstValueNode *op_greater_than_eq(in_func, ConstValueNode *left,
                                   ConstValueNode *right) {
	prepareOperands(in_data, left, right);
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId:
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr >= right->chr);
			}
			break;
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i >= right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i >= right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f >= right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f >= right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator >= between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '>=' must be numeric types (Int or Float).");
}

ConstValueNode *op_less_than_eq(in_func, ConstValueNode *left,
                                ConstValueNode *right) {
	prepareOperands(in_data, left, right);
	switch (left->classId) {
		case Autolang::DefaultClass::charClassId:
			if (right->classId == Autolang::DefaultClass::charClassId) {
				return context.constValuePool.push(left->line,
				                                   left->chr <= right->chr);
			}
			break;
		case Autolang::DefaultClass::intClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->i <= right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->i <= right->f);
				default:
					break;
			}
			break;
		case Autolang::DefaultClass::floatClassId:
			switch (right->classId) {
				case Autolang::DefaultClass::intClassId:
					return context.constValuePool.push(left->line,
					                                   left->f <= right->i);
				case Autolang::DefaultClass::floatClassId:
					return context.constValuePool.push(left->line,
					                                   left->f <= right->f);
				default:
					break;
			}
			break;
		default:
			break;
	}
	throw ParserError(*left, "Invalid types for operator <= between '" + compile.classes[left->classId]->getName(compile) + "' and '" + compile.classes[right->classId]->getName(compile) + "'", "Operands of '<=' must be numeric types (Int or Float).");
}

ConstValueNode *toInt(in_func, ConstValueNode *value) {
	switch (value->classId) {
		case Autolang::DefaultClass::intClassId:
			return value;

		case Autolang::DefaultClass::charClassId:
			return context.constValuePool.push(value->line, static_cast<int64_t>(value->chr));

		case Autolang::DefaultClass::floatClassId:
			return context.constValuePool.push(value->line,
			                                   static_cast<int64_t>(value->f));

		case Autolang::DefaultClass::boolClassId:
			return context.constValuePool.push(
			    value->line, static_cast<int64_t>(value->obj->b));

		default:
			break;
	}
	throw ParserError(*value, "Cannot convert '" + compile.classes[value->classId]->getName(compile) + "' to Int", "Ensure expression evaluates to a numeric type convertible to Int.");
}

ConstValueNode *toFloat(in_func, ConstValueNode *value) {
	switch (value->classId) {
		case Autolang::DefaultClass::intClassId:
			return context.constValuePool.push(value->line,
			                                   static_cast<double>(value->i));

		case Autolang::DefaultClass::floatClassId:
			return value;

		case Autolang::DefaultClass::boolClassId:
			return context.constValuePool.push(
			    value->line, static_cast<double>(value->obj->b));

		default:
			break;
	}
	throw ParserError(*value, "Cannot convert '" + compile.classes[value->classId]->getName(compile) + "' to Float", "Ensure expression evaluates to a numeric type convertible to Float.");
}

ConstValueNode *toBool(in_func, ConstValueNode *value) {
	switch (value->classId) {
		case Autolang::DefaultClass::intClassId:
			return context.constValuePool.push(value->line, value->i != 0);

		case Autolang::DefaultClass::floatClassId:
			return context.constValuePool.push(value->line, value->f != 0);

		case Autolang::DefaultClass::boolClassId:
			return value;

		default:
			break;
	}
	throw ParserError(*value, "Cannot convert '" + compile.classes[value->classId]->getName(compile) + "' to Bool", "Ensure expression evaluates to a type convertible to Bool.");
}

ConstValueNode *toString(in_func, ConstValueNode *value) {
	switch (value->classId) {
		case Autolang::DefaultClass::intClassId:
			return context.constValuePool.push(value->line,
			                                   std::to_string(value->i));

		case Autolang::DefaultClass::charClassId:
			return context.constValuePool.push(
			    value->line,
			    AString::codePointToUtf8(static_cast<uint32_t>(value->chr)));

		case Autolang::DefaultClass::floatClassId:
			return context.constValuePool.push(value->line,
			                                   std::to_string(value->f));

		case Autolang::DefaultClass::boolClassId:
			return context.constValuePool.push(
			    value->line, value->obj->b ? "true" : "false");

		case Autolang::DefaultClass::stringClassId:
			return value;

		default:
			break;
	}
	throw ParserError(*value, "Cannot convert '" + compile.classes[value->classId]->getName(compile) + "' to String", "Ensure expression evaluates to a type convertible to String.");
}

} // namespace Autolang

#endif
