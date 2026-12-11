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

ExprNode *VarNode::copy(in_func) {
	DeclarationNode *newDeclaration;
	auto funcInfo = context.getCurrentFunctionInfo(in_data);
	auto it = funcInfo->reflectDeclarationMap.find(declaration);
	if (it != funcInfo->reflectDeclarationMap.end()) {
		newDeclaration = it->second;
	} else {
		newDeclaration =
		    static_cast<DeclarationNode *>(declaration->copy(in_data));
		funcInfo->reflectDeclarationMap[declaration] = newDeclaration;
		auto func = compile.functions[context.currentFunctionId];
		if (newDeclaration && newDeclaration->id >= func->maxDeclaration) {
			func->maxDeclaration = newDeclaration->id + 1;
			funcInfo->declaration = func->maxDeclaration;
		}
	}
	auto newNode =
	    context.varPool.push(line, newDeclaration, isStore, nullable);
	newNode->copySpanFrom(this);
	newNode->classId = classId;
	newNode->cloneable = cloneable;
	newNode->isForceNonNull = isForceNonNull;
	return newNode;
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
		if (isForceNonNull) {
			bytecodes.push_back(Opcode::CHECK_FORCE_NON_NULL);
		}
		if (cloneable && !isGetPointer && !declaration->isCapturedByClosure) {
			bytecodes.emplace_back(Opcode::CLONE);
		}
	}
}
} // namespace Autolang

#endif