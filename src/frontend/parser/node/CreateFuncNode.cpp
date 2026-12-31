#ifndef CREATE_FUNC_NODE_CPP
#define CREATE_FUNC_NODE_CPP

#include "frontend/ACompiler.hpp"
#include "frontend/parser/node/CreateFuncNode.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "shared/ClassFlags.hpp"

namespace Autolang {

template <bool addToGlobalScope> void CreateFuncNode::pushFunction(in_func) {
	AClass *clazz =
	    contextCallClassId ? compile.classes[*contextCallClassId] : nullptr;
	if ((mode && (mode->flags & LibraryFlags::IS_BUILT_IN)) ||
	    (functionFlags & FunctionFlags::FUNC_IS_BUILTIN)) {
		functionFlags |= FunctionFlags::FUNC_IS_BUILTIN;
	}
	id = compile.registerFunction(
	    mode->path.c_str(), clazz, std::string(context.lexerString[nameId]),
	    new ClassId[parameter->parameters.size()]{},
	    parameter->parameters.size(), Autolang::DefaultClass::voidClassId,
	    functionFlags);
	// Function can be overrided, it will be recreated in override phase
	if (clazz) {
		if (!(clazz->classFlags & ClassFlags::CLASS_HAS_PARENT)) {
			auto classInfo = context.classInfo[*contextCallClassId];
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordClassAllFuncTouch(*contextCallClassId, nameId);
			}
			classInfo->allFunction[nameId].push_back(id);
		}
	} else {
		if constexpr (addToGlobalScope) {
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordGlobalFuncTouch(nameId);
			}
			context.globalFunction[nameId].push_back(id);
		}
	}
	context.functionInfo.push_back(context.functionInfoAllocator.push());
	auto func = compile.functions[id];
	auto funcInfo = context.functionInfo[id];
	funcInfo->clazz = clazz;
	funcInfo->id = id;
	funcInfo->line = line;
	func->maxDeclaration = parameter->parameters.size();
	funcInfo->declaration = parameter->parameters.size();
	funcInfo->parameter = parameter;
	funcInfo->tokenIndex = tokenIndex;
	funcInfo->description = description;
	if (!description.empty()) {
		func->descriptionStringOffset = compile.stringArena.push_back(description);
	}
	if (classDeclaration) {
		funcInfo->returnClass = classDeclaration;
	}
}

template <bool addToGlobalScope>
void CreateFuncNode::pushNativeFunction(in_func, ANativeFunctionData *native) {
	AClass *clazz =
	    contextCallClassId ? compile.classes[*contextCallClassId] : nullptr;
	if ((mode && (mode->flags & LibraryFlags::IS_BUILT_IN)) ||
	    (functionFlags & FunctionFlags::FUNC_IS_BUILTIN)) {
		functionFlags |= FunctionFlags::FUNC_IS_BUILTIN;
	}
	if (!(mode && (mode->flags & LibraryFlags::IS_STANDARD_LIB))) {
		functionFlags |= FunctionFlags::FUNC_IS_HOST_NATIVE;
	}
	id = compile.registerFunction(
	    mode->path.c_str(), clazz, std::string(context.lexerString[nameId]),
	    new ClassId[parameter->parameters.size()]{},
	    parameter->parameters.size(), Autolang::DefaultClass::voidClassId,
	    functionFlags | FunctionFlags::FUNC_IS_NATIVE);
	// Function can be overrided, it will be recreated in override phase
	if (clazz) {
		if (!(clazz->classFlags & ClassFlags::CLASS_HAS_PARENT)) {
			auto classInfo = context.classInfo[*contextCallClassId];
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordClassAllFuncTouch(*contextCallClassId, nameId);
			}
			classInfo->allFunction[nameId].push_back(id);
		}
	} else {
		if constexpr (addToGlobalScope) {
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordGlobalFuncTouch(nameId);
			}
			context.globalFunction[nameId].push_back(id);
		}
	}
	context.functionInfo.push_back(context.functionInfoAllocator.push());
	auto func = compile.functions[id];
	auto funcInfo = context.functionInfo[id];
	func->native = native;
	funcInfo->clazz = clazz;
	funcInfo->id = id;
	funcInfo->line = line;
	func->maxDeclaration = parameter->parameters.size();
	funcInfo->declaration = parameter->parameters.size();
	funcInfo->parameter = parameter;
	funcInfo->tokenIndex = tokenIndex;
	funcInfo->description = description;
	if (!description.empty()) {
		func->descriptionStringOffset = compile.stringArena.push_back(description);
	}
	if (classDeclaration) {
		funcInfo->returnClass = classDeclaration;
	}
}

ExprNode *CreateFuncNode::copy(in_func) {
	auto funcInfo = context.functionInfo[id];
	LexerStringId newNameId = nameId;
	if (nameId == lexerId__CLASS__) {
		if (!context.currentClassId) {
			throwError("Cannot resolve '__CLASS__' outside of class "
			           "declaration context");
		}
		newNameId =
		    context.createLexerStringIfNotExists(
		        compile.classes[*context.currentClassId]->getName(compile));
	}
	auto newCreateFuncNode = context.newFunctions.push(
	    line, tokenIndex, context.currentClassId, newNameId, nullptr,
	    parameter->copy(in_data), functionFlags);
	newCreateFuncNode->description = description;
	if (functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		newCreateFuncNode->pushNativeFunction(in_data,
		                                      compile.functions[id]->native);
		compile.functions[newCreateFuncNode->id]->nativeNameStringOffset =
		    compile.functions[id]->nativeNameStringOffset;
	} else {
		newCreateFuncNode->pushFunction(in_data);
	}
	return newCreateFuncNode;
}

ExprNode *CreateFuncNode::optimize(in_func) {
	if (optimized) {
		return this;
	}
	optimized = true;
	const auto &name = context.lexerString[nameId];
	auto func = compile.functions[id];
	auto funcInfo = context.functionInfo[id];
	if (classDeclaration && !(functionFlags & FunctionFlags::FUNC_SKIP_LOAD)) {
		if (!classDeclaration->classId) {
			classDeclaration->template load<true>(in_data);
		}
		if (classDeclaration->classId) {
			func->returnId = *classDeclaration->classId;
		}
	}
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
	}

	if (contextCallClassId) {
		funcInfo->hash = funcInfo->loadHash(func);
		auto classInfo = context.classInfo[*contextCallClassId];
		if (func->functionFlags & FunctionFlags::FUNC_IS_STATIC) {
			auto &hash = classInfo->staticFunc[nameId];
			auto it = hash.find(funcInfo->hash);
			if (it != hash.end() && compile.functions[it->second]->getName(
			                            compile) == func->getName(compile)) {
				auto previousFunc = compile.functions[it->second];
				auto previousFuncInfo = context.functionInfo[it->second];
				std::string prevPath = previousFunc->path ? previousFunc->path : "unknown";
				throwError("Redefined function: " +
				           funcInfo->toString(in_data) +
				           "", "Previously defined at " + prevPath + ":" + std::to_string(previousFuncInfo->line) + 
				           ". Ensure the function signature is unique or remove the duplicate definition");
			}
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordClassFuncHashTouch(
				    *contextCallClassId, nameId, funcInfo->hash, true,
				    it != hash.end(), it != hash.end() ? it->second : 0);
			}
			hash[funcInfo->hash] = func->id;
		} else {
			auto &hash = classInfo->func[nameId];
			auto it = hash.find(funcInfo->hash);
			if (it != hash.end() && compile.functions[it->second]->getName(
			                            compile) == func->getName(compile)) {
				auto previousFunc = compile.functions[it->second];
				auto previousFuncInfo = context.functionInfo[it->second];
				std::string prevPath = previousFunc->path ? previousFunc->path : "unknown";
				throwError("Redefined function: " +
				           funcInfo->toString(in_data) +
				           "", "Previously defined at " + prevPath + ":" + std::to_string(previousFuncInfo->line) + 
				           ". Ensure the function signature is unique or remove the duplicate definition");
			}
			// std::cerr<<"Created "<<name<<" hash "<<funcInfo->hash<<"\n";
			if (context.undoLog && context.undoLog->active) {
				context.undoLog->recordClassFuncHashTouch(
				    *contextCallClassId, nameId, funcInfo->hash, false,
				    it != hash.end(), it != hash.end() ? it->second : 0);
			}
			hash[funcInfo->hash] = func->id;
		}
	}
	return this;
}

template void CreateFuncNode::pushFunction<false>(in_func);
template void CreateFuncNode::pushFunction<true>(in_func);

} // namespace Autolang

#endif