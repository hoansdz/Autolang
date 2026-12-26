#ifndef AVMLOG_CPP
#define AVMLOG_CPP

#include "backend/vm/ANotifier.hpp"
#include "backend/vm/AVM.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/DefaultFunction.hpp"

namespace Autolang {

void AVM::log() {
	log(data.main);
	std::cerr << "-------------------" << "\n";
	std::cerr << "ConstPool: " << data.constPool.size() << " elements" << "\n";
	for (int i = 0; i < data.constPool.size(); ++i) {
		tempAllocateArea[0] = data.constPool[i];
		std::cerr << '[' << i << "] ";
		Autolang::DefaultFunction::println(*notifier, tempAllocateArea, 1);
	}
	std::cerr << "-------------------" << "\n";
	std::cerr << "Function: " << data.functions.size() << " elements" << "\n";
	// for (auto &func : data.functions) {
	// 	std::cerr << func->toString(data) << std::endl;
	// }
	/*uint32_t totalSize = bytecodes.size() - context.currentBytecodePos +
	    sizeof(AVM) +
	    data.functions.size() * sizeof(Function) +
	    data.classes.size() * sizeof(ClassInfo) +
	    data.constPool.size() * sizeof(AObject*)  +
	    data.constPool.size() * sizeof(AObject)  +
	    estimateUnorderedMapSize(data.funcMap) +
	    estimateUnorderedMapSize(data.classMap) +
	    data.main->maxDeclaration * sizeof(AObject*)
	    ;
	std::cerr<<"TotalSize: "<<static_cast<double>(totalSize) / 1024<<" kb\n";*/
}

std::string Function::toString(CompiledProgram &data) {
	bool isFirst = true;
	std::string result =
	    "[" + std::to_string(id) + "] " + getName(data) + ": (";
	for (int i = 0; i < argSize; ++i) {
		ClassId classId = args[i];
		if (isFirst) {
			isFirst = false;
		} else {
			result += ", ";
		}
		result += data.classes[classId]->getName(data);
	}
	result += ")->";
	result += data.classes[returnId]->getName(data);
	if (functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE)
		result += "?";
	if (descriptionStringOffset != 0) {
		result += " - " + getDescription(data);
	}
	return result;
}

std::string Function::getName(CompiledProgram &data) {
	return data.stringArena.get(nameStringOffset);
}

std::string Function::getDescription(CompiledProgram &data) {
	if (descriptionStringOffset == 0)
		return "";
	return data.stringArena.get(descriptionStringOffset);
}

std::string AClass::getName(CompiledProgram &data) {
	return data.stringArena.get(nameStringOffset);
}

void AClass::log(CompiledProgram &data) {
	ClassId *memberId = &data.allMemberId.data()[memberIdOffset];
	std::cerr << "[" << id << "]: Class " << getName(data)
	          << (parentId ? std::string(" extends ") +
	                             data.classes[parentId]->getName(data)
	                       : "")
	          << "\n";
	for (auto &[name, offset] : memberMap) {
		std::cerr << "[" << offset << "] " << name << ": "
		          << data.classes[memberId[offset]]->getName(data)
		          << (data.allMemberNullable[memberIdOffset + offset] ? "?"
		                                                              : "")
		          << "\n";
	}
	for (auto &[name, vecs] : funcMap) {
		for (auto funcId : vecs) {
			std::cerr << data.functions[funcId]->toString(data) << "\n";
		}
	}
	if (!vtable.empty()) {
		std::cerr << "Vtable\n";
		for (int i = 0; i < vtable.size(); ++i) {
			std::cerr << "[" << i << "]: " << vtable[i] << "\n";
		}
	}
}

#define BYTECODE_PRINT_SINGLE(bytecode)                                        \
	case Autolang::Opcode::bytecode:                                           \
		std::cerr << #bytecode << "\n";                                        \
		break;

#define PRINT_BYTECODE_1_uint32(bytecode)                                      \
	case Autolang::Opcode::bytecode:                                           \
		std::cerr << #bytecode << "    " << get_u32(bytecodes, i) << "\n";     \
		break;

#define PRINT_BYTECODE_2_uint32(bytecode)                                      \
	case Autolang::Opcode::bytecode: {                                         \
		uint32_t pos1 = get_u32(bytecodes, i);                                 \
		uint32_t pos2 = get_u32(bytecodes, i);                                 \
		std::cerr << #bytecode << "  " << pos1 << "  " << pos2 << "\n";        \
		break;                                                                 \
	}

#define PRINT_DATA_CAL_DATA(opcode, data1, data2)                              \
	case Autolang::Opcode::opcode: {                                           \
		uint8_t tablePos = bytecodes[i++];                                     \
		uint32_t pos1 = get_u32(bytecodes, i);                                 \
		uint32_t pos2 = get_u32(bytecodes, i);                                 \
		std::cerr << #opcode << "   " << uint32_t(tablePos) << " " << pos1     \
		          << " " << pos2 << "\n";                                      \
		break;                                                                 \
	}

#define PRINT_DATA_MEMBER_CAL_DATA(opcode, data1, data2)                       \
	case Autolang::Opcode::opcode: {                                           \
		uint8_t tablePos = bytecodes[i++];                                     \
		uint32_t pos1 = get_u32(bytecodes, i);                                 \
		uint32_t pos2 = get_u32(bytecodes, i);                                 \
		uint32_t pos3 = get_u32(bytecodes, i);                                 \
		std::cerr << #opcode << "   " << uint32_t(tablePos) << " " << pos1     \
		          << " " << pos2 << " " << pos3 << "\n";                       \
		break;                                                                 \
	}

#define PRINT_DATA_CAL_DATA_MEMBER(opcode, data1, data2)                       \
	case Autolang::Opcode::opcode: {                                           \
		uint8_t tablePos = bytecodes[i++];                                     \
		uint32_t pos1 = get_u32(bytecodes, i);                                 \
		uint32_t pos2 = get_u32(bytecodes, i);                                 \
		uint32_t pos3 = get_u32(bytecodes, i);                                 \
		std::cerr << #opcode << "   " << uint32_t(tablePos) << " " << pos1     \
		          << " " << pos2 << " " << pos3 << "\n";                       \
		break;                                                                 \
	}

#define PRINT_DATA_MEMBER_CAL_DATA_MEMBER(opcode, data1, data2)                \
	case Autolang::Opcode::opcode: {                                           \
		uint8_t tablePos = bytecodes[i++];                                     \
		uint32_t pos1 = get_u32(bytecodes, i);                                 \
		uint32_t pos2 = get_u32(bytecodes, i);                                 \
		uint32_t pos3 = get_u32(bytecodes, i);                                 \
		uint32_t pos4 = get_u32(bytecodes, i);                                 \
		std::cerr << #opcode << "   " << uint32_t(tablePos) << " " << pos1     \
		          << " " << pos2 << " " << pos3 << " " << pos4 << "\n";        \
		break;                                                                 \
	}

void AVM::log(Function *currentFunction) {
	std::cerr << currentFunction->toString(data) << "\n";
	std::cerr << currentFunction->argSize << " arguments\n";
	std::cerr << "Total " << currentFunction->maxDeclaration
	          << " declarations\n";
	if (currentFunction->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		std::cerr << "Has native function" << "\n";
		return;
	}
	auto *bytecodes = &data.allBytecodes[currentFunction->bytecodes.offset];
	auto size = currentFunction->bytecodes.size;
	std::cerr << "Size: " << size << " bytes" << "\n";
	uint32_t i = 0;
	while (i < size) {
		std::cerr << "[" << i << "] ";
		uint8_t b = bytecodes[i++];
		switch (b) {
			case Autolang::Opcode::CALL_FUNCTION: {
				uint32_t funcId = get_u32(bytecodes, i);
				std::cerr << funcId << " " << data.functions.size() << "\n";
				std::cerr << "CALL_FUNCTION	 "
				          << data.functions[funcId]->getName(data) << "\n";
				break;
			}
			case Autolang::Opcode::CALL_NATIVE_FUNCTION: {
				uint32_t funcId = get_u32(bytecodes, i);
				std::cerr << "CALL_NATIVE_FUNCTION	 "
				          << data.functions[funcId]->getName(data) << "\n";
				break;
			}
			case Autolang::Opcode::CALL_VOID_NATIVE_FUNCTION: {
				uint32_t funcId = get_u32(bytecodes, i);
				std::cerr << "CALL_VOID_NATIVE_FUNCTION	 "
				          << data.functions[funcId]->getName(data) << "\n";
				break;
			}
			case Autolang::Opcode::CALL_FUNCTION_OBJECT: {
				std::cerr << "CALL_FUNCTION_OBJECT	 "
				          << "\n";
				break;
			}
			case Autolang::Opcode::CALL_VOID_FUNCTION: {
				uint32_t funcId = get_u32(bytecodes, i);
				std::cerr << "CALL_VOID_FUNCTION	 "
				          << data.functions[funcId]->getName(data) << "\n";
				break;
			}
			case Autolang::Opcode::CALL_VTABLE_FUNCTION: {
				uint32_t funcPos = get_u32(bytecodes, i);
				uint32_t argumentCount = get_u32(bytecodes, i);
				std::cerr << "CALL_VTABLE_FUNCTION	 " << funcPos << " "
				          << argumentCount << "\n";
				break;
			}
			case Autolang::Opcode::CALL_VTABLE_VOID_FUNCTION: {
				uint32_t funcPos = get_u32(bytecodes, i);
				uint32_t argumentCount = get_u32(bytecodes, i);
				std::cerr << "CALL_VTABLE_VOID_FUNCTION	 " << funcPos << " "
				          << argumentCount << "\n";
				break;
			}
			case Autolang::Opcode::CALL_DATA_CONTRUCTOR: {
				uint32_t funcPos = get_u32(bytecodes, i);
				std::cerr << "CALL_DATA_CONTRUCTOR	 " << funcPos << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_FUNCTION_OBJECT: {
				Function *func = data.functions[get_u32(bytecodes, i)];
				uint32_t size = get_u32(bytecodes, i);
				std::cerr << "CREATE_FUNCTION_OBJECT   " << func->getName(data)
				          << " " << size << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_FUNCTION_OBJECT_FROM_VTABLE: {
				auto funcPos = get_u32(bytecodes, i);
				std::cerr << "CREATE_FUNCTION_OBJECT_FROM_VTABLE   " << funcPos
				          << "\n";
				break;
			}
			case Autolang::Opcode::FOR_LIST: {
				bool isGlobal = bytecodes[i++] == Opcode::STORE_GLOBAL;
				uint32_t containerPos = get_u32(bytecodes, i);
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t posJumpIfFalse = get_u32(bytecodes, i);
				std::cerr << "FOR_LIST	 " << (isGlobal ? "GLOBAL " : "LOCAL ")
				          << containerPos << " " << pos << " JUMP_IF_FALSE "
				          << posJumpIfFalse << "\n";
				break;
			}
			case Autolang::Opcode::FOR_SET: {
				bool isGlobal = bytecodes[i++] == Opcode::STORE_GLOBAL;
				uint32_t containerPos = get_u32(bytecodes, i);
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t posJumpIfFalse = get_u32(bytecodes, i);
				std::cerr << "FOR_SET	 " << (isGlobal ? "GLOBAL " : "LOCAL ")
				          << containerPos << " " << pos << " JUMP_IF_FALSE "
				          << posJumpIfFalse << "\n";
				break;
			}
			case Autolang::Opcode::FOR_STRING: {
				bool isGlobal = bytecodes[i++] == Opcode::STORE_GLOBAL;
				uint32_t containerPos = get_u32(bytecodes, i);
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t posJumpIfFalse = get_u32(bytecodes, i);
				std::cerr << "FOR_STRING	 " << (isGlobal ? "GLOBAL " : "LOCAL ")
				          << containerPos << " " << pos << " JUMP_IF_FALSE "
				          << posJumpIfFalse << "\n";
				break;
			}
			case Autolang::Opcode::FOR_MAP_KEY: {
				bool isGlobal = bytecodes[i++] == Opcode::STORE_GLOBAL;
				uint32_t containerPos = get_u32(bytecodes, i);
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t posJumpIfFalse = get_u32(bytecodes, i);
				std::cerr << "FOR_MAP_KEY	 "
				          << (isGlobal ? "GLOBAL " : "LOCAL ") << containerPos
				          << " " << pos << " JUMP_IF_FALSE " << posJumpIfFalse
				          << "\n";
				break;
			}
			case Autolang::Opcode::FOR_MAP_KEY_VALUE: {
				bool isGlobal = bytecodes[i++] == Opcode::STORE_GLOBAL;
				uint32_t keyPos = get_u32(bytecodes, i);
				uint32_t valPos = get_u32(bytecodes, i);
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t posJumpIfFalse = get_u32(bytecodes, i);
				std::cerr << "FOR_MAP_KEY_VALUE	 "
				          << (isGlobal ? "GLOBAL " : "LOCAL ") << keyPos << " "
				          << valPos << " " << pos << " JUMP_IF_FALSE "
				          << posJumpIfFalse << "\n";
				break;
			}
			case Autolang::Opcode::IN_RANGE:
				std::cerr << "IN_RANGE	 " << (bytecodes[i++] ? "LT" : "LTE")
				          << "\n";
				break;
			case Autolang::Opcode::NOT_IN_RANGE:
				std::cerr << "NOT_IN_RANGE	 " << (bytecodes[i++] ? "LT" : "LTE")
				          << "\n";
				break;
			case Autolang::Opcode::CREATE_RANGE_ARRAY: {
				uint32_t classId = get_u32(bytecodes, i);
				bool isLessThan = bytecodes[i++];
				std::cerr << "CREATE_RANGE_ARRAY	 " << classId << " "
				          << (isLessThan ? "LT" : "LTE") << "\n";
				break;
			}
			case Autolang::Opcode::DUP: {
				std::cerr << "DUP\n";
				break;
			}
			case Autolang::Opcode::TAKE_IF_CHECK: {
				std::cerr << "TAKE_IF_CHECK\n";
				break;
			}
			case Autolang::Opcode::TAKE_UNLESS_CHECK: {
				std::cerr << "TAKE_UNLESS_CHECK\n";
				break;
			}
			case Autolang::Opcode::LOAD_CONST: {
				auto obj = data.constPool[get_u32(bytecodes, i)];
				std::cerr << "LOAD_CONST	 "
				          << DefaultFunction::to_string(*notifier, obj) << "\n";
				// std::cerr << "LOAD_CONST	 " << get_u32(bytecodes, i) << "\n";
				break;
			}
			case Autolang::Opcode::IS:
				std::cerr << "IS	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::NOT_IS:
				std::cerr << "NOT_IS	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::SAFE_CAST:
				std::cerr << "SAFE_CAST	 "
				          << data.classes[get_u32(bytecodes, i)]->getName(data)
				          << "\n";
				break;
			case Autolang::Opcode::UNSAFE_CAST:
				std::cerr << "UNSAFE_CAST	 "
				          << data.classes[get_u32(bytecodes, i)]->getName(data)
				          << "\n";
				break;
			case Autolang::Opcode::UNSAFE_CAST_NULLABLE:
				std::cerr << "UNSAFE_CAST_NULLABLE "
				          << data.classes[get_u32(bytecodes, i)]->getName(data)
				          << "\n";
				break;
			case Autolang::Opcode::ADD_TRY_BLOCK:
				std::cerr << "ADD_TRY_BLOCK	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::REMOVE_TRY_AND_JUMP:
				std::cerr << "REMOVE_TRY_AND_JUMP	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
			case Autolang::Opcode::LOAD_CONST_PRIMARY: {
				auto obj = data.constPool[get_u32(bytecodes, i)];
				std::cerr << "CONST_PRIMARY	 \""
				          << DefaultFunction::to_string(*notifier, obj)
				          << "\"\n";
				// std::cerr << "CONST_PRIMARY	 " << get_u32(bytecodes, i) <<
				// "\n";
				break;
			}
				PRINT_BYTECODE_1_uint32(GET_POINTER_LOCAL);
				PRINT_BYTECODE_1_uint32(GET_POINTER_GLOBAL);
				PRINT_BYTECODE_1_uint32(GET_POINTER_MEMBER);
				PRINT_BYTECODE_1_uint32(GET_POINTER_LATEINIT_MEMBER);
				PRINT_BYTECODE_1_uint32(RETURN_LOCAL);
				PRINT_BYTECODE_1_uint32(RETURN_CONST);
				PRINT_BYTECODE_1_uint32(RETURN_GLOBAL);
				PRINT_BYTECODE_1_uint32(NEGATIVE_LOCAL);
				PRINT_BYTECODE_1_uint32(NEGATIVE_GLOBAL);
				PRINT_BYTECODE_2_uint32(NEGATIVE_LOCAL_MEMBER);
				PRINT_BYTECODE_2_uint32(NEGATIVE_GLOBAL_MEMBER);
				PRINT_BYTECODE_1_uint32(NOT_LOCAL);
				PRINT_BYTECODE_1_uint32(NOT_GLOBAL);
				PRINT_BYTECODE_2_uint32(NOT_LOCAL_MEMBER);
				PRINT_BYTECODE_2_uint32(NOT_GLOBAL_MEMBER);
			case Autolang::Opcode::RETURN_LOCAL_MEMBER: {
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t memberId = get_u32(bytecodes, i);
				std::cerr << "RETURN_LOCAL_MEMBER	 " << pos << "     "
				          << memberId << "\n";
				break;
			}
			case Autolang::Opcode::RETURN_GLOBAL_MEMBER: {
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t memberId = get_u32(bytecodes, i);
				std::cerr << "RETURN_GLOBAL_MEMBER	 " << pos << "     "
				          << memberId << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_OBJECT: {
				uint32_t classId = get_u32(bytecodes, i);
				uint32_t memberCount = get_u32(bytecodes, i);
				std::cerr << "CREATE_OBJECT	 "
				          << data.classes[classId]->getName(data) << "     "
				          << memberCount << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_ARRAY_OBJECT: {
				uint32_t classId = get_u32(bytecodes, i);
				uint32_t keyId = get_u32(bytecodes, i);
				uint32_t memberCount = get_u32(bytecodes, i);
				std::cerr << "CREATE_ARRAY_OBJECT	 "
				          << data.classes[classId]->getName(data) << "     "
				          << data.classes[keyId]->getName(data) << " "
				          << memberCount << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_SET_OBJECT: {
				uint32_t classId = get_u32(bytecodes, i);
				uint32_t keyId = get_u32(bytecodes, i);
				uint32_t count = get_u32(bytecodes, i);
				std::cerr << "CREATE_SET_OBJECT	 "
				          << data.classes[classId]->getName(data) << "     "
				          << data.classes[keyId]->getName(data) << " " << count
				          << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_MAP_OBJECT: {
				uint32_t classId = get_u32(bytecodes, i);
				uint32_t keyId = get_u32(bytecodes, i);
				uint32_t count = get_u32(bytecodes, i);
				std::cerr << "CREATE_MAP_OBJECT	 "
				          << data.classes[classId]->getName(data) << "     "
				          << data.classes[keyId]->getName(data) << " " << count
				          << "\n";
				break;
			}
			case Autolang::Opcode::CREATE_NATIVE_OBJECT: {
				uint32_t classId = get_u32(bytecodes, i);
				std::cerr << "CREATE_NATIVE_OBJECT	 "
				          << data.classes[classId]->getName(data) << "\n";
				break;
			}
			case Autolang::Opcode::LOAD_GLOBAL:
				std::cerr << "LOAD_GLOBAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::STORE_GLOBAL:
				std::cerr << "STORE_GLOBAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::LOAD_LOCAL:
				std::cerr << "LOAD_LOCAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::STORE_LOCAL:
				std::cerr << "STORE_LOCAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::BOX_LOCAL:
				std::cerr << "BOX_LOCAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::BOXED_LOAD_LOCAL:
				std::cerr << "BOXED_LOAD_LOCAL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::BOXED_STORE_LOCAL:
				std::cerr << "BOXED_STORE_LOCAL	 " << get_u32(bytecodes, i) << "\n";
				break;
				PRINT_DATA_CAL_DATA(GLOBAL_CAL_GLOBAL, globalVariables,
				                    globalVariables)
				PRINT_DATA_CAL_DATA(GLOBAL_CAL_LOCAL, globalVariables,
				                    stackAllocator)
				PRINT_DATA_CAL_DATA(GLOBAL_CAL_CONST, globalVariables,
				                    data.constPool)
				PRINT_DATA_CAL_DATA_MEMBER(GLOBAL_CAL_GLOBAL_MEMBER,
				                           globalVariables, globalVariables)
				PRINT_DATA_CAL_DATA_MEMBER(GLOBAL_CAL_LOCAL_MEMBER,
				                           globalVariables, stackAllocator)

				PRINT_DATA_CAL_DATA(LOCAL_CAL_GLOBAL, stackAllocator,
				                    globalVariables)
				PRINT_DATA_CAL_DATA(LOCAL_CAL_LOCAL, stackAllocator,
				                    stackAllocator)
				PRINT_DATA_CAL_DATA(LOCAL_CAL_CONST, stackAllocator,
				                    data.constPool)
				PRINT_DATA_CAL_DATA_MEMBER(LOCAL_CAL_GLOBAL_MEMBER,
				                           stackAllocator, globalVariables)
				PRINT_DATA_CAL_DATA_MEMBER(LOCAL_CAL_LOCAL_MEMBER,
				                           stackAllocator, stackAllocator)

				PRINT_DATA_CAL_DATA(CONST_CAL_GLOBAL, data.constPool,
				                    globalVariables)
				PRINT_DATA_CAL_DATA(CONST_CAL_LOCAL, data.constPool,
				                    stackAllocator)
				PRINT_DATA_CAL_DATA_MEMBER(CONST_CAL_GLOBAL_MEMBER,
				                           data.constPool, globalVariables)
				PRINT_DATA_CAL_DATA_MEMBER(CONST_CAL_LOCAL_MEMBER,
				                           data.constPool, stackAllocator)

				PRINT_DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_GLOBAL,
				                           globalVariables, globalVariables)
				PRINT_DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_LOCAL,
				                           globalVariables, stackAllocator)
				PRINT_DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_CONST,
				                           globalVariables, data.constPool)
				PRINT_DATA_MEMBER_CAL_DATA_MEMBER(
				    GLOBAL_MEMBER_CAL_GLOBAL_MEMBER, globalVariables,
				    globalVariables)
				PRINT_DATA_MEMBER_CAL_DATA_MEMBER(
				    GLOBAL_MEMBER_CAL_LOCAL_MEMBER, globalVariables,
				    stackAllocator)

				PRINT_DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_GLOBAL,
				                           stackAllocator, globalVariables)
				PRINT_DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_LOCAL,
				                           stackAllocator, stackAllocator)
				PRINT_DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_CONST,
				                           stackAllocator, data.constPool)
				PRINT_DATA_MEMBER_CAL_DATA_MEMBER(
				    LOCAL_MEMBER_CAL_GLOBAL_MEMBER, stackAllocator,
				    globalVariables)
				PRINT_DATA_MEMBER_CAL_DATA_MEMBER(LOCAL_MEMBER_CAL_LOCAL_MEMBER,
				                                  stackAllocator,
				                                  stackAllocator)
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_LOCAL);
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_GLOBAL);
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_CONST);
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_LOCAL_CLONE);
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_GLOBAL_CLONE);
				PRINT_BYTECODE_2_uint32(GLOBAL_STORE_CONST_CLONE);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_LOCAL);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_GLOBAL);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_CONST);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_LOCAL_CLONE);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_GLOBAL_CLONE);
				PRINT_BYTECODE_2_uint32(LOCAL_STORE_CONST_CLONE);

				PRINT_BYTECODE_2_uint32(LOCAL_LOAD_MEMBER);
				PRINT_BYTECODE_2_uint32(GLOBAL_LOAD_MEMBER);

			case Autolang::Opcode::GLOBAL_LOAD_MEMBER_AND_STORE: {
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t memberId = get_u32(bytecodes, i);
				std::cerr << "GLOBAL_LOAD_MEMBER_AND_STORE	 " << pos << " "
				          << memberId << "\n";
				break;
			}
			case Autolang::Opcode::LOCAL_LOAD_MEMBER_AND_STORE: {
				uint32_t pos = get_u32(bytecodes, i);
				uint32_t memberId = get_u32(bytecodes, i);
				std::cerr << "LOCAL_LOAD_MEMBER_AND_STORE	 " << pos << " "
				          << memberId << "\n";
				break;
			}
			case Autolang::Opcode::LOAD_MEMBER:
				std::cerr << "LOAD_MEMBER	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::LOAD_LATEINIT_MEMBER:
				std::cerr << "LOAD_LATEINIT_MEMBER	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
			case Autolang::Opcode::LOAD_MEMBER_IF_NNULL_OR_JUMP: {
				uint32_t memberId = get_u32(bytecodes, i);
				uint32_t jumpIfFalsePos = get_u32(bytecodes, i);
				std::cerr << "LOAD_MEMBER_IF_NNULL_OR_JUMP	 "
				          << " " << memberId << " " << jumpIfFalsePos << "\n";
				break;
			}
			case Autolang::Opcode::LOAD_MEMBER_CAN_RET_NULL_OR_JUMP: {
				uint32_t memberId = get_u32(bytecodes, i);
				uint32_t jumpIfFalsePos = get_u32(bytecodes, i);
				std::cerr << "LOAD_MEMBER_CAN_RET_NULL_OR_JUMP	 "
				          << " " << memberId << " " << jumpIfFalsePos << "\n";
				break;
			}
			case Autolang::Opcode::STORE_MEMBER:
				std::cerr << "STORE_MEMBER	 " << get_u32(bytecodes, i) << "\n";
				break;
				BYTECODE_PRINT_SINGLE(POP)
				BYTECODE_PRINT_SINGLE(POP_NO_RELEASE)
				BYTECODE_PRINT_SINGLE(CHECK_FORCE_NON_NULL)
				BYTECODE_PRINT_SINGLE(RETURN)
				BYTECODE_PRINT_SINGLE(RETURN_VALUE)
				BYTECODE_PRINT_SINGLE(INT_FROM_INT)
				BYTECODE_PRINT_SINGLE(FLOAT_FROM_FLOAT)
				BYTECODE_PRINT_SINGLE(REMOVE_TRY)
				BYTECODE_PRINT_SINGLE(LOAD_EXCEPTION)
				BYTECODE_PRINT_SINGLE(WAIT_INPUT)
				BYTECODE_PRINT_SINGLE(THROW_EXCEPTION)
				BYTECODE_PRINT_SINGLE(CLONE)
			case Autolang::Opcode::LOCAL_CAL_CONST_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "LOCAL_LT_CONST_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::GLOBAL_CAL_GLOBAL_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "GLOBAL_LT_GLOBAL_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::GLOBAL_CAL_LOCAL_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "GLOBAL_LT_LOCAL_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::GLOBAL_CAL_CONST_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "GLOBAL_CAL_CONST_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::LOCAL_CAL_LOCAL_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "LOCAL_LT_LOCAL_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::LOCAL_CAL_GLOBAL_JUMP: {
				uint32_t operatorTablePos = bytecodes[i++];
				uint32_t pos1 = get_u32(bytecodes, i);
				uint32_t pos2 = get_u32(bytecodes, i);
				uint32_t jumpPos = get_u32(bytecodes, i);
				std::cerr << "LOCAL_CAL_GLOBAL_JUMP	 " << pos1 << " " << pos2
				          << " " << operatorTablePos << " " << jumpPos << " "
				          << "\n";
				break;
			}
			case Autolang::Opcode::JUMP: {
				std::cerr << "JUMP	 " << get_u32(bytecodes, i) << "\n";
				break;
			}
			case Autolang::Opcode::JUMP_IF_FALSE:
				std::cerr << "JUMP_IF_FALSE	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::JUMP_IF_FALSE_NO_POP:
				std::cerr << "JUMP_IF_FALSE_NO_POP	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
			case Autolang::Opcode::JUMP_IF_TRUE_NO_POP:
				std::cerr << "JUMP_IF_TRUE_NO_POP	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
			case Autolang::Opcode::JUMP_IF_NULL:
				std::cerr << "JUMP_IF_NULL	 " << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::JUMP_AND_DELETE_IF_NULL:
				std::cerr << "JUMP_AND_DELETE_IF_NULL	 "
				          << get_u32(bytecodes, i) << "\n";
				break;
			case Autolang::Opcode::JUMP_AND_SET_IF_NULL:
				std::cerr << "JUMP_AND_SET_IF_NULL	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
			case Autolang::Opcode::JUMP_IF_NON_NULL:
				std::cerr << "JUMP_IF_NON_NULL	 " << get_u32(bytecodes, i)
				          << "\n";
				break;
				PRINT_BYTECODE_1_uint32(PLUS_PLUS_GLOBAL);
				PRINT_BYTECODE_1_uint32(PLUS_PLUS_LOCAL);
				BYTECODE_PRINT_SINGLE(PLUS_PLUS_VALUE);
				BYTECODE_PRINT_SINGLE(MINUS_MINUS_VALUE);
				BYTECODE_PRINT_SINGLE(VALUE_PLUS_PLUS);
				BYTECODE_PRINT_SINGLE(VALUE_MINUS_MINUS);
				BYTECODE_PRINT_SINGLE(FAST_PLUS_PLUS);

				BYTECODE_PRINT_SINGLE(TO_INT)
				BYTECODE_PRINT_SINGLE(TO_FLOAT)
				BYTECODE_PRINT_SINGLE(TO_STRING)
				BYTECODE_PRINT_SINGLE(MINUS_MINUS)
			case Autolang::Opcode::AND_AND:
				std::cerr << "AND	 " << "\n";
				break;
			case Autolang::Opcode::OR_OR:
				std::cerr << "OR	 " << "\n";
				break;
				BYTECODE_PRINT_SINGLE(PLUS)
				BYTECODE_PRINT_SINGLE(I_CAL_I)
				BYTECODE_PRINT_SINGLE(I_CAL_F)
				BYTECODE_PRINT_SINGLE(F_CAL_I)
				BYTECODE_PRINT_SINGLE(F_CAL_F)
				BYTECODE_PRINT_SINGLE(I_MINUS_I)
				BYTECODE_PRINT_SINGLE(I_MINUS_F)
				BYTECODE_PRINT_SINGLE(F_MINUS_I)
				BYTECODE_PRINT_SINGLE(F_MINUS_F)
				BYTECODE_PRINT_SINGLE(MINUS)
				BYTECODE_PRINT_SINGLE(MUL)
				BYTECODE_PRINT_SINGLE(DIVIDE)
				BYTECODE_PRINT_SINGLE(IS_NULL)
				BYTECODE_PRINT_SINGLE(IS_NON_NULL)
				BYTECODE_PRINT_SINGLE(LOAD_TRUE)
				BYTECODE_PRINT_SINGLE(LOAD_FALSE)
				BYTECODE_PRINT_SINGLE(LOAD_NULL)
				BYTECODE_PRINT_SINGLE(PLUS_EQUAL)
				BYTECODE_PRINT_SINGLE(MINUS_EQUAL)
				BYTECODE_PRINT_SINGLE(MUL_EQUAL)
				BYTECODE_PRINT_SINGLE(DIVIDE_EQUAL)
				BYTECODE_PRINT_SINGLE(MOD_EQUAL)
				BYTECODE_PRINT_SINGLE(NEGATIVE)
				BYTECODE_PRINT_SINGLE(MOD)
				BYTECODE_PRINT_SINGLE(BITWISE_AND)
				BYTECODE_PRINT_SINGLE(BITWISE_OR)
				BYTECODE_PRINT_SINGLE(NOT)
				BYTECODE_PRINT_SINGLE(EQUAL_VALUE)
				BYTECODE_PRINT_SINGLE(NOTEQ_VALUE)
				BYTECODE_PRINT_SINGLE(EQUAL_POINTER)
				BYTECODE_PRINT_SINGLE(NOTEQ_POINTER)
				BYTECODE_PRINT_SINGLE(LESS_THAN_EQ)
				BYTECODE_PRINT_SINGLE(LESS_THAN)
				BYTECODE_PRINT_SINGLE(GREATER_THAN_EQ)
				BYTECODE_PRINT_SINGLE(GREATER_THAN)
				BYTECODE_PRINT_SINGLE(FLOAT_TO_INT)
				BYTECODE_PRINT_SINGLE(INT_TO_FLOAT)
				BYTECODE_PRINT_SINGLE(BOOL_TO_INT)
				BYTECODE_PRINT_SINGLE(BOOL_TO_FLOAT)
				PRINT_BYTECODE_1_uint32(ADD_FINALLY_BLOCK);
				BYTECODE_PRINT_SINGLE(REMOVE_FINALLY)
				BYTECODE_PRINT_SINGLE(END_FINALLY)
				BYTECODE_PRINT_SINGLE(RUN_FINALLY)
				BYTECODE_PRINT_SINGLE(DROP_FINALLY_STATE)
				BYTECODE_PRINT_SINGLE(TO_CHAR)
			default:
				throw std::runtime_error("Bytecode not defined " +
				                         std::to_string(b));
				break;
		}
	}
}

} // namespace Autolang

#endif