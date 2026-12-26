#ifndef NULL_COALESCING_NODE_CPP
#define NULL_COALESCING_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/IntrinsicFunctions.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

static ClassId getUntypedEmptyCollectionBase(HasClassIdNode *node) {
	if (!node || node->classDeclaration != nullptr) {
		return DefaultClass::nullClassId;
	}
	switch (node->kind) {
		case NodeType::CREATE_ARRAY: {
			auto *arr = static_cast<CreateArrayNode *>(node);
			if (arr->values.empty() && arr->classId == DefaultClass::nullClassId) {
				return DefaultClass::arrayClassId;
			}
			return DefaultClass::nullClassId;
		}
		case NodeType::CREATE_SET: {
			auto *set = static_cast<CreateSetNode *>(node);
			if (set->values.empty() && set->classId == DefaultClass::nullClassId) {
				return DefaultClass::setClassId;
			}
			return DefaultClass::nullClassId;
		}
		case NodeType::CREATE_MAP: {
			auto *map = static_cast<CreateMapNode *>(node);
			if (map->values.empty() && map->classId == DefaultClass::nullClassId) {
				return DefaultClass::mapClassId;
			}
			return DefaultClass::nullClassId;
		}
		case NodeType::CALL: {
			auto *call = static_cast<CallNode *>(node);
			if (!call->caller && !call->funcObject &&
			    !call->inputGenericArguments && call->arguments.empty()) {
				const auto *entry = findIntrinsicByLexerId(call->nameId);
				if (entry && (entry->elementFromArguments || entry->maxArgs == 0)) {
					if (entry->returnClass == "Array") {
						return DefaultClass::arrayClassId;
					}
					if (entry->returnClass == "Set") {
						return DefaultClass::setClassId;
					}
					if (entry->returnClass == "Map") {
						return DefaultClass::mapClassId;
					}
				}
			}
			return DefaultClass::nullClassId;
		}
		default:
			return DefaultClass::nullClassId;
	}
}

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
			if (right && right->kind == NodeType::CLASS_ACCESS) {
				right->optimize(in_data);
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
	// Block-like expressions only learn it in optimize, from their branches.
	bool isKnown = left->kind != NodeType::IF && left->kind != NodeType::WHEN &&
	               left->kind != NodeType::TRY_CATCH &&
	               left->kind != NodeType::NULL_COALESCING &&
	               left->kind != NodeType::BLOCK;
	// A nullable variable that is only smart cast here can hold null again
	// after a later assignment: optimize decides.
	if (left->kind == NodeType::VAR) {
		auto var = static_cast<VarNode *>(left);
		isKnown = var->isForceNonNull || !var->declaration ||
		          !var->declaration->declaredNullable;
	}
	if (isKnown && !left->isNullable()) {
		if (right && right->kind == NodeType::CLASS_ACCESS) {
			right->optimize(in_data);
		}
		warning(in_data, "Right expression will never be used");
		auto result = left;
		left = nullptr;
		ExprNode::deleteNode(this);
		return result;
	}
	return this;
}

ExprNode *NullCoalescingNode::optimize(in_func) {
	ClassId expectedClassId = this->classId;
	this->classId = DefaultClass::nullClassId;
	auto isUsableExpected = [&](ClassId cid) -> bool {
		return cid != DefaultClass::nullClassId &&
		       cid != DefaultClass::anyClassId &&
		       cid != DefaultClass::voidClassId &&
		       cid < compile.classes.size() && compile.classes[cid] != nullptr;
	};

	left = static_cast<HasClassIdNode *>(left->optimize(in_data));
	if (left->kind == NodeType::VAR) {
		auto var = static_cast<VarNode *>(left);
		if (isDeclaredNullableVar(var) || var->needsNullCheck())
			var->nullable = true;
	}
	// The value of a branch can be such a variable too
	bool leftNullable = left->isNullable();
	if (left->kind != NodeType::VAR && acceptNull(left))
		leftNullable = true;

	ClassId emptyCollBase = getUntypedEmptyCollectionBase(right);
	if (emptyCollBase != DefaultClass::nullClassId) {
		ClassId chosenClassId = DefaultClass::nullClassId;
		if (isUsableExpected(expectedClassId) &&
		    compile.classes[expectedClassId]->genericBaseClassId == emptyCollBase) {
			chosenClassId = expectedClassId;
		} else if (isUsableExpected(left->classId) &&
		           compile.classes[left->classId]->genericBaseClassId == emptyCollBase) {
			chosenClassId = left->classId;
		}
		if (chosenClassId != DefaultClass::nullClassId) {
			right->classId = chosenClassId;
		}
	} else if (right->kind == NodeType::NULL_COALESCING &&
	           right->classId == DefaultClass::nullClassId) {
		if (isUsableExpected(expectedClassId)) {
			right->classId = expectedClassId;
		} else if (isUsableExpected(left->classId)) {
			right->classId = left->classId;
		}
	}

	right = static_cast<HasClassIdNode *>(right->optimize(in_data));
	if (!leftNullable) {
		warning(in_data, "Right expression won't never be used");
	} else {
		if (left->classId == DefaultClass::nullClassId) {
			warning(in_data, "Left expression won't never be used");
			ExprNode::deleteNode(left);
			left = nullptr;
			classId = right->classId;
			classDeclaration = right->classDeclaration;
			nullable = right->isNullable();
			if (!classDeclaration && classId != DefaultClass::nullClassId &&
			    classId != DefaultClass::voidClassId) {
				classDeclaration = ExprNode::getOrCreateClassDeclaration(
				    in_data, classId, line, nullable);
			} else if (classDeclaration && classDeclaration->nullable != nullable) {
				auto *cloned = context.classDeclarationAllocator.push();
				*cloned = *classDeclaration;
				cloned->nullable = nullable;
				classDeclaration = cloned;
			}
			return this;
		}
	}
	classId = left->classId;
	classDeclaration = left->classDeclaration;
	bool rightEndsEarly = (right->kind == NodeType::SKIP || right->kind == NodeType::RET || right->isNeverReturns());
	if (!rightEndsEarly && right->kind == NodeType::BLOCK) {
		auto block = static_cast<BlockNode *>(right);
		if (!block->nodes.empty() && block->nodes.back()) {
			auto lastKind = block->nodes.back()->kind;
			rightEndsEarly = (lastKind == NodeType::SKIP || lastKind == NodeType::RET || block->nodes.back()->isNeverReturns());
		}
	}
	if ((left->classId == DefaultClass::voidClassId && !left->isNullable() && !left->isNeverReturns()) ||
	    (!rightEndsEarly && left->classId != right->classId &&
	     ((left->classId == DefaultClass::voidClassId && !left->isNeverReturns()) ||
	      (right->classId == DefaultClass::voidClassId && !right->isNeverReturns())))) {
		throwError("Left and right operands of null coalescing operator (??) must be of compatible types (got '" +
		           compile.classes[left->classId]->getName(compile) + "' and '" +
		           compile.classes[right->classId]->getName(compile) +
		           "')", "Ensure both operands of '??' evaluate to compatible value types.");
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
	nullable = leftNullable && !rightEndsEarly && right->isNullable();
	if (!classDeclaration && classId != DefaultClass::nullClassId &&
	    classId != DefaultClass::voidClassId) {
		classDeclaration = ExprNode::getOrCreateClassDeclaration(
		    in_data, classId, line, nullable);
	} else if (classDeclaration && classDeclaration->nullable != nullable) {
		auto *cloned = context.classDeclarationAllocator.push();
		*cloned = *classDeclaration;
		cloned->nullable = nullable;
		classDeclaration = cloned;
	}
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
	if (left->kind == NodeType::OPTIONAL_ACCESS &&
	    !static_cast<OptionalAccessNode *>(left)->isForceNonNull) {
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
	if (left->kind == NodeType::OPTIONAL_ACCESS &&
	    !static_cast<OptionalAccessNode *>(left)->isForceNonNull) {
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