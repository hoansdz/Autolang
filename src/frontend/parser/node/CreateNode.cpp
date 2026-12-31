#ifndef CREATE_NODE_CPP
#define CREATE_NODE_CPP

#include "frontend/parser/node/CreateNode.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/Type.hpp"
#include <algorithm>
#include <functional>
#include "frontend/parser/NameSuggestions.hpp"

namespace Autolang {

ExprNode *DeclarationNode::optimize(in_func) {
	if (loaded) {
		return this;
	}
	// Allow variables/parameters/members to have the same name as functions
	// {
	// 	auto it = context.globalFunction.find(baseName);
	// 	if (it != context.globalFunction.end()) {
	// 		std::string hint =
	// 		    "Rename the variable or function to avoid name collision.";
	// 		if (!it->second.empty()) {
	// 			FunctionId prevFuncId = it->second.front();
	// 			auto prevFunc = compile.functions[prevFuncId];
	// 			auto prevFuncInfo = context.functionInfo[prevFuncId];
	// 			std::string prevPath = (prevFunc && prevFunc->path)
	// 			                           ? prevFunc->path
	// 			                           : "unknown";
	// 			hint =
	// 			    "Previously defined at " + prevPath + ":" +
	// 			    std::to_string(prevFuncInfo ? prevFuncInfo->line : 0) +
	// 			    ". " + hint;
	// 		}
	// 		throwError(
	// 		    "Cannot declare variable with the same name as function: '" +
	// 		    name + "'", hint);
	// 	}
	// }
	// if (contextCallClassId) {
	// 	auto classInfo = context.classInfo[*contextCallClassId];
	// 	auto it = classInfo->allFunction.find(baseName);
	// 	if (it != classInfo->allFunction.end()) {
	// 		std::string hint =
	// 		    "Variable names in a class cannot shadow member functions.";
	// 		if (!it->second.empty()) {
	// 			FunctionId prevFuncId = it->second.front();
	// 			auto prevFunc = compile.functions[prevFuncId];
	// 			auto prevFuncInfo = context.functionInfo[prevFuncId];
	// 			std::string prevPath = (prevFunc && prevFunc->path)
	// 			                           ? prevFunc->path
	// 			                           : "unknown";
	// 			hint =
	// 			    "Previously defined at " + prevPath + ":" +
	// 			    std::to_string(prevFuncInfo ? prevFuncInfo->line : 0) +
	// 			    ". " + hint;
	// 		}
	// 		throwError(
	// 		    "Cannot declare variable with the same name as function: '" +
	// 		    name + "'", hint);
	// 	}
	// }
	{
		auto it = context.defaultClassMap.find(baseName);
		if (it != context.defaultClassMap.end()) {
			std::string hint =
			    "Choose a different variable name that does not conflict with existing class names.";
			if (it->second < context.classInfo.size()) {
				auto prevClassInfo = context.classInfo[it->second];
				if (prevClassInfo && prevClassInfo->mode) {
					hint = "Previously defined at " +
					       prevClassInfo->mode->path + ":" +
					       std::to_string(prevClassInfo->line) + ". " + hint;
				}
			}
			throwError(
			    "Cannot declare variable with the same name as class: '" +
			    std::string(name) + "'", hint);
		}
	}
	{
		auto it = context.typealiasMap.find(baseName);
		if (it != context.typealiasMap.end() && !name.empty() && isupper(name[0])) {
			std::string hint =
			    "Choose a different variable name that does not conflict with existing typealias names.";
			if (it->second && it->second->classDeclaration &&
			    it->second->classDeclaration->mode) {
				hint = "Previously defined at " +
				       it->second->classDeclaration->mode->path + ":" +
				       std::to_string(it->second->classDeclaration->line) +
				       ". " + hint;
			}
			throwError(
			    "Cannot declare variable with the same name as typealias: '" +
			    std::string(name) + "'", hint);
		}
	}
	if (classDeclaration) {
		// Doesn't changed
		if (classDeclaration->isGenerics(in_data)) {
			return this;
		}
		loaded = true;
		auto &baseClassName =
		    context.lexerString[classDeclaration->baseClassLexerStringId];
		auto it = context.defaultClassMap.find(
		    classDeclaration->baseClassLexerStringId);
		if (it == context.defaultClassMap.end()) {
			NameSuggestions suggestions = suggestClassNames(in_data, std::string(baseClassName));
			std::string errorMsg =
			    "Cannot find class name: '" + std::string(baseClassName) + "'";
			errorMsg += suggestions.didYouMean();
			errorMsg += "\nHint: Ensure the class name is defined and "
			            "correctly spelled in the current scope.";
			throwError(errorMsg, "", "", suggestions.details());
		}
		auto classInfo = context.classInfo[it->second];
		if (!classInfo->genericData) {
			classId = it->second;
			nullable = classDeclaration->nullable;
			return this;
		}
		if (classInfo->genericData->genericDeclarations.size() !=
		        classDeclaration->inputClassId.size() &&
		    !classDeclaration->isGenericDeclaration) {
			throwError("'" + std::string(baseClassName) + "' expects " +
			           std::to_string(
			               classInfo->genericData->genericDeclarations.size()) +
			           " type argument but " +
			           std::to_string(classDeclaration->inputClassId.size()) +
			           " were given", "Pass the correct number of generic "
			           "type arguments.");
		}
		// Generics
		if (!classDeclaration->classId) {
			throwError("Unresolved class ID for declaration '" + std::string(name) +
			           "'", "Internal compiler error - class declaration "
			           "was not resolved.");
		}
		classId = *classDeclaration->classId;
		// if (classId == DefaultClass::functionClassId) {
		nullable = classDeclaration->nullable;
		// }
		return this;
	}
	// printDebug("DeclarationNode: " + name + " is " +
	//            compile.classes[classId]->getName(compile));
	return this;
}

void DeclarationNode::inferGlobalType(in_func) {
	if (initNode && isGlobal && classId == DefaultClass::nullClassId && !isInferring) {
		isInferring = true;
		auto lastMode = context.mode;
		ParserContext::mode = initNode->mode;
		auto lastFuncId = context.currentFunctionId;
		auto lastClassId = context.currentClassId;
		context.gotoFunction(context.mainFunctionId);
		context.currentClassId = std::nullopt;
		try {
			initNode = initNode->resolve(in_data);
			initNode = initNode->optimize(in_data);
		} catch (const ParserError &err) {
			context.hasError = true;
			initNode = nullptr;
			context.gotoFunction(lastFuncId);
			context.currentClassId = lastClassId;
			context.mode = lastMode;
			isInferring = false;
			throw;
		}
		context.gotoFunction(lastFuncId);
		context.currentClassId = lastClassId;
		context.mode = lastMode;
		isInferring = false;
	}
}

ExprNode *DeclarationNode::copy(in_func) {
	if (context.currentClassId) {
		if (baseName == lexerIdthis) {
			return context.classInfo[*context.currentClassId]->declarationThis;
		}
	}
	if (classDeclaration && !classDeclaration->isGenerics(in_data)) {
		return this;
	}
	ClassDeclaration *newClassDecl = classDeclaration;
	if (classDeclaration && classDeclaration->isGeneric) {
		resetClassDeclTree(classDeclaration);
		newClassDecl = classDeclaration->copy(in_data, false);
	}
	auto newNode = context.declarationNodePool.push(
	    line, context.currentClassId, baseName, name, newClassDecl, isVal,
	    isGlobal, nullable);
	newNode->copySpanFrom(this);
	newNode->mustInferenceNullable = mustInferenceNullable;
	newNode->declaredNullable = declaredNullable;
	newNode->reassigned = reassigned;
	newNode->isLoopBinding = isLoopBinding;
	newNode->isCapturedByClosure = isCapturedByClosure;
	newNode->hasInitialValue = hasInitialValue;
	newNode->initNode = initNode;
	if (isGlobal && context.newPositionOfStaticDeclaration) {
		auto it = context.newPositionOfStaticDeclaration->find(id);
		if (it != context.newPositionOfStaticDeclaration->end()) {
			newNode->id = it->second;
		} else {
			newNode->id = id;
		}
	} else {
		newNode->id = id;
	}
	newNode->tokenIndex = tokenIndex;

	bool isUnresolvedGeneric = newClassDecl && hasUnresolvedGenericDecl(newClassDecl);
	if (newClassDecl && !isUnresolvedGeneric) {
		if (!newClassDecl->classId) {
			newClassDecl->template load<false>(in_data);
			if (!newClassDecl->classId) {
				newClassDecl->template load<true>(in_data);
			}
			if (!newClassDecl->classId) {
				throwError("Bug: DeclarationNode copy: Unresolved class " +
				           newClassDecl->getName(in_data) +
				           "", "Internal compiler error - class "
				           "declaration was not resolved before copy.");
			}
			newNode->classId = *newClassDecl->classId;
			if (newClassDecl->isGeneric &&
			    !newClassDecl->isGenericDeclaration) {
				newClassDecl->classId = std::nullopt;
			}
		} else if (newClassDecl->classId == DefaultClass::functionClassId) {
			newClassDecl->template load<false>(in_data);
			if (!newClassDecl->classId) {
				newClassDecl->template load<true>(in_data);
			}
			newNode->classId = *newClassDecl->classId;
		} else {
			newNode->classId = *newClassDecl->classId;
		}
		// newNode->mustInferenceNullable = classDeclaration->mustInference;
		newNode->nullable = newClassDecl->nullable;
	} else if (newClassDecl) {
		if (newClassDecl->classId && *newClassDecl->classId != DefaultClass::nullClassId) {
			newNode->classId = *newClassDecl->classId;
		} else if (classId) {
			newNode->classId = classId;
		}
		newNode->nullable = newClassDecl->nullable;
	} else {
		newNode->classId = DefaultClass::nullClassId;
		// The type is not known yet, SetNode infers it from the value
		newNode->nullable = mustInferenceNullable && nullable;
	}
	if (classDeclaration && classDeclaration->isGeneric) {
		resetClassDeclTree(classDeclaration);
	}
	return newNode;
}

std::string DeclarationNode::toString(in_func, bool isStaticMember) {
	std::string result = "  ";
	switch (accessModifier) {
		case Lexer::TokenType::PRIVATE:
			result += "private ";
			break;
		case Lexer::TokenType::PROTECTED:
			result += "protected ";
			break;
		default:
			result += "public ";
			break;
	}
	if (isStaticMember || (isGlobal && contextCallClassId.has_value())) {
		result += "static ";
	}
	if (isLateInit) {
		result += "lateinit ";
	}
	result += (isVal ? "val " : "var ");
	result += name;
	result += ": ";
	if (classDeclaration) {
		result += classDeclaration->getName<true>(in_data);
	} else if (classId && classId < compile.classes.size()) {
		result +=
		    compile.classes[classId]->getName(compile) + (nullable ? "?" : "");
	} else {
		result += "Unknown";
	}
	return result;
}

void CreateConstructorNode::pushFunction(in_func) {
	auto *clazz = compile.classes[classId];
	auto *classInfo = context.classInfo[classId];
	funcId = compile.registerFunction<true>(
	    mode->path.c_str(), clazz, std::string(context.lexerString[nameId]),
	    new ClassId[parameter->parameters.size()]{},
	    parameter->parameters.size(), classId,
	    functionFlags | FunctionFlags::FUNC_IS_CONSTRUCTOR);
	classInfo->allFunction[nameId].push_back(funcId);
	context.functionInfo.push_back(context.functionInfoAllocator.push());
	auto func = compile.functions[funcId];
	auto funcInfo = context.functionInfo[funcId];
	funcInfo->clazz = clazz;
	funcInfo->line = line;
	func->maxDeclaration = parameter->parameters.size();
	funcInfo->declaration = parameter->parameters.size();
	funcInfo->parameter = parameter;
	funcInfo->tokenIndex = 0;
	funcInfo->id = funcId;

	if (isPrimary) {
		func->functionFlags |= FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR;
		// printDebug(clazz->getName(compile));
		// printDebug(arguments.size());
		for (size_t i = 1; i < parameter->parameters.size(); ++i) {
			auto param = parameter->parameters[i];
			classInfo->memberMap[param->baseName] = i - 1;
			clazz->memberMap[compile.stringArena.allocateView(param->name)] = i - 1;
			classInfo->member.push_back(param);
		}
	}
}

ExprNode *CreateConstructorNode::copy(in_func) {
	auto constructor = context.createConstructorPool.push(
	    line, *context.currentClassId,
	    context.createLexerStringIfNotExists(
		        compile.classes[*context.currentClassId]->getName(compile)),
	    parameter->copy(in_data), true, functionFlags);
	constructor->pushFunction(in_data);
	return constructor;
}

ExprNode *CreateConstructorNode::optimize(in_func) {
	if (optimized) {
		return this;
	}
	optimized = true;
	const auto &name = context.lexerString[nameId];
	auto func = compile.functions[funcId];
	auto funcInfo = context.functionInfo[funcId];
	auto clazz = compile.classes[classId];
	// Add argument class id
	auto classInfo = context.classInfo[classId];
	ClassId *memberId = compile.getMemberRef(clazz->memberIdOffset);
	for (size_t i = 0; i < parameter->parameters.size(); ++i) {
		auto &param = parameter->parameters[i];
		if (param->classDeclaration) {
			if (!param->classDeclaration->classId) {
				param->classDeclaration->template load<false>(in_data);
			}
			if (param->classDeclaration->classId) {
				param->classId = *param->classDeclaration->classId;
				param->nullable = param->classDeclaration->nullable;
			}
		}
		func->args[i] = param->classId;
		if (isPrimary && i != 0) {
			if (clazz->memberIdOffset + i - 1 < compile.allMemberId.size()) {
				memberId[i - 1] = param->classId;
			}
		}
	}

	// Check redefine
	funcInfo->hash = funcInfo->loadHash(func);
	auto &hash = classInfo->func[nameId];
	auto it = hash.find(funcInfo->hash);
	if (it != hash.end() && compile.functions[it->second]->getName(compile) ==
	                            func->getName(compile)) {
		auto previousFunc = compile.functions[it->second];
		auto previousFuncInfo = context.functionInfo[it->second];
		std::string prevPath =
		    (previousFunc && previousFunc->path) ? previousFunc->path : "unknown";
		throwError("Redefined function: " + funcInfo->toString(in_data) +
		           "", "Previously defined at " + prevPath + ":" +
		           std::to_string(previousFuncInfo ? previousFuncInfo->line : 0) +
		           ". A constructor or function with the same signature "
		           "already exists in this class.");
	}
	hash[funcInfo->hash] = func->id;

	// Check super
	if (clazz->classFlags & ClassFlags::CLASS_HAS_PARENT) {
		if (body.nodes.empty()) {
			throwError("super() must be called first in a derived class "
			           "constructor.", "Call super(...) at the beginning "
			           "of the constructor body.");
		}
		auto *n = body.nodes[0];
		switch (n->kind) {
			case NodeType::CALL: {
				auto node = static_cast<CallNode *>(n);
				if (node->caller || node->nameId != lexerIdsuper) {
					throwError(
					    "super() must be called first in a derived class "
					    "constructor.", "Ensure super(...) call is the "
					    "very first statement.");
				}
				node->isSuper = true;
				node->nameId = context.createLexerStringIfNotExists(
				    compile.classes[clazz->parentId]->getName(compile));
				break;
			}
			default:
				throwError("super() must be called first in a derived class "
				           "constructor.", "First statement must be a "
				           "super(...) call.");
		}
	}

	// Add return bytecodes
	auto thisNode =
	    context.varPool.push(line, classInfo->declarationThis, false, false);
	body.nodes.push_back(context.returnPool.push(line, funcId, thisNode));
	return this;
}

void CreateClassNode::pushClass(in_func) {
	classId = compile.registerClass(std::string(context.lexerString[nameId]), classFlags);
	if (context.undoLog && context.undoLog->active) {
		if (context.defaultClassMap.find(nameId) == context.defaultClassMap.end()) {
			context.undoLog->recordDefaultClassAdd(nameId);
		}
	}
	context.defaultClassMap[nameId] = classId;
	if (nameId == lexerIdVoid) {
		if (context.undoLog && context.undoLog->active &&
		    context.defaultClassMap.find(lexerIdUnit) == context.defaultClassMap.end()) {
			context.undoLog->recordDefaultClassAdd(lexerIdUnit);
		}
		context.defaultClassMap[lexerIdUnit] = classId;
	}
	auto clazz = compile.classes[classId];
	auto classInfo = context.classInfoAllocator.push();
	context.classInfo.push_back(classInfo);
	classInfo->mode = mode;
	classInfo->line = line;
	clazz->memberIdOffset = compile.allMemberId.size();
	clazz->parentId = 0;
	// if (classFlags & ClassFlags::CLASS_HAS_PARENT) {
	// 	if (!classInfo->genericData) {
	// 		return;
	// 	}
	// 	context.allClassDeclarations.push_back();
	// 	if (!superDeclaration->classId) {
	// 		throwError("Unresolved class name " +
	// 		           superDeclaration->getName(in_data));
	// 	}
	// 	auto classInfo = context.classInfo[classId];
	// 	classInfo->parent = *superDeclaration->classId;
	// }
	// auto clazz = compile.classes[classId];
	// std::cerr << "Created class name: " << clazz->getName(compile) << " id "
	// << classId
	//           << "\n";
}

ExprNode *CreateClassNode::optimize(in_func) {
	if (optimized) {
		return this;
	}
	optimized = true;
	const auto &name = context.lexerString[nameId];
	auto classInfo = context.classInfo[classId];
	if (classInfo->genericData) {
		for (auto genericDeclaration :
		     classInfo->genericData->genericDeclarations) {
			if (genericDeclaration->nameId == nameId) {
				throwError("Cannot declare generic type parameter with the "
				           "same name as class: '" +
				           std::string(context.lexerString[genericDeclaration->nameId]) +
				           "'", "Rename the generic type parameter so it "
				           "does not conflict with a class name.");
			}
		}
	} else {
		{ // Function cannot have generics name as Func<T>
			auto it = context.globalFunction.find(nameId);
			if (it != context.globalFunction.end()) {
				std::string hint =
				    "Class names cannot collide with global function names.";
				if (!it->second.empty()) {
					FunctionId prevFuncId = it->second.front();
					auto prevFunc = compile.functions[prevFuncId];
					auto prevFuncInfo = context.functionInfo[prevFuncId];
					std::string prevPath = (prevFunc && prevFunc->path)
					                           ? prevFunc->path
					                           : "unknown";
					hint =
					    "Previously defined at " + prevPath + ":" +
					    std::to_string(prevFuncInfo ? prevFuncInfo->line : 0) +
					    ". " + hint;
				}
				throwError(
				    "Cannot declare class with the same name as function: '" +
				    std::string(name) + "'", hint);
			}
		}
	}
	if (classFlags & ClassFlags::CLASS_HAS_PARENT) {
		if (classInfo->genericData) {
			// std::cerr<<"A "<<name<<"\n";
			return this;
		}
		// std::cerr<<"B "<<name<<"\n";
		if (!superDeclaration->classId) {
			throwError("Unresolved superclass name: '" +
			           superDeclaration->getName(in_data) +
			           "'", "Check if the base class exists and is "
			           "imported properly.");
		}
		ClassId superClassId = *superDeclaration->classId;
		if (superClassId == classId) {
			throwError("Cyclic inheritance detected: class '" +
			               compile.classes[classId]->getName(compile) +
			               "' cannot extend itself",
			           "Break circular dependency in class hierarchy.");
		}
		auto clazz = compile.classes[classId];
		clazz->parentId = superClassId;
	}
	return this;
}

void CreateClassNode::loadSuper(in_func) {
	SmallVector<ClassId, 8> visitingStack;
	loadSuper(in_data, visitingStack);
}

void CreateClassNode::loadSuper(in_func, SmallVector<ClassId, 8> &visitingStack) {
	if (!(classFlags & ClassFlags::CLASS_HAS_PARENT) ||
	    superLoadState == SuperLoadState::VISITED) {
		return;
	}
	if (superLoadState == SuperLoadState::VISITING) {
		std::string cycleChain;
		auto it = std::find(visitingStack.begin(), visitingStack.end(), classId);
		if (it != visitingStack.end()) {
			for (; it != visitingStack.end(); ++it) {
				if (!cycleChain.empty()) {
					cycleChain += " -> ";
				}
				cycleChain += compile.classes[*it]->getName(compile);
			}
			cycleChain += " -> ";
		}
		cycleChain += compile.classes[classId]->getName(compile);
		throwError("Cyclic inheritance detected: " + cycleChain,
		           "Break circular dependency in class hierarchy.");
	}
	{
		auto clazz = compile.classes[classId];
		auto classInfo = context.classInfo[classId];
		if (classInfo->genericData) {
			return;
		}
		auto superClassId = clazz->parentId;
		if (superClassId == 0 || superClassId >= compile.classes.size() ||
		    !compile.classes[superClassId] ||
		    superClassId >= context.classInfo.size() ||
		    !context.classInfo[superClassId]) {
			throwError("Unresolved superclass for class '" +
			               clazz->getName(compile) + "'",
			           "Check if the base class exists and is imported properly.");
		}
		if (superClassId == classId) {
			std::string className = clazz->getName(compile);
			throwError("Cyclic inheritance detected: " + className + " -> " +
			               className,
			           "Break circular dependency in class hierarchy.");
		}
		auto superClass = compile.classes[superClassId];
		auto superClassInfo = context.classInfo[superClassId];

		if (superClass->classFlags & ClassFlags::CLASS_NO_EXTENDS) {
			throwError(
			    "Cannot inherit from class '" + superClass->getName(compile) +
			    "' because it is marked @no_extends", "Remove @no_extends "
			    "from the base class or avoid extending it.");
		}

		struct SuperLoadGuard {
			SuperLoadState &state;
			SmallVector<ClassId, 8> &stack;
			bool committed = false;
			SuperLoadGuard(SuperLoadState &s, SmallVector<ClassId, 8> &st,
			               ClassId cid)
			    : state(s), stack(st) {
				state = SuperLoadState::VISITING;
				stack.push_back(cid);
			}
			~SuperLoadGuard() {
				stack.pop_back();
				if (!committed) {
					state = SuperLoadState::UNVISITED;
				}
			}
		} guard(superLoadState, visitingStack, classId);

		{
			auto node = context.findCreateClassNode(superClassId);
			if (!node) {
				throwError("Bug: Cannot find create class node " +
				           compile.classes[superClassId]->getName(compile) +
				           " " + std::to_string(superClassId) +
				           "", "Internal compiler error - missing class "
				           "AST node.");
			}
			node->loadSuper(in_data, visitingStack);
		}

		if (superClass->inheritance.get(classId)) {
			throwError(
			    "Cyclic inheritance detected for class '" +
			    compile.classes[classId]->getName(compile) +
			    "'", "Break circular dependency in class hierarchy.");
		}

		auto memberToFind = HashMap<std::string_view, DeclarationNode *>();
		memberToFind.reserve(classInfo->member.size());
		for (auto *declaration : classInfo->member) {
			memberToFind[declaration->name] = declaration;
			declaration->id += superClassInfo->member.size();
			classInfo->memberMap[declaration->baseName] = declaration->id;
			clazz->memberMap[compile.stringArena.allocateView(declaration->name)] = declaration->id;
		}
		uint32_t newPosition = superClassInfo->member.size();
		for (auto &declaration : superClassInfo->member) {
			if (declaration->accessModifier == Lexer::TokenType::PRIVATE) {
				continue;
			}
			auto it = memberToFind.find(declaration->name);
			if (it != memberToFind.end()) {
				throwError(std::string("Member '") + std::string(declaration->name) +
				           "' is already declared in superclass '" +
				           superClass->getName(compile) +
				           "'. Overriding is not supported yet.", "Rename "
				           "member variable in child class.");
			}
			classInfo->memberMap[declaration->baseName] = declaration->id;
			clazz->memberMap[compile.stringArena.allocateView(declaration->name)] = declaration->id;
		}
		classInfo->member.reserve(classInfo->member.size() +
		                          superClassInfo->member.size());
		classInfo->member.insert(classInfo->member.begin(),
		                         superClassInfo->member.begin(),
		                         superClassInfo->member.end());
		auto newStaticMember = superClassInfo->staticMember;
		for (auto &[key, declaration] : classInfo->staticMember) {
			if (declaration->accessModifier == Lexer::TokenType::PRIVATE) {
				continue;
			}
			newStaticMember[key] = declaration;
		}
		classInfo->staticMember = std::move(newStaticMember);
		uint32_t maxSize = std::max<ClassId>(
		    superClassId, superClass->inheritance.getSize() * 64);
		clazz->inheritance.from(superClass->inheritance, maxSize);
		clazz->parentId = superClassId;
		clazz->inheritance.set(superClassId);

		// Static can be override without error
		for (auto &[key, superStaticFuncHash] : superClassInfo->staticFunc) {
			auto &hash = classInfo->staticFunc[key];
			for (auto &[hashValue, offset] : superStaticFuncHash) {
				hash[hashValue] = offset;
			}
		}

		if (context.undoLog && context.undoLog->active) {
			context.undoLog->recordClassChildClassesTouch(superClassId, superClassInfo->childClasses.size());
		}
		superClassInfo->childClasses.push_back(classId);

		InheritanceBitset funcOverride;

		for (auto &[funcNameId, superFuncHash] : superClassInfo->func) {
			auto &hash = classInfo->func[funcNameId];
			for (auto &[hashValue, offset] : superFuncHash) {
				auto it = hash.find(hashValue);
				if (it != hash.end()) {
					auto func = compile.functions[it->second];
					auto funcInfo = context.functionInfo[it->second];
					auto superFunc = compile.functions[offset];
					auto superFuncInfo = context.functionInfo[offset];

					// Index virtual position : Three times override -> Twice
					// override -> First override  -> parent
					if (!(superFunc->functionFlags &
					      FunctionFlags::FUNC_IS_VIRTUAL)) {
						if (superFunc->functionFlags &
						    FunctionFlags::FUNC_NO_OVERRIDE) {
							throwError(
							    "Cannot override function " +
							    superFuncInfo->toString(in_data) +
							    " because it is marked @no_override", ""
							    "Method in base class is marked @no_override "
							    "and cannot be redefined.");
						}
						if (context.undoLog && context.undoLog->active) {
							context.undoLog->recordFuncVirtualSave(
							    superFunc->id, superFunc->functionFlags,
							    superFuncInfo->virtualPosition,
							    superFuncInfo->hasVirtualPosition);
						}
						superFunc->functionFlags |=
						    FunctionFlags::FUNC_IS_VIRTUAL;
					}
					func->functionFlags |= FunctionFlags::FUNC_IS_VIRTUAL;
					funcInfo->overriddenFuncId = offset;
					classInfo->overriddenFunctions.emplace_back(it->second,
					                                            offset);

					funcOverride.resize(superFunc->id + 1);
					// std::cerr << superFunc->getName(compile) << " & " <<
					// func->getName(compile) <<
					// "\n"; std::cerr << superFuncInfo->virtualPosition << " &
					// "
					//           << funcInfo->virtualPosition << "\n"
					//           << func->id << " & " << superFunc->id << "\n"
					//           << funcOverride.getSize() << "\n";
					funcOverride.set(superFunc->id);
				}
				hash[hashValue] = offset;
			}
		}

		for (auto &[nameId, vecs] : classInfo->func) {
			auto &classVecs = classInfo->allFunction[nameId];
			for (auto &[_, funcId] : vecs) {
				classVecs.push_back(funcId);
			}
		}

		for (auto &[nameId, vecs] : classInfo->staticFunc) {
			auto &classVecs = classInfo->allFunction[nameId];
			for (auto &[_, funcId] : vecs) {
				classVecs.push_back(funcId);
			}
		}

		for (auto &[name, allFuncVecs] : superClass->funcMap) {
			auto &vecs = clazz->funcMap[name];
			vecs.reserve(vecs.size() + allFuncVecs.size());
			for (auto val : allFuncVecs) {
				auto func = compile.functions[val];
				if (func->functionFlags & FunctionFlags::FUNC_IS_CONSTRUCTOR) {
					continue;
				}
				if (funcOverride.get(val)) {
					continue;
				}
				vecs.push_back(val);
			}
		}

		if (context.vtablesBuilt) {
			for (auto &[childFuncId, baseFuncId] :
			     classInfo->overriddenFunctions) {
				auto *baseFuncInfo = context.functionInfo[baseFuncId];
				if (!baseFuncInfo->hasVirtualPosition && baseFuncInfo->clazz) {
					ClassId rootClassId = baseFuncInfo->clazz->id;
					SmallVector<ClassId, 16> subtree;
					SmallVector<ClassId, 16> stack;
					stack.push_back(rootClassId);
					Offset newSlot = superClass->vtable.size();
					while (!stack.empty()) {
						ClassId curId = stack.back();
						stack.pop_back();
						if (curId == classId ||
						    curId >= compile.classes.size() ||
						    !compile.classes[curId] ||
						    curId >= context.classInfo.size() ||
						    !context.classInfo[curId]) {
							continue;
						}
						if (std::find(subtree.begin(), subtree.end(), curId) !=
						    subtree.end()) {
							continue;
						}
						subtree.push_back(curId);
						auto *curClass = compile.classes[curId];
						if (curClass->vtable.size() > newSlot) {
							newSlot = curClass->vtable.size();
						}
						auto *curInfo = context.classInfo[curId];
						for (ClassId childId : curInfo->childClasses) {
							stack.push_back(childId);
						}
					}
					if (context.undoLog && context.undoLog->active) {
						context.undoLog->recordFuncVirtualSave(
						    baseFuncId, compile.functions[baseFuncId]->functionFlags,
						    baseFuncInfo->virtualPosition,
						    baseFuncInfo->hasVirtualPosition);
					}
					baseFuncInfo->virtualPosition = newSlot;
					baseFuncInfo->hasVirtualPosition = true;
					for (ClassId descId : subtree) {
						auto *descClass = compile.classes[descId];
						if (context.undoLog && context.undoLog->active) {
							context.undoLog->recordClassVtableSave(descId, descClass->vtable);
						}
						if (descClass->vtable.size() <= newSlot) {
							descClass->vtable.resize(newSlot + 1);
						}
						descClass->vtable[newSlot] = baseFuncId;
					}
				}
			}
			buildClassVtable(in_data, classId);
		}

		superLoadState = SuperLoadState::VISITED;
		guard.committed = true;
	}
}

void buildClassVtable(in_func, ClassId classId) {
	if (classId >= compile.classes.size() || !compile.classes[classId] ||
	    classId >= context.classInfo.size() || !context.classInfo[classId]) {
		return;
	}
	auto *clazz = compile.classes[classId];
	auto *classInfo = context.classInfo[classId];
	if (classInfo->genericData || classInfo->vtableBuilt) {
		return;
	}

	if ((clazz->classFlags & ClassFlags::CLASS_HAS_PARENT) &&
	    clazz->parentId != 0 && clazz->parentId != classId) {
		buildClassVtable(in_data, clazz->parentId);
		auto *superClass = compile.classes[clazz->parentId];
		clazz->vtable = superClass->vtable;
	} else {
		clazz->vtable.clear();
	}

	auto assignOwnVirtualSlot = [&](FunctionId fid) {
		if (fid >= compile.functions.size() || !compile.functions[fid] ||
		    fid >= context.functionInfo.size() || !context.functionInfo[fid]) {
			return;
		}
		auto *func = compile.functions[fid];
		auto *funcInfo = context.functionInfo[fid];
		if (funcInfo->clazz != clazz) {
			return;
		}
		if ((func->functionFlags & FunctionFlags::FUNC_IS_VIRTUAL) &&
		    !funcInfo->overriddenFuncId.has_value() &&
		    !funcInfo->hasVirtualPosition) {
			funcInfo->virtualPosition = clazz->vtable.size();
			funcInfo->hasVirtualPosition = true;
			clazz->vtable.push_back(fid);
		}
	};

	for (auto *createFuncNode : classInfo->createFunctionNodes) {
		assignOwnVirtualSlot(createFuncNode->id);
	}
	for (auto &[funcNameId, funcHash] : classInfo->func) {
		for (auto &[_, fid] : funcHash) {
			assignOwnVirtualSlot(fid);
		}
	}

	for (auto &[childFuncId, baseFuncId] : classInfo->overriddenFunctions) {
		auto *baseFuncInfo = context.functionInfo[baseFuncId];
		auto *childFuncInfo = context.functionInfo[childFuncId];
		if (!baseFuncInfo->hasVirtualPosition) {
			baseFuncInfo->virtualPosition = clazz->vtable.size();
			baseFuncInfo->hasVirtualPosition = true;
		}
		Offset slot = baseFuncInfo->virtualPosition;
		childFuncInfo->virtualPosition = slot;
		childFuncInfo->hasVirtualPosition = true;
		if (clazz->vtable.size() <= slot) {
			clazz->vtable.resize(slot + 1);
		}
		clazz->vtable[slot] = childFuncId;
	}

	classInfo->vtableBuilt = true;
}

} // namespace Autolang

#endif