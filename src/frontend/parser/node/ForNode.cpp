#ifndef FOR_NODE_CPP
#define FOR_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

static bool checkUsesMapEntryProps(ExprNode *node, DeclarationNode *decl, ParserContext &context) {
	if (!node || !decl) return false;
	switch (node->kind) {
		case NodeType::GET_PROP: {
			auto prop = static_cast<GetPropNode *>(node);
			if (prop->caller) {
				if (prop->caller->kind == NodeType::VAR) {
					auto v = static_cast<VarNode *>(prop->caller);
					if (v->declaration == decl) {
						if (prop->nameId == lexerIdkey || prop->nameId == lexerIdvalue) return true;
					}
				}
				if (checkUsesMapEntryProps(prop->caller, decl, context)) return true;
			}
			return false;
		}
		case NodeType::BLOCK: {
			auto block = static_cast<BlockNode *>(node);
			for (auto *child : block->nodes) {
				if (checkUsesMapEntryProps(child, decl, context)) return true;
			}
			return false;
		}
		case NodeType::IF: {
			auto ifNode = static_cast<IfNode *>(node);
			if (checkUsesMapEntryProps(ifNode->condition, decl, context)) return true;
			if (checkUsesMapEntryProps(&ifNode->ifTrue, decl, context)) return true;
			if (ifNode->ifFalse && checkUsesMapEntryProps(ifNode->ifFalse, decl, context)) return true;
			return false;
		}
		case NodeType::SET: {
			auto setNode = static_cast<SetNode *>(node);
			if (checkUsesMapEntryProps(setNode->detach, decl, context)) return true;
			if (checkUsesMapEntryProps(setNode->value, decl, context)) return true;
			return false;
		}
		case NodeType::BINARY: {
			auto bin = static_cast<BinaryNode *>(node);
			if (checkUsesMapEntryProps(bin->left, decl, context)) return true;
			if (checkUsesMapEntryProps(bin->right, decl, context)) return true;
			return false;
		}
		case NodeType::UNARY: {
			auto un = static_cast<UnaryNode *>(node);
			if (checkUsesMapEntryProps(un->value, decl, context)) return true;
			return false;
		}
		case NodeType::CALL: {
			auto call = static_cast<CallNode *>(node);
			if (checkUsesMapEntryProps(call->caller, decl, context)) return true;
			for (auto *arg : call->arguments) {
				if (checkUsesMapEntryProps(arg, decl, context)) return true;
			}
			return false;
		}
		case NodeType::FOR: {
			auto forNode = static_cast<ForNode *>(node);
			if (checkUsesMapEntryProps(forNode->data, decl, context)) return true;
			if (checkUsesMapEntryProps(&forNode->body, decl, context)) return true;
			return false;
		}
		case NodeType::WHEN: {
			auto whenNode = static_cast<WhenNode *>(node);
			if (checkUsesMapEntryProps(whenNode->value, decl, context)) return true;
			if (checkUsesMapEntryProps(whenNode->ifNode, decl, context)) return true;
			return false;
		}
		case NodeType::CAST:
		case NodeType::RUNTIME_CAST: {
			auto cast = static_cast<CastNode *>(node);
			if (checkUsesMapEntryProps(cast->value, decl, context)) return true;
			return false;
		}
		case NodeType::NULL_COALESCING: {
			auto nc = static_cast<NullCoalescingNode *>(node);
			if (checkUsesMapEntryProps(nc->left, decl, context)) return true;
			if (checkUsesMapEntryProps(nc->right, decl, context)) return true;
			return false;
		}
		case NodeType::OPTIONAL_ACCESS: {
			auto opt = static_cast<OptionalAccessNode *>(node);
			if (checkUsesMapEntryProps(opt->value, decl, context)) return true;
			return false;
		}
		case NodeType::RET: {
			auto ret = static_cast<ReturnNode *>(node);
			if (checkUsesMapEntryProps(ret->value, decl, context)) return true;
			return false;
		}
		default:
			return false;
	}
}

ExprNode *ForNode::resolve(in_func) {
	// detach = static_cast<VarNode *>(detach->resolve(in_data));
	// switch (detach->kind) {
	// 	case NodeType::VAR:
	// 	case NodeType::GET_PROP: {
	// 		break;
	// 	}
	// 	default: {
	// 		throwError("Invalid assign target");
	// 	}
	// }
	data = static_cast<HasClassIdNode *>(data->resolve(in_data));
	body.resolve(in_data);
	return this;
}

ExprNode *ForNode::optimize(in_func) {
	detach = static_cast<VarNode *>(detach->optimize(in_data));
	if (detachValue != nullptr) {
		detachValue = static_cast<VarNode *>(detachValue->optimize(in_data));
	}
	switch (data->kind) {
		case NodeType::RANGE: {
			if (detachValue != nullptr || !destructureTargets.empty()) {
				throwError("Multiple loop variables are not supported for Range", "Use 'for (i in start..end)'.");
			}
			switch (detach->classId) {
				case Autolang::DefaultClass::nullClassId: {
					detach->declaration->classId =
					    Autolang::DefaultClass::intClassId;
					// Bien lap chua ro kieu duoc khai bao nullable luc parse (DebuggerLoop); Range luon cho Int khong null
					detach->declaration->nullable = false;
					detach->classId = Autolang::DefaultClass::intClassId;
					detach->nullable = false;
					break;
				}
				case Autolang::DefaultClass::intClassId: {
					break;
				}
				default: {
					throwError("Loop control variable for range must be of type Int", "Declare loop variable as Int (e.g., for (i: Int in 0..10)).");
				}
			}
			auto rangeNode = static_cast<RangeNode *>(data);
			data = static_cast<HasClassIdNode *>(rangeNode->optimize(in_data));
			rangeNode = static_cast<RangeNode *>(data);
			rangeNode->from = static_cast<HasClassIdNode *>(rangeNode->from->optimize(in_data));
			if (rangeNode->from->kind == NodeType::CONST_VAL) {
				static_cast<ConstValueNode *>(rangeNode->from)->isLoadPrimary =
				    false;
			}
			switch (rangeNode->from->classId) {
				case Autolang::DefaultClass::intClassId: {
					break;
				}
				default: {
					throwError("Range start value must be of type Int", "Ensure the starting expression of range (start..end) evaluates to an Int.");
				}
			}
			rangeNode->to = static_cast<HasClassIdNode *>(rangeNode->to->optimize(in_data));
			switch (rangeNode->to->classId) {
				case Autolang::DefaultClass::intClassId: {
					break;
				}
				default: {
					throwError("Range end value must be of type Int", "Ensure the ending expression of range (start..end) evaluates to an Int.");
				}
			}
			if (rangeNode->to->kind == NodeType::CONST_VAL) {
				static_cast<ConstValueNode *>(rangeNode->to)->isLoadPrimary =
				    true;
			}
			break;
		}
		case NodeType::CLASS_ACCESS: {
			throwError("Expected iterable value in 'for' loop", "Use an iterable collection like Array, Set, Map, or Range in the for loop.");
		}
		default: {
			data = static_cast<HasClassIdNode *>(data->optimize(in_data));
			if (collectionNode != nullptr) {
				collectionNode->declaration->classId = data->classId;
				collectionNode->declaration->nullable = data->isNullable();
				collectionNode = static_cast<VarNode *>(collectionNode->optimize(in_data));
			}
			if (data->classId == DefaultClass::stringClassId) {
				if (detachValue != nullptr) {
					throwError("Multiple loop variables are not supported for 'String'", "Use 'for (ch in str)'.");
				}
				if (!destructureTargets.empty()) {
					throwError("Destructuring is not supported for 'String'", "Use 'for (ch in str)'.");
				}
				switch (detach->classId) {
					case Autolang::DefaultClass::nullClassId: {
						detach->declaration->classId = DefaultClass::stringClassId;
						detach->declaration->nullable = false;
						detach->classId = DefaultClass::stringClassId;
						detach->nullable = false;
						break;
					}
					case Autolang::DefaultClass::stringClassId: {
						break;
					}
					default: {
						throwError(
						    "Type mismatch: expected 'String' but '" +
						    compile.classes[detach->classId]->getName(compile) +
						    "' found", "Loop control variable for String must be of type String.", "",
						    DiagnosticDetails::typeMismatch("String",
						                                    compile.classes[detach->classId]->getName(compile)));
						break;
					}
				}
				break;
			}
			auto classInfo = context.classInfo[data->classId];
			if (classInfo->genericTypeId.empty()) {
				throwError("Cannot iterate over type '" +
				           compile.classes[data->classId]->getName(compile) + "'", "Only Array, Set, Map, String, and Range types support iteration in for loops.");
			}
			auto clazz = compile.classes[data->classId];
			auto baseClassId = clazz->genericBaseClassId;
handleCollectionArray:
			switch (baseClassId) {
				case DefaultClass::setClassId:
				case DefaultClass::arrayClassId: {
					if (detachValue != nullptr) {
						throwError("Multiple loop variables are not supported for '" + clazz->getName(compile) +
						           "'", "Use 'for (item in list)' or iterate over a Map: 'for (key, value in map)'.");
					}
					auto classType = classInfo->genericTypeId[0];
					ClassId target = *classType->classId;
					switch (detach->classId) {
						case Autolang::DefaultClass::nullClassId: {
							detach->declaration->classId = target;
							detach->declaration->classDeclaration = classType;
							detach->declaration->nullable = classType->nullable;
							detach->classId = target;
							detach->classDeclaration = classType;
							detach->nullable = classType->nullable;
							break;
						}
						default: {
							if (target == detach->classId ||
							    compile.classes[detach->classId]
							        ->inheritance.get(target)) {
								if (!detach->isNullable() &&
								    classInfo->genericTypeId[0]->nullable) {
									throwError(
									    "Cannot assign nullable element to non-nullable variable", "Declare loop variable as nullable (T?) or ensure collection element type is non-nullable.");
								}
								break;
							}
							throwError(
							    "Type mismatch: expected '" +
							    compile.classes[target]->getName(compile) +
							    "' but '" +
							    compile.classes[detach->classId]->getName(
							        compile) +
							    "' found", "Ensure the loop control variable type matches the collection element type.", "",
							    DiagnosticDetails::typeMismatch(compile.classes[target]->getName(compile),
							                                    compile.classes[detach->classId]->getName(compile)));
							break;
						}
					}
					if (!destructureTargets.empty()) {
						auto elemClass = compile.classes[target];
						auto elemInfo = context.classInfo[target];
						bool isArrayElem = (target == DefaultClass::arrayClassId ||
						                    elemClass->genericBaseClassId == DefaultClass::arrayClassId);
						if (isArrayElem) {
							size_t insertIdx = 0;
							for (size_t k = 0; k < destructureTargets.size(); ++k) {
								auto *targetDecl = destructureTargets[k];
								if (!targetDecl) {
									continue;
								}
								auto *varElem = context.varPool.push(line, detach->declaration, false, false);
								auto *constIndex = context.constValuePool.push(line, (int64_t)k);
								auto *callGet = context.callNodePool.push(
								    line, 0, context.currentClassId, varElem,
								    lexerIdLRBRACKET, std::vector<HasClassIdNode *>{constIndex},
								    false, false, false);
								auto *optimizedProp = static_cast<HasClassIdNode *>(callGet->optimize(in_data));

								targetDecl->classId = optimizedProp->classId;
								targetDecl->nullable = optimizedProp->isNullable();
								targetDecl->classDeclaration = optimizedProp->classDeclaration;

								auto *varTarget = context.varPool.push(line, targetDecl, true, true);
								auto *setValue = context.setValuePool.push(line, varTarget, optimizedProp, false);
								auto *optSet = setValue->optimize(in_data);
								body.nodes.insert(body.nodes.begin() + insertIdx, optSet);
								insertIdx++;
							}
							destructureTargets.clear();
						} else {
							std::vector<LexerStringId> propNames;
							for (auto *memberDecl : elemInfo->member) {
								if (memberDecl) {
									propNames.push_back(memberDecl->baseName);
								}
							}
							if (destructureTargets.size() > propNames.size()) {
								throwError("Destructuring declaration has " + std::to_string(destructureTargets.size()) +
								           " variables, but type '" + elemClass->getName(compile) +
								           "' only has " + std::to_string(propNames.size()) +
								           " properties", "Check number of destructured variables");
							}
							size_t insertIdx = 0;
							for (size_t k = 0; k < destructureTargets.size(); ++k) {
								auto *targetDecl = destructureTargets[k];
								if (!targetDecl) {
									continue;
								}
								LexerStringId propId = propNames[k];
								auto *varElem = context.varPool.push(line, detach->declaration, false, false);
								auto *getProp = context.getPropPool.push(
								    line, nullptr, context.currentClassId, varElem, propId, false, false, false);
								auto *optimizedProp = static_cast<HasClassIdNode *>(getProp->optimize(in_data));

								targetDecl->classId = optimizedProp->classId;
								targetDecl->nullable = optimizedProp->isNullable();
								targetDecl->classDeclaration = optimizedProp->classDeclaration;

								auto *varTarget = context.varPool.push(line, targetDecl, true, true);
								auto *setValue = context.setValuePool.push(line, varTarget, optimizedProp, false);
								auto *optSet = setValue->optimize(in_data);
								body.nodes.insert(body.nodes.begin() + insertIdx, optSet);
								insertIdx++;
							}
							destructureTargets.clear();
						}
					}
					break;
				}
				case DefaultClass::mapClassId: {
					if (!destructureTargets.empty()) {
						if (destructureTargets.size() == 1) {
							DeclarationNode *keyDecl = destructureTargets[0];
							if (!keyDecl) {
								keyDecl = context.makeDeclarationNode(
								    in_data, line, context.createLexerStringIfNotExists(".unused_k"),
								    ".unused_k", nullptr, true,
								    context.currentFunctionId == context.mainFunctionId &&
								        !context.currentClosureNode,
								    false, true, true);
								keyDecl->classId = Autolang::DefaultClass::nullClassId;
							}
							detach = context.varPool.push(line, keyDecl, false, false);
							detachValue = nullptr;
							destructureTargets.clear();
						} else if (destructureTargets.size() == 2) {
							DeclarationNode *keyDecl = destructureTargets[0];
							if (!keyDecl) {
								keyDecl = context.makeDeclarationNode(
								    in_data, line, context.createLexerStringIfNotExists(".unused_k"),
								    ".unused_k", nullptr, true,
								    context.currentFunctionId == context.mainFunctionId &&
								        !context.currentClosureNode,
								    false, true, true);
								keyDecl->classId = Autolang::DefaultClass::nullClassId;
							}
							DeclarationNode *valDecl = destructureTargets[1];
							if (!valDecl) {
								valDecl = context.makeDeclarationNode(
								    in_data, line, context.createLexerStringIfNotExists(".unused_v"),
								    ".unused_v", nullptr, true,
								    context.currentFunctionId == context.mainFunctionId &&
								        !context.currentClosureNode,
								    false, true, true);
								valDecl->classId = Autolang::DefaultClass::nullClassId;
							}
							detach = context.varPool.push(line, keyDecl, false, false);
							detachValue = context.varPool.push(line, valDecl, false, false);
							destructureTargets.clear();
						} else {
							throwError("Cannot destructure " + std::to_string(destructureTargets.size()) +
							           " variables from Map", "Map only supports 1 or 2 loop variables: for (key in map) or for ((key, value) in map)");
						}
					} else if (detachValue == nullptr &&
					           (checkUsesMapEntryProps(&body, detach->declaration, context) ||
					            detach->declaration->baseName == lexerIdentry)) {
						auto entriesCall = context.callNodePool.push(
						    line, 0, context.currentClassId, data,
						    context.createLexerStringIfNotExists("entries"),
						    std::vector<HasClassIdNode *>(), false, false, false);
						data = static_cast<HasClassIdNode *>(entriesCall->optimize(in_data));
						if (collectionNode == nullptr) {
							auto collectionDecl = context.makeDeclarationNode(
							    in_data, line,
							    context.createLexerStringIfNotExists(".collection"), ".collection",
							    nullptr, true,
							    iteratorNode->declaration->isGlobal,
							    data->isNullable(), false, false, 0, line, 0);
							if (context.currentClosureNode) {
								collectionDecl->id = context.currentClosureNode->maxDeclaration++;
								if (collectionDecl->id >= context.currentClosureNode->declarationCount) {
									context.currentClosureNode->declarationCount = collectionDecl->id + 1;
								}
							} else {
								auto *targetFunc = iteratorNode->declaration->isGlobal
								    ? context.getMainFunction(in_data)
								    : context.getCurrentFunction(in_data);
								auto *targetFuncInfo = iteratorNode->declaration->isGlobal
								    ? context.getMainFunctionInfo(in_data)
								    : context.getCurrentFunctionInfo(in_data);
								collectionDecl->id = targetFunc->maxDeclaration++;
								if (targetFuncInfo && targetFunc->maxDeclaration > targetFuncInfo->declaration) {
									targetFuncInfo->declaration = targetFunc->maxDeclaration;
								}
							}
							collectionDecl->classId = data->classId;
							collectionNode =
							    context.varPool.push(line, collectionDecl, false, false);
							collectionNode->col = 0;
							collectionNode->endCol = 0;
						} else {
							collectionNode->declaration->classId = data->classId;
							collectionNode->declaration->nullable = data->isNullable();
						}
						collectionNode = static_cast<VarNode *>(collectionNode->optimize(in_data));
						clazz = compile.classes[data->classId];
						classInfo = context.classInfo[data->classId];
						baseClassId = clazz->genericBaseClassId;
						goto handleCollectionArray;
					}
					auto keyType = classInfo->genericTypeId[0];
					ClassId keyTarget = *keyType->classId;
					switch (detach->classId) {
						case Autolang::DefaultClass::nullClassId: {
							detach->declaration->classId = keyTarget;
							detach->declaration->classDeclaration = keyType;
							detach->declaration->nullable = keyType->nullable;
							detach->classId = keyTarget;
							detach->classDeclaration = keyType;
							detach->nullable = keyType->nullable;
							break;
						}
						default: {
							if (keyTarget == detach->classId ||
							    compile.classes[detach->classId]->inheritance.get(keyTarget)) {
								if (!detach->isNullable() && keyType->nullable) {
									throwError(
									    "Cannot assign nullable key to non-nullable variable", "Declare loop variable as nullable (K?) or ensure map key type is non-nullable.");
								}
								break;
							}
							throwError(
							    "Type mismatch: expected '" +
							    compile.classes[keyTarget]->getName(compile) +
							    "' but '" +
							    compile.classes[detach->classId]->getName(compile) +
							    "' found", "Ensure the loop key variable type matches the map key type.", "",
							    DiagnosticDetails::typeMismatch(compile.classes[keyTarget]->getName(compile),
							                                    compile.classes[detach->classId]->getName(compile)));
							break;
						}
					}
					if (detachValue != nullptr) {
						auto valType = classInfo->genericTypeId[1];
						ClassId valTarget = *valType->classId;
						switch (detachValue->classId) {
							case Autolang::DefaultClass::nullClassId: {
								detachValue->declaration->classId = valTarget;
								detachValue->declaration->classDeclaration = valType;
								detachValue->declaration->nullable = valType->nullable;
								detachValue->classId = valTarget;
								detachValue->classDeclaration = valType;
								detachValue->nullable = valType->nullable;
								break;
							}
							default: {
								if (valTarget == detachValue->classId ||
								    compile.classes[detachValue->classId]->inheritance.get(valTarget)) {
									if (!detachValue->isNullable() && valType->nullable) {
										throwError(
										    "Cannot assign nullable value to non-nullable variable", "Declare loop variable as nullable (V?) or ensure map value type is non-nullable.");
									}
									break;
								}
								throwError(
								    "Type mismatch: expected '" +
								    compile.classes[valTarget]->getName(compile) +
								    "' but '" +
								    compile.classes[detachValue->classId]->getName(compile) +
								    "' found", "Ensure the loop value variable type matches the map value type.", "",
								    DiagnosticDetails::typeMismatch(compile.classes[valTarget]->getName(compile),
								                                    compile.classes[detachValue->classId]->getName(compile)));
								break;
							}
						}
					}
					break;
				}
				default: {
					throwError("Cannot iterate over type '" + clazz->getName(compile) + "'", "Only Array, Set, Map, and Range types support iteration in for loops.");
				}
			}
			break;
		}
	}
	{
		// The last statement of a loop body is not the value of the closure or
		// branch around the loop
		ParserContext::SaveMustReturnValueNode mustReturnGuard(context);
		body.optimize(in_data);
	}
	return this;
}

ExprNode *ForNode::copy(in_func) {
	auto funcInfo = context.getCurrentFunctionInfo(in_data);
	auto newDetach = static_cast<VarNode *>(detach->copy(in_data));
	if (funcInfo && detach && detach->declaration && newDetach) {
		funcInfo->reflectDeclarationMap[detach->declaration] =
		    newDetach->declaration;
	}
	VarNode *newDetachValue = nullptr;
	if (detachValue) {
		newDetachValue = static_cast<VarNode *>(detachValue->copy(in_data));
		if (funcInfo && detachValue->declaration && newDetachValue) {
			funcInfo->reflectDeclarationMap[detachValue->declaration] =
			    newDetachValue->declaration;
		}
	}
	VarNode *newIteratorNode = nullptr;
	if (iteratorNode) {
		newIteratorNode = static_cast<VarNode *>(iteratorNode->copy(in_data));
		if (funcInfo && iteratorNode->declaration && newIteratorNode) {
			funcInfo->reflectDeclarationMap[iteratorNode->declaration] =
			    newIteratorNode->declaration;
		}
	}
	VarNode *newCollectionNode = nullptr;
	if (collectionNode) {
		newCollectionNode =
		    static_cast<VarNode *>(collectionNode->copy(in_data));
		if (funcInfo && collectionNode->declaration && newCollectionNode) {
			funcInfo->reflectDeclarationMap[collectionNode->declaration] =
			    newCollectionNode->declaration;
		}
	}
	std::vector<DeclarationNode *> newTargets;
	newTargets.reserve(destructureTargets.size());
	for (auto *target : destructureTargets) {
		newTargets.push_back(reflectDeclaration(in_data, target));
	}
	auto newNode = context.forPool.push(
	    line, newDetach,
	    static_cast<HasClassIdNode *>(data->copy(in_data)), newIteratorNode,
	    newDetachValue, newCollectionNode, std::move(newTargets));
	newNode->copySpanFrom(this);
	newNode->body.nodes.reserve(body.nodes.size());
	for (auto *node : body.nodes) {
		newNode->body.nodes.push_back(node->copy(in_data));
	}
	return newNode;
}

bool ForNode::putOptimizedRangeBytecode(in_func,
                                        std::vector<uint8_t> &bytecodes,
                                        BytecodePos &jumpIfFalseByte,
                                        BytecodePos &firstSkipByte) {
	OperatorId operatorId = static_cast<RangeNode *>(data)->lessThan
	                            ? OperatorId::OP_GREATER_EQ
	                            : OperatorId::OP_GREATER;
	auto *right = static_cast<RangeNode *>(data)->to;
	if (right->kind != NodeType::CONST_VAL) right = iteratorNode;
	if (cannotReadInPlace(right)) {
		return false;
	}
	switch (right->kind) {
		case NodeType::VAR: {
			auto rightNode = static_cast<VarNode *>(right);
			if (detach->declaration->isGlobal) {
				if (rightNode->declaration->isGlobal) {
					bytecodes.emplace_back(detach->declaration->isGlobal
					                           ? Opcode::PLUS_PLUS_GLOBAL
					                           : Opcode::PLUS_PLUS_LOCAL);
					put_opcode_u32(bytecodes, detach->declaration->id);
					bytecodes.emplace_back(Opcode::GLOBAL_CAL_GLOBAL_JUMP);
					bytecodes.emplace_back(operatorId);
					put_opcode_u32(bytecodes, detach->declaration->id);
					put_opcode_u32(bytecodes, rightNode->declaration->id);
					jumpIfFalseByte =
					    bytecodes.size() - context.currentBytecodePos;
					put_opcode_u32(bytecodes, 0);
					return true;
				}
				bytecodes.emplace_back(detach->declaration->isGlobal
				                           ? Opcode::PLUS_PLUS_GLOBAL
				                           : Opcode::PLUS_PLUS_LOCAL);
				put_opcode_u32(bytecodes, detach->declaration->id);
				bytecodes.emplace_back(Opcode::GLOBAL_CAL_LOCAL_JUMP);
				bytecodes.emplace_back(operatorId);
				put_opcode_u32(bytecodes, detach->declaration->id);
				put_opcode_u32(bytecodes, rightNode->declaration->id);
				jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
				put_opcode_u32(bytecodes, 0);
				return true;
			}
			if (rightNode->declaration->isGlobal) {
				bytecodes.emplace_back(detach->declaration->isGlobal
				                           ? Opcode::PLUS_PLUS_GLOBAL
				                           : Opcode::PLUS_PLUS_LOCAL);
				put_opcode_u32(bytecodes, detach->declaration->id);
				bytecodes.emplace_back(Opcode::LOCAL_CAL_GLOBAL_JUMP);
				bytecodes.emplace_back(operatorId);
				put_opcode_u32(bytecodes, detach->declaration->id);
				put_opcode_u32(bytecodes, rightNode->declaration->id);
				jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
				put_opcode_u32(bytecodes, 0);
				return true;
			}
			bytecodes.emplace_back(detach->declaration->isGlobal
			                           ? Opcode::PLUS_PLUS_GLOBAL
			                           : Opcode::PLUS_PLUS_LOCAL);
			put_opcode_u32(bytecodes, detach->declaration->id);
			bytecodes.emplace_back(Opcode::LOCAL_CAL_LOCAL_JUMP);
			bytecodes.emplace_back(operatorId);
			put_opcode_u32(bytecodes, detach->declaration->id);
			put_opcode_u32(bytecodes, rightNode->declaration->id);
			jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			return true;
		}
		case NodeType::CONST_VAL: {
			auto rightNode = static_cast<ConstValueNode *>(right);
			if (right->classId == Autolang::DefaultClass::nullClassId) {
				// throwError("Null must be cleared by optimizer");
				return false;
			}
			if (right->classId == Autolang::DefaultClass::boolClassId) {
				return false;
			}
			bytecodes.emplace_back(detach->declaration->isGlobal
			                           ? Opcode::PLUS_PLUS_GLOBAL
			                           : Opcode::PLUS_PLUS_LOCAL);
			put_opcode_u32(bytecodes, detach->declaration->id);
			bytecodes.emplace_back(detach->declaration->isGlobal
			                           ? Opcode::GLOBAL_CAL_CONST_JUMP
			                           : Opcode::LOCAL_CAL_CONST_JUMP);
			bytecodes.emplace_back(operatorId);
			put_opcode_u32(bytecodes, detach->declaration->id);
			put_opcode_u32(bytecodes, rightNode->id);
			jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			return true;
		}
		default: {
			break;
		}
	}
	return false;
}

void ForNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	BytecodePos jumpIfFalseByte;
	std::optional<BytecodePos> setupJumpIfFalse;
	switch (data->kind) {
		// for (detach in from..to) { body }
		case NodeType::RANGE: {
			auto rangeNode = static_cast<RangeNode *>(data);
			// detach = from
			rangeNode->from->putBytecodes(in_data, bytecodes);
			detach->isStore = true;
			detach->putBytecodes(in_data, bytecodes);

			// Snapshot before the first comparison, including for empty ranges.
			auto *bound = rangeNode->to;
			if (bound->kind != NodeType::CONST_VAL) {
				bound->putBytecodes(in_data, bytecodes);
				bytecodes.emplace_back(Opcode::CLONE);
				iteratorNode->isStore = true;
				iteratorNode->putBytecodes(in_data, bytecodes);
				iteratorNode->isStore = false;
				bound = iteratorNode;
			}
			detach->isStore = false;
			detach->putBytecodes(in_data, bytecodes);
			bound->putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(rangeNode->lessThan ? Opcode::LESS_THAN
			                                           : Opcode::LESS_THAN_EQ);
			bytecodes.emplace_back(Opcode::JUMP_IF_FALSE);
			setupJumpIfFalse = bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			bytecodes.emplace_back(Opcode::JUMP);
			BytecodePos firstSkipByte =
			    bytecodes.size() - context.currentBytecodePos;
			put_opcode_u32(bytecodes, 0);
			// detach++ => skip first
			continuePos = bytecodes.size() - context.currentBytecodePos;
			rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
			                   firstSkipByte,
			                   bytecodes.size() - context.currentBytecodePos);
			if (putOptimizedRangeBytecode(in_data, bytecodes, jumpIfFalseByte,
			                              firstSkipByte)) {

			} else {
				// compare
				detach->putBytecodes(in_data, bytecodes);
				bytecodes.emplace_back(Opcode::FAST_PLUS_PLUS);
				bound->putBytecodes(in_data, bytecodes);
				bytecodes.emplace_back(rangeNode->lessThan
				                           ? Opcode::LESS_THAN
				                           : Opcode::LESS_THAN_EQ);
				bytecodes.emplace_back(Opcode::JUMP_IF_FALSE);
				jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
				put_opcode_u32(bytecodes, 0);
			}
			rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
			                   firstSkipByte,
			                   bytecodes.size() - context.currentBytecodePos);
			break;
		}
		default: {
			data->optimize(in_data);
			if (data->classId == DefaultClass::stringClassId) {
				bytecodes.emplace_back(iteratorNode->declaration->isGlobal
				                           ? Opcode::GLOBAL_STORE_CONST
				                           : Opcode::LOCAL_STORE_CONST);
				put_opcode_u32(bytecodes, iteratorNode->declaration->id);
				put_opcode_u32(bytecodes, 0); // null value

				if (collectionNode != nullptr) {
					if (data->kind == NodeType::VAR) {
						static_cast<AccessNode *>(data)->isStore = false;
					}
					data->putBytecodes(in_data, bytecodes);
					bytecodes.emplace_back(collectionNode->declaration->isGlobal
					                           ? Opcode::STORE_GLOBAL
					                           : Opcode::STORE_LOCAL);
					put_opcode_u32(bytecodes, collectionNode->declaration->id);
				}

				continuePos = bytecodes.size() - context.currentBytecodePos;

				// Skip
				if (collectionNode != nullptr) {
					collectionNode->putBytecodes(in_data, bytecodes);
				} else {
					if (data->kind == NodeType::VAR) {
						static_cast<AccessNode *>(data)->isStore = false;
					}
					data->putBytecodes(in_data, bytecodes);
				}
				bytecodes.emplace_back(Opcode::FOR_STRING);
				bytecodes.emplace_back(iteratorNode->declaration->isGlobal
				                           ? Opcode::STORE_GLOBAL
				                           : Opcode::STORE_LOCAL);
				put_opcode_u32(bytecodes, detach->declaration->id);
				put_opcode_u32(bytecodes, iteratorNode->declaration->id);
				jumpIfFalseByte =
				    bytecodes.size() - context.currentBytecodePos;
				put_opcode_u32(bytecodes, 0);
				break;
			}
			auto clazz = compile.classes[data->classId];
			auto classInfo = context.classInfo[data->classId];
			if (classInfo->genericTypeId.empty()) {
				throwError("Cannot iterate over type '" + clazz->getName(compile) + "'", "Only Array, Set, Map, String, and Range types support iteration in for loops.");
			}
			auto baseClassId = clazz->genericBaseClassId;
			switch (baseClassId) {
				case DefaultClass::setClassId:
				case DefaultClass::arrayClassId: {
					bytecodes.emplace_back(iteratorNode->declaration->isGlobal
					                           ? Opcode::GLOBAL_STORE_CONST
					                           : Opcode::LOCAL_STORE_CONST);
					put_opcode_u32(bytecodes, iteratorNode->declaration->id);
					put_opcode_u32(bytecodes, 0); // null value

					if (collectionNode != nullptr) {
						if (data->kind == NodeType::VAR) {
							static_cast<AccessNode *>(data)->isStore = false;
						}
						data->putBytecodes(in_data, bytecodes);
						bytecodes.emplace_back(collectionNode->declaration->isGlobal
						                           ? Opcode::STORE_GLOBAL
						                           : Opcode::STORE_LOCAL);
						put_opcode_u32(bytecodes, collectionNode->declaration->id);
					}

					continuePos = bytecodes.size() - context.currentBytecodePos;

					// Skip
					if (collectionNode != nullptr) {
						collectionNode->putBytecodes(in_data, bytecodes);
					} else {
						if (data->kind == NodeType::VAR) {
							static_cast<AccessNode *>(data)->isStore = false;
						}
						data->putBytecodes(in_data, bytecodes);
					}
					bytecodes.emplace_back(baseClassId ==
					                               DefaultClass::arrayClassId
					                           ? Opcode::FOR_LIST
					                           : Opcode::FOR_SET);
					bytecodes.emplace_back(iteratorNode->declaration->isGlobal
					                           ? Opcode::STORE_GLOBAL
					                           : Opcode::STORE_LOCAL);
					put_opcode_u32(bytecodes, detach->declaration->id);
					put_opcode_u32(bytecodes, iteratorNode->declaration->id);
					jumpIfFalseByte =
					    bytecodes.size() - context.currentBytecodePos;
					put_opcode_u32(bytecodes, 0);
					break;
				}
				case DefaultClass::mapClassId: {
					bytecodes.emplace_back(iteratorNode->declaration->isGlobal
					                           ? Opcode::GLOBAL_STORE_CONST
					                           : Opcode::LOCAL_STORE_CONST);
					put_opcode_u32(bytecodes, iteratorNode->declaration->id);
					put_opcode_u32(bytecodes, 0); // null value

					if (collectionNode != nullptr) {
						if (data->kind == NodeType::VAR) {
							static_cast<AccessNode *>(data)->isStore = false;
						}
						data->putBytecodes(in_data, bytecodes);
						bytecodes.emplace_back(collectionNode->declaration->isGlobal
						                           ? Opcode::STORE_GLOBAL
						                           : Opcode::STORE_LOCAL);
						put_opcode_u32(bytecodes, collectionNode->declaration->id);
					}

					continuePos = bytecodes.size() - context.currentBytecodePos;

					// Skip
					if (collectionNode != nullptr) {
						collectionNode->putBytecodes(in_data, bytecodes);
					} else {
						if (data->kind == NodeType::VAR) {
							static_cast<AccessNode *>(data)->isStore = false;
						}
						data->putBytecodes(in_data, bytecodes);
					}
					if (detachValue == nullptr) {
						bytecodes.emplace_back(Opcode::FOR_MAP_KEY);
						bytecodes.emplace_back(iteratorNode->declaration->isGlobal
						                           ? Opcode::STORE_GLOBAL
						                           : Opcode::STORE_LOCAL);
						put_opcode_u32(bytecodes, detach->declaration->id);
						put_opcode_u32(bytecodes, iteratorNode->declaration->id);
						jumpIfFalseByte =
						    bytecodes.size() - context.currentBytecodePos;
						put_opcode_u32(bytecodes, 0);
					} else {
						bytecodes.emplace_back(Opcode::FOR_MAP_KEY_VALUE);
						bytecodes.emplace_back(iteratorNode->declaration->isGlobal
						                           ? Opcode::STORE_GLOBAL
						                           : Opcode::STORE_LOCAL);
						put_opcode_u32(bytecodes, detach->declaration->id);
						put_opcode_u32(bytecodes, detachValue->declaration->id);
						put_opcode_u32(bytecodes, iteratorNode->declaration->id);
						jumpIfFalseByte =
						    bytecodes.size() - context.currentBytecodePos;
						put_opcode_u32(bytecodes, 0);
					}
					break;
				}
				default: {
					throwError("Cannot iterate over type '" + clazz->getName(compile) + "'", "Only Array, Set, Map, and Range types support iteration in for loops.");
				}
			}
			break;
		}
	}
	// body
	auto lastMustReturnValueNode = context.mustReturnValueNode;
	context.mustReturnValueNode = nullptr;
	putBody(in_data, bytecodes);
	context.mustReturnValueNode = lastMustReturnValueNode;
	bytecodes.emplace_back(Opcode::JUMP);
	put_opcode_u32(bytecodes, continuePos);
	if (setupJumpIfFalse) {
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
		                   *setupJumpIfFalse,
		                   bytecodes.size() - context.currentBytecodePos);
	}
	rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
	                   jumpIfFalseByte,
	                   bytecodes.size() - context.currentBytecodePos);
	breakPos = bytecodes.size() - context.currentBytecodePos;
}

ForNode::~ForNode() {
	deleteNode(detach);
	deleteNode(data);
	deleteNode(iteratorNode);
	if (detachValue) {
		deleteNode(detachValue);
	}
	if (collectionNode) {
		deleteNode(collectionNode);
	}
}

} // namespace Autolang

#endif