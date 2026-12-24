#ifndef RANGE_NODE_CPP
#define RANGE_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *RangeNode::resolve(in_func) {
	from = static_cast<HasClassIdNode *>(from->resolve(in_data));
	to = static_cast<HasClassIdNode *>(to->resolve(in_data));
	return this;
}

ExprNode *RangeNode::optimize(in_func) {
	from = static_cast<HasClassIdNode *>(from->optimize(in_data));
	if (from->kind == NodeType::CONST_VAL) {
		static_cast<ConstValueNode *>(from)->isLoadPrimary = true;
	}
	if (from->isNullable()) {
		throwError("Type mismatch: inferred type is " +
		           compile.classes[from->classId]->getName(compile) +
		           "? but Int was expected", "The 'from' bound of range expression (..) cannot be nullable. Ensure the start value is non-null Int or unwrap it using '!'.", "",
		    DiagnosticDetails::typeMismatch("Int",
		                                    compile.classes[from->classId]->getName(compile) + "?"));
	}
	to = static_cast<HasClassIdNode *>(to->optimize(in_data));
	if (to->kind == NodeType::CONST_VAL) {
		static_cast<ConstValueNode *>(to)->isLoadPrimary = true;
	}
	if (to->isNullable()) {
		throwError("Type mismatch: inferred type is " +
		           compile.classes[to->classId]->getName(compile) +
		           "? but Int was expected", "The 'to' bound of range expression (..) cannot be nullable. Ensure the end value is non-null Int or unwrap it using '!'.", "",
		    DiagnosticDetails::typeMismatch("Int",
		                                    compile.classes[to->classId]->getName(compile) + "?"));
	}

	auto valueClassDeclaration = context.classDeclarationAllocator.push();
	valueClassDeclaration->classId = DefaultClass::intClassId;
	valueClassDeclaration->baseClassLexerStringId =
	    context.createLexerStringIfNotExists(
	        compile.classes[DefaultClass::intClassId]->getName(compile));
	valueClassDeclaration->line = line;
	valueClassDeclaration->isGeneric = false;

	classDeclaration = context.classDeclarationAllocator.push();
	classDeclaration->baseClassLexerStringId = lexerIdArray;
	classDeclaration->inputClassId = std::vector{valueClassDeclaration};
	classDeclaration->line = line;
	classDeclaration->isGeneric = false;
	classDeclaration->template load<true, false, true>(in_data);
	classId = *classDeclaration->classId;

	return this;
}

void RangeNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	from->putBytecodes(in_data, bytecodes);
	to->putBytecodes(in_data, bytecodes);
	bytecodes.emplace_back(Opcode::CREATE_RANGE_ARRAY);
	put_opcode_u32(bytecodes, classId);
	bytecodes.emplace_back(lessThan ? 1 : 0);
}

void RangeNode::rewrite(in_func, uint8_t *bytecodes) {
	from->rewrite(in_data, bytecodes);
	to->rewrite(in_data, bytecodes);
}

ExprNode *RangeNode::copy(in_func) {
	auto newNode = context.rangeNode.push(
	    line, static_cast<HasClassIdNode *>(from->copy(in_data)),
	    static_cast<HasClassIdNode *>(to->copy(in_data)), lessThan);
	newNode->copySpanFrom(this);
	return newNode;
}

RangeNode::~RangeNode() {
	deleteNode(from);
	deleteNode(to);
}

} // namespace Autolang

#endif