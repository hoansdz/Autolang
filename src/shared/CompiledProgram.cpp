#ifndef COMPILED_PROGRAM_CPP
#define COMPILED_PROGRAM_CPP

#include "shared/CompiledProgram.hpp"
#include "backend/vm/AVM.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/BaselineState.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>

namespace Autolang {

CompiledProgram::CompiledProgram() {}

void CompiledProgram::destroy() {
	manager.refresh();
	functionAllocator.destroy();
	functions.clear();
	funcMap.clear();
	classAllocator.destroy();
	classes.clear();
	classMap.clear();
	constPool.clear();
	constObjectAllocator.destroy();
	constPool.push_back(DefaultClass::nullObject);
	constPool.push_back(DefaultClass::trueObject);
	constPool.push_back(DefaultClass::falseObject);
	allBytecodes.clear();
	allGenericType.clear();
	allMemberId.clear();
	allMemberNullable.clear();
	allGenericTypeNullable.clear();
	allOpcodeLines.clear();
	allMainFunctionOpcodeLines.clear();
	allHandlers.clear();
	allFinallyStates.clear();
	stringArena.softReset();
}

template <bool isConstructor>
FunctionId CompiledProgram::registerFunction(const char *path, AClass *clazz,
                                             std::string name, ClassId *args,
                                             uint32_t argSize, ClassId returnId,
                                             uint32_t functionFlags) {
	uint32_t id = functions.size();
	if (clazz != nullptr) {
		std::string_view memView = stringArena.allocateView(name);
		auto &clsFuncs = clazz->funcMap[memView];
		if (undoLog && undoLog->active) {
			undoLog->recordClassFuncMapTouch(clazz->id, memView);
		}
		clsFuncs.push_back(id);
		name = clazz->getName(*this) + '.' + name;
		// if constexpr (!isConstructor) {
		// 	if (native && !isStatic) //Auto insert "this" if native function in
		// class
		// 	{
		// 		args.insert(args.begin(), clazz->id);
		// 		nullableArgs.insert(nullableArgs.begin(), false);
		// 	}
		// } else { //Auto insert "this" if function is constructor (User can
		// create non native function) 	args.insert(args.begin(), clazz->id);
		// 	nullableArgs.insert(nullableArgs.begin(), false);
		// }
	}
	// printDebug(name);
	// printDebug("BEGIN SIZE FUNC: "+std::to_string(functions.size()) + " " +
	// std::to_string(funcMap.size()));
	auto &funcs = funcMap[name];
	if (undoLog && undoLog->active) {
		undoLog->recordFuncMapTouch(name);
	}
	funcs.push_back(id);
	auto *func = functionAllocator.push();
	func->id = id;
	if (funcs.size() == 1) {
		func->nameStringOffset = stringArena.push_back(name);
	} else {
		func->nameStringOffset = functions[funcs[0]]->nameStringOffset;
	}
	func->args = args;
	func->argSize = argSize;
	func->path = path;
	func->returnId = returnId;
	func->functionFlags = functionFlags;
	functions.push_back(func);

	// std::cerr << "Created " << func->getName(compile) << " " << id << "\n";
	// printDebug("END SIZE FUNC: "+std::to_string(functions.size()) + " " +
	// std::to_string(funcMap.size()));
	return id;
}

ClassId CompiledProgram::registerClass(std::string name, uint32_t classFlags) {
	ClassId id = classes.size();
	AClass *clazz = classAllocator.push();
	// std::cerr << "Created class name: " << name << " " << id << "\n";
	clazz->nameStringOffset = stringArena.push_back(name);
	clazz->id = id;
	clazz->classFlags = classFlags;
	clazz->genericBaseClassId = 0;
	clazz->parentId = 0;
	classes.push_back(clazz);
	if (undoLog && undoLog->active && classMap.find(name) == classMap.end()) {
		undoLog->recordClassMapAdd(name);
	}
	classMap[name] = id;
	return id;
}

template <typename T> std::string toStr(T *value) {
	return std::to_string((uintptr_t)value);
}

template <typename T> std::string toStr(T value) {
	return std::to_string(value);
}

Offset CompiledProgram::registerConstPool(
    HashMap<AString *, uint32_t, AString::Hash, AString::Equal> &map,
    AString *value) {
	auto it = map.find(value);
	if (it != map.end()) {
		delete value;
		return it->second;
	}
	char *arenaData =
	    stringArena.allocate(std::string_view(value->data, value->size));
	delete[] value->data;
	value->data = arenaData;
	value->setRef(true);
	uint32_t id = constPool.size();
	map[value] = id;
	if (undoLog && undoLog->active) {
		undoLog->addedConstStringKeys.push_back(value);
	}
	// printDebug("Value : "+toStr(value)+" at
	// "+std::to_string(constPool.size()));
	constPool.push_back(constObjectAllocator.push(value));
	AObject *obj = constPool.back();
	obj->refCount = Autolang::DefaultClass::refCountForGlobal;
	obj->flags = AObject::Flags::OBJ_IS_CONST;
	return id;
}

Offset CompiledProgram::registerEnumConstPool(ClassId classId) {
	uint32_t id = constPool.size();
	constPool.push_back(constObjectAllocator.push(classId));
	AObject *obj = constPool.back();
	obj->refCount = Autolang::DefaultClass::refCountForGlobal;
	obj->flags = AObject::Flags::OBJ_IS_CONST | AObject::Flags::OBJ_IS_NO_DATA;
	return id;
}

Offset CompiledProgram::registerCharConstPool(HashMap<uint32_t, uint32_t> &map, uint32_t value) {
	auto it = map.find(value);
	if (it != map.end()) {
		return it->second;
	}
	uint32_t id = constPool.size();
	map[value] = id;
	if (undoLog && undoLog->active) {
		undoLog->addedConstCharKeys.push_back(value);
	}
	auto *obj = constObjectAllocator.push(DefaultClass::charClassId);
	obj->refCount = Autolang::DefaultClass::refCountForGlobal;
	obj->flags = AObject::Flags::OBJ_IS_CONST;
	obj->chr = static_cast<AChar>(value);
	constPool.push_back(obj);
	return id;
}

template <typename T>
Offset CompiledProgram::registerConstPool(HashMap<T, uint32_t> &map, T value) {
	auto it = map.find(value);
	if (it != map.end()) {
		return it->second;
	}
	uint32_t id = constPool.size();
	map[value] = id;
	if (undoLog && undoLog->active) {
		if constexpr (std::is_same_v<T, int64_t>) {
			undoLog->addedConstIntKeys.push_back(value);
		} else if constexpr (std::is_same_v<T, double>) {
			undoLog->addedConstFloatKeys.push_back(value);
		}
	}
	// printDebug("Value : "+toStr(value)+" at
	// "+std::to_string(constPool.size()));
	constPool.push_back(constObjectAllocator.push(value));
	AObject *obj = constPool.back();
	obj->refCount = Autolang::DefaultClass::refCountForGlobal;
	obj->flags = AObject::Flags::OBJ_IS_CONST;
	return id;
}

CompiledProgram::~CompiledProgram() {
	manager.destroy();
	classAllocator.destroy();
	functionAllocator.destroy();
	for (auto obj : constPool) {
		if (obj->type == DefaultClass::stringClassId) {
			delete obj->str;
		}
	}
	constObjectAllocator.destroy();
}

template FunctionId CompiledProgram::registerFunction<false>(const char *path, AClass *clazz,
                                                             std::string name, ClassId *args,
                                                             uint32_t argSize, ClassId returnId,
                                                             uint32_t functionFlags);
template FunctionId CompiledProgram::registerFunction<true>(const char *path, AClass *clazz,
                                                            std::string name, ClassId *args,
                                                            uint32_t argSize, ClassId returnId,
                                                            uint32_t functionFlags);

template Offset CompiledProgram::registerConstPool<int64_t>(HashMap<int64_t, uint32_t> &map, int64_t value);
template Offset CompiledProgram::registerConstPool<double>(HashMap<double, uint32_t> &map, double value);

} // namespace Autolang

#endif