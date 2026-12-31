#ifndef CREATE_ARRAY_NODE_CPP
#define CREATE_ARRAY_NODE_CPP

#include "CollectionTypeInference.hpp"

namespace Autolang {

namespace {
constexpr CollectionInference::ElementInferenceOptions kArrayElemOpts{
    "Array", "element", "Elements", "Array<T?>", true, true};
} // namespace

ExprNode *CreateArrayNode::resolve(in_func) {
	for (auto *&value : values) {
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	}
	return this;
}

ExprNode *CreateArrayNode::optimize(in_func) {
	bool needsInference = false;
	ClassId targetExpectedId =
	    CollectionInference::resolveCollectionTargetClassId(
	        in_data, this, DefaultClass::arrayClassId, "Array", "an Array<T>",
	        needsInference);
	if (needsInference) {
		optimizeAndInferenceType(in_data);
		CollectionInference::validateTargetCollectionType(
		    in_data, this, targetExpectedId, "Array");
		return this;
	}
	auto classInfo = context.classInfo[classId];
	auto genericType = classInfo->genericTypeId[0];
	auto valueMustBeClassId = *genericType->classId;
	for (auto *&value : values) {
		CollectionInference::validateAndCastExplicitElement(
		    in_data, value, valueMustBeClassId, genericType->nullable,
		    kArrayElemOpts);
	}
	return this;
}

void CreateArrayNode::optimizeAndInferenceType(in_func) {
	if (values.empty()) {
		if (canSkipFindType)
			return;
		auto *anyDecl = CollectionInference::createDefaultClassDecl(
		    in_data, DefaultClass::anyClassId, line);
		anyDecl->nullable = false;
		CollectionInference::buildGenericCollectionClass(
		    in_data, this, lexerIdArray, std::vector{anyDecl});
		return;
	}
	CollectionInference::InferredElementType valueState;
	for (auto *&value : values) {
		CollectionInference::optimizeAndInferElement(
		    in_data, value, line, valueState, kArrayElemOpts);
	}
	if (!valueState.classId) {
		throwError(
		    "Cannot infer element type for Array initialization",
		    "Provide an explicit type annotation or add typed elements to the "
		    "Array.");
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
	    in_data, this, lexerIdArray, std::vector{valueClassDeclaration});
}

void CreateArrayNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	auto classInfo = context.classInfo[classId];
	bool nullable = !classInfo->genericTypeId.empty() &&
	                classInfo->genericTypeId[0]->nullable;
	for (auto *value : values) {
		if (nullable)
			acceptNull(value);
		value->putBytecodes(in_data, bytecodes);
	}
	ClassId keyId = DefaultClass::anyClassId;
	if (!classInfo->genericTypeId.empty()) {
		if (classInfo->genericTypeId[0]->nullable) {
			keyId = DefaultClass::anyClassId;
		} else if (classInfo->genericTypeId[0]->classId) {
			keyId = *classInfo->genericTypeId[0]->classId;
		}
	}
	bytecodes.emplace_back(Opcode::CREATE_ARRAY_OBJECT);
	put_opcode_u32(bytecodes, classId);
	put_opcode_u32(bytecodes, keyId);
	put_opcode_u32(bytecodes, values.size());
}

void CreateArrayNode::rewrite(in_func, uint8_t *bytecodes) {
	for (auto *value : values) {
		value->rewrite(in_data, bytecodes);
	}
}

ExprNode *CreateArrayNode::copy(in_func) {
	auto *newNode = context.createArrayPool.push(
	    line, nullptr, std::vector<HasClassIdNode *>());
	newNode->copySpanFrom(this);
	for (auto *value : values) {
		newNode->values.push_back(
		    static_cast<HasClassIdNode *>(value->copy(in_data)));
	}
	CollectionInference::copyCollectionClassId(in_data, classDeclaration,
	                                           newNode);
	return newNode;
}

CreateArrayNode::~CreateArrayNode() {}

} // namespace Autolang

#endif
