#ifndef NULL_COALESCING_NODE_CPP
#define NULL_COALESCING_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *NullCoalescingNode::resolve(in_func) {
	left = static_cast<HasClassIdNode *>(left->resolve(in_data));
	right = static_cast<HasClassIdNode *>(right->resolve(in_data));
	switch (left->kind) {
		case NodeType::CONST_VAL: {
			if (left->classId == DefaultClass::nullClassId) {
				warning(in_data, "Left expression will never be used");
				auto result = right;
				right = nullptr;
				ExprNode::deleteNode(this);
				return result;
			}
			warning(in_data, "Right expression will never be used");
			auto result = left;
			left = nullptr;
			ExprNode::deleteNode(this);
			return result;
		}
		default:
			break;
	}
	// If an expression is expicitly marked non-nullable (via '!'),
	// It guaranteed by language semantics to never produce null.
	// Unknown case are treated as nullable at resolve time
	// Example: in `if (a != null) { a ?? b }`, a is still considered nullable
	// in resolve.
	if (!left->isNullable()) {
		warning(in_data, "Right expression will never be used");
		auto result = left;
		left = nullptr;
		ExprNode::deleteNode(this);
		return result;
	}
	return this;
}

ExprNode *NullCoalescingNode::optimize(in_func) {
	left = static_cast<HasClassIdNode *>(left->optimize(in_data));
	right = static_cast<HasClassIdNode *>(right->optimize(in_data));
	if (!left->isNullable()) {
		warning(in_data, "Right expression won't never be used");
	} else {
		if (left->classId == DefaultClass::nullClassId) {
			warning(in_data, "Left expression won't never be used");
			ExprNode::deleteNode(left);
			left = nullptr;
			classId = right->classId;
			return this;
		}
	}
	classId = left->classId;
	classDeclaration = left->classDeclaration;
	bool rightEndsEarly = (right->kind == NodeType::SKIP || right->kind == NodeType::RET || right->kind == NodeType::THROW);
	if (!rightEndsEarly && right->kind == NodeType::BLOCK) {
		auto block = static_cast<BlockNode *>(right);
		if (!block->nodes.empty() && block->nodes.back()) {
			auto lastKind = block->nodes.back()->kind;
			rightEndsEarly = (lastKind == NodeType::SKIP || lastKind == NodeType::RET || lastKind == NodeType::THROW);
		}
	}
	if (!rightEndsEarly && left->classId != right->classId) {
		ClassId commonId = ExprNode::getCommonSuperType(in_data, left->classId, right->classId);
		if (commonId == DefaultClass::anyClassId && left->classId != DefaultClass::anyClassId && right->classId != DefaultClass::anyClassId) {
			throwError("Left and right operands of null coalescing operator (??) must be of compatible types (got '" +
			           compile.classes[left->classId]->getName(compile) + "' and '" +
			           compile.classes[right->classId]->getName(compile) +
			           "')", "Ensure both operands of '??' evaluate to compatible types, or explicitly cast one operand to match.");
		}
		classId = commonId;
		classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, commonId, line, rightEndsEarly ? false : right->isNullable());
	}
	nullable = rightEndsEarly ? false : right->isNullable();
	return this;
}

void NullCoalescingNode::putBytecodes(in_func,
                                      std::vector<uint8_t> &bytecodes) {
										loadOpcodeLine(in_data, bytecodes);
	if (!left) {
		right->putBytecodes(in_data, bytecodes);
		return;
	}
	auto lastJumpIfNullNode = context.jumpIfNullNode;
	context.jumpIfNullNode = this;
	if (left->kind == NodeType::OPTIONAL_ACCESS) {
		static_cast<OptionalAccessNode *>(left)->value->putBytecodes(in_data,
		                                                             bytecodes);
	} else {
		left->putBytecodes(in_data, bytecodes);
	}
	bool isLeftVoid = (left->classId == DefaultClass::voidClassId);
	uint32_t rCheckAndJumpPos = 0;
	if (!isLeftVoid) {
		bytecodes.emplace_back(Opcode::JUMP_AND_DELETE_IF_NULL);
		rCheckAndJumpPos = bytecodes.size() - context.currentBytecodePos;
		put_opcode_u32(bytecodes, 0);
	}
	bytecodes.emplace_back(Opcode::JUMP);
	uint32_t rJumpIfNonNullPos = bytecodes.size() - context.currentBytecodePos;
	put_opcode_u32(bytecodes, 0);
	jumpIfNullPos = bytecodes.size() - context.currentBytecodePos;
	context.jumpIfNullNode = lastJumpIfNullNode;
	if (right->kind == NodeType::BLOCK) {
		auto block = static_cast<BlockNode *>(right);
		bool rightEndsEarly = false;
		if (!block->nodes.empty() && block->nodes.back()) {
			auto lastKind = block->nodes.back()->kind;
			rightEndsEarly = (lastKind == NodeType::SKIP || lastKind == NodeType::RET || lastKind == NodeType::THROW);
		}
		if (rightEndsEarly) {
			block->putBytecodes(in_data, bytecodes);
		} else {
			for (size_t idx = 0; idx < block->nodes.size(); ++idx) {
				if (!block->nodes[idx]) continue;
				if (idx + 1 < block->nodes.size()) {
					block->nodes[idx]->putBytecodesIfMustBeCalled(in_data, bytecodes);
				} else {
					block->nodes[idx]->putBytecodes(in_data, bytecodes);
				}
			}
		}
	} else {
		right->putBytecodes(in_data, bytecodes);
	}

	if (!isLeftVoid) {
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
		                   rCheckAndJumpPos, jumpIfNullPos);
	}
	rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
	                   rJumpIfNonNullPos,
	                   bytecodes.size() - context.currentBytecodePos);
}

void NullCoalescingNode::rewrite(in_func, uint8_t *bytecodes) {
	if (!left) {
		right->rewrite(in_data, bytecodes);
		return;
	}
	auto lastJumpIfNullNode = context.jumpIfNullNode;
	context.jumpIfNullNode = this;
	if (left->kind == NodeType::OPTIONAL_ACCESS) {
		static_cast<OptionalAccessNode *>(left)->value->rewrite(in_data,
		                                                        bytecodes);
	} else {
		left->rewrite(in_data, bytecodes);
	}
	context.jumpIfNullNode = lastJumpIfNullNode;
	right->rewrite(in_data, bytecodes);
}

ExprNode *NullCoalescingNode::copy(in_func) {
	auto newNode = context.nullCoalescingPool.push(
	    line, static_cast<HasClassIdNode *>(left->copy(in_data)),
	    static_cast<HasClassIdNode *>(right->copy(in_data)));
	newNode->copySpanFrom(this);
	return newNode;
}

NullCoalescingNode::~NullCoalescingNode() {
	deleteNode(left);
	deleteNode(right);
}

} // namespace Autolang

#endif