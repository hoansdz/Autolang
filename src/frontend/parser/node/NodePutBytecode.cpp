#ifndef NODE_PUT_BYTECODE_CPP
#define NODE_PUT_BYTECODE_CPP

#include "frontend/parser/node/NodePutBytecode.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/node/CreateNode.hpp"

namespace Autolang {

void SkipNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	for (size_t i = context.tryScopes.size(); i > context.loopTryScope; --i) {
		switch (context.tryScopes[i - 1]) {
			case ParserContext::TryScope::CATCH:
				bytecodes.emplace_back(Opcode::REMOVE_TRY);
				break;
			case ParserContext::TryScope::FINALLY:
				bytecodes.emplace_back(Opcode::RUN_FINALLY);
				break;
			case ParserContext::TryScope::IN_FINALLY:
				bytecodes.emplace_back(Opcode::DROP_FINALLY_STATE);
				break;
		}
	}
	bytecodes.emplace_back(Opcode::JUMP);
	jumpBytePos = bytecodes.size() - context.currentBytecodePos;
	put_opcode_u32(bytecodes, 0);
}

void SkipNode::rewrite(in_func, uint8_t *bytecodes) {
	switch (type) {
		case Lexer::TokenType::CONTINUE:
			rewrite_opcode_u32(bytecodes, jumpBytePos, context.continuePos);
			break;
		case Lexer::TokenType::BREAK:
			rewrite_opcode_u32(bytecodes, jumpBytePos, context.breakPos);
			break;
		default:
			throwError("Invalid jump target type for skip node (expected 'continue' or 'break')", "Ensure 'continue' or 'break' statement is placed within a valid loop construct.");
	}
}

ExprNode *SkipNode::copy(in_func) {
	auto newNode = context.skipNodePool.push(type, line);
	newNode->copySpanFrom(this);
	return newNode;
}

void CanBreakContinueNode::rewrite(in_func, uint8_t *bytecodes) {
	uint32_t lastContinuePos = context.continuePos;
	uint32_t lastBreakPos = context.breakPos;
	context.continuePos = continuePos;
	context.breakPos = breakPos;
	body.rewrite(in_data, bytecodes);
	context.continuePos = lastContinuePos;
	context.breakPos = lastBreakPos;
}

void CanBreakContinueNode::putBody(in_func, std::vector<uint8_t> &bytecodes) {
	size_t lastLoopTryScope = context.loopTryScope;
	context.loopTryScope = context.tryScopes.size();
	body.putBytecodes(in_data, bytecodes);
	context.loopTryScope = lastLoopTryScope;
}

void WhileNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	BytecodePos startPos = bytecodes.size() - context.currentBytecodePos;

	if (condition->kind == NodeType::CONST_VAL) {
		// Is bool because optimize forbiddened others
		if (!static_cast<ConstValueNode *>(condition)->obj->b) {
			warning(in_data, "While command won't never be called here");
			return;
		}
		ParserContext::SaveMustReturnValueNode mustReturnGuard(context);
		putBody(in_data, bytecodes);
		continuePos = step.nodes.empty()
		                  ? startPos
		                  : bytecodes.size() - context.currentBytecodePos;
		step.putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(Opcode::JUMP);
		put_opcode_u32(bytecodes, startPos);
		breakPos = bytecodes.size() - context.currentBytecodePos;
		return;
	}

	condition->putBytecodes(in_data, bytecodes);
	bytecodes.emplace_back(Opcode::JUMP_IF_FALSE);
	size_t jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
	put_opcode_u32(bytecodes, 0);
	ParserContext::SaveMustReturnValueNode mustReturnGuard(context);
	putBody(in_data, bytecodes);
	continuePos = step.nodes.empty()
	                  ? startPos
	                  : bytecodes.size() - context.currentBytecodePos;
	step.putBytecodes(in_data, bytecodes);
	bytecodes.emplace_back(Opcode::JUMP);
	put_opcode_u32(bytecodes, startPos);
	rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
	                   jumpIfFalseByte,
	                   bytecodes.size() - context.currentBytecodePos);
	breakPos = bytecodes.size() - context.currentBytecodePos;
}

void ReturnNode::putOptimizedBytecodes(in_func, HasClassIdNode *value, 
                                       std::vector<uint8_t> &bytecodes) {
	if (value) {
		if (value->classId == DefaultClass::voidClassId) {
			value->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::RETURN);
			return;
		}
		switch (cannotReadInPlace(value) ? NodeType::UNKNOW : value->kind) {
			case NodeType::VAR: {
				auto node = static_cast<VarNode *>(value);
				if (node->declaration->isCapturedByClosure && !node->declaration->isGlobal) {
					break;
				}
				bytecodes.emplace_back(
				    node->declaration->isGlobal ? RETURN_GLOBAL : RETURN_LOCAL);
				put_opcode_u32(bytecodes, node->declaration->id);
				return;
			}
			case NodeType::CONST_VAL: {
				auto node = static_cast<ConstValueNode *>(value);
				bytecodes.emplace_back(RETURN_CONST);
				put_opcode_u32(bytecodes, node->id);
				return;
			}
			case NodeType::GET_PROP: {
				auto node = static_cast<GetPropNode *>(value);
				if (node->isStatic) {
					node->caller->putBytecodesIfMustBeCalled(in_data,
					                                         bytecodes);
					bytecodes.emplace_back(RETURN_GLOBAL);
					put_opcode_u32(bytecodes, node->declaration->id);
					return;
				}
				if (node->caller->kind != NodeType::VAR || node->classId == DefaultClass::functionClassId) {
					break;
				}
				auto caller = static_cast<VarNode *>(node->caller);
				bytecodes.emplace_back(caller->declaration->isGlobal
				                           ? RETURN_GLOBAL_MEMBER
				                           : RETURN_LOCAL_MEMBER);
				put_opcode_u32(bytecodes, caller->declaration->id);
				put_opcode_u32(bytecodes, node->declaration->id);
				return;
			}
			default:
				break;
		}
		value->putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(Opcode::RETURN_VALUE);
		return;
	}
	bytecodes.emplace_back(Opcode::RETURN);
}

void ReturnNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	putOptimizedBytecodes(in_data, value, bytecodes);
}

void ClassAccessNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	if (isUnit) {
		return;
	}
	throwCannotUseAsValue(in_data);
}

} // namespace Autolang

#endif