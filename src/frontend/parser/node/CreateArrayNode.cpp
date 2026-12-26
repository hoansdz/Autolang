#ifndef CREATE_ARRAY_NODE_CPP
#define CREATE_ARRAY_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/DefaultClass.hpp"

namespace Autolang {

ExprNode *CreateArrayNode::resolve(in_func) {
	for (auto *&value : values) {
		value = static_cast<HasClassIdNode *>(value->resolve(in_data));
	}
	return this;
}

ExprNode *CreateArrayNode::optimize(in_func) {
	if (classDeclaration) {
		if (!classDeclaration->classId.has_value()) {
			classDeclaration->template load<true>(in_data);
		}
		classId = *classDeclaration->classId;
	}
	ClassId targetExpectedId = classId;
	if (classId == DefaultClass::nullClassId ||
	    (!classDeclaration && compile.classes[classId]->genericBaseClassId != DefaultClass::arrayClassId)) {
		// throwError("Cannot infer element type for Array initialization", "		// Provide an explicit type annotation or add typed elements to the
		// Array.");
		optimizeAndInferenceType(in_data);
		if (targetExpectedId != DefaultClass::nullClassId && targetExpectedId != DefaultClass::anyClassId) {
			bool ok = (classId == targetExpectedId);
			if (!ok && targetExpectedId < compile.classes.size() && compile.classes[classId]) {
				ok = compile.classes[classId]->inheritance.get(targetExpectedId) ||
				     canImplicitConvert(in_data, targetExpectedId, this);
			}
			if (!ok) {
				throwError("Type mismatch: Expected " +
				           compile.classes[targetExpectedId]->getName(compile) +
				           " but '" +
				           compile.classes[classId]->getName(compile) +
				           "' found", "Ensure target variable type is compatible with Array.", "",
				    DiagnosticDetails::typeMismatch(compile.classes[targetExpectedId]->getName(compile),
				                                    compile.classes[classId]->getName(compile)));
			}
		}
		return this;
	}
	auto clazz = compile.classes[classId];
	auto classInfo = context.classInfo[classId];
	if (clazz->genericBaseClassId != DefaultClass::arrayClassId) {
		throwError("Type mismatch, expected Array<> but '" +
		           compile.classes[classId]->getName(compile) +
		           "' found", "Ensure target variable type is an Array<T> "
		           "instance.", "",
		    DiagnosticDetails::typeMismatch("Array<>",
		                                    compile.classes[classId]->getName(compile)));
	}
	auto genericType = classInfo->genericTypeId[0];
	auto valueMustBeClassId = *genericType->classId;
	for (auto *&value : values) {
		switch (value->kind) {
		case NodeType::CREATE_ARRAY:
			if (compile.classes[valueMustBeClassId]->genericBaseClassId == DefaultClass::arrayClassId) {
				static_cast<HasClassIdNode *>(value)->classId = valueMustBeClassId;
			}
			break;
		case NodeType::CREATE_SET:
			if (compile.classes[valueMustBeClassId]->genericBaseClassId == DefaultClass::setClassId) {
				static_cast<HasClassIdNode *>(value)->classId = valueMustBeClassId;
			}
			break;
		case NodeType::CREATE_MAP:
			if (compile.classes[valueMustBeClassId]->genericBaseClassId == DefaultClass::mapClassId) {
				static_cast<HasClassIdNode *>(value)->classId = valueMustBeClassId;
			}
			break;
		case NodeType::NULL_COALESCING:
			if (valueMustBeClassId != DefaultClass::nullClassId &&
			    valueMustBeClassId != DefaultClass::anyClassId &&
			    valueMustBeClassId != DefaultClass::voidClassId &&
			    static_cast<HasClassIdNode *>(value)->classId == DefaultClass::nullClassId) {
				static_cast<HasClassIdNode *>(value)->classId = valueMustBeClassId;
			}
			break;
		default:
			break;
		}
		value = static_cast<HasClassIdNode *>(value->optimize(in_data));
		if (value->classId == DefaultClass::voidClassId && !value->isNeverReturns()) {
			throwError("Cannot use expression of type 'Void' as an Array element",
			           "Array elements must evaluate to a value, not Void/Unit.");
		}
		if (!genericType->nullable && isNullableElement(value)) {
			throwError("Elements in Array must be non-null", "The "
				           "Array element type is non-nullable. Use Array<T?> "
				           "to allow null elements.");
		}
		if (value->classId == valueMustBeClassId) {
			continue;
		}
		switch (value->classId) {
			case DefaultClass::intClassId: {
				if (valueMustBeClassId == DefaultClass::floatClassId) {
					value = context.castPool.push(value,
					                              DefaultClass::floatClassId);
					continue;
				}
				break;
			}
			case DefaultClass::boolClassId: {
				switch (valueMustBeClassId) {
					case DefaultClass::intClassId: {
						value = context.castPool.push(value,
						                              DefaultClass::intClassId);
						continue;
					}
					case DefaultClass::floatClassId: {
						value = context.castPool.push(
						    value, DefaultClass::floatClassId);
						continue;
					}
				}
				break;
			}
			case DefaultClass::nullClassId: {
				if (genericType->nullable) {
					continue;
				}
				throwError("Elements in Array must be non-null", "The "
				           "Array element type is non-nullable. Use Array<T?> "
				           "to allow null elements.");
			}
		}
		if (valueMustBeClassId == DefaultClass::anyClassId ||
		    compile.classes[value->classId]->inheritance.get(valueMustBeClassId)) {
			continue;
		}
		throwError("Cannot cast " +
		           compile.classes[value->classId]->getName(compile) + " to " +
		           compile.classes[valueMustBeClassId]->getName(compile) +
		           "", "Ensure all elements in the Array match the "
		           "expected element type or provide an explicit conversion.", "",
		    DiagnosticDetails::typeMismatch(compile.classes[valueMustBeClassId]->getName(compile),
		                                    compile.classes[value->classId]->getName(compile)));
	}
	return this;
}

void CreateArrayNode::optimizeAndInferenceType(in_func) {
	if (values.empty()) {
		if (canSkipFindType)
			return;
		auto valueClassDeclaration = context.classDeclarationAllocator.push();
		valueClassDeclaration->line = line;
		valueClassDeclaration->isGeneric = false;
		valueClassDeclaration->classId = DefaultClass::anyClassId;
		valueClassDeclaration->nullable = false;
		valueClassDeclaration->baseClassLexerStringId =
		    context.createLexerStringIfNotExists(
		        compile.classes[DefaultClass::anyClassId]->getName(compile));

		classDeclaration = context.classDeclarationAllocator.push();
		classDeclaration->baseClassLexerStringId = lexerIdArray;
		classDeclaration->inputClassId = std::vector{valueClassDeclaration};
		classDeclaration->line = line;
		classDeclaration->isGeneric = false;
		classDeclaration->template load<true, false, true>(in_data);
		classId = *classDeclaration->classId;
		return;
	}
	std::optional<ClassId> valueMustBeClassId;
	bool nullable = false;
	ClassDeclaration *valueClassDeclaration;
	bool mustReload = false;
	for (auto *&value : values) {
		if (value->kind == NodeType::CREATE_ARRAY ||
		    value->kind == NodeType::CREATE_SET ||
		    value->kind == NodeType::CREATE_MAP) {
			if (valueMustBeClassId) {
				if (value->kind == NodeType::CREATE_SET &&
				    static_cast<CreateSetNode *>(value)->values.empty() &&
				    compile.classes[*valueMustBeClassId]->genericBaseClassId ==
				        DefaultClass::mapClassId) {
					value = context.createMapPool.push(
					    value->line, nullptr,
					    std::vector<std::pair<HasClassIdNode *,
					                          HasClassIdNode *>>());
				}
				value->classDeclaration = valueClassDeclaration;
			} else {
				switch (value->kind) {
					case NodeType::CREATE_ARRAY: {
						static_cast<CreateArrayNode *>(value)->canSkipFindType =
						    true;
						break;
					}
					case NodeType::CREATE_SET: {
						static_cast<CreateSetNode *>(value)->canSkipFindType =
						    true;
						break;
					}
					case NodeType::CREATE_MAP: {
						static_cast<CreateMapNode *>(value)->canSkipFindType =
						    true;
						break;
					}
					default:
						break;
				}
				value = static_cast<HasClassIdNode *>(value->optimize(in_data));
				if (value->classId == DefaultClass::nullClassId) {
					mustReload = true;
					continue;
				}
				goto doneOptimizeValue;
			}
		}
		value = static_cast<HasClassIdNode *>(value->optimize(in_data));
	doneOptimizeValue:;
		if (value->classId == DefaultClass::voidClassId && !value->isNeverReturns()) {
			throwError("Cannot use expression of type 'Void' as an Array element",
			           "Array elements must evaluate to a value, not Void/Unit.");
		}
		if (!valueMustBeClassId) {
			if (value->classId == DefaultClass::nullClassId) {
				nullable = true;
			} else {
				valueMustBeClassId = value->classId;
				if (value->classDeclaration) {
					valueClassDeclaration = value->classDeclaration;
				} else {
					valueClassDeclaration =
					    context.classDeclarationAllocator.push();
					valueClassDeclaration->classId = value->classId;
					valueClassDeclaration->baseClassLexerStringId =
					    context.createLexerStringIfNotExists(
					        compile.classes[value->classId]->getName(compile));
					valueClassDeclaration->line = line;
					valueClassDeclaration->isGeneric = false;
				}
			}
			continue;
		}
		if (value->classId == *valueMustBeClassId ||
		    *valueMustBeClassId == DefaultClass::anyClassId ||
		    compile.classes[value->classId]->inheritance.get(*valueMustBeClassId)) {
			continue;
		}
		switch (value->classId) {
			case DefaultClass::intClassId: {
				if (valueMustBeClassId == DefaultClass::floatClassId) {
					value = context.castPool.push(value,
					                              DefaultClass::floatClassId);
					continue;
				}
				if (*valueMustBeClassId == DefaultClass::boolClassId) {
					valueMustBeClassId = DefaultClass::intClassId;
					mustReload = true;
					continue;
				}
				break;
			}
			case DefaultClass::floatClassId: {
				if (*valueMustBeClassId == DefaultClass::intClassId ||
				    *valueMustBeClassId == DefaultClass::boolClassId) {
					valueMustBeClassId = DefaultClass::floatClassId;
					mustReload = true;
					continue;
				}
				break;
			}
			case DefaultClass::boolClassId: {
				switch (*valueMustBeClassId) {
					case DefaultClass::intClassId: {
						value = context.castPool.push(value,
						                              DefaultClass::intClassId);
						continue;
					}
					case DefaultClass::floatClassId: {
						value = context.castPool.push(
						    value, DefaultClass::floatClassId);
						continue;
					}
				}
				break;
			}
			case DefaultClass::nullClassId: {
				nullable = true;
				continue;
			}
		}
		if (valueMustBeClassId && *valueMustBeClassId != DefaultClass::anyClassId) {
			ClassId commonId = ExprNode::getCommonSuperType(in_data, *valueMustBeClassId, value->classId);
			if (commonId != *valueMustBeClassId) {
				valueMustBeClassId = commonId;
				valueClassDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, commonId, line, false);
				mustReload = true;
				continue;
			}
		}
	}
	if (!valueMustBeClassId) {
		throwError(
		    "Cannot infer element type for Array initialization", "Provide "
		    "an explicit type annotation or add typed elements to the Array.");
		return;
	}
	if (mustReload) {
		for (auto *&value : values) {
			if (value->classId == *valueMustBeClassId ||
			    *valueMustBeClassId == DefaultClass::anyClassId ||
			    compile.classes[value->classId]->inheritance.get(*valueMustBeClassId)) {
				continue;
			}
			switch (value->classId) {
				case DefaultClass::intClassId: {
					if (*valueMustBeClassId == DefaultClass::floatClassId) {
						value = context.castPool.push(value, DefaultClass::floatClassId);
					}
					continue;
				}
				case DefaultClass::boolClassId: {
					switch (*valueMustBeClassId) {
						case DefaultClass::intClassId:
							value = context.castPool.push(value, DefaultClass::intClassId);
							break;
						case DefaultClass::floatClassId:
							value = context.castPool.push(value, DefaultClass::floatClassId);
							break;
						default:
							break;
					}
					continue;
				}
				case DefaultClass::nullClassId: {
					switch (value->kind) {
						case NodeType::CREATE_SET: {
							auto setNode = static_cast<CreateSetNode *>(value);
							if (setNode->values.empty() &&
							    compile.classes[*valueMustBeClassId]->genericBaseClassId ==
							        DefaultClass::mapClassId) {
								value = context.createMapPool.push(
								    value->line, nullptr,
								    std::vector<std::pair<HasClassIdNode *,
								                          HasClassIdNode *>>());
							}
							value->classId = *valueMustBeClassId;
							value->classDeclaration = valueClassDeclaration;
							value = static_cast<HasClassIdNode *>(value->optimize(in_data));
							continue;
						}
						case NodeType::CREATE_MAP:
						case NodeType::CREATE_ARRAY: {
							value->classId = *valueMustBeClassId;
							value->classDeclaration = valueClassDeclaration;
							value = static_cast<HasClassIdNode *>(value->optimize(in_data));
							continue;
						}
						default:
							break;
					}
					continue;
				}
			}
		}
	}
	for (auto *value : values)
		nullable = nullable || isNullableElement(value);
	valueClassDeclaration =
	    createElementDeclaration(in_data, valueClassDeclaration, nullable);
	valueClassDeclaration->classId = *valueMustBeClassId;
	if (valueClassDeclaration->baseClassLexerStringId == 0) {
		valueClassDeclaration->baseClassLexerStringId =
		    context.createLexerStringIfNotExists(
		        compile.classes[*valueMustBeClassId]->getName(compile));
	}
	classDeclaration = context.classDeclarationAllocator.push();
	classDeclaration->baseClassLexerStringId = lexerIdArray;
	classDeclaration->inputClassId = std::vector{valueClassDeclaration};
	classDeclaration->line = line;
	classDeclaration->isGeneric = false;
	classDeclaration->template load<true, false, true>(in_data);
	classId = *classDeclaration->classId;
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
	if (classDeclaration) {
		if (classDeclaration->isGeneric) {
			resetClassDeclTree(classDeclaration);
		}
		if (!classDeclaration->classId) {
			classDeclaration->template load<false>(in_data);
			if (!classDeclaration->classId) {
				classDeclaration->template load<true>(in_data);
			}
			if (!classDeclaration->classId) {
				throwError("Bug: DeclarationNode copy: Unresolved class " +
				           classDeclaration->getName(in_data) +
				           "", "Internal compiler error - class "
				           "declaration was not resolved before copy.");
			}
			newNode->classId = *classDeclaration->classId;
			if (classDeclaration->isGeneric) {
				resetClassDeclTree(classDeclaration);
			}
		} else {
			newNode->classId = *classDeclaration->classId;
		}
	}
	return newNode;
}

CreateArrayNode::~CreateArrayNode() {}

} // namespace Autolang

#endif