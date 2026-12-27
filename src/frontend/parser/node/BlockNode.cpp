#ifndef BLOCK_NODE_CPP
#define BLOCK_NODE_CPP

#include <algorithm>
#include "Node.hpp"
#include "frontend/parser/ImplicitConversion.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

static AccessTarget extractAssignmentTarget(in_func, ExprNode *node, bool &outIsNonNull, bool typesKnown) {
	if (!node || node->kind != NodeType::SET) return {};
	auto setNode = static_cast<SetNode *>(node);
	if (!setNode->detach || !setNode->value) return {};
	AccessTarget decl;
	switch (setNode->detach->kind) {
	case NodeType::VAR:
	case NodeType::GET_PROP:
		decl = accessTargetOf(static_cast<HasClassIdNode *>(setNode->detach));
		break;
	case NodeType::UNKNOW: {
		auto unknow = static_cast<UnknowNode *>(setNode->detach);
		auto found = context.findDeclaration(in_data, unknow->line, unknow->nameId, true);
		if (found && (found->kind == NodeType::VAR || found->kind == NodeType::GET_PROP)) {
			decl = accessTargetOf(found);
		}
		break;
	}
	default:
		break;
	}
	if (!decl) return {};
	outIsNonNull = !setNode->value->isNullable();
	// Block-like values only learn whether they can be null in optimize
	if (!typesKnown) {
		switch (setNode->value->kind) {
		case NodeType::IF:
		case NodeType::WHEN:
		case NodeType::TRY_CATCH:
		case NodeType::BLOCK:
		case NodeType::NULL_COALESCING:
			outIsNonNull = false;
			break;
		default:
			break;
		}
	}
	return decl;
}

enum class VarBranchStatus {
	UNMODIFIED,
	ASSIGNED_NON_NULL,
	ASSIGNED_NULLABLE,
	EXITS_EARLY
};

bool alwaysExits(const ExprNode *node) {
	if (!node) return false;
	switch (node->kind) {
		case NodeType::RET:
		case NodeType::THROW:
		case NodeType::SKIP:
			return true;
		case NodeType::BLOCK: {
			auto &nodes = static_cast<const BlockNode *>(node)->nodes;
			return !nodes.empty() && alwaysExits(nodes.back());
		}
		case NodeType::IF: {
			auto *ifNode = static_cast<const IfNode *>(node);
			return ifNode->ifFalse && alwaysExits(&ifNode->ifTrue) && alwaysExits(ifNode->ifFalse);
		}
		case NodeType::WHEN:
			return alwaysExits(static_cast<const WhenNode *>(node)->ifNode);
		default:
			return false;
	}
}

template <typename Container>
static VarBranchStatus analyzeVarInBranch(in_func, const Container &nodes, const AccessTarget &targetDecl, bool typesKnown) {
	if (nodes.empty() || !nodes.back()) return VarBranchStatus::UNMODIFIED;
	if (alwaysExits(nodes.back())) {
		return VarBranchStatus::EXITS_EARLY;
	}
	for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
		ExprNode *stmt = *it;
		if (!stmt) continue;
		bool isNonNull = false;
		auto decl = extractAssignmentTarget(in_data, stmt, isNonNull, typesKnown);
		if (decl == targetDecl) {
			return isNonNull ? VarBranchStatus::ASSIGNED_NON_NULL : VarBranchStatus::ASSIGNED_NULLABLE;
		}
	}
	return VarBranchStatus::UNMODIFIED;
}

static void checkAndApplyGuardCasts(in_func, ExprNode *node, SmallVector<SmartCastInfo, 4> &activeGuardCasts, bool typesKnown) {
	if (!node) return;

	// Null coalescing guard analysis (e.g., val x = n ?: return)
	auto extractElvisNodeLocal = [](ExprNode *n) -> NullCoalescingNode * {
		if (!n) return nullptr;
		if (n->kind == NodeType::NULL_COALESCING) {
			return static_cast<NullCoalescingNode *>(n);
		}
		if (n->kind == NodeType::SET) {
			auto *sn = static_cast<SetNode *>(n);
			if (sn->value && sn->value->kind == NodeType::NULL_COALESCING) {
				return static_cast<NullCoalescingNode *>(sn->value);
			}
		}
		return nullptr;
	};

	auto *nc = extractElvisNodeLocal(node);
	if (nc && nc->right) {
		bool rightEndsEarly = (nc->right->kind == NodeType::SKIP || nc->right->kind == NodeType::RET || nc->right->kind == NodeType::THROW);
		if (!rightEndsEarly && nc->right->kind == NodeType::BLOCK) {
			auto *block = static_cast<BlockNode *>(nc->right);
			if (!block->nodes.empty() && block->nodes.back()) {
				auto lastKind = block->nodes.back()->kind;
				rightEndsEarly = (lastKind == NodeType::SKIP || lastKind == NodeType::RET || lastKind == NodeType::THROW);
			}
		}
		if (rightEndsEarly) {
			auto extractRootVar = [](ExprNode *expr) -> DeclarationNode * {
				if (!expr) return nullptr;
				if (expr->kind == NodeType::VAR) return static_cast<VarNode *>(expr)->declaration;
				if (expr->kind == NodeType::OPTIONAL_ACCESS) {
					auto *opt = static_cast<OptionalAccessNode *>(expr);
					if (opt->value && opt->value->kind == NodeType::VAR) return static_cast<VarNode *>(opt->value)->declaration;
				}
				return nullptr;
			};
			auto *targetDecl = extractRootVar(nc->left);
			if (targetDecl) {
				SmartCastInfo info;
				info.declaration = targetDecl;
				info.targetNullable = false;
				info.apply();
				activeGuardCasts.push_back(info);
			}
		}
	}

	// "when" is a chain of if statements
	if (node->kind == NodeType::WHEN) {
		node = static_cast<WhenNode *>(node)->ifNode;
		if (!node) return;
	}

	// Without a break, a loop ends only when its condition is false
	if (node->kind == NodeType::WHILE) {
		auto *loop = static_cast<WhileNode *>(node);
		if (loop->hasBreak) return;
		for (auto &cast : loop->falseCasts) {
			if (!cast.declaration || cast.targetNullable) continue;
			cast.apply();
			activeGuardCasts.push_back(cast);
		}
		return;
	}

	// If statement flow analysis
	if (node->kind == NodeType::IF) {
		auto ifNode = static_cast<IfNode *>(node);
		if (!ifNode->ifFalse) {
			bool returns = ifNode->trueBranchReturns;
			if (!returns) returns = alwaysExits(&ifNode->ifTrue);
			for (auto &cast : ifNode->falseCasts) {
				if (!cast.declaration) continue;
				if (returns) {
					cast.apply();
					activeGuardCasts.push_back(cast);
				} else if (!cast.targetNullable) {
					auto status = analyzeVarInBranch(in_data, ifNode->ifTrue.nodes, cast.target(), typesKnown);
					if (status == VarBranchStatus::ASSIGNED_NON_NULL || status == VarBranchStatus::EXITS_EARLY) {
						cast.apply();
						activeGuardCasts.push_back(cast);
					}
				}
			}
		} else if (ifNode->ifFalse) {
			bool returns = ifNode->falseBranchReturns;
			if (!returns) returns = alwaysExits(ifNode->ifFalse);
			if (returns) {
				for (auto &cast : ifNode->trueCasts) {
					cast.apply();
					activeGuardCasts.push_back(cast);
				}
			}

			SmallVector<AccessTarget, 4> candidates;
			for (auto &c : ifNode->trueCasts) {
				if (c.declaration && std::find(candidates.begin(), candidates.end(), c.target()) == candidates.end()) {
					candidates.push_back(c.target());
				}
			}
			for (auto &c : ifNode->falseCasts) {
				if (c.declaration && std::find(candidates.begin(), candidates.end(), c.target()) == candidates.end()) {
					candidates.push_back(c.target());
				}
			}
			for (auto *stmt : ifNode->ifTrue.nodes) {
				bool isNonNull = false;
				auto d = extractAssignmentTarget(in_data, stmt, isNonNull, typesKnown);
				if (d && std::find(candidates.begin(), candidates.end(), d) == candidates.end()) {
					candidates.push_back(d);
				}
			}

			for (auto &decl : candidates) {
				bool trueNonNull = false;
				for (auto &c : ifNode->trueCasts) {
					if (c.target() == decl && !c.targetNullable) {
						trueNonNull = true;
						break;
					}
				}
				auto trueStatus = analyzeVarInBranch(in_data, ifNode->ifTrue.nodes, decl, typesKnown);
				if (trueStatus == VarBranchStatus::ASSIGNED_NON_NULL || trueStatus == VarBranchStatus::EXITS_EARLY) {
					trueNonNull = true;
				} else if (trueStatus == VarBranchStatus::ASSIGNED_NULLABLE) {
					trueNonNull = false;
				}

				bool falseNonNull = false;
				for (auto &c : ifNode->falseCasts) {
					if (c.target() == decl && !c.targetNullable) {
						falseNonNull = true;
						break;
					}
				}
				auto falseStatus = analyzeVarInBranch(in_data, ifNode->ifFalse->nodes, decl, typesKnown);
				if (falseStatus == VarBranchStatus::ASSIGNED_NON_NULL || falseStatus == VarBranchStatus::EXITS_EARLY) {
					falseNonNull = true;
				} else if (falseStatus == VarBranchStatus::ASSIGNED_NULLABLE) {
					falseNonNull = false;
				}

				if (trueNonNull && falseNonNull) {
					SmartCastInfo info;
					info.declaration = decl.declaration;
					info.path = decl.path;
					info.targetNullable = false;
					info.apply();
					activeGuardCasts.push_back(info);
				}
			}
		}
	}
}

// A statement that fails inside a closure leaves the closure as the current
// one. The statements after it must see the state from before the failure.
struct ErrorRecovery {
	ParserContext &context;
	CreateClosureNode *closureNode;
	HasClassIdNode *mustReturnValueNode;
	JumpIfNullNode *jumpIfNullNode;
	explicit ErrorRecovery(ParserContext &context)
	    : context(context), closureNode(context.currentClosureNode),
	      mustReturnValueNode(context.mustReturnValueNode),
	      jumpIfNullNode(context.jumpIfNullNode) {}
	void restore() {
		context.currentClosureNode = closureNode;
		context.mustReturnValueNode = mustReturnValueNode;
		context.jumpIfNullNode = jumpIfNullNode;
	}
};

ExprNode *BlockNode::resolve(in_func) {
	ParserContext::mode = mode;
	size_t i = 0;
	ErrorRecovery errorRecovery(context);
	SmallVector<SmartCastInfo, 4> activeGuardCasts;
	while (i < nodes.size()) {
		if (nodes[i] == nullptr) {
			nodes.erase(nodes.begin() + i);
			continue;
		}
		try {
			nodes[i] = nodes[i]->resolve(in_data);
		} catch (const ParserError &err) {
			errorRecovery.restore();
			context.hasError = true;
			context.logError(err);
			nodes[i] = nullptr;
			++i;
			continue;
		}
		if (nodes[i] && nodes[i]->kind == NodeType::BLOCK) {
			auto subBlock = static_cast<BlockNode *>(nodes[i]);
			auto subNodes = std::move(subBlock->nodes);
			nodes.erase(nodes.begin() + i);
			nodes.insert(nodes.begin() + i, subNodes.begin(), subNodes.end());
			continue;
		}
		if (nodes[i]) {
			checkAndApplyGuardCasts(in_data, nodes[i], activeGuardCasts, false);
		}
		++i;
	}
	for (auto it = activeGuardCasts.rbegin(); it != activeGuardCasts.rend(); ++it) {
		it->restore();
	}
	return this;
}

void BlockNode::rewrite(in_func, uint8_t *bytecodes) {
	for (auto *node : nodes) {
		if (!node) continue;
		node->rewrite(in_data, bytecodes);
	}
}

void BlockNode::refresh() {
	for (auto *node : nodes) {
		ExprNode::deleteNode(node);
	}
	nodes.clear();
}

void BlockNode::loadReturnValueClassId(in_func, uint32_t line,
                                       std::optional<ClassId> &currentClassId,
                                       ClassId newClassId) {
	if (!currentClassId) {
		// std::cerr << compile.classes[newClassId]->getName(compile) << "\n";
		currentClassId = newClassId;
		return;
	}
	if (*currentClassId == newClassId) {
		return;
	}
	if ((*currentClassId == DefaultClass::intClassId ||
	     *currentClassId == DefaultClass::floatClassId) &&
	    (newClassId == DefaultClass::intClassId ||
	     newClassId == DefaultClass::floatClassId)) {
		currentClassId = DefaultClass::floatClassId;
		autoCastToFloat = true;
		return;
	}
	if (*currentClassId < compile.classes.size() && compile.classes[*currentClassId] &&
	    compile.classes[*currentClassId]->inheritance.get(newClassId)) {
		currentClassId = newClassId;
		return;
	}
	if (newClassId < compile.classes.size() && compile.classes[newClassId] &&
	    compile.classes[newClassId]->inheritance.get(*currentClassId)) {
		return;
	}
	ClassId commonId = ExprNode::getCommonSuperType(in_data, *currentClassId, newClassId);
	currentClassId = commonId;
}

void BlockNode::loadClassNode(in_func, ExprNode *&node,
                              std::optional<ClassId> &currentClassId,
                              bool &nullable, bool &isStatic, bool &hasValue,
                              ClassDeclaration *&newClassDeclaration) {
	if (!node) return;
	switch (node->kind) {
		case NodeType::CALL: {
			node = node->optimize(in_data);

			auto *n = static_cast<HasClassIdNode *>(node);
			if (n->classId == DefaultClass::voidClassId)
				break;
			if (!hasValue) {
				hasValue = true;
			}
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			switch (n->classId) {
				case DefaultClass::intClassId: {
					if (currentClassId == DefaultClass::floatClassId) {
						node = static_cast<HasClassIdNode *>(
						    context.castPool
						        .push(n, DefaultClass::floatClassId)
						        ->resolve(in_data));
						node = node->optimize(in_data);
					}
					break;
				}
				case DefaultClass::functionClassId: {
					newClassDeclaration = n->classDeclaration;
					break;
				}
				default: {
					if (n->classDeclaration && !n->classDeclaration->inputClassId.empty()) {
						newClassDeclaration = n->classDeclaration;
					}
					break;
				}
			}
			if (!nullable) {
				nullable = n->isNullable();
			}
			if (isStatic) {
				isStatic = n->isStaticValue();
			}
			break;
		}
		case NodeType::CREATE_SET: {
			auto n = static_cast<HasClassIdNode *>(node);
			if (!hasValue) {
				hasValue = true;
			}
			ClassId targetExpectedClassId = DefaultClass::nullClassId;
			if (context.mustReturnValueNode) {
				if (context.mustReturnValueNode->kind == NodeType::IF) {
					targetExpectedClassId = static_cast<IfNode *>(context.mustReturnValueNode)->classId;
				} else if (context.mustReturnValueNode->kind == NodeType::TRY_CATCH) {
					auto *tc = static_cast<TryCatchNode *>(context.mustReturnValueNode);
					if (tc->classId != DefaultClass::voidClassId) {
						targetExpectedClassId = tc->classId;
					}
				} else if (context.mustReturnValueNode->kind == NodeType::CREATE_CLOSURE) {
					auto *cn = static_cast<CreateClosureNode *>(context.mustReturnValueNode);
					if (cn->classDeclaration && !cn->classDeclaration->inputClassId.empty() && cn->classDeclaration->inputClassId[0]) {
						if (cn->classDeclaration->inputClassId[0]->classId) {
							targetExpectedClassId = *cn->classDeclaration->inputClassId[0]->classId;
						}
					}
				}
			}
			auto checkExpectedTarget = [&](HasClassIdNode *targetNode) {
				if (targetExpectedClassId != DefaultClass::nullClassId && targetExpectedClassId != DefaultClass::anyClassId) {
					bool ok = (targetNode->classId == targetExpectedClassId);
					if (!ok && targetNode->classId != DefaultClass::nullClassId && targetExpectedClassId < compile.classes.size() && compile.classes[targetNode->classId]) {
						ok = compile.classes[targetNode->classId]->inheritance.get(targetExpectedClassId) ||
						     canImplicitConvert(in_data, targetExpectedClassId, targetNode);
					}
					if (!ok) {
						targetNode->throwError("Type mismatch: expected '" +
						              compile.classes[targetExpectedClassId]->getName(compile) +
						              "' but found '" +
						              compile.classes[targetNode->classId]->getName(compile) + "'",
						              "Assigned expression type does not match target type.", "TYPE_MISMATCH",
						    DiagnosticDetails::typeMismatch(compile.classes[targetExpectedClassId]->getName(compile),
						                                    compile.classes[targetNode->classId]->getName(compile)));
					}
				}
			};
			if (!currentClassId) {
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				currentClassId = n->classId;
				if (n->classDeclaration) {
					newClassDeclaration = n->classDeclaration;
				}
				break;
			}
			if (n->classDeclaration) {
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				loadReturnValueClassId(in_data, line, currentClassId,
				                       n->classId);
				break;
			}
			if (n->classId == DefaultClass::nullClassId) {
				if (*currentClassId < compile.classes.size() && compile.classes[*currentClassId] &&
				    compile.classes[*currentClassId]->genericBaseClassId == DefaultClass::mapClassId) {
					node = context.createMapPool.push(
					    node->line, nullptr,
					    std::vector<
					        std::pair<HasClassIdNode *, HasClassIdNode *>>{});
					n = static_cast<HasClassIdNode *>(node);
					n->classId = *currentClassId;
				} else if (*currentClassId < compile.classes.size() && compile.classes[*currentClassId] &&
				           compile.classes[*currentClassId]->genericBaseClassId == DefaultClass::setClassId) {
					n->classId = *currentClassId;
				}
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				loadReturnValueClassId(in_data, line, currentClassId, n->classId);
				break;
			}
			node = n->optimize(in_data);
			n = static_cast<HasClassIdNode *>(node);
			checkExpectedTarget(n);
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			break;
		}
		case NodeType::CREATE_MAP:
		case NodeType::CREATE_ARRAY: {
			auto n = static_cast<HasClassIdNode *>(node);
			if (!hasValue) {
				hasValue = true;
			}
			ClassId targetExpectedClassId = DefaultClass::nullClassId;
			if (context.mustReturnValueNode) {
				if (context.mustReturnValueNode->kind == NodeType::IF) {
					targetExpectedClassId = static_cast<IfNode *>(context.mustReturnValueNode)->classId;
				} else if (context.mustReturnValueNode->kind == NodeType::TRY_CATCH) {
					auto *tc = static_cast<TryCatchNode *>(context.mustReturnValueNode);
					if (tc->classId != DefaultClass::voidClassId) {
						targetExpectedClassId = tc->classId;
					}
				} else if (context.mustReturnValueNode->kind == NodeType::CREATE_CLOSURE) {
					auto *cn = static_cast<CreateClosureNode *>(context.mustReturnValueNode);
					if (cn->classDeclaration && !cn->classDeclaration->inputClassId.empty() && cn->classDeclaration->inputClassId[0]) {
						if (cn->classDeclaration->inputClassId[0]->classId) {
							targetExpectedClassId = *cn->classDeclaration->inputClassId[0]->classId;
						}
					}
				}
			}
			auto checkExpectedTarget = [&](HasClassIdNode *targetNode) {
				if (targetExpectedClassId != DefaultClass::nullClassId && targetExpectedClassId != DefaultClass::anyClassId) {
					bool ok = (targetNode->classId == targetExpectedClassId);
					if (!ok && targetNode->classId != DefaultClass::nullClassId && targetExpectedClassId < compile.classes.size() && compile.classes[targetNode->classId]) {
						ok = compile.classes[targetNode->classId]->inheritance.get(targetExpectedClassId) ||
						     canImplicitConvert(in_data, targetExpectedClassId, targetNode);
					}
					if (!ok) {
						targetNode->throwError("Type mismatch: expected '" +
						              compile.classes[targetExpectedClassId]->getName(compile) +
						              "' but found '" +
						              compile.classes[targetNode->classId]->getName(compile) + "'",
						              "Assigned expression type does not match target type.", "TYPE_MISMATCH",
						    DiagnosticDetails::typeMismatch(compile.classes[targetExpectedClassId]->getName(compile),
						                                    compile.classes[targetNode->classId]->getName(compile)));
					}
				}
			};
			if (!currentClassId) {
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				currentClassId = n->classId;
				if (n->classDeclaration) {
					newClassDeclaration = n->classDeclaration;
				}
				break;
			}
			if (n->classDeclaration) {
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				loadReturnValueClassId(in_data, line, currentClassId,
				                       n->classId);
				break;
			}
			if (n->classId == DefaultClass::nullClassId) {
				ClassId expectedBase = (node->kind == NodeType::CREATE_ARRAY) ? DefaultClass::arrayClassId : DefaultClass::mapClassId;
				if (*currentClassId < compile.classes.size() && compile.classes[*currentClassId] &&
				    compile.classes[*currentClassId]->genericBaseClassId == expectedBase) {
					n->classId = *currentClassId;
				}
				node = n->optimize(in_data);
				n = static_cast<HasClassIdNode *>(node);
				checkExpectedTarget(n);
				loadReturnValueClassId(in_data, line, currentClassId, n->classId);
				return;
			}
			node = n->optimize(in_data);
			n = static_cast<HasClassIdNode *>(node);
			checkExpectedTarget(n);
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			break;
		}
		case NodeType::CREATE_CLOSURE: {
			auto n = static_cast<CreateClosureNode *>(node);
			if (!hasValue) {
				hasValue = true;
			}
			if (currentClassId &&
			    currentClassId != DefaultClass::functionClassId) {
				n->throwError(
				    "Cannot cast 'Function' to '" +
				    compile.classes[*currentClassId]->getName(compile) + "'" +
				    "", "A closure expression cannot be assigned or returned as a non-Function type.", "",
				    DiagnosticDetails::typeMismatch(compile.classes[*currentClassId]->getName(compile),
				                                    "Function"));
			}
			if (newClassDeclaration) {
				// if (n->mustInfer) {
				n->inferFrom(in_data, newClassDeclaration);
				// }
				node = node->optimize(in_data);
				n = static_cast<CreateClosureNode *>(node);
				if (!newClassDeclaration->isSame(n->classDeclaration)) {
					n->throwError("Cannot cast '" +
					              newClassDeclaration->getName(in_data) +
					              "' to '" +
					              n->classDeclaration->getName(in_data) + "'" +
					              "", "Ensure closure parameter and return signatures match the expected Function declaration.", "",
					    DiagnosticDetails::typeMismatch(n->classDeclaration->getName(in_data),
					                                    newClassDeclaration->getName(in_data)));
				}
			} else {
				node = node->optimize(in_data);
				n = static_cast<CreateClosureNode *>(node);
				newClassDeclaration = n->classDeclaration;
				currentClassId = DefaultClass::functionClassId;
			}
			if (!nullable) {
				nullable = n->isNullable();
			}
			if (isStatic) {
				isStatic = n->isStaticValue();
			}
			break;
		}
		case NodeType::PAIR:
		case NodeType::CAST:
		case NodeType::RUNTIME_CAST:
		case NodeType::NULL_COALESCING:
		case NodeType::OPTIONAL_ACCESS:
		case NodeType::UNARY:
		case NodeType::CONST_VAL:
		case NodeType::BINARY:
		case NodeType::GET_PROP:
		case NodeType::VAR: {
			if (!hasValue) {
				hasValue = true;
			}
			if (node->kind == NodeType::NULL_COALESCING) {
				auto *nc = static_cast<NullCoalescingNode *>(node);
				if (nc->classId == DefaultClass::nullClassId &&
				    currentClassId &&
				    *currentClassId != DefaultClass::nullClassId &&
				    *currentClassId != DefaultClass::anyClassId &&
				    *currentClassId != DefaultClass::voidClassId) {
					nc->classId = *currentClassId;
				}
			}
			node = node->optimize(in_data);
			auto n = static_cast<HasClassIdNode *>(node);
			if (n->isNullable()) {
				if (!nullable) {
					nullable = true;
				}
				if (n->kind == NodeType::CONST_VAL) {
					break;
				}
			}
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			switch (n->classId) {
				case DefaultClass::intClassId: {
					if (currentClassId == DefaultClass::floatClassId) {
						node = static_cast<HasClassIdNode *>(
						    context.castPool
						        .push(n, DefaultClass::floatClassId)
						        ->resolve(in_data));
						node = node->optimize(in_data);
					}
					break;
				}
				case DefaultClass::functionClassId: {
					newClassDeclaration = n->classDeclaration;
					break;
				}
				default: {
					if (n->classDeclaration && !n->classDeclaration->inputClassId.empty()) {
						newClassDeclaration = n->classDeclaration;
					}
					break;
				}
			}
			if (isStatic) {
				isStatic = n->isStaticValue();
			}
			break;
		}
		case NodeType::WHEN: {
			node = node->optimize(in_data);
			auto *n = static_cast<WhenNode *>(node);

			if (!n->ifNode || n->classId == DefaultClass::nullClassId) {
				break;
			}

			if (!hasValue && n->ifNode->mustReturnValue) {
				hasValue = true;
			}

			if (autoCastToFloat) {
				n->ifNode->ifTrue.autoCastToFloat = true;
				if (n->ifNode->ifFalse) {
					n->ifNode->ifFalse->autoCastToFloat = true;
				}
			}

			if (n->ifNode->mustReturnValue && n->classId != DefaultClass::voidClassId) {
				loadReturnValueClassId(in_data, line, currentClassId, n->classId);
				if (!nullable) {
					nullable = n->isNullable();
				}
				if (isStatic) {
					isStatic = n->isStaticValue();
				}
				if (n->classDeclaration) {
					newClassDeclaration = n->classDeclaration;
				}
			}
			break;
		}
		case NodeType::IF: {
			node = node->optimize(in_data);
			auto *n = static_cast<IfNode *>(node);

			if (n->classId == DefaultClass::nullClassId) {
				break;
			}

			if (!hasValue && n->mustReturnValue) {
				hasValue = true;
			}

			if (autoCastToFloat) {
				n->ifTrue.autoCastToFloat = true;
				if (n->ifFalse) {
					n->ifFalse->autoCastToFloat = true;
				}
			}

			if (n->mustReturnValue && n->classId != DefaultClass::voidClassId) {
				loadReturnValueClassId(in_data, line, currentClassId, n->classId);
				if (!nullable) {
					nullable = n->isNullable();
				}
				if (isStatic) {
					isStatic = n->isStaticValue();
				}
				if (n->classDeclaration) {
					newClassDeclaration = n->classDeclaration;
				}
			}
			break;
		}
		case NodeType::TRY_CATCH: {
			auto *tc = static_cast<TryCatchNode *>(node);
			bool parentRequiresValue = false;
			if (context.mustReturnValueNode) {
				if (context.mustReturnValueNode->kind == NodeType::IF) {
					parentRequiresValue = static_cast<IfNode *>(context.mustReturnValueNode)->mustReturnValue;
				} else if (context.mustReturnValueNode->kind == NodeType::TRY_CATCH) {
					parentRequiresValue = static_cast<TryCatchNode *>(context.mustReturnValueNode)->mustReturnValue;
				} else if (context.mustReturnValueNode->kind == NodeType::CREATE_CLOSURE) {
					auto *cn = static_cast<CreateClosureNode *>(context.mustReturnValueNode);
					if (cn->inferReturn && tc->hasCatch) {
						for (auto *ret : cn->inferredReturns) {
							if (ret->value && ret->value->classId != DefaultClass::voidClassId) {
								parentRequiresValue = true;
								break;
							}
						}
					}
					if (cn->classDeclaration && !cn->classDeclaration->inputClassId.empty() && cn->classDeclaration->inputClassId[0]) {
						parentRequiresValue = (cn->classDeclaration->inputClassId[0]->classId.has_value() &&
						                       *cn->classDeclaration->inputClassId[0]->classId != DefaultClass::voidClassId &&
						                       *cn->classDeclaration->inputClassId[0]->classId != DefaultClass::nullClassId);
					}
				}
			}
			if (parentRequiresValue && !tc->mustReturnValue) {
				if (!tc->hasCatch) {
					tc->throwError(
					    "'try' expression must return a value, so it must have a 'catch' branch",
					    "Add a 'catch (e) { ... }' branch to handle exceptions when evaluated as an expression");
				}
				tc->mustReturnValue = true;
			}
			node = tc->optimize(in_data);
			tc = static_cast<TryCatchNode *>(node);
			if (autoCastToFloat) {
				tc->body.autoCastToFloat = true;
				for (auto &clause : tc->catchClauses) {
					clause.body.autoCastToFloat = true;
				}
			}
			if (tc->mustReturnValue) {
				if (tc->classId != DefaultClass::voidClassId) {
					if (!hasValue) {
						hasValue = true;
					}
					loadReturnValueClassId(in_data, line, currentClassId, tc->classId);
					if (tc->classDeclaration) {
						newClassDeclaration = tc->classDeclaration;
					}
					if (!nullable) {
						nullable = tc->isNullable();
					}
					if (isStatic) {
						isStatic = tc->isStaticValue();
					}
				}
			} else {
				bool anyCatchHasValue = false;
				for (auto &clause : tc->catchClauses) {
					if (clause.body.hasValue()) {
						anyCatchHasValue = true;
						break;
					}
				}
				if (tc->body.hasValue() || anyCatchHasValue ||
				    (tc->hasFinally && tc->finallyBody.hasValue())) {
					hasValue = true;
				}
				if (context.currentClosureNode && context.currentClosureNode->funcId) {
					auto func = compile.functions[*context.currentClosureNode->funcId];
					if (func->returnId != DefaultClass::nullClassId &&
					    func->returnId != DefaultClass::voidClassId) {
						currentClassId = func->returnId;
					}
				}
			}
			break;
		}
		case NodeType::RET: {
			auto n = static_cast<ReturnNode *>(node);

			if (!context.currentClosureNode || context.currentClosureNode->inferReturn) {
				node = node->optimize(in_data);
				break;
			}

			if (!context.mustReturnValueNode || context.mustReturnValueNode->kind != NodeType::CREATE_CLOSURE) {
				auto &closureBody = context.currentClosureNode->body;
				if (n->value) {
					if (closureBody.autoCastToFloat) {
						n->value = static_cast<HasClassIdNode *>(
						    context.castPool
						        .push(n->value, DefaultClass::floatClassId)
						        ->resolve(in_data));
						node = n->optimize(in_data);
						break;
					}
					auto value = static_cast<ExprNode *>(n->value);
					bool closureHasValue = closureBody.hasValue();
					loadClassNode(in_data, value,
					              *context.currentClosureCurrentClassId,
					              *context.currentClosureNullable,
					              *context.currentClosureIsStatic,
					              closureHasValue, newClassDeclaration);
					if (closureHasValue && context.currentClosureCurrentClassId->has_value()) {
						closureBody.classId = **context.currentClosureCurrentClassId;
					}
					node = n->optimize(in_data);
					break;
				}
				node = n->optimize(in_data);
				if (*context.currentClosureCurrentClassId) {
					if (*context.currentClosureCurrentClassId !=
					    DefaultClass::voidClassId) {
						throwError(
						    "Cannot cast '" +
						    compile
						        .classes[**context.currentClosureCurrentClassId]
						        ->getName(compile) +
						    "' to 'Void'" +
						    "", "Function with 'Void' return type cannot return a value.", "",
						    DiagnosticDetails::typeMismatch("Void",
						                                    compile.classes[**context.currentClosureCurrentClassId]->getName(compile)));
					}
				} else {
					*context.currentClosureCurrentClassId =
					    DefaultClass::voidClassId;
				}
				break;
			}

			if (!n->value) {
				if (!hasValue) {
					hasValue = true;
				}
				node = node->optimize(in_data);

				if (currentClassId) {
					if (currentClassId != DefaultClass::voidClassId) {
						throwError(
						    "Cannot cast '" +
						    compile.classes[*currentClassId]->getName(compile) +
						    "' to 'Void'" +
						    "", "Function with 'Void' return type cannot return a value.", "",
						    DiagnosticDetails::typeMismatch("Void",
						                                    compile.classes[*currentClassId]->getName(compile)));
					}
				} else {
					currentClassId = DefaultClass::voidClassId;
				}
				break;
			}
			auto value = static_cast<ExprNode *>(n->value);
			std::optional<ClassId> prevClassId = currentClassId;
			bool valueHasValue = false;
			loadClassNode(in_data, value, currentClassId, nullable, isStatic,
			              valueHasValue, newClassDeclaration);
			if (!valueHasValue) {
				if (value->isNeverReturns()) {
					if (!hasValue) {
						hasValue = true;
					}
					node = value;
					break;
				}
				if (prevClassId && *prevClassId != DefaultClass::voidClassId) {
					throwError(
					    "Cannot cast 'Void' to '" +
					    compile.classes[*prevClassId]->getName(compile) + "'",
					    "Closure body must return a value matching the declared function return type.", "",
					    DiagnosticDetails::typeMismatch(compile.classes[*prevClassId]->getName(compile),
					                                    "Void"));
				}
				if (!currentClassId) {
					currentClassId = DefaultClass::voidClassId;
				}
			} else if (!hasValue) {
				hasValue = true;
			}
			node = value;
			break;
		}
		default: {
			node = node->optimize(in_data);
			break;
		}
	}
}

static bool endsWithClosureExit(ExprNode *node) {
	if (!node) return false;
	if (node->kind == NodeType::RET || node->isNeverReturns()) return true;
	switch (node->kind) {
		case NodeType::BLOCK: {
			auto &body = static_cast<BlockNode *>(node)->nodes;
			return !body.empty() && endsWithClosureExit(body.back());
		}
		case NodeType::WHILE:
			return static_cast<WhileNode *>(node)->isEndless();
		case NodeType::WHEN:
			return endsWithClosureExit(static_cast<WhenNode *>(node)->ifNode);
		case NodeType::IF: {
			auto *branch = static_cast<IfNode *>(node);
			return endsWithClosureExit(&branch->ifTrue) && endsWithClosureExit(branch->ifFalse);
		}
		case NodeType::TRY_CATCH: {
			auto *tc = static_cast<TryCatchNode *>(node);
			if (tc->hasFinally && endsWithClosureExit(&tc->finallyBody)) return true;
			if (!endsWithClosureExit(&tc->body)) return false;
			for (auto &clause : tc->catchClauses) {
				if (!endsWithClosureExit(&clause.body)) return false;
			}
			return true;
		}
		default:
			return false;
	}
}

void BlockNode::loadClassAndOptimize(in_func) {
	std::optional<ClassId> currentClassId;
	bool nullable = false;
	bool hasValue = false;
	bool isStatic = context.mustReturnValueNode->isStaticValue();
	ClassDeclaration *newClassDeclaration = nullptr;
	switch (context.mustReturnValueNode->kind) {
		case NodeType::CREATE_CLOSURE: {
			auto *n =
			    static_cast<CreateClosureNode *>(context.mustReturnValueNode);
			context.currentClosureCurrentClassId = &currentClassId;
			context.currentClosureNullable = &nullable;
			context.currentClosureIsStatic = &isStatic;
			auto returnClass = n->classDeclaration->inputClassId[0];
			if (returnClass) {
				currentClassId = *returnClass->classId;
				if (returnClass->classId == DefaultClass::functionClassId) {
					newClassDeclaration = returnClass;
				}
				if (returnClass->classId == DefaultClass::floatClassId) {
					autoCastToFloat = true;
				}
			}
			break;
		}
		case NodeType::IF: {
			auto *n = static_cast<IfNode *>(context.mustReturnValueNode);
			if (n->classId == DefaultClass::nullClassId) {
				break;
			}
			if (n->classDeclaration) {
				newClassDeclaration = n->classDeclaration;
			}
			currentClassId = n->classId;
			if (n->classId == DefaultClass::floatClassId) {
				autoCastToFloat = true;
			}
			break;
		}
		case NodeType::TRY_CATCH: {
			auto *n = static_cast<TryCatchNode *>(context.mustReturnValueNode);
			if (n->classId == DefaultClass::nullClassId || n->classId == DefaultClass::voidClassId) {
				break;
			}
			if (n->classDeclaration) {
				newClassDeclaration = n->classDeclaration;
			}
			currentClassId = n->classId;
			if (n->classId == DefaultClass::floatClassId) {
				autoCastToFloat = true;
			}
			break;
		}
	}
	NullReassignScope nullReassignScope(context.nullReassigned);
	SmallVector<SmartCastInfo, 4> activeGuardCasts;
	for (size_t i = 0; i < nodes.size(); ++i) {
		auto *&node = nodes[i];
		if (!node) continue;
		if (i < nodes.size() - 1) {
			node = node->optimize(in_data);
		} else {
			loadClassNode(in_data, node, currentClassId, nullable, isStatic,
			              hasValue, newClassDeclaration);
		}
		if (node) {
			checkAndApplyGuardCasts(in_data, node, activeGuardCasts, true);
		}
	}
	for (auto it = activeGuardCasts.rbegin(); it != activeGuardCasts.rend(); ++it) {
		it->restore();
	}
	// Explicit exits and the fallthrough expression must agree before we
	// insert conversions. A later Float can widen every earlier Int.
	auto *closure = context.currentClosureNode;
	if (closure && closure->inferReturn && context.mustReturnValueNode == closure &&
	    !closure->inferredReturns.empty()) {
		auto *tail = nodes.empty() ? nullptr : nodes.back();
		if (endsWithClosureExit(tail)) {
			currentClassId.reset();
			newClassDeclaration = nullptr;
			nullable = false;
		} else if ((!hasValue || !currentClassId) && !nullable) {
			currentClassId = DefaultClass::voidClassId;
		}
		auto tailId = currentClassId;
		for (auto *ret : closure->inferredReturns) {
			auto *value = ret->value;
			auto id = value ? value->classId : DefaultClass::voidClassId;
			if (value && value->isNullable()) {
				nullable = true;
				if (value->kind == NodeType::CONST_VAL) continue;
			}
			if (!currentClassId) {
				currentClassId = id;
				if (value && value->classDeclaration && !value->classDeclaration->inputClassId.empty())
					newClassDeclaration = value->classDeclaration;
				continue;
			}
			if (*currentClassId == id) continue;
			auto previous = *currentClassId;
			if (previous == DefaultClass::voidClassId || id == DefaultClass::voidClassId) {
				ret->throwError("Closure must return a value on every path", "Return a value on all paths or none.");
			}
			if ((previous == DefaultClass::intClassId && id == DefaultClass::floatClassId) ||
			    (previous == DefaultClass::floatClassId && id == DefaultClass::intClassId)) {
				currentClassId = DefaultClass::floatClassId;
			} else if (compile.classes[previous]->inheritance.get(id)) {
				currentClassId = id;
			} else if (!compile.classes[id]->inheritance.get(previous)) {
				ret->throwError("Incompatible closure return types: " +
				    compile.classes[previous]->getName(compile) + " and " +
				    compile.classes[id]->getName(compile), "Return compatible values on all paths.");
			}
			if (*currentClassId != previous) newClassDeclaration = nullptr;
		}
		if (currentClassId == DefaultClass::floatClassId) {
			autoCastToFloat = tailId == DefaultClass::intClassId;
			for (auto *ret : closure->inferredReturns) {
				if (ret->value && ret->value->classId == DefaultClass::intClassId) {
					ret->value = context.castPool.push(ret->value, DefaultClass::floatClassId);
				}
			}
		}
		hasValue = currentClassId && currentClassId != DefaultClass::voidClassId;
	}
	this->nullable = nullable;
	this->isStatic = isStatic;
	this->hasValueAllCases = hasValue;
	if (hasValue && currentClassId) {
		this->classId = *currentClassId;
		if (this->classId == DefaultClass::anyClassId || !newClassDeclaration) {
			this->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, *currentClassId, line, this->nullable);
		} else {
			this->classDeclaration = newClassDeclaration;
		}
	} else {
		this->classId = DefaultClass::voidClassId;
		this->classDeclaration = newClassDeclaration;
	}

	context.mustReturnValueNode->setNullable(nullable);
	context.mustReturnValueNode->setIsStatic(isStatic);
	switch (context.mustReturnValueNode->kind) {
		case NodeType::IF: {
			auto *n = static_cast<IfNode *>(context.mustReturnValueNode);
			if (nullable) {
				n->nullable = true;
			}
			bool branchEndsEarly = !nodes.empty() && nodes.back() && (nodes.back()->kind == NodeType::THROW || nodes.back()->kind == NodeType::RET || nodes.back()->kind == NodeType::SKIP);
			if (!currentClassId) {
				if (!n->mustReturnValue || nullable || branchEndsEarly) {
					return;
				}
				throwError("Expression branch must return a value", "All branches of an 'if' expression must evaluate to a value of a compatible type.");
			}
			if (!this->hasValue() && n->mustReturnValue && !branchEndsEarly) {
				throwError("Expression branch must return a value", "All branches of an 'if' expression must evaluate to a value of a compatible type.");
			}
			if (newClassDeclaration) {
				n->classDeclaration = newClassDeclaration;
			}
			if (n->classId == DefaultClass::nullClassId) {
				n->classId = *currentClassId;
				if (n->classId == DefaultClass::anyClassId || !n->classDeclaration) {
					n->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, *currentClassId, line, n->nullable);
				}
				return;
			}
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			n->classId = *currentClassId;
			if (n->classId == DefaultClass::anyClassId || !n->classDeclaration) {
				n->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, *currentClassId, line, n->nullable);
			}
			return;
		}
		case NodeType::TRY_CATCH: {
			auto *n = static_cast<TryCatchNode *>(context.mustReturnValueNode);
			if (nullable) {
				n->nullable = true;
			}
			bool branchEndsEarly = !nodes.empty() && nodes.back() && (nodes.back()->kind == NodeType::THROW || nodes.back()->kind == NodeType::RET || nodes.back()->kind == NodeType::SKIP);
			if (!currentClassId) {
				if (!n->mustReturnValue || nullable || branchEndsEarly) {
					return;
				}
				throwError("Expression branch must return a value", "All branches of a 'try' expression must evaluate to a value of a compatible type.");
			}
			if (!this->hasValue() && n->mustReturnValue && !branchEndsEarly) {
				throwError("Expression branch must return a value", "All branches of a 'try' expression must evaluate to a value of a compatible type.");
			}
			if (newClassDeclaration) {
				n->classDeclaration = newClassDeclaration;
			}
			if (n->classId == DefaultClass::nullClassId || n->classId == DefaultClass::voidClassId) {
				n->classId = *currentClassId;
				if (n->classId == DefaultClass::anyClassId || !n->classDeclaration) {
					n->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, *currentClassId, line, n->nullable);
				}
				return;
			}
			loadReturnValueClassId(in_data, line, currentClassId, n->classId);
			n->classId = *currentClassId;
			if (n->classId == DefaultClass::anyClassId || !n->classDeclaration) {
				n->classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, *currentClassId, line, n->nullable);
			}
			return;
		}
		case NodeType::CREATE_CLOSURE: {
			auto *n =
			    static_cast<HasClassIdNode *>(context.mustReturnValueNode);
			if (!currentClassId ||
			    currentClassId == DefaultClass::voidClassId) {
				// A safe call of a Void function has no value on either path
				bool isVoidSafeCall = currentClassId && !nodes.empty() && nodes.back() &&
				                      nodes.back()->kind == NodeType::OPTIONAL_ACCESS;
				if (nullable && !isVoidSafeCall) {
					throwError("Cannot infer return type for closure because "
					           "its body is a null literal", "Specify an explicit return type or return a typed expression instead of raw 'null'.");
				}
				auto classDeclaration =
				    context.classDeclarationAllocator.push();
				classDeclaration->baseClassLexerStringId = lexerIdVoid;
				classDeclaration->classId = DefaultClass::voidClassId;
				classDeclaration->line = n->classDeclaration->line;
				n->classDeclaration->inputClassId[0] = classDeclaration;
				return;
			}

			if (!this->hasValue()) {
				throwError("Expression branch must return a value", "Closure body must return a value matching the declared function return type.");
			}

			// Because it return function
			if (newClassDeclaration) {
				if (nullable) {
					newClassDeclaration->nullable = true;
				}
				auto returnClass = n->classDeclaration->inputClassId[0];
				if (returnClass && nullable && !returnClass->nullable) {
					throwError("Cannot cast '" +
					           newClassDeclaration->getName<true>(in_data) +
					           "' to '" + returnClass->getName<true>(in_data) +
					           "'", "Closure return type must match or inherit from the target Function signature.", "",
					    DiagnosticDetails::typeMismatch(returnClass->getName<true>(in_data),
					                                    newClassDeclaration->getName<true>(in_data)));
				}
				n->classDeclaration->inputClassId[0] = newClassDeclaration;
				return;
			}

			auto classDeclaration = context.classDeclarationAllocator.push();
			classDeclaration->baseClassLexerStringId =
			    context.createLexerStringIfNotExists(
			        compile.classes[*currentClassId]->getName(compile));
			classDeclaration->classId = *currentClassId;
			classDeclaration->line = n->classDeclaration->line;
			if (nullable) {
				classDeclaration->nullable = true;
			}
			auto returnClass = n->classDeclaration->inputClassId[0];
			if (returnClass && nullable && !returnClass->nullable) {
				throwError("Cannot cast '" +
				           classDeclaration->getName<true>(in_data) + "' to '" +
				           returnClass->getName<true>(in_data) +
				           "'", "Closure return type must match or inherit from the expected return type.", "",
				    DiagnosticDetails::typeMismatch(returnClass->getName<true>(in_data),
				                                    classDeclaration->getName<true>(in_data)));
			}
			n->classDeclaration->inputClassId[0] = classDeclaration;
			return;
		}
		default:
			break;
	}
}

ExprNode *BlockNode::optimize(in_func) {
	if (context.currentClosureNode && context.currentClosureNode->inferReturn &&
	    context.mustReturnValueNode == context.currentClosureNode &&
	    this != &context.functionInfo[*context.currentClosureNode->funcId]->body) {
		auto *closure = context.currentClosureNode;
		context.mustReturnValueNode = nullptr;
		auto *result = optimize(in_data);
		context.mustReturnValueNode = closure;
		return result;
	}
	if (context.mustReturnValueNode) {
		loadClassAndOptimize(in_data);
		return this;
	}
	NullReassignScope nullReassignScope(context.nullReassigned);
	ErrorRecovery errorRecovery(context);
	SmallVector<SmartCastInfo, 4> activeGuardCasts;
	for (size_t i = 0; i < nodes.size(); ++i) {
		if (!nodes[i]) continue;
		try {
			nodes[i] = nodes[i]->optimize(in_data);
			checkAndApplyGuardCasts(in_data, nodes[i], activeGuardCasts, true);
		} catch (const ParserError &err) {
			errorRecovery.restore();
			context.hasError = true;
			context.logError(err);
			nodes[i] = nullptr;
		}
	}
	for (auto it = activeGuardCasts.rbegin(); it != activeGuardCasts.rend(); ++it) {
		it->restore();
	}
	if (!nodes.empty() && nodes.back() != nullptr) {
		auto *lastNode = nodes.back();
		switch (lastNode->kind) {
			case NodeType::VAR:
			case NodeType::CONST_VAL:
			case NodeType::CREATE_ARRAY:
			case NodeType::CREATE_MAP:
			case NodeType::CREATE_SET:
			case NodeType::NULL_COALESCING:
			case NodeType::CAST:
			case NodeType::RUNTIME_CAST:
			case NodeType::OPTIONAL_ACCESS:
			case NodeType::UNARY:
			case NodeType::BINARY:
			case NodeType::GET_PROP:
			case NodeType::CREATE_CLOSURE:
			case NodeType::CALL: {
				auto *hasNode = static_cast<HasClassIdNode *>(lastNode);
				if (hasNode->classId != DefaultClass::voidClassId) {
					this->classId = hasNode->classId;
					this->classDeclaration = hasNode->classDeclaration;
					this->nullable = hasNode->isNullable();
					this->isStatic = hasNode->isStaticValue();
					this->hasValueAllCases = true;
				}
				break;
			}
			case NodeType::IF: {
				auto *ifNode = static_cast<IfNode *>(lastNode);
				if (ifNode->mustReturnValue && ifNode->classId != DefaultClass::voidClassId) {
					this->classId = ifNode->classId;
					this->classDeclaration = ifNode->classDeclaration;
					this->nullable = ifNode->isNullable();
					this->isStatic = ifNode->isStaticValue();
					this->hasValueAllCases = true;
				}
				break;
			}
			case NodeType::WHEN: {
				auto *whenNode = static_cast<WhenNode *>(lastNode);
				if (whenNode->ifNode && whenNode->ifNode->mustReturnValue && whenNode->classId != DefaultClass::voidClassId) {
					this->classId = whenNode->classId;
					this->classDeclaration = whenNode->classDeclaration;
					this->nullable = whenNode->isNullable();
					this->isStatic = whenNode->isStaticValue();
					this->hasValueAllCases = true;
				}
				break;
			}
			case NodeType::TRY_CATCH: {
				auto *tcNode = static_cast<TryCatchNode *>(lastNode);
				if (tcNode->mustReturnValue && tcNode->classId != DefaultClass::voidClassId) {
					this->classId = tcNode->classId;
					this->classDeclaration = tcNode->classDeclaration;
					this->nullable = tcNode->isNullable();
					this->isStatic = tcNode->isStaticValue();
					this->hasValueAllCases = true;
				}
				break;
			}
			default:
				break;
		}
	}
	return this;
}

void BlockNode::addJumpPosition(in_func, BytecodePos pos) {
	switch (context.mustReturnValueNode->kind) {
		case NodeType::IF: {
			static_cast<IfNode *>(context.mustReturnValueNode)
			    ->jumpPosition.push_back(pos);
			break;
		}
		case NodeType::CREATE_CLOSURE: {
			static_cast<FunctionAccessNode *>(context.mustReturnValueNode)
			    ->jumpPosition.push_back(pos);
			break;
		}
		default:
			throwError(
			    "Cannot add jump position to non-branching node in BlockNode", "Internal compiler error - jump targets are only supported on conditional or closure nodes.");
	}
}

void BlockNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	if (context.mustReturnValueNode) {
		for (size_t i = 0; i < nodes.size(); ++i) {
			auto *node = nodes[i];
			if (!node) continue;
			if (i < nodes.size() - 1) {
				node->putBytecodesIfMustBeCalled(in_data, bytecodes);
				continue;
			}
			if (context.mustReturnValueNode->kind == NodeType::IF) {
				auto mustReturnValueNode =
				    static_cast<IfNode *>(context.mustReturnValueNode);
				switch (node->kind) {
					case NodeType::CALL: {
						node->putBytecodes(in_data, bytecodes);
						auto *n = static_cast<CallNode *>(node);
						if (n->classId == DefaultClass::voidClassId)
							break;
						if (n->nullable &&
						    mustReturnValueNode->isForceNonNull) {
							bytecodes.emplace_back(
							    Opcode::CHECK_FORCE_NON_NULL);
						}
						if (autoCastToFloat) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}

					case NodeType::CREATE_CLOSURE:
					case NodeType::FUNCTION_ACCESS:
					case NodeType::CONST_VAL:
					case NodeType::BINARY:
					case NodeType::CREATE_ARRAY:
					case NodeType::CREATE_MAP:
					case NodeType::CREATE_SET:
					case NodeType::NULL_COALESCING:
					case NodeType::OPTIONAL_ACCESS:
					case NodeType::UNARY: {
						node->putBytecodes(in_data, bytecodes);
						if (static_cast<HasClassIdNode *>(node)->isNullable() &&
						    mustReturnValueNode->isForceNonNull) {
							bytecodes.emplace_back(
							    Opcode::CHECK_FORCE_NON_NULL);
						}
						if (autoCastToFloat) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}
					case NodeType::TRY_CATCH: {
						auto *tc = static_cast<TryCatchNode *>(node);
						if (!tc->mustReturnValue) {
							node->putBytecodes(in_data, bytecodes);
							break;
						}
						node->putBytecodes(in_data, bytecodes);
						if (tc->isNullable() &&
						    mustReturnValueNode->isForceNonNull) {
							bytecodes.emplace_back(
							    Opcode::CHECK_FORCE_NON_NULL);
						}
						if (autoCastToFloat) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}
					case NodeType::CAST:
					case NodeType::RUNTIME_CAST:
					case NodeType::GET_PROP:
					case NodeType::VAR: {
						node->putBytecodes(in_data, bytecodes);
						if (static_cast<HasClassIdNode *>(node)->isNullable() &&
						    mustReturnValueNode->isForceNonNull) {
							bytecodes.emplace_back(
							    Opcode::CHECK_FORCE_NON_NULL);
						}
						if (autoCastToFloat &&
						    static_cast<HasClassIdNode *>(node)->classId !=
						        DefaultClass::floatClassId) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}
					case NodeType::WHEN: {
						auto *n = static_cast<WhenNode *>(node)->ifNode;
						if (n && mustReturnValueNode->isForceNonNull) {
							n->isForceNonNull = true;
						}
						if (!n || !n->mustReturnValue) {
							if (n && autoCastToFloat) {
								n->ifTrue.autoCastToFloat = true;

								if (n->ifFalse) {
									n->ifFalse->autoCastToFloat = true;
								}
							}
							node->putBytecodes(in_data, bytecodes);
						} else {
							node->putBytecodes(in_data, bytecodes);
							if (n->nullable &&
							    mustReturnValueNode->isForceNonNull) {
								bytecodes.emplace_back(
								    Opcode::CHECK_FORCE_NON_NULL);
							}
							if (autoCastToFloat) {
								bytecodes.emplace_back(Opcode::TO_FLOAT);
							}
						}

						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}
					case NodeType::IF: {
						auto *n = static_cast<IfNode *>(node);

						if (!n->mustReturnValue) {
							if (autoCastToFloat) {
								n->ifTrue.autoCastToFloat = true;

								if (n->ifFalse) {
									n->ifFalse->autoCastToFloat = true;
								}
							}
							node->putBytecodes(in_data, bytecodes);
						} else {
							node->putBytecodes(in_data, bytecodes);
							if (n->nullable &&
							    mustReturnValueNode->isForceNonNull) {
								bytecodes.emplace_back(
								    Opcode::CHECK_FORCE_NON_NULL);
							}
							if (autoCastToFloat) {
								bytecodes.emplace_back(Opcode::TO_FLOAT);
							}
						}

						if (i != nodes.size() - 1) {
							bytecodes.emplace_back(Opcode::JUMP);
							static_cast<IfNode *>(context.mustReturnValueNode)
							    ->jumpPosition.push_back(
							        bytecodes.size() -
							        context.currentBytecodePos);
							put_opcode_u32(bytecodes, 0);
						}
						break;
					}
					case NodeType::DECLARATION:
					case NodeType::SET:
					case NodeType::FOR:
					case NodeType::THROW:
					case NodeType::RET:
					case NodeType::SKIP: {
						node->putBytecodes(in_data, bytecodes);
						break;
					}
					default: {
						throwError("Unsupported expression node type for block "
						           "return value", "Expression node inside block cannot be evaluated to a return value.");
					}
				}
			} else if (context.mustReturnValueNode->kind == NodeType::TRY_CATCH) {
				auto mustReturnValueNode =
				    static_cast<TryCatchNode *>(context.mustReturnValueNode);
				switch (node->kind) {
					case NodeType::CALL: {
						node->putBytecodes(in_data, bytecodes);
						auto *n = static_cast<CallNode *>(node);
						if (n->classId == DefaultClass::voidClassId)
							break;
						if (autoCastToFloat) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						break;
					}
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
					case NodeType::GET_PROP:
					case NodeType::VAR: {
						node->putBytecodes(in_data, bytecodes);
						if (autoCastToFloat &&
						    static_cast<HasClassIdNode *>(node)->classId !=
						        DefaultClass::floatClassId) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						break;
					}
					case NodeType::TRY_CATCH: {
						auto *tc = static_cast<TryCatchNode *>(node);
						if (!tc->mustReturnValue) {
							node->putBytecodes(in_data, bytecodes);
							break;
						}
						node->putBytecodes(in_data, bytecodes);
						if (autoCastToFloat &&
						    tc->classId != DefaultClass::floatClassId) {
							bytecodes.emplace_back(Opcode::TO_FLOAT);
						}
						break;
					}
					case NodeType::IF: {
						auto *n = static_cast<IfNode *>(node);
						if (autoCastToFloat) {
							n->ifTrue.autoCastToFloat = true;
							if (n->ifFalse) {
								n->ifFalse->autoCastToFloat = true;
							}
						}
						node->putBytecodes(in_data, bytecodes);
						break;
					}
					case NodeType::WHEN: {
						auto *n = static_cast<WhenNode *>(node)->ifNode;
						if (n && autoCastToFloat) {
							n->ifTrue.autoCastToFloat = true;
							if (n->ifFalse) {
								n->ifFalse->autoCastToFloat = true;
							}
						}
						node->putBytecodes(in_data, bytecodes);
						break;
					}
					case NodeType::DECLARATION:
					case NodeType::SET:
					case NodeType::FOR:
					case NodeType::THROW:
					case NodeType::RET:
					case NodeType::SKIP: {
						node->putBytecodes(in_data, bytecodes);
						break;
					}
					default: {
						throwError("Unsupported expression node type for block "
						           "return value", "Expression node inside block cannot be evaluated to a return value.");
					}
				}
			} else {
				switch (node->kind) {
					case NodeType::CALL: {
						auto *n = static_cast<CallNode *>(node);
						switch (n->classId) {
							case DefaultClass::voidClassId: {
								node->putBytecodes(in_data, bytecodes);
								break;
							}
							case DefaultClass::intClassId: {
								if (autoCastToFloat) {
									ReturnNode::putOptimizedBytecodes(
									    in_data,
									    context.castPool.push(
									        n, DefaultClass::floatClassId),
									    bytecodes);
									break;
								}
							}
							default: {
								ReturnNode::putOptimizedBytecodes(in_data, n,
								                                  bytecodes);
								break;
							}
						}
						break;
					}
					case NodeType::CREATE_CLOSURE:
					case NodeType::FUNCTION_ACCESS:
					case NodeType::CONST_VAL:
					case NodeType::BINARY:
					case NodeType::GET_PROP:
					case NodeType::VAR:
					case NodeType::CREATE_ARRAY:
					case NodeType::CREATE_MAP:
					case NodeType::CREATE_SET:
					case NodeType::NULL_COALESCING:
					case NodeType::CAST:
					case NodeType::RUNTIME_CAST:
					case NodeType::OPTIONAL_ACCESS:
					case NodeType::UNARY: {
						if (static_cast<HasClassIdNode *>(node)->classId ==
						    DefaultClass::voidClassId) {
							node->putBytecodes(in_data, bytecodes);
							break;
						}
						if (autoCastToFloat) {
							ReturnNode::putOptimizedBytecodes(
							    in_data,
							    context.castPool.push(
							        static_cast<HasClassIdNode *>(node),
							        DefaultClass::floatClassId),
							    bytecodes);
							break;
						}
						ReturnNode::putOptimizedBytecodes(
						    in_data, static_cast<HasClassIdNode *>(node),
						    bytecodes);
						break;
					}
					case NodeType::WHEN: {
						auto *n = static_cast<WhenNode *>(node)->ifNode;
						if (!n || !n->mustReturnValue || n->classId == DefaultClass::voidClassId) {
							if (n && autoCastToFloat) {
								n->ifTrue.autoCastToFloat = true;

								if (n->ifFalse) {
									n->ifFalse->autoCastToFloat = true;
								}
							}

							node->putBytecodes(in_data, bytecodes);
							break;
						}
						if (autoCastToFloat) {
							ReturnNode::putOptimizedBytecodes(
							    in_data,
							    context.castPool.push(
							        static_cast<HasClassIdNode *>(node),
							        DefaultClass::floatClassId),
							    bytecodes);
							break;
						}
						ReturnNode::putOptimizedBytecodes(
						    in_data, static_cast<HasClassIdNode *>(node),
						    bytecodes);
						break;
					}
					case NodeType::IF: {
						auto *n = static_cast<IfNode *>(node);
						if (!n->mustReturnValue || n->classId == DefaultClass::voidClassId) {
							if (autoCastToFloat) {
								n->ifTrue.autoCastToFloat = true;

								if (n->ifFalse) {
									n->ifFalse->autoCastToFloat = true;
								}
							}

							node->putBytecodes(in_data, bytecodes);
							break;
						}
						if (autoCastToFloat) {
							ReturnNode::putOptimizedBytecodes(
							    in_data,
							    context.castPool.push(
							        static_cast<HasClassIdNode *>(node),
							        DefaultClass::floatClassId),
							    bytecodes);
							break;
						}
						ReturnNode::putOptimizedBytecodes(
						    in_data, static_cast<HasClassIdNode *>(node),
						    bytecodes);
						break;
					}
					case NodeType::TRY_CATCH: {
						auto *tc = static_cast<TryCatchNode *>(node);
						if (!tc->mustReturnValue || tc->classId == DefaultClass::voidClassId) {
							node->putBytecodes(in_data, bytecodes);
							break;
						}
						if (autoCastToFloat) {
							ReturnNode::putOptimizedBytecodes(
							    in_data,
							    context.castPool.push(
							        static_cast<HasClassIdNode *>(node),
							        DefaultClass::floatClassId),
							    bytecodes);
							break;
						}
						ReturnNode::putOptimizedBytecodes(
						    in_data, static_cast<HasClassIdNode *>(node),
						    bytecodes);
						break;
					}
					default: {
						node->putBytecodes(in_data, bytecodes);
						break;
					}
				}
			}
		}
		return;
	}
	for (auto *node : nodes) {
		if (!node) continue;
		node->putBytecodesIfMustBeCalled(in_data, bytecodes);
	}
}

ExprNode *BlockNode::copy(in_func) {
	BlockNode *newNode = context.blockNodePool.push(line);
	newNode->copySpanFrom(this);
	newNode->mode = mode;
	newNode->nodes.reserve(nodes.size());
	for (auto &node : nodes) {
		newNode->nodes.push_back(node ? node->copy(in_data) : nullptr);
	}
	newNode->hasValueAllCases = hasValueAllCases;
	newNode->autoCastToFloat = autoCastToFloat;
	newNode->classId = classId;
	newNode->classDeclaration = classDeclaration;
	newNode->nullable = nullable;
	newNode->isStatic = isStatic;
	return newNode;
}

BlockNode::~BlockNode() {
	for (auto *node : nodes) {
		deleteNode(node);
	}
}

} // namespace Autolang

#endif
