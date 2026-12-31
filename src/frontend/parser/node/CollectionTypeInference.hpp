#ifndef COLLECTION_TYPE_INFERENCE_HPP
#define COLLECTION_TYPE_INFERENCE_HPP

#include "Node.hpp"
#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/DefaultClass.hpp"
#include <optional>
#include <string>
#include <vector>

namespace Autolang {
namespace CollectionInference {

struct InferredElementType {
	std::optional<ClassId> classId;
	ClassDeclaration *declaration = nullptr;
	bool nullable = false;
	bool mustReload = false;
};

struct ElementInferenceOptions {
	const char *collectionName; // "Array", "Set", "Map"
	const char *roleName;       // "element", "key", "value"
	const char *pluralRole;     // "Elements", "Keys", "Values"
	const char *nullableHint;   // e.g. "Array<T?>"
	bool allowNullInInference = true;
	bool allowEmptySetToMap = true;
};

inline bool matchesCollectionBase(in_func, ClassId classId,
                                  ClassId expectedBaseClassId) {
	return classId < compile.classes.size() && compile.classes[classId] &&
	       compile.classes[classId]->genericBaseClassId == expectedBaseClassId;
}

inline void validateTargetCollectionType(in_func, HasClassIdNode *node,
                                         ClassId targetExpectedId,
                                         const char *collectionName) {
	if (targetExpectedId == DefaultClass::nullClassId ||
	    targetExpectedId == DefaultClass::anyClassId) {
		return;
	}
	bool ok = (node->classId == targetExpectedId);
	if (!ok && targetExpectedId < compile.classes.size() &&
	    compile.classes[node->classId]) {
		ok = compile.classes[node->classId]->inheritance.get(targetExpectedId) ||
		     canImplicitConvert(in_data, targetExpectedId, node);
	}
	if (!ok) {
		node->throwError(
		    "Type mismatch: Expected " +
		        compile.classes[targetExpectedId]->getName(compile) + " but '" +
		        compile.classes[node->classId]->getName(compile) + "' found",
		    std::string("Ensure target variable type is compatible with ") +
		        collectionName + ".",
		    "",
		    DiagnosticDetails::typeMismatch(
		        compile.classes[targetExpectedId]->getName(compile),
		        compile.classes[node->classId]->getName(compile)));
	}
}

inline ClassId resolveCollectionTargetClassId(in_func, HasClassIdNode *node,
                                              ClassId expectedBaseClassId,
                                              const char *collectionName,
                                              const char *expectedTypeLabel,
                                              bool &needsInference) {
	if (node->classDeclaration && !node->classDeclaration->classId.has_value()) {
		node->classDeclaration->template load<true>(in_data);
	}
	if (node->classDeclaration) {
		node->classId = *node->classDeclaration->classId;
	}
	ClassId targetExpectedId = node->classId;
	if (node->classId == DefaultClass::nullClassId ||
	    (!node->classDeclaration &&
	     compile.classes[node->classId]->genericBaseClassId !=
	         expectedBaseClassId)) {
		needsInference = true;
		return targetExpectedId;
	}
	auto clazz = compile.classes[node->classId];
	if (clazz->genericBaseClassId != expectedBaseClassId) {
		node->throwError(
		    std::string("Type mismatch, expected ") + collectionName +
		        "<> but '" + clazz->getName(compile) + "' found",
		    std::string("Ensure target variable type is ") + expectedTypeLabel +
		        " instance.",
		    "",
		    DiagnosticDetails::typeMismatch(std::string(collectionName) + "<>",
		                                    clazz->getName(compile)));
	}
	needsInference = false;
	return targetExpectedId;
}

inline void propagateExpectedElementType(in_func, HasClassIdNode *elem,
                                         ClassId expectedId) {
	switch (elem->kind) {
		case NodeType::CREATE_ARRAY:
			if (matchesCollectionBase(in_data, expectedId,
			                          DefaultClass::arrayClassId)) {
				elem->classId = expectedId;
			}
			break;
		case NodeType::CREATE_SET:
			if (matchesCollectionBase(in_data, expectedId,
			                          DefaultClass::setClassId)) {
				elem->classId = expectedId;
			}
			break;
		case NodeType::CREATE_MAP:
			if (matchesCollectionBase(in_data, expectedId,
			                          DefaultClass::mapClassId)) {
				elem->classId = expectedId;
			}
			break;
		case NodeType::NULL_COALESCING:
			if (expectedId != DefaultClass::nullClassId &&
			    expectedId != DefaultClass::anyClassId &&
			    expectedId != DefaultClass::voidClassId &&
			    elem->classId == DefaultClass::nullClassId) {
				elem->classId = expectedId;
			}
			break;
		default:
			break;
	}
}

inline void rejectVoidElement(in_func, HasClassIdNode *elem,
                              const ElementInferenceOptions &opts) {
	if (elem->classId == DefaultClass::voidClassId && !elem->isNeverReturns()) {
		elem->throwError(std::string("Cannot use expression of type 'Void' as ") +
		                     (opts.roleName[0] == 'e' ? "an " : "a ") +
		                     opts.collectionName + " " + opts.roleName,
		                 std::string(opts.collectionName) + " " +
		                     opts.roleName +
		                     "s must evaluate to a value, not Void/Unit.");
	}
}

inline void validateAndCastExplicitElement(in_func, HasClassIdNode *&elem,
                                           ClassId expectedId,
                                           bool expectedNullable,
                                           const ElementInferenceOptions &opts) {
	propagateExpectedElementType(in_data, elem, expectedId);
	elem = static_cast<HasClassIdNode *>(elem->optimize(in_data));
	rejectVoidElement(in_data, elem, opts);

	if (!expectedNullable && isNullableElement(elem)) {
		elem->throwError(
		    std::string(opts.pluralRole) + " in " + opts.collectionName +
		        " must be non-null",
		    std::string("The ") + opts.collectionName + " " + opts.roleName +
		        " type is non-nullable. Use " + opts.nullableHint +
		        " to allow null " + opts.roleName + "s.");
	}
	if (elem->classId == expectedId) {
		return;
	}
	switch (elem->classId) {
		case DefaultClass::intClassId:
			if (expectedId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
				return;
			}
			break;
		case DefaultClass::boolClassId:
			if (expectedId == DefaultClass::intClassId) {
				elem = context.castPool.push(elem, DefaultClass::intClassId);
				return;
			}
			if (expectedId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
				return;
			}
			break;
		case DefaultClass::nullClassId:
			if (expectedNullable) {
				return;
			}
			elem->throwError(
			    std::string(opts.pluralRole) + " in " + opts.collectionName +
			        " must be non-null",
			    std::string("The ") + opts.collectionName + " " +
			        opts.roleName + " type is non-nullable. Use " +
			        opts.nullableHint + " to allow null " + opts.roleName +
			        "s.");
			return;
		default:
			break;
	}
	if (expectedId == DefaultClass::anyClassId ||
	    compile.classes[elem->classId]->inheritance.get(expectedId)) {
		return;
	}
	elem->throwError(
	    "Cannot cast " + compile.classes[elem->classId]->getName(compile) +
	        " to " + compile.classes[expectedId]->getName(compile),
	    std::string("Ensure ") + opts.collectionName + " " + opts.roleName +
	        " matches the expected " + opts.roleName +
	        " type or provide an explicit conversion.",
	    "",
	    DiagnosticDetails::typeMismatch(
	        compile.classes[expectedId]->getName(compile),
	        compile.classes[elem->classId]->getName(compile)));
}

inline bool isNestedCollectionLiteral(HasClassIdNode *node) {
	return node->kind == NodeType::CREATE_ARRAY ||
	       node->kind == NodeType::CREATE_SET ||
	       node->kind == NodeType::CREATE_MAP;
}

inline void setNestedSkipFindType(HasClassIdNode *node) {
	switch (node->kind) {
		case NodeType::CREATE_ARRAY:
			static_cast<CreateArrayNode *>(node)->canSkipFindType = true;
			break;
		case NodeType::CREATE_SET:
			static_cast<CreateSetNode *>(node)->canSkipFindType = true;
			break;
		case NodeType::CREATE_MAP:
			static_cast<CreateMapNode *>(node)->canSkipFindType = true;
			break;
		default:
			break;
	}
}

inline HasClassIdNode *maybeConvertEmptySetToMap(in_func, HasClassIdNode *node,
                                                 ClassId targetClassId) {
	if (node->kind == NodeType::CREATE_SET &&
	    static_cast<CreateSetNode *>(node)->values.empty() &&
	    matchesCollectionBase(in_data, targetClassId,
	                          DefaultClass::mapClassId)) {
		return context.createMapPool.push(
		    node->line, nullptr,
		    std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>>());
	}
	return node;
}

inline ClassDeclaration *createDefaultClassDecl(in_func, ClassId classId,
                                                uint32_t line) {
	auto *decl = context.classDeclarationAllocator.push();
	decl->classId = classId;
	decl->baseClassLexerStringId = context.createLexerStringIfNotExists(
	    compile.classes[classId]->getName(compile));
	decl->line = line;
	decl->isGeneric = false;
	return decl;
}

inline bool optimizeAndInferElement(in_func, HasClassIdNode *&elem,
                                    uint32_t line, InferredElementType &state,
                                    const ElementInferenceOptions &opts) {
	if (isNestedCollectionLiteral(elem)) {
		if (state.classId) {
			if (opts.allowEmptySetToMap) {
				elem = maybeConvertEmptySetToMap(in_data, elem, *state.classId);
			}
			elem->classDeclaration = state.declaration;
		} else {
			setNestedSkipFindType(elem);
			elem = static_cast<HasClassIdNode *>(elem->optimize(in_data));
			if (elem->classId == DefaultClass::nullClassId) {
				state.mustReload = true;
				return false;
			}
			goto doneOptimize;
		}
	}
	elem = static_cast<HasClassIdNode *>(elem->optimize(in_data));
doneOptimize:;
	rejectVoidElement(in_data, elem, opts);

	if (!state.classId) {
		if (opts.allowNullInInference &&
		    elem->classId == DefaultClass::nullClassId) {
			state.nullable = true;
		} else {
			state.classId = elem->classId;
			state.declaration = elem->classDeclaration
			                        ? elem->classDeclaration
			                        : createDefaultClassDecl(in_data,
			                                                 elem->classId,
			                                                 line);
		}
		return true;
	}

	if (elem->classId == *state.classId ||
	    *state.classId == DefaultClass::anyClassId ||
	    compile.classes[elem->classId]->inheritance.get(*state.classId)) {
		return true;
	}

	switch (elem->classId) {
		case DefaultClass::intClassId:
			if (*state.classId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
				return true;
			}
			if (*state.classId == DefaultClass::boolClassId) {
				state.classId = DefaultClass::intClassId;
				state.mustReload = true;
				return true;
			}
			break;
		case DefaultClass::floatClassId:
			if (*state.classId == DefaultClass::intClassId ||
			    *state.classId == DefaultClass::boolClassId) {
				state.classId = DefaultClass::floatClassId;
				state.mustReload = true;
				return true;
			}
			break;
		case DefaultClass::boolClassId:
			if (*state.classId == DefaultClass::intClassId) {
				elem = context.castPool.push(elem, DefaultClass::intClassId);
				return true;
			}
			if (*state.classId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
				return true;
			}
			break;
		case DefaultClass::nullClassId:
			if (opts.allowNullInInference) {
				state.nullable = true;
				return true;
			}
			break;
		default:
			break;
	}

	if (*state.classId != DefaultClass::anyClassId) {
		ClassId commonId = ExprNode::getCommonSuperType(
		    in_data, *state.classId, elem->classId);
		if (commonId != *state.classId) {
			state.classId = commonId;
			state.declaration = ExprNode::getOrCreateClassDeclaration(
			    in_data, commonId, line, false);
			state.mustReload = true;
		}
	}
	return true;
}

inline void reloadInferredElement(in_func, HasClassIdNode *&elem,
                                  const InferredElementType &state,
                                  bool skipConstNull) {
	ClassId targetId = *state.classId;
	if (elem->classId == targetId || targetId == DefaultClass::anyClassId ||
	    compile.classes[elem->classId]->inheritance.get(targetId)) {
		return;
	}
	switch (elem->classId) {
		case DefaultClass::intClassId:
			if (targetId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
			}
			return;
		case DefaultClass::boolClassId:
			if (targetId == DefaultClass::intClassId) {
				elem = context.castPool.push(elem, DefaultClass::intClassId);
			} else if (targetId == DefaultClass::floatClassId) {
				elem = context.castPool.push(elem, DefaultClass::floatClassId);
			}
			return;
		case DefaultClass::nullClassId:
			if (skipConstNull && elem->kind == NodeType::CONST_VAL) {
				return;
			}
			if (isNestedCollectionLiteral(elem)) {
				elem = maybeConvertEmptySetToMap(in_data, elem, targetId);
				elem->classId = targetId;
				elem->classDeclaration = state.declaration;
				elem = static_cast<HasClassIdNode *>(elem->optimize(in_data));
			}
			return;
		default:
			return;
	}
}

inline ClassDeclaration *finalizeElementDeclaration(
    in_func, ClassDeclaration *baseDecl, ClassId classId, bool nullable) {
	ClassDeclaration *result =
	    createElementDeclaration(in_data, baseDecl, nullable);
	result->classId = classId;
	if (result->baseClassLexerStringId == 0) {
		result->baseClassLexerStringId = context.createLexerStringIfNotExists(
		    compile.classes[classId]->getName(compile));
	}
	return result;
}

inline void buildGenericCollectionClass(in_func, HasClassIdNode *node,
                                        uint32_t baseLexerId,
                                        std::vector<ClassDeclaration *> args) {
	node->classDeclaration = context.classDeclarationAllocator.push();
	node->classDeclaration->baseClassLexerStringId = baseLexerId;
	node->classDeclaration->inputClassId = std::move(args);
	node->classDeclaration->line = node->line;
	node->classDeclaration->isGeneric = false;
	node->classDeclaration->template load<true, false, true>(in_data);
	node->classId = *node->classDeclaration->classId;
}

inline void copyCollectionClassId(in_func, ClassDeclaration *classDeclaration,
                                  HasClassIdNode *newNode) {
	if (!classDeclaration)
		return;
	if (classDeclaration->isGeneric) {
		resetClassDeclTree(classDeclaration);
	}
	if (!classDeclaration->classId) {
		classDeclaration->template load<false>(in_data);
		if (!classDeclaration->classId) {
			classDeclaration->template load<true>(in_data);
		}
		if (!classDeclaration->classId) {
			newNode->throwError(
			    "Bug: DeclarationNode copy: Unresolved class " +
			        classDeclaration->getName(in_data),
			    "Internal compiler error - class declaration was not resolved "
			    "before copy.");
		}
		newNode->classId = *classDeclaration->classId;
		if (classDeclaration->isGeneric) {
			resetClassDeclTree(classDeclaration);
		}
	} else {
		newNode->classId = *classDeclaration->classId;
	}
}

} // namespace CollectionInference
} // namespace Autolang

#endif
