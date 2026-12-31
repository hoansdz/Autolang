#ifndef CREATE_MAP_NODE_CPP
#define CREATE_MAP_NODE_CPP

#include "CollectionTypeInference.hpp"

namespace Autolang {

namespace {
constexpr CollectionInference::ElementInferenceOptions kMapKeyOpts{
    "Map", "key", "Keys", "Map<K?, V>", false, false};
constexpr CollectionInference::ElementInferenceOptions kMapValueOpts{
    "Map", "value", "Values", "Map<K, V?>", false, true};
} // namespace

ExprNode *CreateMapNode::resolve(in_func) {
	for (auto &[key, value] : values) {
		key = static_cast<HasClassIdNode *>(key->resolve(in_data));
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	}
	return this;
}

ExprNode *CreateMapNode::optimize(in_func) {
	bool needsInference = false;
	ClassId targetExpectedId =
	    CollectionInference::resolveCollectionTargetClassId(
	        in_data, this, DefaultClass::mapClassId, "Map", "a Map<K, V>",
	        needsInference);
	if (needsInference) {
		optimizeAndInferenceType(in_data);
		CollectionInference::validateTargetCollectionType(
		    in_data, this, targetExpectedId, "Map");
		return this;
	}
	auto classInfo = context.classInfo[classId];
	auto keyGenericType = classInfo->genericTypeId[0];
	auto valueGenericType = classInfo->genericTypeId[1];
	auto keyMustBeClassId = *keyGenericType->classId;
	auto valueMustBeClassId = *valueGenericType->classId;
	for (auto &[key, value] : values) {
		CollectionInference::validateAndCastExplicitElement(
		    in_data, key, keyMustBeClassId, keyGenericType->nullable,
		    kMapKeyOpts);
		CollectionInference::validateAndCastExplicitElement(
		    in_data, value, valueMustBeClassId, valueGenericType->nullable,
		    kMapValueOpts);
	}
	return this;
}

void CreateMapNode::optimizeAndInferenceType(in_func) {
	if (values.empty()) {
		if (canSkipFindType)
			return;
		throwError(
		    "Cannot infer key/value type for Map initialization",
		    "Provide an explicit type annotation or add typed entries to the "
		    "Map.");
		return;
	}
	CollectionInference::InferredElementType keyState;
	CollectionInference::InferredElementType valueState;

	for (auto &[key, value] : values) {
		CollectionInference::optimizeAndInferElement(
		    in_data, key, line, keyState, kMapKeyOpts);
		CollectionInference::optimizeAndInferElement(
		    in_data, value, line, valueState, kMapValueOpts);
	}

	if (!keyState.classId || !valueState.classId) {
		throwError(
		    "Cannot infer key/value type for Map initialization",
		    "Provide an explicit type annotation or add typed entries to the "
		    "Map.");
		return;
	}

	if (keyState.mustReload) {
		for (auto &[key, value] : values) {
			// 'null' stays null, only an empty literal takes the type
			CollectionInference::reloadInferredElement(in_data, key, keyState,
			                                           true);
		}
	}

	if (valueState.mustReload) {
		for (auto &[key, value] : values) {
			// 'null' stays null, only an empty literal takes the type
			CollectionInference::reloadInferredElement(in_data, value,
			                                           valueState, true);
		}
	}

	bool nullableKey = false;
	bool nullableValue = false;
	for (auto &[key, value] : values) {
		nullableKey = nullableKey || isNullableElement(key);
		nullableValue = nullableValue || isNullableElement(value);
	}
	auto *keyClassDeclaration = CollectionInference::finalizeElementDeclaration(
	    in_data, keyState.declaration, *keyState.classId, nullableKey);
	auto *valueClassDeclaration =
	    CollectionInference::finalizeElementDeclaration(
	        in_data, valueState.declaration, *valueState.classId,
	        nullableValue);
	CollectionInference::buildGenericCollectionClass(
	    in_data, this, lexerIdMap,
	    std::vector{keyClassDeclaration, valueClassDeclaration});
}

void CreateMapNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	auto classInfo = context.classInfo[classId];
	for (auto it = values.rbegin(); it != values.rend(); ++it) {
		if (classInfo->genericTypeId[0]->nullable)
			acceptNull(it->first);
		if (classInfo->genericTypeId[1]->nullable)
			acceptNull(it->second);
		it->first->putBytecodes(in_data, bytecodes);
		it->second->putBytecodes(in_data, bytecodes);
	}
	auto keyId = *classInfo->genericTypeId[0]->classId;
	bytecodes.emplace_back(Opcode::CREATE_MAP_OBJECT);
	put_opcode_u32(bytecodes, classId);
	if (classInfo->genericTypeId[0]->nullable) {
		put_opcode_u32(bytecodes, DefaultClass::anyClassId);
	} else {
		put_opcode_u32(bytecodes, keyId);
	}
	put_opcode_u32(bytecodes, values.size());
}

void CreateMapNode::rewrite(in_func, uint8_t *bytecodes) {
	for (auto &[key, value] : values) {
		key->rewrite(in_data, bytecodes);
		value->rewrite(in_data, bytecodes);
	}
}

ExprNode *CreateMapNode::copy(in_func) {
	auto *newNode = context.createMapPool.push(
	    line, nullptr,
	    std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>>());
	newNode->copySpanFrom(this);
	newNode->canSkipFindType = canSkipFindType;
	for (auto &[key, value] : values) {
		newNode->values.push_back(std::make_pair(
		    static_cast<HasClassIdNode *>(key->copy(in_data)),
		    static_cast<HasClassIdNode *>(value->copy(in_data))));
	}
	CollectionInference::copyCollectionClassId(in_data, classDeclaration,
	                                           newNode);
	return newNode;
}

CreateMapNode::~CreateMapNode() {}

} // namespace Autolang

#endif
