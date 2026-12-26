#ifndef OPTIONAL_ACCESS_NODE_CPP
#define OPTIONAL_ACCESS_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *OptionalAccessNode::resolve(in_func) {
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	// switch (value->kind) {
	// 	case NodeType::VAR:
	// 	case NodeType::CONST_VAL:
	// 		return this;
	// 	default:
	// 		break;
	// };
	return this;
}

ExprNode *OptionalAccessNode::optimize(in_func) {
	value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	classId = value->classId;
	if (isForceNonNull) {
		nullable = false;
		classDeclaration = value->classDeclaration;
		if (classDeclaration && classDeclaration->nullable) {
			auto *cloned = context.classDeclarationAllocator.push();
			*cloned = *classDeclaration;
			cloned->nullable = false;
			classDeclaration = cloned;
		}
		return this;
	}
	nullable = value->isNullable();
	return this;
}

void OptionalAccessNode::putBytecodes(in_func,
                                      std::vector<uint8_t> &bytecodes) {
										loadOpcodeLine(in_data, bytecodes);
	auto lastJumpIfNullNode = context.jumpIfNullNode;
	context.jumpIfNullNode = this;
	value->putBytecodes(in_data, bytecodes);
	context.jumpIfNullNode = lastJumpIfNullNode;

	jumpIfNullPos = bytecodes.size() - context.currentBytecodePos;
	if (isForceNonNull && classId != DefaultClass::voidClassId) {
		bytecodes.emplace_back(Opcode::CHECK_FORCE_NON_NULL);
	}
}

void OptionalAccessNode::rewrite(in_func, uint8_t *bytecodes) {
	auto lastJumpIfNullNode = context.jumpIfNullNode;
	context.jumpIfNullNode = this;
	value->rewrite(in_data, bytecodes);
	context.jumpIfNullNode = lastJumpIfNullNode;
}

ExprNode *OptionalAccessNode::copy(in_func) {
	auto newNode = context.optionalAccessNodePool.push(
	    line, static_cast<HasClassIdNode *>(value->copy(in_data)));
	newNode->copySpanFrom(this);
	newNode->isForceNonNull = isForceNonNull;
	return newNode;
}

OptionalAccessNode::~OptionalAccessNode() { ExprNode::deleteNode(value); }

} // namespace Autolang

#endif