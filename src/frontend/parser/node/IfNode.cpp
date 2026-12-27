#ifndef IF_NODE_CPP
#define IF_NODE_CPP

#include "Node.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

void SmartCastInfo::apply() {
	if (!declaration) return;
	if (!path.empty()) {
		declaration->memberCasts.push_back({path, targetClassDeclaration,
		                                    targetClassId, hasTargetClass,
		                                    targetNullable});
		return;
	}
	originalClassId = declaration->classId;
	originalClassDeclaration = declaration->classDeclaration;
	originalNullable = declaration->nullable;
	originalNullReassigned = declaration->nullReassigned;
	declaration->nullReassigned = false;

	if (hasTargetClass) {
		declaration->classId = targetClassId;
		declaration->classDeclaration = targetClassDeclaration;
	}
	declaration->nullable = targetNullable;
}

void SmartCastInfo::restore() {
	if (!declaration) return;
	if (!path.empty()) {
		// Casts nest, and those of one condition are restored together
		if (!declaration->memberCasts.empty()) {
			declaration->memberCasts.pop_back();
		}
		return;
	}
	declaration->classId = originalClassId;
	declaration->classDeclaration = originalClassDeclaration;
	declaration->nullable = originalNullable;
	declaration->nullReassigned = originalNullReassigned;
}

std::string accessPath(HasClassIdNode *node) {
	if (!node) return "";
	switch (node->kind) {
	case NodeType::VAR: {
		auto declaration = static_cast<VarNode *>(node)->declaration;
		if (!declaration) return "";
		return "v" + std::to_string(reinterpret_cast<uintptr_t>(declaration));
	}
	case NodeType::GET_PROP: {
		auto getProp = static_cast<GetPropNode *>(node);
		if (getProp->isStatic) {
			if (!getProp->declaration) return "";
			return "v" + std::to_string(reinterpret_cast<uintptr_t>(
			                 getProp->declaration));
		}
		auto caller = accessPath(getProp->caller);
		if (caller.empty()) return "";
		return caller + "." + std::to_string(getProp->nameId);
	}
	case NodeType::CALL: {
		auto call = static_cast<CallNode *>(node);
		if (call->funcObject) return "";
		std::string path;
		if (call->caller) {
			path = accessPath(call->caller);
			if (path.empty()) return "";
		}
		path += "." + std::to_string(call->nameId) + "#" +
		        std::to_string(call->funcId) + "(";
		for (auto argument : call->arguments) {
			auto argumentPath = accessPath(argument);
			if (argumentPath.empty()) return "";
			path += argumentPath + ",";
		}
		return path + ")";
	}
	case NodeType::BINARY: {
		auto binary = static_cast<BinaryNode *>(node);
		auto left = accessPath(binary->left);
		auto right = accessPath(binary->right);
		if (left.empty() || right.empty()) return "";
		return "[" + left + " " + std::to_string(static_cast<int>(binary->op)) +
		       " " + right + "]";
	}
	case NodeType::CONST_VAL: {
		auto value = static_cast<ConstValueNode *>(node);
		if (value->classId != DefaultClass::intClassId) return "";
		return "i" + std::to_string(value->i);
	}
	case NodeType::CAST:
		return accessPath(static_cast<CastNode *>(node)->value);
	case NodeType::OPTIONAL_ACCESS:
		return accessPath(static_cast<OptionalAccessNode *>(node)->value);
	default:
		return "";
	}
}

void SmartCastInfo::reflect(in_func) {
	auto &map = context.getCurrentFunctionInfo(in_data)->reflectDeclarationMap;
	auto it = map.find(declaration);
	if (it != map.end()) declaration = it->second;
	if (path.empty()) return;
	// A variable is written as 'v' and the address of its declaration
	std::string newPath;
	size_t i = 0;
	while (i < path.size()) {
		newPath += path[i];
		if (path[i++] != 'v') continue;
		uintptr_t address = 0;
		while (i < path.size() && path[i] >= '0' && path[i] <= '9') {
			address = address * 10 + static_cast<uintptr_t>(path[i++] - '0');
		}
		auto variable = map.find(reinterpret_cast<DeclarationNode *>(address));
		if (variable != map.end()) {
			address = reinterpret_cast<uintptr_t>(variable->second);
		}
		newPath += std::to_string(address);
	}
	path = std::move(newPath);
}

AccessTarget accessTargetOf(HasClassIdNode *access) {
	auto declaration = static_cast<AccessNode *>(access)->declaration;
	if (access->kind == NodeType::VAR || !declaration) {
		return {declaration, ""};
	}
	auto path = accessPath(access);
	if (path.empty()) return {};
	return {declaration, std::move(path)};
}

static AccessTarget extractDeclaration(in_func, HasClassIdNode *node) {
	if (!node) return {};
	if (node->kind == NodeType::VAR || node->kind == NodeType::GET_PROP) {
		return accessTargetOf(node);
	}
	if (node->kind == NodeType::UNKNOW) {
		auto unknow = static_cast<UnknowNode *>(node);
		auto found = context.findDeclaration(in_data, unknow->line, unknow->nameId, true);
		if (found && (found->kind == NodeType::VAR || found->kind == NodeType::GET_PROP)) {
			return accessTargetOf(found);
		}
	}
	return {};
}

// A getter resolves to a call. Only direct reads through immutable
// declarations can reuse a null check on a member in later statements.
static bool isStableMember(HasClassIdNode *node) {
	if (!node || node->kind != NodeType::GET_PROP) return false;
	while (node && node->kind == NodeType::GET_PROP) {
		auto *field = static_cast<GetPropNode *>(node);
		if (!field->declaration || !field->declaration->isVal) return false;
		node = field->caller;
	}
	if (!node || node->kind != NodeType::VAR) return false;
	auto *decl = static_cast<VarNode *>(node)->declaration;
	return decl && (decl->isVal || (!decl->isGlobal && !decl->isCapturedByClosure &&
	                                !decl->reassigned));
}

static bool isNullNode(in_func, HasClassIdNode *node) {
	if (!node) return false;
	if (node->kind == NodeType::CONST_VAL && node->classId == DefaultClass::nullClassId) {
		return true;
	}
	if (node->kind == NodeType::UNKNOW) {
		auto unknow = static_cast<UnknowNode *>(node);
		if (unknow->nameId == lexerIdnull) {
			return true;
		}
	}
	return false;
}

static bool extractTargetClass(in_func, HasClassIdNode *right, ClassId &outClassId, ClassDeclaration *&outDecl) {
	if (!right) return false;
	if (right->kind == NodeType::CLASS_ACCESS) {
		auto ca = static_cast<ClassAccessNode *>(right);
		outClassId = ca->classId;
		outDecl = context.classDeclarationAllocator.push();
		outDecl->line = ca->line;
		outDecl->classId = ca->classId;
		return true;
	}
	if (right->kind == NodeType::UNKNOW) {
		auto unknow = static_cast<UnknowNode *>(right);
		LexerStringId nameId = unknow->nameId;
		auto itDef = context.defaultClassMap.find(nameId);
		if (itDef != context.defaultClassMap.end()) {
			outClassId = itDef->second;
			outDecl = context.classDeclarationAllocator.push();
			outDecl->line = unknow->line;
			outDecl->baseClassLexerStringId = nameId;
			outDecl->classId = outClassId;
			return true;
		}
		auto itAlias = context.typealiasMap.find(nameId);
		if (itAlias != context.typealiasMap.end()) {
			if (itAlias->second->classDeclaration && itAlias->second->classDeclaration->classId) {
				outClassId = *itAlias->second->classDeclaration->classId;
				outDecl = itAlias->second->classDeclaration;
				return true;
			}
		}
		auto itCls = compile.classMap.find(std::string(context.lexerString[nameId]));
		if (itCls != compile.classMap.end()) {
			outClassId = itCls->second;
			outDecl = context.classDeclarationAllocator.push();
			outDecl->line = unknow->line;
			outDecl->baseClassLexerStringId = nameId;
			outDecl->classId = outClassId;
			return true;
		}
	}
	return false;
}

static void addSmartCast(SmallVector<SmartCastInfo, 2> &casts, const AccessTarget &decl,
                         bool nullable, bool hasClass = false, ClassId classId = 0,
                         ClassDeclaration *classDecl = nullptr) {
	if (!decl) return;
	for (auto &c : casts) {
		if (c.target() == decl) {
			c.targetNullable = nullable;
			if (hasClass) {
				c.hasTargetClass = true;
				c.targetClassId = classId;
				c.targetClassDeclaration = classDecl;
			}
			return;
		}
	}
	SmartCastInfo info;
	info.declaration = decl.declaration;
	info.path = decl.path;
	info.targetNullable = nullable;
	info.hasTargetClass = hasClass;
	info.targetClassId = classId;
	info.targetClassDeclaration = classDecl;
	casts.push_back(info);
}

// 'node' was compared with null
static void addNullCheckCast(in_func, HasClassIdNode *node,
                             SmallVector<SmartCastInfo, 2> &casts) {
	auto target = extractDeclaration(in_data, node);
	if (!target) return;
	addSmartCast(casts, target, false);
	if (!isStableMember(node)) return;
	for (auto &cast : casts) {
		if (cast.target() == target) cast.fromStableMember = true;
	}
}

// Variable that must be non-null whenever the safe access chain is non-null:
// 'x' in x?.a, x?.a.b, x?.f(). Empty when x can be null and the
// chain still has a value.
static AccessTarget extractSafeAccessRoot(in_func, HasClassIdNode *node) {
	while (node && node->kind == NodeType::CAST) {
		node = static_cast<CastNode *>(node)->value;
	}
	if (!node || node->kind != NodeType::OPTIONAL_ACCESS) return {};
	node = static_cast<OptionalAccessNode *>(node)->value;
	bool rootIsSafeAccessed = false;
	while (node) {
		switch (node->kind) {
		case NodeType::GET_PROP: {
			auto getProp = static_cast<GetPropNode *>(node);
			// A member of 'this' is itself the root. A member of any other
			// object is not: its declaration is shared by every instance.
			if (rootIsSafeAccessed && getProp->caller &&
			    getProp->caller->kind == NodeType::VAR) {
				auto receiver =
				    static_cast<VarNode *>(getProp->caller)->declaration;
				if (receiver && receiver->baseName == lexerIdthis) {
					return accessTargetOf(getProp);
				}
			}
			rootIsSafeAccessed = getProp->accessNullable;
			node = getProp->caller;
			break;
		}
		case NodeType::CALL: {
			auto call = static_cast<CallNode *>(node);
			rootIsSafeAccessed = call->accessNullable;
			node = call->caller;
			break;
		}
		case NodeType::VAR:
		case NodeType::UNKNOW:
			return rootIsSafeAccessed ? extractDeclaration(in_data, node)
			                          : AccessTarget{};
		default:
			return {};
		}
	}
	return {};
}

// Types are only known after optimize. Before that, only literals are certain.
static bool isSurelyNonNull(in_func, HasClassIdNode *node, bool typesKnown) {
	if (!node || isNullNode(in_data, node)) return false;
	while (node->kind == NodeType::CAST) {
		node = static_cast<CastNode *>(node)->value;
	}
	if (node->kind == NodeType::CONST_VAL) {
		return node->classId != DefaultClass::nullClassId;
	}
	return typesKnown && node->classId != DefaultClass::nullClassId &&
	       !node->isNullable();
}

static void addSafeAccessCast(in_func, HasClassIdNode *access,
                              HasClassIdNode *other, bool typesKnown,
                              SmallVector<SmartCastInfo, 2> &equalCasts,
                              SmallVector<SmartCastInfo, 2> &notEqualCasts) {
	auto decl = extractSafeAccessRoot(in_data, access);
	if (!decl) return;
	SmallVector<SmartCastInfo, 2> *casts = nullptr;
	if (isNullNode(in_data, other)) {
		casts = &notEqualCasts;
	} else if (isSurelyNonNull(in_data, other, typesKnown)) {
		casts = &equalCasts;
	}
	if (!casts) return;
	addSmartCast(*casts, decl, false);
	for (auto &cast : *casts) {
		if (cast.target() == decl) cast.fromSafeAccess = true;
	}
}

void mergeSafeAccessCasts(in_func, HasClassIdNode *cond,
                          SmallVector<SmartCastInfo, 2> *trueCasts,
                          SmallVector<SmartCastInfo, 2> *falseCasts) {
	SmallVector<SmartCastInfo, 2> foundTrue, foundFalse;
	extractSmartCasts(in_data, cond, foundTrue, foundFalse, true);
	auto merge = [](SmallVector<SmartCastInfo, 2> &found,
	                SmallVector<SmartCastInfo, 2> *casts) {
		if (!casts) return;
		for (auto &cast : found) {
			if (cast.fromSafeAccess || (cast.fromStableMember && !cast.hasTargetClass)) {
				addSmartCast(*casts, cast.target(), false);
			}
		}
	};
	merge(foundTrue, trueCasts);
	merge(foundFalse, falseCasts);
}

void extractSmartCasts(in_func, HasClassIdNode *cond,
                       SmallVector<SmartCastInfo, 2> &trueCasts,
                       SmallVector<SmartCastInfo, 2> &falseCasts,
                       bool typesKnown) {
	if (!cond) return;
	switch (cond->kind) {
	case NodeType::BINARY: {
		auto binary = static_cast<BinaryNode *>(cond);
		switch (binary->op) {
		case Lexer::TokenType::AND_AND:
		case Lexer::TokenType::AND: {
			SmallVector<SmartCastInfo, 2> dummy1, dummy2;
			extractSmartCasts(in_data, binary->left, trueCasts, dummy1, typesKnown);
			extractSmartCasts(in_data, binary->right, trueCasts, dummy2, typesKnown);
			return;
		}
		case Lexer::TokenType::OR_OR:
		case Lexer::TokenType::OR: {
			SmallVector<SmartCastInfo, 2> dummy1, dummy2;
			extractSmartCasts(in_data, binary->left, dummy1, falseCasts, typesKnown);
			extractSmartCasts(in_data, binary->right, dummy2, falseCasts, typesKnown);
			return;
		}
		case Lexer::TokenType::NOTEQ:
		case Lexer::TokenType::NOTEQEQ: {
			if (isNullNode(in_data, binary->right)) {
				addNullCheckCast(in_data, binary->left, trueCasts);
			} else if (isNullNode(in_data, binary->left)) {
				addNullCheckCast(in_data, binary->right, trueCasts);
			}
			addSafeAccessCast(in_data, binary->left, binary->right, typesKnown,
			                  falseCasts, trueCasts);
			addSafeAccessCast(in_data, binary->right, binary->left, typesKnown,
			                  falseCasts, trueCasts);
			return;
		}
		case Lexer::TokenType::EQEQ:
		case Lexer::TokenType::EQEQEQ: {
			if (isNullNode(in_data, binary->right)) {
				addNullCheckCast(in_data, binary->left, falseCasts);
			} else if (isNullNode(in_data, binary->left)) {
				addNullCheckCast(in_data, binary->right, falseCasts);
			}
			addSafeAccessCast(in_data, binary->left, binary->right, typesKnown,
			                  trueCasts, falseCasts);
			addSafeAccessCast(in_data, binary->right, binary->left, typesKnown,
			                  trueCasts, falseCasts);
			return;
		}
		case Lexer::TokenType::IS: {
			auto decl = extractDeclaration(in_data, binary->left);
			ClassId cid = 0;
			ClassDeclaration *targetClassDecl = nullptr;
			if (decl && extractTargetClass(in_data, binary->right, cid, targetClassDecl)) {
				addSmartCast(trueCasts, decl, false, true, cid, targetClassDecl);
			}
			return;
		}
		case Lexer::TokenType::NOT_IS: {
			auto decl = extractDeclaration(in_data, binary->left);
			ClassId cid = 0;
			ClassDeclaration *targetClassDecl = nullptr;
			if (decl && extractTargetClass(in_data, binary->right, cid, targetClassDecl)) {
				addSmartCast(falseCasts, decl, false, true, cid, targetClassDecl);
			}
			return;
		}
		case Lexer::TokenType::IN_: {
			if (binary->right->kind == NodeType::RANGE) {
				auto decl = extractDeclaration(in_data, binary->left);
				if (decl) {
					auto outDecl = context.classDeclarationAllocator.push();
					outDecl->line = binary->line;
					outDecl->classId = DefaultClass::intClassId;
					addSmartCast(trueCasts, decl, false, true, DefaultClass::intClassId, outDecl);
				}
			}
			return;
		}
		default:
			break;
		}
		break;
	}
	case NodeType::UNARY: {
		auto unary = static_cast<UnaryNode *>(cond);
		if (unary->op == Lexer::TokenType::EXMARK || unary->op == Lexer::TokenType::NOT) {
			extractSmartCasts(in_data, unary->value, falseCasts, trueCasts, typesKnown);
			return;
		}
		break;
	}
	case NodeType::CALL: {
		auto call = static_cast<CallNode *>(cond);
		if (call->nameId != 0) {
			if (call->nameId == lexerIdisNullOrEmpty || call->nameId == lexerIdisNullOrBlank) {
				auto decl = extractDeclaration(in_data, call->caller);
				if (decl) {
					addSmartCast(falseCasts, decl, false);
				}
				return;
			}
			if (call->nameId == lexerIdisNotNullOrEmpty || call->nameId == lexerIdisNotNullOrBlank) {
				auto decl = extractDeclaration(in_data, call->caller);
				if (decl) {
					addSmartCast(trueCasts, decl, false);
				}
				return;
			}
		}
		break;
	}
	default:
		break;
	}
}

ExprNode *IfNode::resolve(in_func) {
	condition = static_cast<HasClassIdNode *>(condition->resolve(in_data));
	// if (condition->kind == NodeType::CONST_VAL) {
	// 	if (static_cast<ConstValueNode *>(condition)->classId !=
	// 	    Autolang::DefaultClass::boolClassId) {
	// 		throwError("Cannot use expression of type '" +
	// 		           condition->getClassName(in_data) +
	// 		           "' as a condition, expected 'Bool'");
	// 	}
	// 	// Is bool because optimize forbiddened others
	// 	if (static_cast<ConstValueNode *>(condition)->obj->b) {
	// 		if (ifFalse) {
	// 			warning(in_data, "Else body will never be used");
	// 		}
	// 		auto result = context.blockNodePool.push(ifTrue.line);
	// 		result->nodes = std::move(ifTrue.nodes);
	// 		result->resolve(in_data);
	// 		ExprNode::deleteNode(this);
	// 		return result;
	// 	} else if (ifFalse) {
	// 		auto result = ifFalse;
	// 		result->resolve(in_data);
	// 		ifFalse = nullptr;
	// 		ExprNode::deleteNode(this);
	// 		return result;
	// 	}
	// 	return this;
	// }
	for (auto &cast : trueCasts) cast.apply();
	ifTrue.resolve(in_data);
	for (auto &cast : trueCasts) cast.restore();
	if (alwaysExits(&ifTrue)) trueBranchReturns = true;
	if (ifFalse) {
		for (auto &cast : falseCasts) cast.apply();
		ifFalse->resolve(in_data);
		for (auto &cast : falseCasts) cast.restore();
		if (alwaysExits(ifFalse)) falseBranchReturns = true;
	}
	return this;
}

ExprNode *IfNode::optimize(in_func) {
	condition = static_cast<HasClassIdNode *>(condition->optimize(in_data));
	switch (condition->classId) {
		case Autolang::DefaultClass::intClassId: {
			auto zeroNode =
			    context.constValuePool.push(condition->line, (int64_t)0);
			auto binaryNode = context.binaryNodePool.push(
			    condition->line, 0, context.currentClassId,
			    Lexer::TokenType::NOTEQ, condition, zeroNode);
			auto resolved = binaryNode->resolve(in_data);
			condition =
			    static_cast<HasClassIdNode *>(resolved->optimize(in_data));
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			auto zeroNode =
			    context.constValuePool.push(condition->line, (double)0.0);
			auto binaryNode = context.binaryNodePool.push(
			    condition->line, 0, context.currentClassId,
			    Lexer::TokenType::NOTEQ, condition, zeroNode);
			auto resolved = binaryNode->resolve(in_data);
			condition =
			    static_cast<HasClassIdNode *>(resolved->optimize(in_data));
			break;
		}
		default:
			break;
	}
	if (condition->classId != Autolang::DefaultClass::boolClassId)
		throwError("Cannot use expression of type '" +
		           condition->getClassName(in_data) +
		           "' as a condition, expected 'Bool'", "Ensure the condition expression evaluates to a 'Bool' value or explicit boolean comparison.", "",
		    DiagnosticDetails::typeMismatch("Bool",
		                                    condition->getClassName(in_data)));

	mergeSafeAccessCasts(in_data, condition, &trueCasts, &falseCasts);

	auto lastMustReturnValueNode = context.mustReturnValueNode;
	bool loadReturnBlock = mustReturnValue || lastMustReturnValueNode;
	if (loadReturnBlock) {
		context.mustReturnValueNode = this;
	}
	if (!ifFalse || mustReturnValue) {
		for (auto &cast : trueCasts) cast.apply();
		ifTrue.optimize(in_data);
		for (auto &cast : trueCasts) cast.restore();
		ClassId trueClassId = classId;
		if (ifFalse) {
			for (auto &cast : falseCasts) cast.apply();
			ifFalse = static_cast<BlockNode *>(ifFalse->optimize(in_data));
			for (auto &cast : falseCasts) cast.restore();
		} else {
			if (loadReturnBlock && ifTrue.hasValue() && condition->kind == NodeType::CONST_VAL &&
			    static_cast<ConstValueNode *>(condition)->obj->b) {
				mustReturnValue = true;
			}
		}
		if (classId == DefaultClass::floatClassId &&
			trueClassId == DefaultClass::intClassId) {
			ifTrue.autoCastToFloat = true;
		}
	} else {
		for (auto &cast : trueCasts) cast.apply();
		ifTrue.optimize(in_data);
		for (auto &cast : trueCasts) cast.restore();
		ClassId trueClassId = classId;
		if (ifFalse) {
			for (auto &cast : falseCasts) cast.apply();
			ifFalse = static_cast<BlockNode *>(ifFalse->optimize(in_data));
			for (auto &cast : falseCasts) cast.restore();
		}
		if (classId == DefaultClass::floatClassId &&
		    trueClassId == DefaultClass::intClassId) {
			ifTrue.autoCastToFloat = true;
		}
		bool trueEndsEarly = !ifTrue.nodes.empty() && ifTrue.nodes.back() && (ifTrue.nodes.back()->kind == NodeType::THROW || ifTrue.nodes.back()->kind == NodeType::RET || ifTrue.nodes.back()->kind == NodeType::SKIP);
		bool falseEndsEarly = ifFalse && !ifFalse->nodes.empty() && ifFalse->nodes.back() && (ifFalse->nodes.back()->kind == NodeType::THROW || ifFalse->nodes.back()->kind == NodeType::RET || ifFalse->nodes.back()->kind == NodeType::SKIP);
		if (loadReturnBlock && (ifTrue.hasValue() || trueEndsEarly) && (ifFalse && (ifFalse->hasValue() || falseEndsEarly)) && (ifTrue.hasValue() || (ifFalse && ifFalse->hasValue()))) {
			mustReturnValue = true;
			if (trueEndsEarly && ifFalse && ifFalse->hasValue()) {
				classId = ifFalse->classId;
				classDeclaration = ifFalse->classDeclaration;
				nullable = ifFalse->isNullable();
			} else if (falseEndsEarly && ifTrue.hasValue()) {
				classId = ifTrue.classId;
				classDeclaration = ifTrue.classDeclaration;
				nullable = ifTrue.isNullable();
			}
		}
		if (classId == DefaultClass::anyClassId || (!classDeclaration && classId != DefaultClass::nullClassId)) {
			classDeclaration = ExprNode::getOrCreateClassDeclaration(in_data, classId, line, nullable);
		}
	}
	// std::cerr << getClassName(in_data) << "\n";
	if (loadReturnBlock) {
		if (classId == DefaultClass::nullClassId && nullable) {
			throwError("Cannot infer return type for 'if' expression because "
			           "its body is a null literal", "Explicitly specify the type or ensure the expression body returns a concrete typed value.");
		}
		context.mustReturnValueNode = lastMustReturnValueNode;
	}
	return this;
}

ExprNode *IfNode::copy(in_func) {
	auto newNode = context.ifPool.push(line, mustReturnValue);
	newNode->copySpanFrom(this);
	newNode->condition =
	    static_cast<HasClassIdNode *>(condition->copy(in_data));
	newNode->trueCasts = trueCasts;
	newNode->falseCasts = falseCasts;
	newNode->trueBranchReturns = trueBranchReturns;
	newNode->falseBranchReturns = falseBranchReturns;
	for (auto &cast : newNode->trueCasts) cast.reflect(in_data);
	for (auto &cast : newNode->falseCasts) cast.reflect(in_data);
	newNode->ifTrue.nodes.reserve(ifTrue.nodes.size());
	for (auto node : ifTrue.nodes) {
		newNode->ifTrue.nodes.push_back(node->copy(in_data));
	}
	if (ifFalse) {
		newNode->ifFalse = static_cast<BlockNode *>(ifFalse->copy(in_data));
	}
	return newNode;
}

void IfNode::putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {
	loadOpcodeLine(in_data, bytecodes);
	condition->putBytecodes(in_data, bytecodes);
	bytecodes.emplace_back(Opcode::JUMP_IF_FALSE);
	size_t jumpIfFalseByte = bytecodes.size() - context.currentBytecodePos;
	put_opcode_u32(bytecodes, 0);
	auto lastMustReturnValueNode = context.mustReturnValueNode;
	if (mustReturnValue) {
		context.mustReturnValueNode = this;
	} else {
		context.mustReturnValueNode = nullptr;
	}
	ifTrue.putBytecodes(in_data, bytecodes);
	if (ifFalse) {
		bytecodes.emplace_back(Opcode::JUMP);
		size_t jumpIfTrueByte = bytecodes.size() - context.currentBytecodePos;
		put_opcode_u32(bytecodes, 0);
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
		                   jumpIfFalseByte,
		                   bytecodes.size() - context.currentBytecodePos);
		ifFalse->putBytecodes(in_data, bytecodes);
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
		                   jumpIfTrueByte,
		                   bytecodes.size() - context.currentBytecodePos);
	} else {
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos,
		                   jumpIfFalseByte,
		                   bytecodes.size() - context.currentBytecodePos);
	}
	context.mustReturnValueNode = lastMustReturnValueNode;
	BytecodePos endBlock = bytecodes.size() - context.currentBytecodePos;
	for (auto pos : jumpPosition) {
		rewrite_opcode_u32(bytecodes.data() + context.currentBytecodePos, pos,
		                   endBlock);
	}
}

void IfNode::rewrite(in_func, uint8_t *bytecodes) {
	if (condition)
		condition->rewrite(in_data, bytecodes);
	ifTrue.rewrite(in_data, bytecodes);
	if (ifFalse)
		ifFalse->rewrite(in_data, bytecodes);
}

IfNode::~IfNode() {
	deleteNode(condition);
	deleteNode(ifFalse);
}

} // namespace Autolang

#endif