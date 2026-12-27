#ifndef VAR_NODE_CPP
#define VAR_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

ExprNode *VarNode::resolve(in_func) {
	if (declaration) {
		classId = declaration->classId;
		isVal = declaration->isVal;
		classDeclaration = declaration->classDeclaration;
		if (nullable) {
			nullable = declaration->nullable;
		}
	}
	return this;
}

ExprNode *VarNode::optimize(in_func) {
	if (isThisBeforeSuper(in_data, this))
		throwThisBeforeSuper(in_data, this);
	// std::cerr << "loaded " << declaration->getName(compile) << " "
	//           << compile.classes[declaration->classId]->getName(compile) <<
	//           "\n";
	if (declaration) {
		if (declaration->isGlobal && declaration->classId == DefaultClass::nullClassId) {
			declaration->inferGlobalType(in_data);
		}
		classId = declaration->classId;
		isVal = declaration->isVal;
		classDeclaration = declaration->classDeclaration;
		if (nullable) {
			nullable = declaration->nullable; // #
		} else if (fromLookup && !isForceNonNull && !isStore &&
		           declaration->nullReassigned) {
			nullable = true;
		}
	}
	if (cloneable) {
		switch (classId) {
			case DefaultClass::intClassId:
			case DefaultClass::floatClassId:
			case DefaultClass::charClassId: {
				break;
			}
			default: {
				cloneable = false;
				break;
			}
		}
	}
	return this;
}

DeclarationNode *reflectDeclaration(in_func, DeclarationNode *declaration) {
	if (!declaration) {
		return nullptr;
	}
	auto funcInfo = context.getCurrentFunctionInfo(in_data);
	auto it = funcInfo->reflectDeclarationMap.find(declaration);
	if (it != funcInfo->reflectDeclarationMap.end()) {
		return it->second;
	}
	auto newDeclaration =
	    static_cast<DeclarationNode *>(declaration->copy(in_data));
	funcInfo->reflectDeclarationMap[declaration] = newDeclaration;
	auto func = compile.functions[context.currentFunctionId];
	if (newDeclaration && newDeclaration->id >= func->maxDeclaration) {
		func->maxDeclaration = newDeclaration->id + 1;
		funcInfo->declaration = func->maxDeclaration;
	}
	return newDeclaration;
}

ExprNode *VarNode::copy(in_func) {
	DeclarationNode *newDeclaration = reflectDeclaration(in_data, declaration);
	// A type parameter is never nullable in the template, the type argument
	// that replaces it can be: ask the new declaration again
	auto newNode = context.varPool.push(
	    line, newDeclaration, isStore,
	    nullable || (fromLookup && !isForceNonNull && !declaration->nullable &&
	                 newDeclaration->nullable));
	newNode->copySpanFrom(this);
	newNode->classId = classId;
	newNode->cloneable = cloneable;
	newNode->isForceNonNull = isForceNonNull;
	newNode->isInitDeclaration = isInitDeclaration;
	newNode->fromLookup = fromLookup;
	newNode->skipNullCheck = skipNullCheck;
	return newNode;
}

bool VarNode::needsNullCheck() {
	if (isForceNonNull)
		return true;
	if (!declaration || nullable || isStore || isCaptureRawBox || skipNullCheck)
		return false;
	// Globals and captured variables can be changed by code that has not been
	// optimized yet
	return declaration->declaredNullable &&
	       (declaration->assignedNullable ||
	        (!declaration->isVal &&
	         (declaration->isGlobal || declaration->isCapturedByClosure)));
}

bool isDeclaredNullableVar(HasClassIdNode *node) {
	if (!node || node->kind != NodeType::VAR)
		return false;
	auto var = static_cast<VarNode *>(node);
	// A later assignment in a loop is not known yet, so every 'var' counts
	return !var->isForceNonNull && var->declaration &&
	       var->declaration->declaredNullable &&
	       (!var->declaration->isVal || var->declaration->assignedNullable);
}

bool isThisBeforeSuper(in_func, HasClassIdNode *node) {
	return context.superArgumentOf && node->kind == NodeType::VAR &&
	       static_cast<VarNode *>(node)->declaration ==
	           context.classInfo[*context.superArgumentOf]->declarationThis;
}

void throwThisBeforeSuper(in_func, ExprNode *node) {
	auto clazz = compile.classes[*context.superArgumentOf];
	node->throwError(
	    "Cannot use 'this' or members inherited from '" +
	        compile.classes[clazz->parentId]->getName(compile) +
	        "' in the arguments of super(...)",
	    "The parent part of the object does not exist until super(...) "
	    "returns. Pass constructor parameters instead.");
}

bool isNullableElement(HasClassIdNode *node) {
	return node->isNullable() ||
	       (node->kind == NodeType::CONST_VAL &&
	        node->classId == DefaultClass::nullClassId);
}

ClassDeclaration *createElementDeclaration(in_func,
                                           ClassDeclaration *declaration,
                                           bool nullable) {
	auto *element = context.classDeclarationAllocator.push();
	*element = *declaration;
	element->nullable = nullable;
	return element;
}

bool acceptNull(HasClassIdNode *node) {
	if (!node)
		return false;
	auto acceptBranch = [](BlockNode &block) {
		if (block.nodes.empty() || !block.nodes.back())
			return false;
		auto last = dynamic_cast<HasClassIdNode *>(block.nodes.back());
		return acceptNull(last);
	};
	switch (node->kind) {
		case NodeType::VAR: {
			if (!isDeclaredNullableVar(node))
				return false;
			static_cast<VarNode *>(node)->skipNullCheck = true;
			return true;
		}
		case NodeType::GET_PROP: {
			auto getProp = static_cast<GetPropNode *>(node);
			if (!getProp->checkedByCast)
				return false;
			getProp->isForceNonNull = false;
			return true;
		}
		case NodeType::OPTIONAL_ACCESS:
			return !static_cast<OptionalAccessNode *>(node)->isForceNonNull;
		case NodeType::CAST: {
			auto cast = static_cast<CastNode *>(node);
			return !cast->isForceNonNull && acceptNull(cast->value);
		}
		case NodeType::NULL_COALESCING: {
			auto right = static_cast<NullCoalescingNode *>(node)->right;
			if (static_cast<NullableNode *>(node)->isForceNonNull || !right ||
			    (right->classId != node->classId &&
			     node->classId == DefaultClass::floatClassId))
				return false;
			return acceptNull(right);
		}
		case NodeType::IF: {
			auto ifNode = static_cast<IfNode *>(node);
			if (ifNode->isForceNonNull || !ifNode->ifFalse)
				return false;
			bool first = acceptBranch(ifNode->ifTrue);
			return acceptBranch(*ifNode->ifFalse) || first;
		}
		case NodeType::WHEN: {
			auto when = static_cast<WhenNode *>(node);
			return !when->isForceNonNull && acceptNull(when->ifNode);
		}
		case NodeType::BLOCK:
			return acceptBranch(*static_cast<BlockNode *>(node));
		case NodeType::TRY_CATCH: {
			auto tryNode = static_cast<TryCatchNode *>(node);
			bool result = acceptBranch(tryNode->body);
			result = acceptBranch(tryNode->catchBody) || result;
			for (auto &clause : tryNode->catchClauses)
				result = acceptBranch(clause.body) || result;
			return result;
		}
		default:
			return false;
	}
}

bool VarNode::isBoxed() {
	return declaration && declaration->isCapturedByClosure &&
	       !declaration->isGlobal;
}

bool cannotReadInPlace(HasClassIdNode *node) {
	if (node->kind == NodeType::VAR) {
		auto var = static_cast<VarNode *>(node);
		return var->needsNullCheck() || var->isBoxed();
	}
	if (node->kind == NodeType::GET_PROP) {
		auto prop = static_cast<GetPropNode *>(node);
		return prop->isForceNonNull ||
		       (!prop->isStatic && prop->caller &&
		        prop->caller->kind == NodeType::VAR &&
		        cannotReadInPlace(prop->caller));
	}
	return false;
}

NullReassignScope::~NullReassignScope() {
	for (size_t i = start; i < list.size(); ++i)
		list[i]->nullReassigned = false;
	list.resize(start);
}

bool VarNode::isStaticValue() { return declaration && declaration->isGlobal; }

void VarNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	if (isStore) {
		if (declaration->isCapturedByClosure && !declaration->isGlobal) {
			if (isInitDeclaration) {
				bytecodes.emplace_back(Opcode::BOX_LOCAL);
			} else {
				bytecodes.emplace_back(Opcode::BOXED_STORE_LOCAL);
			}
		} else {
			bytecodes.emplace_back(declaration->isGlobal ? Opcode::STORE_GLOBAL
			                                             : Opcode::STORE_LOCAL);
		}
		put_opcode_u32(bytecodes, declaration->id);
	} else {
		if (isGetPointer) {
			bytecodes.emplace_back(declaration->isGlobal
			                           ? Opcode::GET_POINTER_GLOBAL
			                           : Opcode::GET_POINTER_LOCAL);
			put_opcode_u32(bytecodes, declaration->id);
		} else {
			if (declaration->isCapturedByClosure && !declaration->isGlobal && !isCaptureRawBox) {
				bytecodes.emplace_back(Opcode::BOXED_LOAD_LOCAL);
			} else {
				bytecodes.emplace_back(declaration->isGlobal ? Opcode::LOAD_GLOBAL
				                                             : Opcode::LOAD_LOCAL);
			}
			put_opcode_u32(bytecodes, declaration->id);
		}
		if (needsNullCheck()) {
			bytecodes.push_back(Opcode::CHECK_FORCE_NON_NULL);
		}
		if (cloneable && !isGetPointer && !declaration->isCapturedByClosure) {
			bytecodes.emplace_back(Opcode::CLONE);
		}
	}
}
} // namespace Autolang

#endif