#ifndef WHEN_NODE_CPP
#define WHEN_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *WhenNode::resolve(in_func) {
	if (value)
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	if (ifNode) ifNode->resolve(in_data);
	return this;
}

ExprNode *WhenNode::optimize(in_func) {
	if (ifNode && isForceNonNull) {
		ifNode->isForceNonNull = true;
	}
	if (value) {
		value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	}
	if (ifNode) {
		if (classId != DefaultClass::nullClassId) {
			ifNode->classId = classId;
			if (classId == DefaultClass::functionClassId) {
				ifNode->classDeclaration = classDeclaration;
			}
			ifNode->nullable = nullable;
		}
		ifNode = static_cast<IfNode *>(ifNode->optimize(in_data));
		classId = ifNode->classId;
		nullable = ifNode->nullable;
		if (ifNode->classDeclaration) {
			classDeclaration = ifNode->classDeclaration;
		} else if (classId == DefaultClass::anyClassId || (!classDeclaration && classId != DefaultClass::nullClassId)) {
			classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, classId, line, nullable);
		}
	} else {
		// 'when' không có nhánh nào thì không sinh giá trị, giống khối rỗng
		classId = DefaultClass::voidClassId;
		nullable = false;
	}
	return this;
}

void WhenNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	if (value) value->putBytecodes(in_data, bytecodes);
	if (ifNode == nullptr)
		return;
	ifNode->putBytecodes(in_data, bytecodes);
}

void WhenNode::rewrite(in_func, uint8_t *bytecodes) {
	if (value)
		value->rewrite(in_data, bytecodes);
	if (ifNode == nullptr)
		return;
	ifNode->rewrite(in_data, bytecodes);
}

ExprNode *WhenNode::copy(in_func) {
	if (ifNode == nullptr)
		return this;
	auto newValue =
	    value ? static_cast<HasClassIdNode *>(value->copy(in_data)) : nullptr;
	auto newNode = context.whenNodePool.push(
	    line, newValue, static_cast<IfNode *>(ifNode->copy(in_data)));
	newNode->copySpanFrom(this);
	return newNode;
}

WhenNode::~WhenNode() {}

} // namespace Autolang

#endif