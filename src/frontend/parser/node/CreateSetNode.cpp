#ifndef CREATE_SET_NODE_CPP
#define CREATE_SET_NODE_CPP

#include "CollectionTypeInference.hpp"

namespace Autolang {

namespace {
constexpr CollectionInference::ElementInferenceOptions kSetElemOpts{
    "Set", "element", "Elements", "Set<T?>", true, true};
} // namespace

ExprNode *CreateSetNode::resolve(in_func) {
	for (auto *&value : values) {
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	}
	return this;
}

ExprNode *CreateSetNode::optimize(in_func) {
	bool needsInference = false;
	ClassId targetExpectedId =
	    CollectionInference::resolveCollectionTargetClassId(
	        in_data, this, DefaultClass::setClassId, "Set", "a Set<T>",
	        needsInference);
	if (needsInference) {
		optimizeAndInferenceType(in_data);
		CollectionInference::validateTargetCollectionType(
		    in_data, this, targetExpectedId, "Set");
		return this;
	}
	auto classInfo = context.classInfo[classId];
	auto genericType = classInfo->genericTypeId[0];
	auto valueMustBeClassId = *genericType->classId;
	for (auto *&value : values) {
		CollectionInference::validateAndCastExplicitElement(
		    in_data, value, valueMustBeClassId, genericType->nullable,
		    kSetElemOpts);
	}
	return this;
}

void CreateSetNode::optimizeAndInferenceType(in_func) {
	if (values.empty()) {
		if (canSkipFindType)
			return;
		throwError(
		    "Cannot infer element type for Set initialization",
		    "Provide an explicit type annotation or add typed elements to the "
		    "Set.");
		return;
	}
	CollectionInference::InferredElementType valueState;
	for (auto *&value : values) {
		CollectionInference::optimizeAndInferElement(
		    in_data, value, line, valueState, kSetElemOpts);
	}
	if (!valueState.classId) {
		throwError(
		    "Cannot infer element type for Set initialization",
		    "Provide an explicit type annotation or add typed elements to the "
		    "Set.");
		return;
	}
	if (valueState.mustReload) {
		for (auto *&value : values) {
			CollectionInference::reloadInferredElement(in_data, value,
			                                           valueState, false);
		}
	}
	for (auto *value : values) {
		valueState.nullable = valueState.nullable || isNullableElement(value);
	}
	auto *valueClassDeclaration =
	    CollectionInference::finalizeElementDeclaration(
	        in_data, valueState.declaration, *valueState.classId,
	        valueState.nullable);
	CollectionInference::buildGenericCollectionClass(
	    in_data, this, lexerIdSet, std::vector{valueClassDeclaration});
}

void CreateSetNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	auto classInfo = context.classInfo[classId];
	for (auto *value : values) {
		if (classInfo->genericTypeId[0]->nullable)
			acceptNull(value);
		value->putBytecodes(in_data, bytecodes);
	}
	auto keyId = *classInfo->genericTypeId[0]->classId;
	bytecodes.emplace_back(Opcode::CREATE_SET_OBJECT);
	put_opcode_u32(bytecodes, classId);
	if (classInfo->genericTypeId[0]->nullable) {
		put_opcode_u32(bytecodes, DefaultClass::anyClassId);
	} else {
		put_opcode_u32(bytecodes, keyId);
	}
	put_opcode_u32(bytecodes, values.size());
}

void CreateSetNode::rewrite(in_func, uint8_t *bytecodes) {
	for (auto *value : values) {
		value->rewrite(in_data, bytecodes);
	}
}

ExprNode *CreateSetNode::copy(in_func) {
	auto *newNode = context.createSetPool.push(line, nullptr,
	                                           std::vector<HasClassIdNode *>());
	newNode->copySpanFrom(this);
	newNode->canSkipFindType = canSkipFindType;
	for (auto *value : values) {
		newNode->values.push_back(
		    static_cast<HasClassIdNode *>(value->copy(in_data)));
	}
	CollectionInference::copyCollectionClassId(in_data, classDeclaration,
	                                           newNode);
	return newNode;
}

CreateSetNode::~CreateSetNode() {}

} // namespace Autolang

#endif
