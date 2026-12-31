#ifndef AFUNCTION_HPP
#define AFUNCTION_HPP

#include "shared/ANativeFunctionData.hpp"
#include "shared/Bytecodes.hpp"
#include "shared/CompiledProgram.hpp"
#include "shared/FunctionFlags.hpp"
#include "shared/ObjectManager.hpp"
#include "shared/StackAllocator.hpp"
#include "shared/Type.hpp"


namespace Autolang {

struct Function {
	const char* path;
	StringArenaOffset nameStringOffset;
	StringArenaOffset descriptionStringOffset = 0;
	StringArenaOffset nativeNameStringOffset = 0;
	uint32_t nativeLimitId = UINT32_MAX;
	uint32_t nativeMetaId = UINT32_MAX;
	uint32_t nativeMockId = UINT32_MAX;
	uint32_t argSize;
	uint32_t opcodeIndex = 0;
	uint32_t opcodeLineCount = 0;
	ClassId returnId;
	uint32_t functionFlags;
	uint32_t maxDeclaration;
	FunctionId id;
	ClassId *args;
	union {
		ANativeFunctionData *native;
		Bytecodes bytecodes;
	};
	Function()
	    : args(nullptr), returnId(0),
	      functionFlags(FunctionFlags::FUNC_IS_NATIVE), maxDeclaration(0),
	      id(0) {}
	// Function(ClassId id, std::string name, AObject
	// *(*native)(NativeFuncInput),
	//          bool isStatic, ClassId *args, bool* nullableArgs, argsSize,
	//          uint32_t returnId, bool returnNullable)
	//     : id(id), name(name), native(native), isStatic(isStatic),
	//       returnNullable(returnNullable), args(args),
	//       nullableArgs(nullableArgs), returnId(returnId),
	//       maxDeclaration(native ? nullableArgs.size() : 0) {}

	~Function() {
		// if (!(functionFlags & FunctionFlags::FUNC_IS_NATIVE)) {
		// 	bytecodes.~vector<uint8_t>();
		// }
		if (args)
			delete[] args;
	}

	std::string getName(CompiledProgram &data);
	std::string getDescription(CompiledProgram &data);

	// Support log
	std::string toString(CompiledProgram &data);
};

} // namespace Autolang

#endif