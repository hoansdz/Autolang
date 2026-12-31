#ifndef GET_PROP_NODE_CPP
#define GET_PROP_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/Type.hpp"
#include "frontend/parser/NameSuggestions.hpp"

namespace Autolang {

void GetPropNode::throwMemberError(std::string message, std::string hint, std::string code, DiagnosticDetails details) {
	if (memberCol > 0) {
		ParserContext::mode = mode;
		if (code.empty()) {
			code = classifyErrorCode(message);
		}
		uint32_t errLine = memberLine ? memberLine : line;
		uint32_t errEndLine = memberEndLine ? memberEndLine : errLine;
		uint32_t errEndCol = (memberEndCol > memberCol) ? memberEndCol : (memberCol + 1);
		ParserError error(errLine, memberCol, errEndLine, errEndCol,
		                  std::move(message), std::move(hint), std::move(code));
		error.details = std::move(details);
		throw error;
	}
	throwError(std::move(message), std::move(hint), std::move(code), std::move(details));
}

ExprNode *GetPropNode::resolve(in_func) {
	caller = static_cast<HasClassIdNode *>(caller->resolve(in_data));
	if (caller->kind == NodeType::CLASS_ACCESS) {
		auto *classInfo = context.classInfo[caller->classId];
		{
			auto itLoadConst = classInfo->constValue.find(nameId);
			if (itLoadConst != classInfo->constValue.end()) {
				auto *srcConst = itLoadConst->second;
				auto *res = context.constValuePool.push(line, srcConst->obj, srcConst->id);
				res->classId = srcConst->classId;
				res->copySpanFrom(this);
				return res;
			}
		}
		auto it = classInfo->staticMember.find(nameId);
		if (it != classInfo->staticMember.end()) {
			// throwError("Cannot find static member name: '" +
			//            context.lexerString[nameId] + "'");
			auto declarationNode = it->second;
			ExprNode::deleteNode(caller);
			auto res = context.varPool.push(line, declarationNode, isStore,
			                                  nullable);
			res->copySpanFrom(this);
			return res;
		}
	}
	return this;
}

// Fields of the class itself get their initial values before super(...), what
// it inherits does not
static ParserContext::SuperArgumentScope checkThisBeforeSuper(in_func,
                                                              GetPropNode &node) {
	if (!isThisBeforeSuper(in_data, node.caller))
		return {context, context.superArgumentOf};
	auto clazz = compile.classes[*context.superArgumentOf];
	const auto &name = context.lexerString[node.nameId];
	auto &inherited = compile.classes[clazz->parentId]->memberMap;
	if (clazz->memberMap.find(name) == clazz->memberMap.end() ||
	    inherited.find(name) != inherited.end())
		throwThisBeforeSuper(in_data, &node);
	return {context, std::nullopt};
}

namespace {

bool resolveMemberAccess(in_func, GetPropNode &node, bool skipIfNotFound,
                         ExprNode *&outFallbackCall) {
	outFallbackCall = nullptr;
	auto superArgument = checkThisBeforeSuper(in_data, node);
	if (node.caller->kind != NodeType::CLASS_ACCESS) {
		node.caller = static_cast<HasClassIdNode *>(node.caller->optimize(in_data));
	}
	if (node.caller->isNullable() && node.caller->kind != NodeType::CLASS_ACCESS) {
		if (!node.accessNullable) {
			node.caller->throwError(
			    "You can't use '.' with nullable value, you must use '?.'", "",
			    "NULLABLE_NOT_CHECKED");
		}
	} else if (node.accessNullable) {
		node.warning(in_data,
		             "You should use '.' with non null value instead of '?.'");
		node.accessNullable = false;
		node.castAccess = isDeclaredNullableVar(node.caller);
	}
	switch (node.caller->kind) {
		case NodeType::CLASS_ACCESS:
			node.isStatic = true;
			break;
		case NodeType::IF:
		case NodeType::WHEN:
		case NodeType::CREATE_CLOSURE:
		case NodeType::FUNCTION_ACCESS:
		case NodeType::CONST_VAL:
		case NodeType::BINARY:
		case NodeType::CREATE_ARRAY:
		case NodeType::CREATE_MAP:
		case NodeType::CREATE_SET:
		case NodeType::NULL_COALESCING:
		case NodeType::OPTIONAL_ACCESS:
		case NodeType::UNARY:
		case NodeType::CAST:
		case NodeType::RUNTIME_CAST:
		case NodeType::CALL:
		case NodeType::GET_PROP:
			break;
		case NodeType::VAR:
			static_cast<VarNode *>(node.caller)->isStore = false;
			break;
		default:
			node.throwError("Cannot resolve target expression for member access");
	}
	auto clazz = compile.classes[node.caller->classId];
	auto classInfo = context.classInfo[clazz->id];
	const auto &name = context.lexerString[node.nameId];
	auto it = clazz->memberMap.find(name);
	if (it == clazz->memberMap.end()) {
		// Find static member
		auto it_ = classInfo->staticMember.find(node.nameId);
		if (it_ == classInfo->staticMember.end()) {
			if (skipIfNotFound) {
				return true;
			}
			if (!node.isStore) {
				auto itFunc = classInfo->allFunction.find(node.nameId);
				if (itFunc != classInfo->allFunction.end()) {
					auto callNode = context.callNodePool.push(
					    node.line, 0, node.contextCallClassId, node.caller,
					    node.nameId, std::vector<HasClassIdNode *>(),
					    node.isStatic, node.nullable, node.accessNullable);
					callNode->copySpanFrom(&node);
					auto res = callNode->optimize(in_data);
					if (res)
						res->copySpanFrom(&node);
					outFallbackCall = res;
					return false;
				}
			}
			NameSuggestions suggestions{std::string(name)};
			for (auto *decl : classInfo->member) {
				if (decl) {
					suggestions.add(decl->name);
				}
			}
			for (const auto [memberNameId, declarationNode] :
			     classInfo->staticMember) {
				if (declarationNode) {
					suggestions.add(declarationNode->name);
				}
			}
			for (const auto &[funcNameId, funcVec] : classInfo->allFunction) {
				std::string desc;
				if (!funcVec.empty()) {
					auto funcInfo = context.functionInfo[funcVec[0]];
					if (funcInfo)
						desc = funcInfo->description;
				}
				suggestions.add(context.lexerString[funcNameId], true, desc);
			}

			std::string errorMsg = "Cannot find member name '" +
			                       std::string(name) + "' in class '" +
			                       clazz->getName(compile) + "'";
			auto itExactFunc = classInfo->allFunction.find(node.nameId);
			if (itExactFunc != classInfo->allFunction.end()) {
				errorMsg +=
				    "\nDid you mean function: '" + std::string(name) + "()' ?";
				if (!itExactFunc->second.empty()) {
					auto fInfo = context.functionInfo[itExactFunc->second[0]];
					if (fInfo && !fInfo->description.empty()) {
						errorMsg += " (" + fInfo->description + ")";
					}
				}
			} else if (suggestions.hasBest()) {
				if (suggestions.isFunction()) {
					errorMsg += "\nDid you mean function: '" +
					            suggestions.best() + "()' ?";
				} else {
					errorMsg += suggestions.didYouMean();
				}
				if (!suggestions.description().empty()) {
					errorMsg += " (" + suggestions.description() + ")";
				}
			}
			errorMsg += "\nHint: Check member name spelling or verify whether "
			            "it is declared in class '" +
			            clazz->getName(compile) + "'.";
			node.throwMemberError(errorMsg, "", "", suggestions.details());
		}
		node.declaration = it_->second;
		if (node.declaration->accessModifier != Lexer::TokenType::PUBLIC &&
		    (!node.contextCallClassId || *node.contextCallClassId != clazz->id)) {
			node.throwMemberError("Cannot access private member name '" +
			                      std::string(name) + "'");
		}
		node.isStatic = true;
		node.isVal = node.declaration->isVal;
		node.id = node.declaration->id;
		node.classId = node.declaration->classId;
		if (node.classId == DefaultClass::functionClassId) {
			node.classDeclaration = node.declaration->classDeclaration;
		}
	} else if (node.isStatic) {
		node.throwMemberError("Cannot access non-static member '" +
		                      std::string(name) + "' from static context");
	}
	if (!node.isStatic) {
		// a.a = ...
		node.declaration = classInfo->member[it->second];
		node.isVal = !node.isInitial && node.declaration->isVal;
		if (node.declaration->accessModifier != Lexer::TokenType::PUBLIC &&
		    (!node.contextCallClassId || *node.contextCallClassId != clazz->id)) {
			node.throwMemberError("Cannot access private member name '" +
			                      std::string(name) + "'");
		}
		node.id = it->second;
		node.classId = node.declaration->classId;
		if (node.classId == DefaultClass::functionClassId) {
			node.classDeclaration = node.declaration->classDeclaration;
		}
	}
	if (node.nullable) {
		node.nullable = node.declaration->nullable;
	}
	node.applyMemberCast();
	if (node.cloneable) {
		switch (node.classId) {
			case DefaultClass::intClassId:
			case DefaultClass::floatClassId:
			case DefaultClass::charClassId:
				break;
			default:
				node.cloneable = false;
				break;
		}
	}
	return false;
}

} // namespace

bool GetPropNode::optimizeSkipIfNotFoundMember(in_func) {
	ExprNode *fallbackCall = nullptr;
	return resolveMemberAccess(in_data, *this, true, fallbackCall);
}

void GetPropNode::applyMemberCast() {
	if (isStore || declaration->memberCasts.empty()) return;
	auto path = accessPath(this);
	if (path.empty()) return;
	for (auto &cast : declaration->memberCasts) {
		if (cast.path != path) continue;
		if (cast.hasClass) {
			classId = cast.classId;
			classDeclaration = cast.classDeclaration;
		}
		if (nullable && !cast.nullable) {
			nullable = false;
			// Any call since the test can have cleared the member
			if (!isForceNonNull) {
				isForceNonNull = true;
				checkedByCast = true;
			}
		}
	}
}

ExprNode *GetPropNode::optimize(in_func) {
	ExprNode *fallbackCall = nullptr;
	resolveMemberAccess(in_data, *this, false, fallbackCall);
	return fallbackCall ? fallbackCall : this;
}

ExprNode *GetPropNode::copy(in_func) {
	DeclarationNode *newDeclaration = nullptr;
	if (declaration) {
		auto funcInfo = context.getCurrentFunctionInfo(in_data);
		auto it = funcInfo->reflectDeclarationMap.find(declaration);
		if (it != funcInfo->reflectDeclarationMap.end()) {
			newDeclaration = it->second;
		} else {
			newDeclaration =
			    static_cast<DeclarationNode *>(declaration->copy(in_data));
		}
	}
	auto newCaller =
	    caller ? static_cast<HasClassIdNode *>(caller->copy(in_data)) : nullptr;
	auto newNode = context.getPropPool.push(
	    line, newDeclaration, contextCallClassId, newCaller, nameId, isInitial,
	    nullable, accessNullable);
	newNode->copySpanFrom(this);
	newNode->castAccess = castAccess;
	newNode->memberLine = memberLine;
	newNode->memberCol = memberCol;
	newNode->memberEndLine = memberEndLine;
	newNode->memberEndCol = memberEndCol;
	newNode->isStore = isStore;
	newNode->classId = classId;
	newNode->isForceNonNull = isForceNonNull;
	newNode->checkedByCast = checkedByCast;
	newNode->cloneable = cloneable;
	return newNode;
}

void GetPropNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	if (castAccess && !isStatic && !isStore && context.jumpIfNullNode &&
	    caller->kind == NodeType::VAR) {
		// The variable may be null again: '?.' decides, as without the cast
		accessNullable = true;
		static_cast<VarNode *>(caller)->skipNullCheck = true;
	}
	if (!isStatic) {
		switch (caller->kind) {
			case NodeType::VAR: {
				auto varNode = static_cast<VarNode *>(caller);
				if (varNode->isBoxed()) {
					break;
				}
				if (!isStore) {
					if (accessNullable || varNode->isNullable() ||
					    varNode->needsNullCheck() ||
					    isGetPointer) {
						break;
					}
					if (declaration->isLateInit) {
						bytecodes.emplace_back(
						    varNode->declaration->isGlobal
						        ? Opcode::GLOBAL_LOAD_LATEINIT_MEMBER
						        : Opcode::LOCAL_LOAD_LATEINIT_MEMBER);
					} else {
						bytecodes.emplace_back(varNode->declaration->isGlobal
						                           ? Opcode::GLOBAL_LOAD_MEMBER
						                           : Opcode::LOCAL_LOAD_MEMBER);
					}
					put_opcode_u32(bytecodes, varNode->declaration->id);
					put_opcode_u32(bytecodes, id);
					if (isForceNonNull) {
						bytecodes.emplace_back(Opcode::CHECK_FORCE_NON_NULL);
					}
					if (cloneable) {
						bytecodes.emplace_back(Opcode::CLONE);
					}
					return;
				}
				if (accessNullable) {
					throwError(
					    "Bug: Setnode not ensure store data is non nullable");
				}
				if (varNode->needsNullCheck()) {
					break;
				}
				bytecodes.emplace_back(
				    varNode->declaration->isGlobal
				        ? Opcode::GLOBAL_LOAD_MEMBER_AND_STORE
				        : Opcode::LOCAL_LOAD_MEMBER_AND_STORE);
				put_opcode_u32(bytecodes, varNode->declaration->id);
				put_opcode_u32(bytecodes, id);
				return;
			}
			default:
				break;
		}
		caller->putBytecodes(in_data, bytecodes);
		if (isStore) {
			if (accessNullable) {
				throwError(
				    "Bug: Setnode not ensure store data is non nullable");
			}
			bytecodes.emplace_back(Opcode::STORE_MEMBER);
			put_opcode_u32(bytecodes, id);
			return;
		}
		if (accessNullable) {
			bytecodes.emplace_back(
			    context.jumpIfNullNode->returnNullIfNull
			        ? Opcode::LOAD_MEMBER_CAN_RET_NULL_OR_JUMP
			        : Opcode::LOAD_MEMBER_IF_NNULL_OR_JUMP);
			put_opcode_u32(bytecodes, id);
			jumpIfNullPos = bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			if (isForceNonNull) {
				bytecodes.emplace_back(Opcode::CHECK_FORCE_NON_NULL);
			}
		} else {
			if (declaration->isLateInit) {
				bytecodes.emplace_back(isGetPointer
				                           ? Opcode::GET_POINTER_LATEINIT_MEMBER
				                           : Opcode::LOAD_LATEINIT_MEMBER);
			} else {
				bytecodes.emplace_back(isGetPointer ? Opcode::GET_POINTER_MEMBER
				                                    : Opcode::LOAD_MEMBER);
			}
			put_opcode_u32(bytecodes, id);
			if (isForceNonNull) {
				bytecodes.emplace_back(Opcode::CHECK_FORCE_NON_NULL);
			}
			if (cloneable && !isGetPointer) {
				bytecodes.emplace_back(Opcode::CLONE);
			}
		}
		return;
	}
	caller->putBytecodesIfMustBeCalled(in_data, bytecodes);
	if (accessNullable) {
		if (isStore) {
			throwError("Bug: Setnode not ensure store data is non nullable");
		}
		warning(in_data,
		        "Access static variables: we recommend call " +
		            compile.classes[caller->classId]->getName(compile) + "." +
		            std::string(context.lexerString[nameId]));
		accessNullable = false;
	}
	if (isStore) {
		bytecodes.emplace_back(Opcode::STORE_GLOBAL);
		put_opcode_u32(bytecodes, id);
	} else {
		if (isGetPointer) {
			bytecodes.emplace_back(Opcode::GET_POINTER_GLOBAL);
		} else {
			bytecodes.emplace_back(Opcode::LOAD_GLOBAL);
		}
		put_opcode_u32(bytecodes, id);
		if (isForceNonNull) {
			bytecodes.emplace_back(Opcode::CHECK_FORCE_NON_NULL);
		}
		if (cloneable && !isGetPointer) {
			bytecodes.emplace_back(Opcode::CLONE);
		}
	}
}

void GetPropNode::rewrite(in_func, uint8_t *bytecodes) {
	if (caller) {
		caller->rewrite(in_data, bytecodes);
	}
	if (context.jumpIfNullNode) {
		if (!isStatic && accessNullable && !isStore) {
			rewrite_opcode_u32(bytecodes, jumpIfNullPos,
			                   context.jumpIfNullNode->jumpIfNullPos);
		}
	}
}

GetPropNode::~GetPropNode() { deleteNode(caller); }

} // namespace Autolang

#endif