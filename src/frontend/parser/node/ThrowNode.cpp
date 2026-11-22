#ifndef THROW_NODE_CPP
#define THROW_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *ThrowNode::resolve(in_func) {
	value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	return this;
}

ExprNode *ThrowNode::optimize(in_func) {
	value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	switch (value->kind) {
		case NodeType::CLASS_ACCESS:
			throwError("Expression in throw statement must produce a value", "Class reference cannot be thrown directly. Instantiate the exception object (e.g. `throw Exception(...)`).");
		default: {
			if (value->isNullable()) {
				throwError("Cannot throw nullable expression", "Ensure the expression evaluated in the throw statement is non-nullable or explicitly unwrap it using '!' or null check.");
			}
			auto valueClass = compile.classes[value->classId];
			if (!(value->classId == DefaultClass::exceptionClassId ||
			      valueClass->inheritance.get(
			          DefaultClass::exceptionClassId))) {
				throwError("Thrown expression must be an Exception (got '" +
				           valueClass->getName(compile) +
				           "')", "Ensure the thrown value inherits from Exception or is an instance of Exception.");
			}
		}
	}
	return this;
}

void ThrowNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	value->putBytecodes(in_data, bytecodes);
	bytecodes.emplace_back(Opcode::THROW_EXCEPTION);
}

void ThrowNode::rewrite(in_func, uint8_t *bytecodes) {}

ExprNode *ThrowNode::copy(in_func) {
	auto newNode = context.throwPool.push(
	    line, static_cast<HasClassIdNode *>(value->copy(in_data)));
	newNode->copySpanFrom(this);
	return newNode;
}

ThrowNode::~ThrowNode() { deleteNode(value); }

} // namespace Autolang

#endif