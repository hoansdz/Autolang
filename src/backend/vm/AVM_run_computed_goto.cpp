#ifndef AVM_RUN_SWITCH_CPP
#define AVM_RUN_SWITCH_CPP

/*
 * =============================================================================
 * COMPUTED GOTO IMPLEMENTATION — ANALYSIS & KNOWN ISSUES
 * =============================================================================
 *
 * ARCHITECTURE:
 *   Instead of a while+switch loop, each opcode is a `do_OPCODE` label and
 *   ends with DISPATCH() = `goto *dispatchTable[bytecodes[ip++]]`.
 *   dispatchTable is a static array[256] of void*, initialized once.
 *
 * IMPORTANT DIFFERENCES WITH switch version:
 *   1. Variables `bytecodes`, `size`, `currentFunction` are LOCAL VARIABLES of resume(),
 *      updated only at label `resumeCallFrame:`.
 *   2. `ip` is a MACRO = `currentCallFrame->i`, so it reflects the current callframe.
 *   3. callFunction template (AVM.cpp:116) returns false after pushing a new callframe
 *      and setting i=0, without calling resume() recursively. Then `goto resumeCallFrame`
 *      in the dispatch handler updates bytecodes/size from the new callframe.
 *   4. callFunctionObject (AVM.cpp:256) for non-native functions ultimately
 *      calls callFunction(CallFrame*, uint32_t) (AVM.cpp:336) -> recursive resume().
 *      This differs from the CALL_FUNCTION template.
 *
 * KNOWN BUG — ACCESS VIOLATION (0xC0000005) AFTER testWhen:
 *   - Crash occurs when running testFunctional (functional.atl), which uses closures
 *     and FunctionObject (CREATE_FUNCTION_OBJECT + CALL_FUNCTION_OBJECT).
 *   - Exit code: -1073741819 = 0xC0000005 = Windows Access Violation.
 *   - Suspect: `callFunctionObject` path. When a closure is called via
 *     CALL_FUNCTION_OBJECT, `callFunctionObject` calls `callFunction(CallFrame*, uint32_t)`
 *     (AVM.cpp:336) -> recursive resume(). Inner resume() runs with its own `topCallFrame`.
 *     After inner resume() finishes (doneReturnFunction: pop frame, return),
 *     outer resume() continues DISPATCH(). But then outer resume() may also
 *     hit `doneReturnFunction` where `callFrames.getSize() == topCallFrame`
 *     is incorrect if frame count diverged due to inner resume popping.
 *
 *   - Specific suspicion: `do_RETURN_LOCAL` and `doneReturnFunction` in outer
 *     resume() will check `callFrames.getSize() == topCallFrame`. After inner
 *     resume() ran and popped its frame, outer `topCallFrame` retains its initial value.
 *     This could cause outer resume() to set state=HALTED prematurely,
 *     or corrupt the frame stack.
 *
 *   - Next debug steps: Add print statements to `doneReturnFunction` to inspect
 *     `callFrames.getSize()` and `topCallFrame` at crash time,
 *     or test functional.atl independently to isolate.
 *
 *   - Potential fix: After `callFunctionObject` returns true, update
 *     `bytecodes`, `size`, `currentFunction` from current `currentCallFrame`
 *     (similar to `goto resumeCallFrame`). Or adjust `callFunctionObject`
 *     path to not invoke resume() recursively, returning false for main loop handling.
 *
 * EXCEPTION HANDLING:
 *   Synchronized with switch: uses `data.allCatchPosition` + `catchPositionIndex`
 *   instead of `currentCallFrame->catchPosition` (legacy per-frame vector).
 *
 * ADDED OPCODES (relative to the original version of this file):
 *   - CHECK_FORCE_NON_NULL
 *   - LOCAL_LOAD_LATEINIT_MEMBER
 *   - GLOBAL_LOAD_LATEINIT_MEMBER
 *   - LOAD_LATEINIT_MEMBER
 *   - IS opcode: uses notifier->instanceof() instead of inline check
 *   - ADD_TRY_BLOCK/REMOVE_TRY: uses data.allCatchPosition
 *   - doneReturnFunction: cleanup allCatchPosition
 *
 * CALL_NATIVE_FUNCTION:
 *   callNativeFunction does not exist (removed/commented out in switch).
 *   do_CALL_NATIVE_FUNCTION and do_CALL_VOID_NATIVE_FUNCTION -> goto do_ILLEGAL.
 * =============================================================================
 */

#define ip (currentCallFrame->i)

#include "backend/libs/array.hpp"
#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/AVM.hpp"
#include "frontend/parser/OperatorId.hpp"
#include "shared/DefaultOperator.hpp"
#include <chrono>
#include <functional>
#include <iostream>

namespace Autolang {

static inline bool isCompoundAssignOperator(uint8_t tablePos) {
	return tablePos == OperatorId::OP_PLUS_EQ ||
	       tablePos == OperatorId::OP_MINUS_EQ ||
	       tablePos == OperatorId::OP_MUL_EQ ||
	       tablePos == OperatorId::OP_DIV_EQ ||
	       tablePos == OperatorId::OP_MOD_EQ;
}

static inline AObject *cloneIfPrimitive(ANotifier *notifier, AObject *obj) {
	switch (obj->type) {
		case DefaultClass::intClassId: {
			auto newObj = notifier->createInt(obj->i);
			newObj->retain();
			return newObj;
		}
		case DefaultClass::floatClassId: {
			auto newObj = notifier->createFloat(obj->f);
			newObj->retain();
			return newObj;
		}
		case DefaultClass::charClassId: {
			auto newObj = notifier->createChar(obj->chr);
			newObj->retain();
			return newObj;
		}
		default: {
			obj->retain();
			return obj;
		}
	}
}

static inline void detachPrimitiveForWrite(ANotifier *notifier,
                                           AObject *&slotRef) {
	AObject *slotObj = slotRef;
	if (!slotObj) {
		return;
	}
	if ((slotObj->flags & AObject::Flags::OBJ_IS_CONST) ||
	    slotObj->refCount > 1) {
		AObject *newObj = nullptr;
		switch (slotObj->type) {
			case DefaultClass::intClassId:
				newObj = notifier->createInt(slotObj->i);
				break;
			case DefaultClass::floatClassId:
				newObj = notifier->createFloat(slotObj->f);
				break;
			case DefaultClass::charClassId:
				newObj = notifier->createChar(slotObj->chr);
				break;
			default:
				return;
		}
		newObj->retain();
		notifier->release(slotObj);
		slotRef = newObj;
	}
}

#define DATA_CAL_DATA(opcode, data1, data2)                                    \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		AObject *&slot1 = data1[get_u32(bytecodes, ip)];                       \
		uint32_t idx2 = get_u32(bytecodes, ip);                                \
		if (!slot1 || !data2[idx2]) {                                          \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		if (isCompoundAssignOperator(tablePos)) {                              \
			detachPrimitiveForWrite(notifier, slot1);                          \
			void *outerPtr = pointerVariable;                                  \
			ClassId outerClassId = pointerClassId;                             \
			if (slot1->type == DefaultClass::stringClassId ||                  \
			    (slot1->flags & AObject::Flags::OBJ_IS_ARRAY)) {               \
				pointerVariable = &slot1;                                      \
				pointerClassId = slot1->type;                                  \
			} else {                                                           \
				pointerVariable = nullptr;                                     \
				pointerClassId = 0;                                            \
			}                                                                  \
			tempAllocateArea[0] = slot1;                                       \
			tempAllocateArea[1] = data2[idx2];                                 \
			bool ok = fastOperate<2>(operatorTable[tablePos]);                 \
			pointerVariable = outerPtr;                                        \
			pointerClassId = outerClassId;                                     \
			if (!ok)                                                           \
				goto resumeCallFrame;                                          \
			DISPATCH();                                                        \
		}                                                                      \
		tempAllocateArea[0] = slot1;                                           \
		tempAllocateArea[1] = data2[idx2];                                     \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define CONST_CAL_DATA(opcode, data1, data2)                                   \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		tempAllocateArea[0] = data1[get_u32(bytecodes, ip)];                   \
		tempAllocateArea[1] = data2[get_u32(bytecodes, ip)];                   \
		if (!tempAllocateArea[0] || !tempAllocateArea[1]) {                    \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define DATA_MEMBER_CAL_DATA(opcode, data1, data2)                             \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		uint32_t pos = get_u32(bytecodes, ip);                                 \
		AObject *parent = data1[pos];                                          \
		if (!parent) {                                                         \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		AObject *&slot1 = parent->member->data[get_u32(bytecodes, ip)];        \
		uint32_t idx2 = get_u32(bytecodes, ip);                                \
		if (!slot1 || !data2[idx2]) {                                          \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		if (isCompoundAssignOperator(tablePos)) {                              \
			detachPrimitiveForWrite(notifier, slot1);                          \
			void *outerPtr = pointerVariable;                                  \
			ClassId outerClassId = pointerClassId;                             \
			if (slot1->type == DefaultClass::stringClassId ||                  \
			    (slot1->flags & AObject::Flags::OBJ_IS_ARRAY)) {               \
				pointerVariable = &slot1;                                      \
				pointerClassId = slot1->type;                                  \
			} else {                                                           \
				pointerVariable = nullptr;                                     \
				pointerClassId = 0;                                            \
			}                                                                  \
			tempAllocateArea[0] = slot1;                                       \
			tempAllocateArea[1] = data2[idx2];                                 \
			bool ok = fastOperate<2>(operatorTable[tablePos]);                 \
			pointerVariable = outerPtr;                                        \
			pointerClassId = outerClassId;                                     \
			if (!ok)                                                           \
				goto resumeCallFrame;                                          \
			DISPATCH();                                                        \
		}                                                                      \
		tempAllocateArea[0] = slot1;                                           \
		tempAllocateArea[1] = data2[idx2];                                     \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define DATA_CAL_DATA_MEMBER(opcode, data1, data2)                             \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		AObject *&slot1 = data1[get_u32(bytecodes, ip)];                       \
		uint32_t pos = get_u32(bytecodes, ip);                                 \
		AObject *parent = data2[pos];                                          \
		if (!parent || !slot1) {                                               \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		uint32_t memberIdx2 = get_u32(bytecodes, ip);                          \
		if (isCompoundAssignOperator(tablePos)) {                              \
			detachPrimitiveForWrite(notifier, slot1);                          \
			void *outerPtr = pointerVariable;                                  \
			ClassId outerClassId = pointerClassId;                             \
			if (slot1->type == DefaultClass::stringClassId ||                  \
			    (slot1->flags & AObject::Flags::OBJ_IS_ARRAY)) {               \
				pointerVariable = &slot1;                                      \
				pointerClassId = slot1->type;                                  \
			} else {                                                           \
				pointerVariable = nullptr;                                     \
				pointerClassId = 0;                                            \
			}                                                                  \
			tempAllocateArea[0] = slot1;                                       \
			tempAllocateArea[1] = parent->member->data[memberIdx2];            \
			bool ok = fastOperate<2>(operatorTable[tablePos]);                 \
			pointerVariable = outerPtr;                                        \
			pointerClassId = outerClassId;                                     \
			if (!ok)                                                           \
				goto resumeCallFrame;                                          \
			DISPATCH();                                                        \
		}                                                                      \
		tempAllocateArea[0] = slot1;                                           \
		tempAllocateArea[1] = parent->member->data[memberIdx2];                \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define CONST_CAL_DATA_MEMBER(opcode, data1, data2)                            \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		tempAllocateArea[0] = data1[get_u32(bytecodes, ip)];                   \
		uint32_t pos = get_u32(bytecodes, ip);                                 \
		AObject *parent = data2[pos];                                          \
		if (!parent || !tempAllocateArea[0]) {                                 \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		tempAllocateArea[1] =                                                  \
		    parent->member->data[get_u32(bytecodes, ip)];                      \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define DATA_MEMBER_CAL_DATA_MEMBER(opcode, data1, data2)                      \
	do_##opcode : {                                                            \
		uint8_t tablePos = bytecodes[ip++];                                    \
		uint32_t pos1 = get_u32(bytecodes, ip);                                \
		AObject *parent1 = data1[pos1];                                        \
		if (!parent1) {                                                        \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		AObject *&slot1 = parent1->member->data[get_u32(bytecodes, ip)];       \
		uint32_t pos2 = get_u32(bytecodes, ip);                                \
		AObject *parent2 = data2[pos2];                                        \
		if (!parent2 || !slot1) {                                              \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		uint32_t memberIdx2 = get_u32(bytecodes, ip);                          \
		if (isCompoundAssignOperator(tablePos)) {                              \
			detachPrimitiveForWrite(notifier, slot1);                          \
			void *outerPtr = pointerVariable;                                  \
			ClassId outerClassId = pointerClassId;                             \
			if (slot1->type == DefaultClass::stringClassId ||                  \
			    (slot1->flags & AObject::Flags::OBJ_IS_ARRAY)) {               \
				pointerVariable = &slot1;                                      \
				pointerClassId = slot1->type;                                  \
			} else {                                                           \
				pointerVariable = nullptr;                                     \
				pointerClassId = 0;                                            \
			}                                                                  \
			tempAllocateArea[0] = slot1;                                       \
			tempAllocateArea[1] = parent2->member->data[memberIdx2];           \
			bool ok = fastOperate<2>(operatorTable[tablePos]);                 \
			pointerVariable = outerPtr;                                        \
			pointerClassId = outerClassId;                                     \
			if (!ok)                                                           \
				goto resumeCallFrame;                                          \
			DISPATCH();                                                        \
		}                                                                      \
		tempAllocateArea[0] = slot1;                                           \
		tempAllocateArea[1] = parent2->member->data[memberIdx2];               \
		if (!fastOperate<2>(operatorTable[tablePos]))                          \
			goto resumeCallFrame;                                              \
		DISPATCH();                                                            \
	}

#define DATA_STORE_DATA(opcode, data1, data2)                                  \
	do_##opcode : {                                                            \
		AObject *&obj1 = data1[get_u32(bytecodes, ip)];                        \
		AObject *obj2 = data2[get_u32(bytecodes, ip)];                         \
		if (!obj2) {                                                           \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		obj2->retain();                                                        \
		if (obj1 != nullptr) {                                                 \
			data.manager.release(obj1);                                        \
		}                                                                      \
		obj1 = obj2;                                                           \
		DISPATCH();                                                            \
	}

#define DATA_STORE_DATA_CLONE(opcode, data1, data2)                            \
	do_##opcode : {                                                            \
		AObject *&obj1 = data1[get_u32(bytecodes, ip)];                        \
		AObject *obj2 = data2[get_u32(bytecodes, ip)];                         \
		if (!obj2) {                                                           \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		if (obj1 != nullptr) {                                                 \
			data.manager.release(obj1);                                        \
		}                                                                      \
		switch (obj2->type) {                                                  \
			case DefaultClass::charClassId: {                                  \
				auto newValue = notifier->createChar(obj2->chr);               \
				newValue->retain();                                            \
				obj1 = newValue;                                               \
				break;                                                         \
			}                                                                  \
			case DefaultClass::intClassId: {                                   \
				auto newValue = notifier->createInt(obj2->i);                  \
				newValue->retain();                                            \
				obj1 = newValue;                                               \
				break;                                                         \
			}                                                                  \
			case DefaultClass::floatClassId: {                                 \
				auto newValue = notifier->createFloat(obj2->f);                \
				newValue->retain();                                            \
				obj1 = newValue;                                               \
				break;                                                         \
			}                                                                  \
			default: {                                                         \
				obj2->retain();                                                \
				obj1 = obj2;                                                   \
				break;                                                         \
			}                                                                  \
		}                                                                      \
		DISPATCH();                                                            \
	}

#define NEGATIVE_DATA(opcode, data)                                            \
	do_##opcode : {                                                            \
		auto obj = data[get_u32(bytecodes, ip)];                               \
		if (!obj) {                                                            \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		switch (obj->type) {                                                   \
			case DefaultClass::intClassId: {                                   \
				auto newValue = notifier->createInt(-obj->i);                  \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
			case DefaultClass::floatClassId: {                                 \
				auto newValue = notifier->createFloat(-obj->f);                \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
			case DefaultClass::boolClassId: {                                  \
				auto newValue = notifier->createInt(-obj->b);                  \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
		}                                                                      \
		DISPATCH();                                                            \
	}

#define NEGATIVE_DATA_MEMBER(opcode, data1)                                    \
	do_##opcode : {                                                            \
		auto parent = data1[get_u32(bytecodes, ip)];                           \
		if (!parent) {                                                         \
			notifier->throwException("Variable is used before initialization");\
			goto resumeCallFrame;                                              \
		}                                                                      \
		auto obj = parent->member->data[get_u32(bytecodes, ip)];               \
		switch (obj->type) {                                                   \
			case DefaultClass::intClassId: {                                   \
				auto newValue = notifier->createInt(-obj->i);                  \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
			case DefaultClass::floatClassId: {                                 \
				auto newValue = notifier->createFloat(-obj->f);                \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
			case DefaultClass::boolClassId: {                                  \
				auto newValue = notifier->createBool(-obj->b);                 \
				newValue->retain();                                            \
				stack.push(newValue);                                          \
				break;                                                         \
			}                                                                  \
		}                                                                      \
		DISPATCH();                                                            \
	}
void AVM::resume() {
	static ANativeFunction operatorTable[] = {

	    /*  0 */ DefaultFunction::plus_plus,   // ++
	    /*  1 */ DefaultFunction::minus_minus, // --

	    /*  2 */ DefaultFunction::plus,      // +
	    /*  3 */ DefaultFunction::plus_eq,   // +=
	    /*  4 */ DefaultFunction::minus,     // -
	    /*  5 */ DefaultFunction::minus_eq,  // -=
	    /*  6 */ DefaultFunction::mul,       // *
	    /*  7 */ DefaultFunction::mul_eq,    // *=
	    /*  8 */ DefaultFunction::divide,    // /
	    /*  9 */ DefaultFunction::divide_eq, // /=

	    /* 10 */ DefaultFunction::mod,    // %
	    /* 11 */ DefaultFunction::mod_eq, // %=

	    /* 11 */ DefaultFunction::bitwise_and, // &
	    /* 12 */ DefaultFunction::bitwise_or,  // |

	    /* 13 */ DefaultFunction::negative, // unary -
	    /* 14 */ DefaultFunction::op_not,   // !

	    /* 15 */ DefaultFunction::op_and_and, // &&
	    /* 16 */ DefaultFunction::op_or_or,   // ||

	    /* 17 */ DefaultFunction::op_less_than,       // <
	    /* 18 */ DefaultFunction::op_greater_than,    // >
	    /* 19 */ DefaultFunction::op_less_than_eq,    // <=
	    /* 20 */ DefaultFunction::op_greater_than_eq, // >=

	    /* 21 */ DefaultFunction::op_eqeq,   // ==
	    /* 22 */ DefaultFunction::op_not_eq, // !=

	    /* 23 */ DefaultFunction::op_eq_pointer,    // === (pointer equality)
	    /* 24 */ DefaultFunction::op_not_eq_pointer // !== (pointer inequality)
	};
	uint32_t topCallFrame = callFrames.getSize();
	auto currentCallFrame = callFrames.top();

	Function *currentFunction = nullptr;
	uint8_t *bytecodes = nullptr;
	size_t size = 0;
resumeCallFrame:;
	if (currentCallFrame->exception) {
		if (isFatalException) {
			while (data.allHandlers.size() >
			       currentCallFrame->handlerIndex) {
				data.allHandlers.pop_back();
			}
		}
		if (data.allHandlers.size() > currentCallFrame->handlerIndex) {
			auto handler = data.allHandlers.back();
			data.allHandlers.pop_back();
			if (handler.type == HandlerEntry::CATCH) {
				currentCallFrame->i = handler.targetPos;
			} else {
				data.allFinallyStates.push_back(
				    {FinallyState::EXCEPTION, currentCallFrame->exception});
				currentCallFrame->exception = nullptr;
				currentCallFrame->i = handler.targetPos;
			}
		} else {
			stackAllocator.clear(
			    data.manager, currentCallFrame->fromStackAllocator,
			    currentCallFrame->fromStackAllocator +
			        currentCallFrame->func->maxDeclaration - 1);
			while (stack.getSize() > currentCallFrame->startStackCount) {
				auto obj = stack.pop();
				data.manager.release(obj);
			}
			pointerVariable = currentCallFrame->savedPointerVariable;
			pointerClassId = currentCallFrame->savedPointerClassId;
			if (callFrames.getSize() == topCallFrame) {
				callFrames.pop();
				state = VMState::ERR;
				if (callFrames.getSize() != 0) {
					auto oldCallFrame = callFrames.top();
					oldCallFrame->exception = currentCallFrame->exception;
					currentCallFrame = oldCallFrame;
					stackAllocator.freeTo(oldCallFrame->fromStackAllocator);
					return;
				}
				stackAllocator.freeTo(0);
				return;
			}
			callFrames.pop();
			auto oldCallFrame = callFrames.top();
			oldCallFrame->exception = currentCallFrame->exception;
			currentCallFrame = oldCallFrame;
			stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
			goto resumeCallFrame;
		}
	}
	currentFunction = currentCallFrame->func;
	bytecodes =
	    data.allBytecodes.data() + currentCallFrame->func->bytecodes.offset;

	size = currentCallFrame->func->bytecodes.size;
	notifier->callFrame = currentCallFrame;
	// std::cerr << "Called function " <<
	// currentCallFrame->func->getName(compile) << " "
	//           << currentCallFrame->fromStackAllocator << " with "
	//           << currentCallFrame->func->argSize << " arguments and "
	//           << currentCallFrame->func->maxDeclaration
	//           << " declaration and bytecode size: " << size
	//           << " and from stack allocator: "
	//           << currentCallFrame->fromStackAllocator << "\n";
	try {
		static void *dispatchTable[256];
		static bool dispatchInitialized = false;
		if (!dispatchInitialized) {
			dispatchInitialized = true;
			for (int __i = 0; __i < 256; ++__i)
				dispatchTable[__i] = &&do_ILLEGAL;
			dispatchTable[Autolang::Opcode::CALL_FUNCTION_OBJECT] =
			    &&do_CALL_FUNCTION_OBJECT;
			dispatchTable[Autolang::Opcode::CALL_FUNCTION] = &&do_CALL_FUNCTION;
			dispatchTable[Autolang::Opcode::CALL_VOID_FUNCTION] =
			    &&do_CALL_VOID_FUNCTION;
			dispatchTable[Autolang::Opcode::CALL_NATIVE_FUNCTION] =
			    &&do_CALL_NATIVE_FUNCTION;
			dispatchTable[Autolang::Opcode::CALL_VOID_NATIVE_FUNCTION] =
			    &&do_CALL_VOID_NATIVE_FUNCTION;
			dispatchTable[Autolang::Opcode::CALL_VTABLE_FUNCTION] =
			    &&do_CALL_VTABLE_FUNCTION;
			dispatchTable[Autolang::Opcode::CALL_VTABLE_VOID_FUNCTION] =
			    &&do_CALL_VTABLE_VOID_FUNCTION;
			dispatchTable[Autolang::Opcode::CREATE_FUNCTION_OBJECT] =
			    &&do_CREATE_FUNCTION_OBJECT;
			dispatchTable
			    [Autolang::Opcode::CREATE_FUNCTION_OBJECT_FROM_VTABLE] =
			        &&do_CREATE_FUNCTION_OBJECT_FROM_VTABLE;
			dispatchTable[Autolang::Opcode::CALL_DATA_CONTRUCTOR] =
			    &&do_CALL_DATA_CONTRUCTOR;
			dispatchTable[Autolang::Opcode::FOR_LIST] = &&do_FOR_LIST;
			dispatchTable[Autolang::Opcode::FOR_STRING] = &&do_FOR_STRING;
			dispatchTable[Autolang::Opcode::FOR_SET] = &&do_FOR_SET;
			dispatchTable[Autolang::Opcode::FOR_MAP_KEY] = &&do_FOR_MAP_KEY;
			dispatchTable[Autolang::Opcode::FOR_MAP_KEY_VALUE] =
			    &&do_FOR_MAP_KEY_VALUE;
			dispatchTable[Autolang::Opcode::IN_RANGE] = &&do_IN_RANGE;
			dispatchTable[Autolang::Opcode::NOT_IN_RANGE] = &&do_NOT_IN_RANGE;
			dispatchTable[Autolang::Opcode::CREATE_RANGE_ARRAY] =
			    &&do_CREATE_RANGE_ARRAY;
			dispatchTable[Autolang::Opcode::DUP] = &&do_DUP;
			dispatchTable[Autolang::Opcode::TAKE_IF_CHECK] = &&do_TAKE_IF_CHECK;
			dispatchTable[Autolang::Opcode::TAKE_UNLESS_CHECK] = &&do_TAKE_UNLESS_CHECK;
			dispatchTable[Autolang::Opcode::ADD_FINALLY_BLOCK] =
			    &&do_ADD_FINALLY_BLOCK;
			dispatchTable[Autolang::Opcode::REMOVE_FINALLY] =
			    &&do_REMOVE_FINALLY;
			dispatchTable[Autolang::Opcode::END_FINALLY] =
			    &&do_END_FINALLY;
			dispatchTable[Autolang::Opcode::LOAD_CONST] = &&do_LOAD_CONST;
			dispatchTable[Autolang::Opcode::LOAD_CONST_PRIMARY] =
			    &&do_LOAD_CONST_PRIMARY;
			dispatchTable[Autolang::Opcode::POP] = &&do_POP;
			dispatchTable[Autolang::Opcode::POP_NO_RELEASE] =
			    &&do_POP_NO_RELEASE;
			dispatchTable[Autolang::Opcode::CHECK_FORCE_NON_NULL] =
			    &&do_CHECK_FORCE_NON_NULL;
			dispatchTable[Autolang::Opcode::NOT] = &&do_NOT;
			dispatchTable[Autolang::Opcode::NEGATIVE] = &&do_NEGATIVE;
			dispatchTable[Autolang::Opcode::RETURN_LOCAL] = &&do_RETURN_LOCAL;
			dispatchTable[Autolang::Opcode::CREATE_OBJECT] = &&do_CREATE_OBJECT;
			dispatchTable[Autolang::Opcode::CREATE_ARRAY_OBJECT] =
			    &&do_CREATE_ARRAY_OBJECT;
			dispatchTable[Autolang::Opcode::CREATE_SET_OBJECT] =
			    &&do_CREATE_SET_OBJECT;
			dispatchTable[Autolang::Opcode::CREATE_MAP_OBJECT] =
			    &&do_CREATE_MAP_OBJECT;
			dispatchTable[Autolang::Opcode::CREATE_NATIVE_OBJECT] =
			    &&do_CREATE_NATIVE_OBJECT;
			dispatchTable[Autolang::Opcode::LOAD_GLOBAL] = &&do_LOAD_GLOBAL;
			dispatchTable[Autolang::Opcode::STORE_GLOBAL] = &&do_STORE_GLOBAL;
			dispatchTable[Autolang::Opcode::LOAD_LOCAL] = &&do_LOAD_LOCAL;
			dispatchTable[Autolang::Opcode::STORE_LOCAL] = &&do_STORE_LOCAL;
			dispatchTable[Autolang::Opcode::BOX_LOCAL] = &&do_BOX_LOCAL;
			dispatchTable[Autolang::Opcode::BOXED_LOAD_LOCAL] =
			    &&do_BOXED_LOAD_LOCAL;
			dispatchTable[Autolang::Opcode::BOXED_STORE_LOCAL] =
			    &&do_BOXED_STORE_LOCAL;
			dispatchTable[Autolang::Opcode::LOCAL_LOAD_MEMBER] =
			    &&do_LOCAL_LOAD_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_LOAD_MEMBER] =
			    &&do_GLOBAL_LOAD_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_LOAD_LATEINIT_MEMBER] =
			    &&do_LOCAL_LOAD_LATEINIT_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_LOAD_LATEINIT_MEMBER] =
			    &&do_GLOBAL_LOAD_LATEINIT_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_LOAD_MEMBER_AND_STORE] =
			    &&do_GLOBAL_LOAD_MEMBER_AND_STORE;
			dispatchTable[Autolang::Opcode::LOCAL_LOAD_MEMBER_AND_STORE] =
			    &&do_LOCAL_LOAD_MEMBER_AND_STORE;
			dispatchTable[Autolang::Opcode::LOAD_MEMBER] = &&do_LOAD_MEMBER;
			dispatchTable[Autolang::Opcode::LOAD_LATEINIT_MEMBER] =
			    &&do_LOAD_LATEINIT_MEMBER;
			dispatchTable[Autolang::Opcode::LOAD_MEMBER_IF_NNULL_OR_JUMP] =
			    &&do_LOAD_MEMBER_IF_NNULL_OR_JUMP;
			dispatchTable[Autolang::Opcode::LOAD_MEMBER_CAN_RET_NULL_OR_JUMP] =
			    &&do_LOAD_MEMBER_CAN_RET_NULL_OR_JUMP;
			dispatchTable[Autolang::Opcode::STORE_MEMBER] = &&do_STORE_MEMBER;
			dispatchTable[Autolang::Opcode::RETURN] = &&do_RETURN;
			dispatchTable[Autolang::Opcode::RETURN_VALUE] = &&do_RETURN_VALUE;
			dispatchTable[Autolang::Opcode::RETURN_CONST] = &&do_RETURN_CONST;
			dispatchTable[Autolang::Opcode::RETURN_GLOBAL] = &&do_RETURN_GLOBAL;
			dispatchTable[Autolang::Opcode::RETURN_LOCAL_MEMBER] =
			    &&do_RETURN_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::RETURN_GLOBAL_MEMBER] =
			    &&do_RETURN_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::JUMP_IF_FALSE] = &&do_JUMP_IF_FALSE;
			dispatchTable[Autolang::Opcode::JUMP_IF_FALSE_NO_POP] =
			    &&do_JUMP_IF_FALSE_NO_POP;
			dispatchTable[Autolang::Opcode::JUMP_IF_TRUE_NO_POP] =
			    &&do_JUMP_IF_TRUE_NO_POP;
			dispatchTable[Autolang::Opcode::JUMP] = &&do_JUMP;
			dispatchTable[Autolang::Opcode::JUMP_IF_NULL] = &&do_JUMP_IF_NULL;
			dispatchTable[Autolang::Opcode::JUMP_AND_DELETE_IF_NULL] =
			    &&do_JUMP_AND_DELETE_IF_NULL;
			dispatchTable[Autolang::Opcode::JUMP_AND_SET_IF_NULL] =
			    &&do_JUMP_AND_SET_IF_NULL;
			dispatchTable[Autolang::Opcode::JUMP_IF_NON_NULL] =
			    &&do_JUMP_IF_NON_NULL;
			dispatchTable[Autolang::Opcode::IS] = &&do_IS;
			dispatchTable[Autolang::Opcode::NOT_IS] = &&do_NOT_IS;
			dispatchTable[Autolang::Opcode::SAFE_CAST] = &&do_SAFE_CAST;
			dispatchTable[Autolang::Opcode::UNSAFE_CAST] = &&do_UNSAFE_CAST;
			dispatchTable[Autolang::Opcode::UNSAFE_CAST_NULLABLE] =
			    &&do_UNSAFE_CAST_NULLABLE;
			dispatchTable[Autolang::Opcode::WAIT_INPUT] = &&do_WAIT_INPUT;
			dispatchTable[Autolang::Opcode::LOAD_EXCEPTION] =
			    &&do_LOAD_EXCEPTION;
			dispatchTable[Autolang::Opcode::THROW_EXCEPTION] =
			    &&do_THROW_EXCEPTION;
			dispatchTable[Autolang::Opcode::ADD_TRY_BLOCK] = &&do_ADD_TRY_BLOCK;
			dispatchTable[Autolang::Opcode::REMOVE_TRY_AND_JUMP] =
			    &&do_REMOVE_TRY_AND_JUMP;
			dispatchTable[Autolang::Opcode::REMOVE_TRY] = &&do_REMOVE_TRY;
			dispatchTable[Autolang::Opcode::CLONE] = &&do_CLONE;
			dispatchTable[Autolang::Opcode::TO_INT] = &&do_TO_INT;
			dispatchTable[Autolang::Opcode::TO_FLOAT] = &&do_TO_FLOAT;
			dispatchTable[Autolang::Opcode::TO_STRING] = &&do_TO_STRING;
			dispatchTable[Autolang::Opcode::PLUS_PLUS] = &&do_PLUS_PLUS;
			dispatchTable[Autolang::Opcode::PLUS_PLUS_GLOBAL] =
			    &&do_PLUS_PLUS_GLOBAL;
			dispatchTable[Autolang::Opcode::PLUS_PLUS_LOCAL] =
			    &&do_PLUS_PLUS_LOCAL;
			dispatchTable[Autolang::Opcode::MINUS_MINUS] = &&do_MINUS_MINUS;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_CONST_JUMP] =
			    &&do_GLOBAL_CAL_CONST_JUMP;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_LOCAL_JUMP] =
			    &&do_GLOBAL_CAL_LOCAL_JUMP;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_GLOBAL_JUMP] =
			    &&do_GLOBAL_CAL_GLOBAL_JUMP;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_CONST_JUMP] =
			    &&do_LOCAL_CAL_CONST_JUMP;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_LOCAL_JUMP] =
			    &&do_LOCAL_CAL_LOCAL_JUMP;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_GLOBAL_JUMP] =
			    &&do_LOCAL_CAL_GLOBAL_JUMP;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_GLOBAL] =
			    &&do_GLOBAL_CAL_GLOBAL;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_LOCAL] =
			    &&do_GLOBAL_CAL_LOCAL;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_CONST] =
			    &&do_GLOBAL_CAL_CONST;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_GLOBAL_MEMBER] =
			    &&do_GLOBAL_CAL_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_CAL_LOCAL_MEMBER] =
			    &&do_GLOBAL_CAL_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_GLOBAL] =
			    &&do_LOCAL_CAL_GLOBAL;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_LOCAL] =
			    &&do_LOCAL_CAL_LOCAL;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_CONST] =
			    &&do_LOCAL_CAL_CONST;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_GLOBAL_MEMBER] =
			    &&do_LOCAL_CAL_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_CAL_LOCAL_MEMBER] =
			    &&do_LOCAL_CAL_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::CONST_CAL_LOCAL] =
			    &&do_CONST_CAL_LOCAL;
			dispatchTable[Autolang::Opcode::CONST_CAL_GLOBAL] =
			    &&do_CONST_CAL_GLOBAL;
			dispatchTable[Autolang::Opcode::CONST_CAL_LOCAL_MEMBER] =
			    &&do_CONST_CAL_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::CONST_CAL_GLOBAL_MEMBER] =
			    &&do_CONST_CAL_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_MEMBER_CAL_LOCAL] =
			    &&do_LOCAL_MEMBER_CAL_LOCAL;
			dispatchTable[Autolang::Opcode::LOCAL_MEMBER_CAL_GLOBAL] =
			    &&do_LOCAL_MEMBER_CAL_GLOBAL;
			dispatchTable[Autolang::Opcode::LOCAL_MEMBER_CAL_CONST] =
			    &&do_LOCAL_MEMBER_CAL_CONST;
			dispatchTable[Autolang::Opcode::LOCAL_MEMBER_CAL_LOCAL_MEMBER] =
			    &&do_LOCAL_MEMBER_CAL_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_MEMBER_CAL_GLOBAL_MEMBER] =
			    &&do_LOCAL_MEMBER_CAL_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_MEMBER_CAL_LOCAL] =
			    &&do_GLOBAL_MEMBER_CAL_LOCAL;
			dispatchTable[Autolang::Opcode::GLOBAL_MEMBER_CAL_GLOBAL] =
			    &&do_GLOBAL_MEMBER_CAL_GLOBAL;
			dispatchTable[Autolang::Opcode::GLOBAL_MEMBER_CAL_CONST] =
			    &&do_GLOBAL_MEMBER_CAL_CONST;
			dispatchTable[Autolang::Opcode::GLOBAL_MEMBER_CAL_GLOBAL_MEMBER] =
			    &&do_GLOBAL_MEMBER_CAL_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_MEMBER_CAL_LOCAL_MEMBER] =
			    &&do_GLOBAL_MEMBER_CAL_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_LOAD_MEMBER] =
			    &&do_GLOBAL_LOAD_MEMBER;
			dispatchTable[Autolang::Opcode::LOCAL_LOAD_MEMBER] =
			    &&do_LOCAL_LOAD_MEMBER;
			dispatchTable[Autolang::Opcode::GLOBAL_LOAD_MEMBER_AND_STORE] =
			    &&do_GLOBAL_LOAD_MEMBER_AND_STORE;
			dispatchTable[Autolang::Opcode::LOCAL_LOAD_MEMBER_AND_STORE] =
			    &&do_LOCAL_LOAD_MEMBER_AND_STORE;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_GLOBAL] =
			    &&do_GLOBAL_STORE_GLOBAL;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_LOCAL] =
			    &&do_GLOBAL_STORE_LOCAL;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_CONST] =
			    &&do_GLOBAL_STORE_CONST;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_GLOBAL_CLONE] =
			    &&do_GLOBAL_STORE_GLOBAL_CLONE;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_LOCAL_CLONE] =
			    &&do_GLOBAL_STORE_LOCAL_CLONE;
			dispatchTable[Autolang::Opcode::GLOBAL_STORE_CONST_CLONE] =
			    &&do_GLOBAL_STORE_CONST_CLONE;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_GLOBAL] =
			    &&do_LOCAL_STORE_GLOBAL;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_LOCAL] =
			    &&do_LOCAL_STORE_LOCAL;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_CONST] =
			    &&do_LOCAL_STORE_CONST;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_GLOBAL_CLONE] =
			    &&do_LOCAL_STORE_GLOBAL_CLONE;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_LOCAL_CLONE] =
			    &&do_LOCAL_STORE_LOCAL_CLONE;
			dispatchTable[Autolang::Opcode::LOCAL_STORE_CONST_CLONE] =
			    &&do_LOCAL_STORE_CONST_CLONE;
			dispatchTable[Autolang::Opcode::NOT_LOCAL] = &&do_NOT_LOCAL;
			dispatchTable[Autolang::Opcode::NOT_GLOBAL] = &&do_NOT_GLOBAL;
			dispatchTable[Autolang::Opcode::NOT_LOCAL_MEMBER] =
			    &&do_NOT_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::NOT_GLOBAL_MEMBER] =
			    &&do_NOT_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::NEGATIVE_LOCAL] =
			    &&do_NEGATIVE_LOCAL;
			dispatchTable[Autolang::Opcode::NEGATIVE_GLOBAL] =
			    &&do_NEGATIVE_GLOBAL;
			dispatchTable[Autolang::Opcode::NEGATIVE_LOCAL_MEMBER] =
			    &&do_NEGATIVE_LOCAL_MEMBER;
			dispatchTable[Autolang::Opcode::NEGATIVE_GLOBAL_MEMBER] =
			    &&do_NEGATIVE_GLOBAL_MEMBER;
			dispatchTable[Autolang::Opcode::AND_AND] = &&do_AND_AND;
			dispatchTable[Autolang::Opcode::OR_OR] = &&do_OR_OR;
			dispatchTable[Autolang::Opcode::EQUAL_VALUE] = &&do_EQUAL_VALUE;
			dispatchTable[Autolang::Opcode::NOTEQ_VALUE] = &&do_NOTEQ_VALUE;
			dispatchTable[Autolang::Opcode::IS_NULL] = &&do_IS_NULL;
			dispatchTable[Autolang::Opcode::IS_NON_NULL] = &&do_IS_NON_NULL;
			dispatchTable[Autolang::Opcode::LOAD_NULL] = &&do_LOAD_NULL;
			dispatchTable[Autolang::Opcode::LOAD_TRUE] = &&do_LOAD_TRUE;
			dispatchTable[Autolang::Opcode::LOAD_FALSE] = &&do_LOAD_FALSE;
			dispatchTable[Autolang::Opcode::EQUAL_POINTER] = &&do_EQUAL_POINTER;
			dispatchTable[Autolang::Opcode::NOTEQ_POINTER] = &&do_NOTEQ_POINTER;
			dispatchTable[Autolang::Opcode::LESS_THAN_EQ] = &&do_LESS_THAN_EQ;
			dispatchTable[Autolang::Opcode::LESS_THAN] = &&do_LESS_THAN;
			dispatchTable[Autolang::Opcode::GREATER_THAN_EQ] =
			    &&do_GREATER_THAN_EQ;
			dispatchTable[Autolang::Opcode::GREATER_THAN] = &&do_GREATER_THAN;
			dispatchTable[Autolang::Opcode::INT_FROM_INT] = &&do_INT_FROM_INT;
			dispatchTable[Autolang::Opcode::FLOAT_TO_INT] = &&do_FLOAT_TO_INT;
			dispatchTable[Autolang::Opcode::FLOAT_FROM_FLOAT] =
			    &&do_FLOAT_FROM_FLOAT;
			dispatchTable[Autolang::Opcode::INT_TO_FLOAT] = &&do_INT_TO_FLOAT;
			dispatchTable[Autolang::Opcode::BOOL_TO_INT] = &&do_BOOL_TO_INT;
			dispatchTable[Autolang::Opcode::BOOL_TO_FLOAT] = &&do_BOOL_TO_FLOAT;
			dispatchTable[Autolang::Opcode::I_CAL_I] = &&do_I_CAL_I;
			dispatchTable[Autolang::Opcode::I_CAL_F] = &&do_I_CAL_F;
			dispatchTable[Autolang::Opcode::F_CAL_F] = &&do_F_CAL_F;
			dispatchTable[Autolang::Opcode::F_CAL_I] = &&do_F_CAL_I;
			dispatchTable[Autolang::Opcode::I_MINUS_I] = &&do_I_MINUS_I;
			dispatchTable[Autolang::Opcode::I_MINUS_F] = &&do_I_MINUS_F;
			dispatchTable[Autolang::Opcode::F_MINUS_F] = &&do_F_MINUS_F;
			dispatchTable[Autolang::Opcode::F_MINUS_I] = &&do_F_MINUS_I;
			dispatchTable[Autolang::Opcode::PLUS] = &&do_PLUS;
			dispatchTable[Autolang::Opcode::MINUS] = &&do_MINUS;
			dispatchTable[Autolang::Opcode::MUL] = &&do_MUL;
			dispatchTable[Autolang::Opcode::DIVIDE] = &&do_DIVIDE;
			dispatchTable[Autolang::Opcode::PLUS_EQUAL] = &&do_PLUS_EQUAL;
			dispatchTable[Autolang::Opcode::MINUS_EQUAL] = &&do_MINUS_EQUAL;
			dispatchTable[Autolang::Opcode::MUL_EQUAL] = &&do_MUL_EQUAL;
			dispatchTable[Autolang::Opcode::DIVIDE_EQUAL] = &&do_DIVIDE_EQUAL;
			dispatchTable[Autolang::Opcode::MOD_EQUAL] = &&do_MOD_EQUAL;
			dispatchTable[Autolang::Opcode::MOD] = &&do_MOD;
			dispatchTable[Autolang::Opcode::BITWISE_AND] = &&do_BITWISE_AND;
			dispatchTable[Autolang::Opcode::BITWISE_OR] = &&do_BITWISE_OR;
		}

#ifdef AUTOLANG_LIMIT_OPCODE
#define DISPATCH()                                                             \
	if (ip >= size)                                                            \
		goto endFunction;                                                      \
	if (--currentLimitOpcodeCount == 0) {                                      \
		notifier->throwFatalException("Instruction limit exceeded (" +         \
		                              std::to_string(limitOpcodeCount) + ")"); \
		goto resumeCallFrame;                                                  \
	}                                                                          \
	if (data.manager.areaAllocator.changedMemory) {                            \
		if (!data.manager.checkAndCollectIfNeeded(0)) {                        \
			notifier->throwMemoryLimitExceeded();                              \
			goto resumeCallFrame;                                              \
		}                                                                      \
		data.manager.areaAllocator.changedMemory = false;                      \
	}                                                                          \
	goto *dispatchTable[bytecodes[ip++]]
#else
#define DISPATCH()                                                             \
	if (ip >= size)                                                            \
		goto endFunction;                                                      \
	if (data.manager.areaAllocator.changedMemory) {                            \
		if (!data.manager.checkAndCollectIfNeeded(0)) {                        \
			notifier->throwMemoryLimitExceeded();                              \
			goto resumeCallFrame;                                              \
		}                                                                      \
		data.manager.areaAllocator.changedMemory = false;                      \
	}                                                                          \
	goto *dispatchTable[bytecodes[ip++]]
#endif

		DISPATCH();

	do_ILLEGAL: {
		std::cerr << "Illegal opcode: " << int(bytecodes[ip - 1])
		          << " at i=" << (ip - 1) << "\n";
		notifier->throwFatalException("VMException: illegal opcode");
		goto resumeCallFrame;
	}

	do_CALL_FUNCTION_OBJECT: {
		auto obj = stack.pop();
		if (!callFunctionObject(obj)) {
			data.manager.release(obj);
			// std::cerr << "A\n";
			goto resumeCallFrame;
		}
		data.manager.release(obj);
		DISPATCH();
	}

	do_CALL_FUNCTION: {
		if (!callFunction<false, true, false>(currentCallFrame, currentFunction,
		                                      bytecodes, ip)) {
			goto resumeCallFrame;
		}
		DISPATCH();
	}

	do_CALL_VOID_FUNCTION: {
		if (!callFunction<false, false, false>(
		        currentCallFrame, currentFunction, bytecodes, ip)) {
			goto resumeCallFrame;
		}
		// if (state == VMState::WAITING) {
		// 	return;
		// }
		DISPATCH();
	}

	// do_CALL_NATIVE_FUNCTION: {
	// 	if (!callNativeFunction<true>(currentCallFrame, currentFunction,
	// 	                              bytecodes, ip)) {
	// 		goto resumeCallFrame;
	// 	}
	// 	DISPATCH();
	// }
	do_CALL_NATIVE_FUNCTION:
	do_CALL_VOID_NATIVE_FUNCTION:
		goto do_ILLEGAL;

	do_CALL_VTABLE_FUNCTION: {
		if (!callFunction<true, true, false>(currentCallFrame, currentFunction,
		                                     bytecodes, ip)) {
			goto resumeCallFrame;
		}
		DISPATCH();
	}

	do_CALL_VTABLE_VOID_FUNCTION: {
		if (!callFunction<true, false, false>(currentCallFrame, currentFunction,
		                                      bytecodes, ip)) {
			goto resumeCallFrame;
		}
		// if (state == VMState::WAITING) {
		// 	return;
		// }
		DISPATCH();
	}

	do_CREATE_FUNCTION_OBJECT: {
		Function *func = data.functions[get_u32(bytecodes, ip)];
		uint32_t size = get_u32(bytecodes, ip);
		AObject **args = new AObject *[func->argSize];
		for (uint32_t idx = size; idx-- > 0;) {
			args[idx] = stack.pop();
		}
		auto funcObj = new FunctionObject(size, args, func);
		auto obj = data.manager.get(funcObj);
		obj->retain();
		stack.push(obj);
		DISPATCH();
	}

	do_CREATE_FUNCTION_OBJECT_FROM_VTABLE: {
		auto funcPos = get_u32(bytecodes, ip);
		AObject **args = new AObject *[1];
		args[0] = stack.pop();
		Function *func =
		    data.functions[data.classes[args[0]->type]->vtable[funcPos]];
		auto funcObj = new FunctionObject(1, args, func);
		auto obj = data.manager.get(funcObj);
		obj->retain();
		stack.push(obj);
		DISPATCH();
	}

	do_CALL_DATA_CONTRUCTOR: {
		if (!callFunction<false, true, true>(currentCallFrame, currentFunction,
		                                     bytecodes, ip)) {
			goto resumeCallFrame;
		}
		DISPATCH();
	}

	do_FOR_LIST: {
		AObject *list = stack.pop();
		bool isGlobal = bytecodes[ip++] == Opcode::STORE_GLOBAL;
		AObject **iterator;
		AObject **container;
		if (isGlobal) {
			container = &globalVariables[get_u32(bytecodes, ip)];
			iterator = &globalVariables[get_u32(bytecodes, ip)];
		} else {
			container = &stackAllocator[get_u32(bytecodes, ip)];
			iterator = &stackAllocator[get_u32(bytecodes, ip)];
		}
		// if (!list) {
		// 	ip = get_u32(bytecodes, ip);
		// 	break;
		// }
		auto getElement = [&](uint32_t idx) -> AObject * {
			switch (list->array->key) {
				case DefaultClass::intClassId:
					return notifier->createInt(
					    list->array->intData[idx]);
				case DefaultClass::floatClassId:
					return notifier->createFloat(
					    list->array->floatData[idx]);
				default:
					return list->array->objData[idx];
			}
		};
		if (*iterator == DefaultClass::nullObject) {
			if (*container != nullptr) {
				data.manager.release(*container);
				*container = nullptr;
			}
			if (list->array->size == 0) {
				data.manager.release(list);
				ip = get_u32(bytecodes, ip);
				DISPATCH();
			}
			*iterator = data.manager.createIntObject(0);
			(*iterator)->retain();
			*container = getElement(0);
			(*container)->retain();
			data.manager.release(list);
			ip += 4;
			DISPATCH();
		}
		data.manager.release(*container);
		*container = nullptr;
		uint32_t newIndex = ++(*iterator)->i;
		if (list->array->size == newIndex) {
			data.manager.release(*iterator);
			*iterator = nullptr;
			data.manager.release(list);
			ip = get_u32(bytecodes, ip);
			DISPATCH();
		}
		*container = getElement(newIndex);
		(*container)->retain();
		data.manager.release(list);
		ip += 4;
		DISPATCH();
	}

	do_FOR_STRING: {
		AObject *strObj = stack.pop();
		bool isGlobal = bytecodes[ip++] == Opcode::STORE_GLOBAL;
		AObject **iterator;
		AObject **container;
		if (isGlobal) {
			container = &globalVariables[get_u32(bytecodes, ip)];
			iterator = &globalVariables[get_u32(bytecodes, ip)];
		} else {
			container = &stackAllocator[get_u32(bytecodes, ip)];
			iterator = &stackAllocator[get_u32(bytecodes, ip)];
		}
		AString *str = (strObj && strObj->type == DefaultClass::stringClassId) ? strObj->str : nullptr;
		uint32_t strLen = str ? str->size : 0;
		if (*iterator == DefaultClass::nullObject) {
			if (*container != nullptr) {
				data.manager.release(*container);
				*container = nullptr;
			}
			if (strLen == 0) {
				data.manager.release(strObj);
				ip = get_u32(bytecodes, ip);
				DISPATCH();
			}
			*iterator = data.manager.createIntObject(0);
			(*iterator)->retain();
			*container = notifier->createString(AString::from(str->data[0]));
			(*container)->retain();
			data.manager.release(strObj);
			ip += 4;
			DISPATCH();
		}
		data.manager.release(*container);
		*container = nullptr;
		uint32_t newIndex = ++(*iterator)->i;
		if (newIndex >= strLen) {
			data.manager.release(*iterator);
			*iterator = nullptr;
			data.manager.release(strObj);
			ip = get_u32(bytecodes, ip);
			DISPATCH();
		}
		*container = notifier->createString(AString::from(str->data[newIndex]));
		(*container)->retain();
		data.manager.release(strObj);
		ip += 4;
		DISPATCH();
	}

	do_FOR_SET: {
		auto setObject = stack.pop();
		auto unorderedSetData =
		    static_cast<Autolang::Libs::set::AUnorderedSet *>(
		        setObject->data->data);
		bool isGlobal = bytecodes[ip++] == Opcode::STORE_GLOBAL;
		AObject **iterator;
		AObject **container;
		if (isGlobal) {
			container = &globalVariables[get_u32(bytecodes, ip)];
			iterator = &globalVariables[get_u32(bytecodes, ip)];
		} else {
			container = &stackAllocator[get_u32(bytecodes, ip)];
			iterator = &stackAllocator[get_u32(bytecodes, ip)];
		}

		switch (unorderedSetData->type) {
			case DefaultClass::intClassId: {
				auto set = static_cast<Autolang::Libs::set::IntHashSet *>(
				    unorderedSetData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (set->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto it = new Autolang::Libs::set::IntHashSet::iterator(
					    set->begin());
					*iterator = notifier->createNativeData(
					    setObject->type, it,
					    [](ANotifier &notifier,
					       void *unorderedSetData) -> void {
						    delete static_cast<
						        Autolang::Libs::set::IntHashSet::iterator *>(
						        unorderedSetData);
					    });
					(*iterator)->retain();
					*container = notifier->createInt(**it);
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it =
				    *static_cast<Autolang::Libs::set::IntHashSet::iterator *>(
				        (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == set->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = notifier->createInt(*it);
				(*container)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::floatClassId: {
				auto set = static_cast<Autolang::Libs::set::FloatHashSet *>(
				    unorderedSetData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (set->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto it = new Autolang::Libs::set::FloatHashSet::iterator(
					    set->begin());
					*iterator = notifier->createNativeData(
					    setObject->type, it,
					    [](ANotifier &notifier,
					       void *unorderedSetData) -> void {
						    delete static_cast<
						        Autolang::Libs::set::FloatHashSet::iterator *>(
						        unorderedSetData);
					    });
					(*iterator)->retain();
					*container = notifier->createFloat(**it);
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it =
				    *static_cast<Autolang::Libs::set::FloatHashSet::iterator *>(
				        (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == set->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = notifier->createFloat(*it);
				(*container)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::stringClassId: {
				auto set = static_cast<Autolang::Libs::set::StringHashSet *>(
				    unorderedSetData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (set->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto it = new Autolang::Libs::set::StringHashSet::iterator(
					    set->begin());
					*iterator = notifier->createNativeData(
					    setObject->type, it,
					    [](ANotifier &notifier,
					       void *unorderedSetData) -> void {
						    delete static_cast<
						        Autolang::Libs::set::StringHashSet::iterator *>(
						        unorderedSetData);
					    });
					(*iterator)->retain();
					*container = **it;
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::set::StringHashSet::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == set->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = *it;
				(*container)->retain();
				ip += 4;
				break;
			}

			default: {
				auto set = static_cast<Autolang::Libs::set::ObjectHashSet *>(
				    unorderedSetData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (set->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto it = new Autolang::Libs::set::ObjectHashSet::iterator(
					    set->begin());
					*iterator = notifier->createNativeData(
					    setObject->type, it,
					    [](ANotifier &notifier,
					       void *unorderedSetData) -> void {
						    delete static_cast<
						        Autolang::Libs::set::ObjectHashSet::iterator *>(
						        unorderedSetData);
					    });
					(*iterator)->retain();
					*container = **it;
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::set::ObjectHashSet::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == set->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = *it;
				(*container)->retain();
				ip += 4;
				break;
			}
		}

		data.manager.release(setObject);
		DISPATCH();
	}

	do_FOR_MAP_KEY: {
		auto mapObject = stack.pop();
		auto hashMapData = static_cast<Autolang::Libs::map::AHashMap *>(
		    mapObject->data->data);
		bool isGlobal = bytecodes[ip++] == Opcode::STORE_GLOBAL;
		AObject **container;
		AObject **iterator;
		if (isGlobal) {
			container = &globalVariables[get_u32(bytecodes, ip)];
			iterator = &globalVariables[get_u32(bytecodes, ip)];
		} else {
			container = &stackAllocator[get_u32(bytecodes, ip)];
			iterator = &stackAllocator[get_u32(bytecodes, ip)];
		}

		switch (hashMapData->type) {
			case DefaultClass::intClassId: {
				auto map = static_cast<Autolang::Libs::map::IntHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr = new Autolang::Libs::map::IntHashMap::iterator(
					    map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::IntHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*container = notifier->createInt((*itPtr)->first);
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::IntHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = notifier->createInt(it->first);
				(*container)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::floatClassId: {
				auto map = static_cast<Autolang::Libs::map::FloatHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr = new Autolang::Libs::map::FloatHashMap::iterator(
					    map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::FloatHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*container = notifier->createFloat((*itPtr)->first);
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::FloatHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = notifier->createFloat(it->first);
				(*container)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::stringClassId: {
				auto map = static_cast<Autolang::Libs::map::StringHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr =
					    new Autolang::Libs::map::StringHashMap::iterator(
					        map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::StringHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*container = (*itPtr)->first;
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::StringHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = it->first;
				(*container)->retain();
				ip += 4;
				break;
			}

			default: {
				auto map = static_cast<Autolang::Libs::map::ObjectHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*container != nullptr) {
						data.manager.release(*container);
						*container = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr =
					    new Autolang::Libs::map::ObjectHashMap::iterator(
					        map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::ObjectHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*container = (*itPtr)->first;
					(*container)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::ObjectHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*container);
				*container = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*container = it->first;
				(*container)->retain();
				ip += 4;
				break;
			}
		}

		data.manager.release(mapObject);
		DISPATCH();
	}

	do_FOR_MAP_KEY_VALUE: {
		auto mapObject = stack.pop();
		auto hashMapData = static_cast<Autolang::Libs::map::AHashMap *>(
		    mapObject->data->data);
		bool isGlobal = bytecodes[ip++] == Opcode::STORE_GLOBAL;
		AObject **keyContainer;
		AObject **valContainer;
		AObject **iterator;
		if (isGlobal) {
			keyContainer = &globalVariables[get_u32(bytecodes, ip)];
			valContainer = &globalVariables[get_u32(bytecodes, ip)];
			iterator = &globalVariables[get_u32(bytecodes, ip)];
		} else {
			keyContainer = &stackAllocator[get_u32(bytecodes, ip)];
			valContainer = &stackAllocator[get_u32(bytecodes, ip)];
			iterator = &stackAllocator[get_u32(bytecodes, ip)];
		}

		auto getValObj = [&](AObject *value) -> AObject * {
			if (!value)
				return DefaultClass::nullObject;
			switch (value->type) {
				case DefaultClass::intClassId:
					return notifier->createInt(value->i);
				case DefaultClass::floatClassId:
					return notifier->createFloat(value->f);
				default:
					return value;
			}
		};

		switch (hashMapData->type) {
			case DefaultClass::intClassId: {
				auto map = static_cast<Autolang::Libs::map::IntHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*keyContainer != nullptr) {
						data.manager.release(*keyContainer);
						*keyContainer = nullptr;
					}
					if (*valContainer != nullptr) {
						data.manager.release(*valContainer);
						*valContainer = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr = new Autolang::Libs::map::IntHashMap::iterator(
					    map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::IntHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*keyContainer = notifier->createInt((*itPtr)->first);
					(*keyContainer)->retain();
					*valContainer = getValObj((*itPtr)->second);
					(*valContainer)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::IntHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*keyContainer);
				*keyContainer = nullptr;
				data.manager.release(*valContainer);
				*valContainer = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*keyContainer = notifier->createInt(it->first);
				(*keyContainer)->retain();
				*valContainer = getValObj(it->second);
				(*valContainer)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::floatClassId: {
				auto map = static_cast<Autolang::Libs::map::FloatHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*keyContainer != nullptr) {
						data.manager.release(*keyContainer);
						*keyContainer = nullptr;
					}
					if (*valContainer != nullptr) {
						data.manager.release(*valContainer);
						*valContainer = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr = new Autolang::Libs::map::FloatHashMap::iterator(
					    map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::FloatHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*keyContainer = notifier->createFloat((*itPtr)->first);
					(*keyContainer)->retain();
					*valContainer = getValObj((*itPtr)->second);
					(*valContainer)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::FloatHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*keyContainer);
				*keyContainer = nullptr;
				data.manager.release(*valContainer);
				*valContainer = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*keyContainer = notifier->createFloat(it->first);
				(*keyContainer)->retain();
				*valContainer = getValObj(it->second);
				(*valContainer)->retain();
				ip += 4;
				break;
			}

			case DefaultClass::stringClassId: {
				auto map = static_cast<Autolang::Libs::map::StringHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*keyContainer != nullptr) {
						data.manager.release(*keyContainer);
						*keyContainer = nullptr;
					}
					if (*valContainer != nullptr) {
						data.manager.release(*valContainer);
						*valContainer = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr =
					    new Autolang::Libs::map::StringHashMap::iterator(
					        map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::StringHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*keyContainer = (*itPtr)->first;
					(*keyContainer)->retain();
					*valContainer = getValObj((*itPtr)->second);
					(*valContainer)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::StringHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*keyContainer);
				*keyContainer = nullptr;
				data.manager.release(*valContainer);
				*valContainer = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*keyContainer = it->first;
				(*keyContainer)->retain();
				*valContainer = getValObj(it->second);
				(*valContainer)->retain();
				ip += 4;
				break;
			}

			default: {
				auto map = static_cast<Autolang::Libs::map::ObjectHashMap *>(
				    hashMapData->data);
				if (*iterator == DefaultClass::nullObject) {
					if (*keyContainer != nullptr) {
						data.manager.release(*keyContainer);
						*keyContainer = nullptr;
					}
					if (*valContainer != nullptr) {
						data.manager.release(*valContainer);
						*valContainer = nullptr;
					}
					if (map->empty()) {
						ip = get_u32(bytecodes, ip);
						break;
					}
					auto itPtr =
					    new Autolang::Libs::map::ObjectHashMap::iterator(
					        map->begin());
					*iterator = notifier->createNativeData(
					    mapObject->type, itPtr,
					    [](ANotifier &notifier, void *data) -> void {
						    delete static_cast<
						        Autolang::Libs::map::ObjectHashMap::iterator *>(
						        data);
					    });
					(*iterator)->retain();
					*keyContainer = (*itPtr)->first;
					(*keyContainer)->retain();
					*valContainer = getValObj((*itPtr)->second);
					(*valContainer)->retain();
					ip += 4;
					break;
				}
				auto &it = *static_cast<
				    Autolang::Libs::map::ObjectHashMap::iterator *>(
				    (*iterator)->data->data);
				++it;
				data.manager.release(*keyContainer);
				*keyContainer = nullptr;
				data.manager.release(*valContainer);
				*valContainer = nullptr;
				if (it == map->end()) {
					data.manager.release(*iterator);
					*iterator = nullptr;
					ip = get_u32(bytecodes, ip);
					break;
				}
				*keyContainer = it->first;
				(*keyContainer)->retain();
				*valContainer = getValObj(it->second);
				(*valContainer)->retain();
				ip += 4;
				break;
			}
		}

		data.manager.release(mapObject);
		DISPATCH();
	}

	do_IN_RANGE: {
		auto obj2 = stack.pop();
		auto obj1 = stack.pop();
		auto obj = stack.pop();
		bool isLessThan = bytecodes[ip++];
		if (obj->type != Autolang::DefaultClass::intClassId) {
			stack.push(notifier->createBool(false));
		} else if (isLessThan) {
			stack.push(
			    notifier->createBool(obj->i >= obj1->i && obj->i < obj2->i));
		} else {
			stack.push(
			    notifier->createBool(obj->i >= obj1->i && obj->i <= obj2->i));
		}
		data.manager.release(obj);
		data.manager.release(obj1);
		data.manager.release(obj2);
		DISPATCH();
	}

	do_NOT_IN_RANGE: {
		auto obj2 = stack.pop();
		auto obj1 = stack.pop();
		auto obj = stack.pop();
		bool isLessThan = bytecodes[ip++];
		if (obj->type != Autolang::DefaultClass::intClassId) {
			stack.push(notifier->createBool(true));
		} else if (isLessThan) {
			stack.push(
			    notifier->createBool(!(obj->i >= obj1->i && obj->i < obj2->i)));
		} else {
			stack.push(
			    notifier->createBool(!(obj->i >= obj1->i && obj->i <= obj2->i)));
		}
		data.manager.release(obj);
		data.manager.release(obj1);
		data.manager.release(obj2);
		DISPATCH();
	}

	do_CREATE_RANGE_ARRAY: {
		ClassId classId = get_u32(bytecodes, ip);
		bool isLessThan = bytecodes[ip++];
		auto obj2 = stack.pop();
		auto obj1 = stack.pop();
		int64_t start = (obj1->type == Autolang::DefaultClass::floatClassId)
		                    ? static_cast<int64_t>(obj1->f)
		                    : obj1->i;
		int64_t end = (obj2->type == Autolang::DefaultClass::floatClassId)
		                  ? static_cast<int64_t>(obj2->f)
		                  : obj2->i;
		if (isLessThan) {
			end -= 1;
		}
		int64_t count = (end >= start) ? (end - start + 1) : 0;
		auto obj = notifier->createArray(classId, Autolang::DefaultClass::intClassId,
		                                 static_cast<uint32_t>(count));
		for (int64_t val = start, idx = 0; val <= end; ++val, ++idx) {
			obj->array->intData[idx] = val;
		}
		stack.push(obj);
		stack.top()->retain();
		data.manager.release(obj1);
		data.manager.release(obj2);
		DISPATCH();
	}

	do_DUP: {
		auto top = stack.top();
		top->retain();
		stack.push(top);
		DISPATCH();
	}

	do_TAKE_IF_CHECK: {
		auto cond = stack.pop();
		bool ok = cond->b;
		data.manager.release(cond);
		if (!ok) {
			auto val = stack.pop();
			data.manager.release(val);
			stack.push(Autolang::DefaultClass::nullObject);
		}
		DISPATCH();
	}

	do_TAKE_UNLESS_CHECK: {
		auto cond = stack.pop();
		bool ok = cond->b;
		data.manager.release(cond);
		if (ok) {
			auto val = stack.pop();
			data.manager.release(val);
			stack.push(Autolang::DefaultClass::nullObject);
		}
		DISPATCH();
	}

	do_LOAD_CONST: {
		stack.push(getConstObject(get_u32(bytecodes, ip)));
		// std::cerr<<stack.top()<<" created\n";
		DISPATCH();
	}

	do_LOAD_CONST_PRIMARY: {
		stack.push(data.constPool[get_u32(bytecodes, ip)]);
		// stack.top()->retain();
		DISPATCH();
	}

	do_POP: {
		auto obj = stack.pop();
		if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
			--obj->refCount;
		}
		data.manager.tryRelease(obj);
		DISPATCH();
	}

	do_POP_NO_RELEASE: {
		auto obj = stack.pop();
		if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
			--obj->refCount;
		}
		DISPATCH();
	}

	do_CHECK_FORCE_NON_NULL: {
		auto obj = stack.top();
		if (obj == DefaultClass::nullObject) {
			notifier->throwException(
			    "Cannot unwrap null value with '!' operator");
			goto resumeCallFrame;
		}
		DISPATCH();
	}

	do_RETURN_LOCAL: {
		while (stack.getSize() > currentCallFrame->startStackCount) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		AObject *&last = stackAllocator[get_u32(bytecodes, ip)];
		stack.push(last);
		last = nullptr;
		goto doneReturnFunction;
	}

	do_CREATE_OBJECT: {
		ClassId classId = get_u32(bytecodes, ip);
		size_t count = static_cast<size_t>(get_u32(bytecodes, ip));
		stack.push(data.manager.get(classId, count));
		stack.top()->retain();
		DISPATCH();
	}

	do_CREATE_ARRAY_OBJECT: {
		ClassId classId = get_u32(bytecodes, ip);
		ClassId keyId = get_u32(bytecodes, ip);
		uint32_t count = get_u32(bytecodes, ip);
		auto obj = notifier->createArray(classId, keyId, count);
		switch (keyId) {
			case Autolang::DefaultClass::intClassId: {
				for (uint32_t idx = count; idx-- > 0;) {
					auto val = stack.pop();
					obj->array->intData[idx] =
					    (val->type ==
					     Autolang::DefaultClass::floatClassId)
					        ? static_cast<int64_t>(val->f)
					        : val->i;
					data.manager.release(val);
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				for (uint32_t idx = count; idx-- > 0;) {
					auto val = stack.pop();
					obj->array->floatData[idx] =
					    (val->type ==
					     Autolang::DefaultClass::intClassId)
					        ? static_cast<double>(val->i)
					        : val->f;
					data.manager.release(val);
				}
				break;
			}
			default: {
				for (uint32_t idx = count; idx-- > 0;) {
					obj->array->objData[idx] = stack.pop();
				}
				break;
			}
		}
		stack.push(obj);
		stack.top()->retain();
		DISPATCH();
	}

	do_CREATE_SET_OBJECT: {
		ClassId classId = get_u32(bytecodes, ip);
		ClassId keyId = get_u32(bytecodes, ip);
		uint32_t count = get_u32(bytecodes, ip);
		auto obj = Autolang::Libs::set::constructor(*notifier, classId, keyId);
		obj->flags |= AObject::Flags::OBJ_IS_SET;
		tempAllocateArea[0] = obj;
		for (; count-- > 0;) {
			tempAllocateArea[1] = stack.pop();
			Autolang::Libs::set::add(*notifier, tempAllocateArea, 2);
		}
		stack.push(obj);
		stack.top()->retain();
		DISPATCH();
	}

	do_CREATE_MAP_OBJECT: {
		ClassId classId = get_u32(bytecodes, ip);
		ClassId keyId = get_u32(bytecodes, ip);
		uint32_t count = get_u32(bytecodes, ip);
		auto obj = Autolang::Libs::map::constructor(*notifier, classId, keyId);
		obj->flags |= AObject::Flags::OBJ_IS_MAP;
		tempAllocateArea[0] = obj;
		for (; count-- > 0;) {
			tempAllocateArea[2] = stack.pop();
			tempAllocateArea[1] = stack.pop();
			Autolang::Libs::map::set(*notifier, tempAllocateArea, 3);
		}
		stack.push(obj);
		stack.top()->retain();
		DISPATCH();
	}

	do_CREATE_NATIVE_OBJECT: {
		ClassId classId = get_u32(bytecodes, ip);
		stack.push(
		    data.manager.get(classId, new ANativeData{nullptr, nullptr}));
		stack.top()->retain();
		DISPATCH();
	}

	do_LOAD_GLOBAL: {
		AObject *obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		stack.push(obj);
		stack.top()->retain();
		DISPATCH();
	}

	do_STORE_GLOBAL: {
		setGlobalVariables(get_u32(bytecodes, ip), stack.pop());
		DISPATCH();
	}

	do_LOAD_LOCAL: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = stackAllocator[pos];
		assert(obj != nullptr);
		stack.push(obj);
		obj->retain();
		DISPATCH();
	}

	do_STORE_LOCAL: {
		auto obj = stack.pop();
		uint32_t pos = get_u32(bytecodes, ip);
		// std::cerr << pos << " "
		//           << DefaultFunction::to_string(*notifier, obj)
		//           << " " <<
		//           data.classes[obj->type]->getName(compile) <<
		//           "\n";
		stackAllocator.set(data.manager, pos, obj);
		DISPATCH();
	}

	do_BOX_LOCAL: {
		auto obj = stack.pop();
		uint32_t pos = get_u32(bytecodes, ip);
		auto box = notifier->createBox(obj);
		box->retain();
		if (obj) notifier->release(obj);
		stackAllocator.set(data.manager, pos, box);
		DISPATCH();
	}

	do_BOXED_LOAD_LOCAL: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *box = stackAllocator[pos];
		if (box && (box->flags & AObject::Flags::OBJ_IS_BOX)) {
			AObject *inner = box->boxedValue;
			if (inner) {
				inner->retain();
				stack.push(inner);
			} else {
				stack.push(notifier->getNullObject());
			}
		} else if (box) {
			box->retain();
			stack.push(box);
		}
		DISPATCH();
	}

	do_BOXED_STORE_LOCAL: {
		auto obj = stack.pop();
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *box = stackAllocator[pos];
		if (box && (box->flags & AObject::Flags::OBJ_IS_BOX)) {
			auto old = box->boxedValue;
			box->boxedValue = obj;
			if (obj) obj->retain();
			if (old) data.manager.release(old);
		} else {
			stackAllocator.set(data.manager, pos, obj);
		}
		if (obj) notifier->release(obj);
		DISPATCH();
	}
		DATA_STORE_DATA(LOCAL_STORE_LOCAL, stackAllocator, stackAllocator)
		DATA_STORE_DATA(LOCAL_STORE_GLOBAL, stackAllocator, globalVariables)
		DATA_STORE_DATA(LOCAL_STORE_CONST, stackAllocator, data.constPool)
		DATA_STORE_DATA_CLONE(LOCAL_STORE_LOCAL_CLONE, stackAllocator,
		                      stackAllocator)
		DATA_STORE_DATA_CLONE(LOCAL_STORE_GLOBAL_CLONE, stackAllocator,
		                      globalVariables)
		DATA_STORE_DATA_CLONE(LOCAL_STORE_CONST_CLONE, stackAllocator,
		                      data.constPool)
		DATA_STORE_DATA(GLOBAL_STORE_LOCAL, globalVariables, stackAllocator)
		DATA_STORE_DATA(GLOBAL_STORE_GLOBAL, globalVariables, globalVariables)
		DATA_STORE_DATA(GLOBAL_STORE_CONST, globalVariables, data.constPool)
		DATA_STORE_DATA_CLONE(GLOBAL_STORE_LOCAL_CLONE, globalVariables,
		                      stackAllocator)
		DATA_STORE_DATA_CLONE(GLOBAL_STORE_GLOBAL_CLONE, globalVariables,
		                      globalVariables)
		DATA_STORE_DATA_CLONE(GLOBAL_STORE_CONST_CLONE, globalVariables,
		                      data.constPool)

	do_LOCAL_LOAD_MEMBER: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = stackAllocator[pos];
		AObject *member = obj->member->data[get_u32(bytecodes, ip)];
		member->retain();
		stack.push(member);
		DISPATCH();
	}

	do_GLOBAL_LOAD_MEMBER: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = globalVariables[pos];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		AObject *member = obj->member->data[get_u32(bytecodes, ip)];
		member->retain();
		stack.push(member);
		DISPATCH();
	}

	do_LOCAL_LOAD_LATEINIT_MEMBER: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = stackAllocator[pos];
		uint32_t memberIndex = get_u32(bytecodes, ip);
		AObject *member = obj->member->data[memberIndex];
		if (member) {
			member->retain();
			stack.push(member);
			DISPATCH();
		}
		{
			auto clazz = data.classes[obj->type];
			std::string className = notifier->getClassName(obj->type);
			for (auto &[name, index] : clazz->memberMap) {
				if (index != memberIndex)
					continue;
				notifier->throwException("Member '" + std::string(name) +
				                         "' at class '" + className +
				                         "' is uninitialized");
				goto resumeCallFrame;
			}
		}
		DISPATCH();
	}

	do_GLOBAL_LOAD_LATEINIT_MEMBER: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = globalVariables[pos];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		uint32_t memberIndex = get_u32(bytecodes, ip);
		AObject *member = obj->member->data[memberIndex];
		if (member) {
			member->retain();
			stack.push(member);
			DISPATCH();
		}
		{
			auto clazz = data.classes[obj->type];
			std::string className = notifier->getClassName(obj->type);
			for (auto &[name, index] : clazz->memberMap) {
				if (index != memberIndex)
					continue;
				notifier->throwException("Member '" + std::string(name) +
				                         "' at class '" + className +
				                         "' is uninitialized");
				goto resumeCallFrame;
			}
		}
		DISPATCH();
	}

	do_GLOBAL_LOAD_MEMBER_AND_STORE: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = globalVariables[pos];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		AObject *&slot = obj->member->data[get_u32(bytecodes, ip)];
		AObject *last = slot;
		// Store first: releasing the old value must not leave a dangling field
		slot = stack.pop();
		data.manager.release(last);
		DISPATCH();
	}

	do_LOCAL_LOAD_MEMBER_AND_STORE: {
		uint32_t pos = get_u32(bytecodes, ip);
		AObject *obj = stackAllocator[pos];
		// std::cerr<<currentFunction->getName(compile)<<"
		// "<<DefaultFunction::to_string(*notifier, obj)<<"
		// "<<pos<<" "<<obj->member->size<<"\n";
		AObject *&slot = obj->member->data[get_u32(bytecodes, ip)];
		AObject *last = slot;
		// Store first: releasing the old value must not leave a dangling field
		slot = stack.pop();
		data.manager.release(last);
		DISPATCH();
	}

	do_LOAD_MEMBER: {
		AObject *parent = stack.top();
		stack.top() = (*parent->member)[get_u32(bytecodes, ip)];
		stack.top()->retain();
		data.manager.release(parent);
		DISPATCH();
	}

	do_LOAD_LATEINIT_MEMBER: {
		AObject *parent = stack.top();
		uint32_t memberIndex = get_u32(bytecodes, ip);
		AObject *member = parent->member->data[memberIndex];
		if (member) {
			stack.top() = member;
			member->retain();
			data.manager.release(parent);
			DISPATCH();
		}
		{
			auto clazz = data.classes[parent->type];
			std::string className = notifier->getClassName(parent->type);
			for (auto &[name, index] : clazz->memberMap) {
				if (index != memberIndex)
					continue;
				data.manager.release(parent);
				notifier->throwException("Member '" + std::string(name) +
				                         "' at class '" + className +
				                         "' is uninitialized");
				goto resumeCallFrame;
			}
		}
		DISPATCH();
	}

	do_LOAD_MEMBER_IF_NNULL_OR_JUMP: {
		AObject *obj = stack.top();
		if (obj != Autolang::DefaultClass::nullObject) {
			stack.top() = (*obj->member)[get_u32(bytecodes, ip)];
			stack.top()->retain();
			ip += 4;
			data.manager.release(obj);
		} else {
			stack.pop();
			ip += 4;
			ip = get_u32(bytecodes, ip);
		}
		DISPATCH();
	}

	do_LOAD_MEMBER_CAN_RET_NULL_OR_JUMP: {
		AObject *obj = stack.top();
		if (obj != Autolang::DefaultClass::nullObject) {
			stack.top() = (*obj->member)[get_u32(bytecodes, ip)];
			stack.top()->retain();
			ip += 4;
			data.manager.release(obj);
		} else {
			ip += 4;
			ip = get_u32(bytecodes, ip);
		}
		DISPATCH();
	}

	do_STORE_MEMBER: {
		AObject *parent = stack.pop();
		AObject *&last = parent->member->data[get_u32(bytecodes, ip)];
		if (last != nullptr) {
			data.manager.release(last);
		}
		// New value
		last = stack.pop();
		data.manager.release(parent);
		DISPATCH();
	}

	do_RETURN: {
		while (stack.getSize() > currentCallFrame->startStackCount) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		goto doneReturnFunction;
	}

	do_RETURN_VALUE: {
		auto value = stack.pop();
		while (stack.getSize() > currentCallFrame->startStackCount) {
			auto obj = stack.pop();
			// std::cerr << "VALUE: "
			//           << DefaultFunction::to_string(*notifier,
			//           obj)
			//           << "\n";
			data.manager.release(obj);
		}
		stack.push(value);
		// std::cerr << "VALUE: "
		//           << DefaultFunction::to_string(*notifier, value)
		//           << "\n";
		goto doneReturnFunction;
	}

	do_RETURN_CONST: {
		uint32_t pos = currentCallFrame->startStackCount;
		while (stack.getSize() > pos) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		stack.push(getConstObject(get_u32(bytecodes, ip)));
		goto doneReturnFunction;
	}

	do_RETURN_GLOBAL: {
		uint32_t pos = currentCallFrame->startStackCount;
		while (stack.getSize() > pos) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		stack.push(cloneIfPrimitive(notifier, obj));
		goto doneReturnFunction;
	}

	do_RETURN_LOCAL_MEMBER: {
		uint32_t pos = currentCallFrame->startStackCount;
		while (stack.getSize() > pos) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		uint32_t localPos = get_u32(bytecodes, ip);
		auto parent = stackAllocator[localPos];
		if (!parent) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		auto obj =
		    parent->member->data[get_u32(bytecodes, ip)];
		stack.push(cloneIfPrimitive(notifier, obj));
		goto doneReturnFunction;
	}

	do_RETURN_GLOBAL_MEMBER: {
		uint32_t pos = currentCallFrame->startStackCount;
		while (stack.getSize() > pos) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
		uint32_t globalPos = get_u32(bytecodes, ip);
		auto parent = globalVariables[globalPos];
		if (!parent) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		auto obj =
		    parent->member->data[get_u32(bytecodes, ip)];
		stack.push(cloneIfPrimitive(notifier, obj));
		goto doneReturnFunction;
	}

	do_JUMP_IF_FALSE: {
		AObject *obj = stack.pop();
		if (obj == DefaultClass::falseObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_JUMP_IF_FALSE_NO_POP: {
		AObject *obj = stack.top();
		if (obj == DefaultClass::falseObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
			stack.pop();
		}
		DISPATCH();
	}

	do_JUMP_IF_TRUE_NO_POP: {
		AObject *obj = stack.top();
		if (obj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
			stack.pop();
		}
		DISPATCH();
	}

	do_JUMP: {
		ip = get_u32(bytecodes, ip);
		DISPATCH();
	}

	do_JUMP_IF_NULL: {
		AObject *obj = stack.pop();
		if (obj == Autolang::DefaultClass::nullObject) {
			ip = get_u32(bytecodes, ip);
			DISPATCH();
		}
		// if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
		// 	data.manager.release(obj);
		// }
		ip += 4;
		DISPATCH();
	}

	do_JUMP_AND_DELETE_IF_NULL: {
		AObject *obj = stack.top();
		if (obj == Autolang::DefaultClass::nullObject) {
			ip = get_u32(bytecodes, ip);
			stack.pop();
			// --obj->refCount;
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_JUMP_AND_SET_IF_NULL: {
		auto obj = stack.top();
		if (obj == Autolang::DefaultClass::nullObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_JUMP_IF_NON_NULL: {
		auto obj = stack.pop();
		if (obj != Autolang::DefaultClass::nullObject) {
			if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
				data.manager.release(obj);
			}
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_IS: {
		auto obj = stack.pop();
		uint32_t classId = get_u32(bytecodes, ip);
		stack.push(data.manager.createBoolObject(
		    notifier->instanceof(obj, classId)));
		// stack.top()->retain();
		data.manager.release(obj);
		DISPATCH();
	}

	do_NOT_IS: {
		auto obj = stack.pop();
		uint32_t classId = get_u32(bytecodes, ip);
		stack.push(data.manager.createBoolObject(
		    !notifier->instanceof(obj, classId)));
		// stack.top()->retain();
		data.manager.release(obj);
		DISPATCH();
	}

	do_SAFE_CAST: {
		auto obj = stack.top();
		uint32_t classId = get_u32(bytecodes, ip);
		if (obj->type == classId ||
		    data.classes[obj->type]->inheritance.get(classId)) {
			DISPATCH();
		}
		stack.pop();
		data.manager.release(obj);
		stack.push(DefaultClass::nullObject);
		// DefaultClass::nullObject->retain();
		DISPATCH();
	}

	do_UNSAFE_CAST: {
		auto obj = stack.top();
		uint32_t classId = get_u32(bytecodes, ip);
		if (obj->type == classId ||
		    data.classes[obj->type]->inheritance.get(classId)) {
			DISPATCH();
		}
		notifier->throwException("Cannot cast '" +
		                         notifier->getClassName(obj->type) + "' to '" +
		                         notifier->getClassName(classId) + "'");
		data.manager.release(stack.pop());
		goto resumeCallFrame;
	}

	do_UNSAFE_CAST_NULLABLE: {
		auto obj = stack.top();
		uint32_t classId = get_u32(bytecodes, ip);
		if (obj->type == DefaultClass::nullClassId ||
		    obj->type == classId ||
		    data.classes[obj->type]->inheritance.get(classId)) {
			DISPATCH();
		}
		notifier->throwException("Cannot cast '" +
		                         notifier->getClassName(obj->type) + "' to '" +
		                         notifier->getClassName(classId) + "'");
		data.manager.release(stack.pop());
		goto resumeCallFrame;
	}

	do_WAIT_INPUT: {
		state = VMState::WAITING;
		DISPATCH();
	}

	do_LOAD_EXCEPTION: {
		// The frame hands its reference over to the stack
		stack.push(currentCallFrame->exception);
		currentCallFrame->exception = nullptr;
		DISPATCH();
	}

	do_THROW_EXCEPTION: {
		currentCallFrame->exception = stack.pop();
		goto resumeCallFrame;
	}

	do_ADD_TRY_BLOCK: {
		data.allHandlers.push_back(
		    {HandlerEntry::CATCH, get_u32(bytecodes, ip)});
		DISPATCH();
	}

	do_REMOVE_TRY_AND_JUMP: {
		assert(data.allHandlers.size() >
		       currentCallFrame->handlerIndex);
		data.allHandlers.pop_back();
		ip = get_u32(bytecodes, ip);
		DISPATCH();
	}

	do_REMOVE_TRY: {
		assert(data.allHandlers.size() >
		       currentCallFrame->handlerIndex);
		data.allHandlers.pop_back();
		DISPATCH();
	}

	do_ADD_FINALLY_BLOCK: {
		data.allHandlers.push_back(
		    {HandlerEntry::FINALLY, get_u32(bytecodes, ip)});
		DISPATCH();
	}

	do_REMOVE_FINALLY: {
		assert(data.allHandlers.size() >
		       currentCallFrame->handlerIndex);
		data.allHandlers.pop_back();
		data.allFinallyStates.push_back({FinallyState::NORMAL, nullptr});
		DISPATCH();
	}

	do_END_FINALLY: {
		assert(!data.allFinallyStates.empty());
		auto finState = data.allFinallyStates.back();
		data.allFinallyStates.pop_back();
		switch (finState.reason) {
			case FinallyState::NORMAL:
				DISPATCH();
			case FinallyState::RETURN_VALUE:
				stack.push(finState.savedObj);
				goto doneReturnFunction;
			case FinallyState::RETURN_VOID:
				goto doneReturnFunction;
			case FinallyState::EXCEPTION:
				currentCallFrame->exception = finState.savedObj;
				goto resumeCallFrame;
		}
	}

	do_CLONE: {
		auto value = stack.top();
		switch (value->type) {
			case DefaultClass::charClassId: {
				auto newValue = notifier->createChar(value->chr);
				newValue->retain();
				stack.pop();
				notifier->release(value);
				stack.push(newValue);
				break;
			}
			case DefaultClass::intClassId: {
				auto newValue = notifier->createInt(value->i);
				newValue->retain();
				stack.pop();
				notifier->release(value);
				stack.push(newValue);
				break;
			}
			case DefaultClass::floatClassId: {
				auto newValue = notifier->createFloat(value->f);
				newValue->retain();
				stack.pop();
				notifier->release(value);
				stack.push(newValue);
				break;
			}
			case DefaultClass::nullClassId: {
				break;
			}
			default: {
				notifier->throwException("Cannot clone");
				goto resumeCallFrame;
			}
		}
		DISPATCH();
	}

	do_TO_INT: {
		if (!operate<Autolang::DefaultFunction::to_int, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_TO_FLOAT: {
		if (!operate<Autolang::DefaultFunction::to_float, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_TO_STRING: {
		if (!operate<Autolang::DefaultFunction::to_string, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_PLUS_PLUS: {
		// if (!operate<Autolang::DefaultFunction::plus_plus, 1>())
		// 	goto resumeCallFrame;
		++stack.top()->i;
		DISPATCH();
	}

	do_PLUS_PLUS_GLOBAL: {
		AObject *&slot = globalVariables[get_u32(bytecodes, ip)];
		if (!slot) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		detachPrimitiveForWrite(notifier, slot);
		++slot->i;
		DISPATCH();
	}

	do_PLUS_PLUS_LOCAL: {
		// if (!operate<Autolang::DefaultFunction::plus_plus, 1>())
		// 	goto resumeCallFrame;
		AObject *&slot = stackAllocator[get_u32(bytecodes, ip)];
		detachPrimitiveForWrite(notifier, slot);
		++slot->i;
		DISPATCH();
	}

	do_MINUS_MINUS: {
		if (!operate<Autolang::DefaultFunction::minus_minus, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}

		DATA_CAL_DATA(GLOBAL_CAL_GLOBAL, globalVariables, globalVariables)
		DATA_CAL_DATA(GLOBAL_CAL_LOCAL, globalVariables, stackAllocator)
		DATA_CAL_DATA(GLOBAL_CAL_CONST, globalVariables, data.constPool)
		DATA_CAL_DATA_MEMBER(GLOBAL_CAL_GLOBAL_MEMBER, globalVariables,
		                     globalVariables)
		DATA_CAL_DATA_MEMBER(GLOBAL_CAL_LOCAL_MEMBER, globalVariables,
		                     stackAllocator)

		DATA_CAL_DATA(LOCAL_CAL_GLOBAL, stackAllocator, globalVariables)
		DATA_CAL_DATA(LOCAL_CAL_LOCAL, stackAllocator, stackAllocator)
		DATA_CAL_DATA(LOCAL_CAL_CONST, stackAllocator, data.constPool)
		DATA_CAL_DATA_MEMBER(LOCAL_CAL_GLOBAL_MEMBER, stackAllocator,
		                     globalVariables)
		DATA_CAL_DATA_MEMBER(LOCAL_CAL_LOCAL_MEMBER, stackAllocator,
		                     stackAllocator)

		CONST_CAL_DATA(CONST_CAL_GLOBAL, data.constPool, globalVariables)
		CONST_CAL_DATA(CONST_CAL_LOCAL, data.constPool, stackAllocator)
		CONST_CAL_DATA_MEMBER(CONST_CAL_GLOBAL_MEMBER, data.constPool,
		                      globalVariables)
		CONST_CAL_DATA_MEMBER(CONST_CAL_LOCAL_MEMBER, data.constPool,
		                      stackAllocator)

		DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_GLOBAL, globalVariables,
		                     globalVariables)
		DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_LOCAL, globalVariables,
		                     stackAllocator)
		DATA_MEMBER_CAL_DATA(GLOBAL_MEMBER_CAL_CONST, globalVariables,
		                     data.constPool)
		DATA_MEMBER_CAL_DATA_MEMBER(GLOBAL_MEMBER_CAL_GLOBAL_MEMBER,
		                            globalVariables, globalVariables)
		DATA_MEMBER_CAL_DATA_MEMBER(GLOBAL_MEMBER_CAL_LOCAL_MEMBER,
		                            globalVariables, stackAllocator)

		DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_GLOBAL, stackAllocator,
		                     globalVariables)
		DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_LOCAL, stackAllocator,
		                     stackAllocator)
		DATA_MEMBER_CAL_DATA(LOCAL_MEMBER_CAL_CONST, stackAllocator,
		                     data.constPool)
		DATA_MEMBER_CAL_DATA_MEMBER(LOCAL_MEMBER_CAL_GLOBAL_MEMBER,
		                            stackAllocator, globalVariables)
		DATA_MEMBER_CAL_DATA_MEMBER(LOCAL_MEMBER_CAL_LOCAL_MEMBER,
		                            stackAllocator, stackAllocator)

	do_GLOBAL_CAL_CONST_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		tempAllocateArea[0] = obj;
		tempAllocateArea[1] = data.constPool[get_u32(bytecodes, ip)];
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_GLOBAL_CAL_LOCAL_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		tempAllocateArea[0] = obj;
		tempAllocateArea[1] = stackAllocator[get_u32(bytecodes, ip)];
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_GLOBAL_CAL_GLOBAL_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		auto obj1 = globalVariables[get_u32(bytecodes, ip)];
		auto obj2 = globalVariables[get_u32(bytecodes, ip)];
		if (!obj1 || !obj2) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		tempAllocateArea[0] = obj1;
		tempAllocateArea[1] = obj2;
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_LOCAL_CAL_CONST_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		tempAllocateArea[0] = stackAllocator[get_u32(bytecodes, ip)];
		tempAllocateArea[1] = data.constPool[get_u32(bytecodes, ip)];
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_LOCAL_CAL_LOCAL_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		tempAllocateArea[0] = stackAllocator[get_u32(bytecodes, ip)];
		tempAllocateArea[1] = stackAllocator[get_u32(bytecodes, ip)];
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_LOCAL_CAL_GLOBAL_JUMP: {
		uint8_t tablePos = bytecodes[ip++];
		tempAllocateArea[0] = stackAllocator[get_u32(bytecodes, ip)];
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		tempAllocateArea[1] = obj;
		auto resObj = operatorTable[tablePos](*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			goto resumeCallFrame;
		}
		if (resObj == DefaultClass::trueObject) {
			ip = get_u32(bytecodes, ip);
		} else {
			ip += 4;
		}
		DISPATCH();
	}

	do_PLUS: {
		if (!operate<Autolang::DefaultFunction::plus, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_MINUS: {
		if (!operate<Autolang::DefaultFunction::minus, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_MUL: {
		if (!operate<Autolang::DefaultFunction::mul, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_DIVIDE: {
		if (!operate<Autolang::DefaultFunction::divide, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_PLUS_EQUAL: {
		if (!operate<Autolang::DefaultFunction::plus_eq, 2, false>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_MINUS_EQUAL:
		if (!operate<Autolang::DefaultFunction::minus_eq, 2, false>())
			goto resumeCallFrame;
		DISPATCH();

	do_MUL_EQUAL:
		if (!operate<Autolang::DefaultFunction::mul_eq, 2, false>())
			goto resumeCallFrame;
		DISPATCH();

	do_DIVIDE_EQUAL:
		if (!operate<Autolang::DefaultFunction::divide_eq, 2, false>())
			goto resumeCallFrame;
		DISPATCH();

	do_MOD_EQUAL:
		if (!operate<Autolang::DefaultFunction::mod_eq, 2, false>())
			goto resumeCallFrame;
		DISPATCH();

	do_MOD: {
		if (!operate<Autolang::DefaultFunction::mod, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_BITWISE_AND: {
		if (!operate<Autolang::DefaultFunction::bitwise_and, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_BITWISE_OR: {
		if (!operate<Autolang::DefaultFunction::bitwise_or, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_NEGATIVE: {
		if (!operate<Autolang::DefaultFunction::negative, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}
		NEGATIVE_DATA(NEGATIVE_LOCAL, stackAllocator);
		NEGATIVE_DATA(NEGATIVE_GLOBAL, globalVariables);
		NEGATIVE_DATA_MEMBER(NEGATIVE_LOCAL_MEMBER, stackAllocator);
		NEGATIVE_DATA_MEMBER(NEGATIVE_GLOBAL_MEMBER, globalVariables);

	do_NOT: {
		if (!operate<Autolang::DefaultFunction::op_not, 1>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_NOT_LOCAL: {
		auto obj = stackAllocator[get_u32(bytecodes, ip)];
		stack.push(notifier->createBool(!obj->b));
		DISPATCH();
	}

	do_NOT_GLOBAL: {
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		stack.push(notifier->createBool(!obj->b));
		DISPATCH();
	}

	do_NOT_LOCAL_MEMBER: {
		auto obj = stackAllocator[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		stack.push(notifier->createBool(
		    !obj->member->data[get_u32(bytecodes, ip)]->b));
		DISPATCH();
	}

	do_NOT_GLOBAL_MEMBER: {
		auto obj = globalVariables[get_u32(bytecodes, ip)];
		if (!obj) {
			notifier->throwException("Variable is used before initialization");
			goto resumeCallFrame;
		}
		stack.push(notifier->createBool(
		    !obj->member->data[get_u32(bytecodes, ip)]->b));
		DISPATCH();
	}

	do_AND_AND: {
		if (!operate<Autolang::DefaultFunction::op_and_and, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_OR_OR: {
		if (!operate<Autolang::DefaultFunction::op_or_or, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_EQUAL_VALUE:
		if (!operate<Autolang::DefaultFunction::op_eqeq, 2>())
			goto resumeCallFrame;
		DISPATCH();

	do_NOTEQ_VALUE:
		if (!operate<Autolang::DefaultFunction::op_not_eq, 2>())
			goto resumeCallFrame;
		DISPATCH();
		// Support restart(), null refcount default 2 bilion. If call
		// restart(), null will be reset to 2 bilion

	do_IS_NULL: {
		AObject *obj = stack.pop();
		if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
			--obj->refCount;
		}
		stack.push(ObjectManager::createBoolObject(
		    obj == Autolang::DefaultClass::nullObject));
		// stack.top()->retain();
		DISPATCH();
	}

	do_IS_NON_NULL: {
		AObject *obj = stack.pop();
		if (!(obj->flags & AObject::Flags::OBJ_IS_CONST)) {
			--obj->refCount;
		}
		stack.push(ObjectManager::createBoolObject(
		    obj != Autolang::DefaultClass::nullObject));
		// stack.top()->retain();
		DISPATCH();
	}

	do_LOAD_NULL: {
		stack.push(Autolang::DefaultClass::nullObject);
		// stack.top()->retain();
		DISPATCH();
	}

	do_LOAD_TRUE: {
		stack.push(Autolang::DefaultClass::trueObject);
		// stack.top()->retain();
		DISPATCH();
	}

	do_LOAD_FALSE: {
		assert(Autolang::DefaultClass::falseObject != nullptr);
		stack.push(Autolang::DefaultClass::falseObject);
		// stack.top()->retain();
		DISPATCH();
	}

	do_EQUAL_POINTER: {
		if (!operate<Autolang::DefaultFunction::op_eq_pointer, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_NOTEQ_POINTER: {
		if (!operate<Autolang::DefaultFunction::op_not_eq_pointer, 2>())
			goto resumeCallFrame;
		DISPATCH();
	}

	do_LESS_THAN_EQ:
		if (!operate<Autolang::DefaultFunction::op_less_than_eq, 2>())
			goto resumeCallFrame;
		DISPATCH();

	do_LESS_THAN:
		if (!operate<Autolang::DefaultFunction::op_less_than, 2>())
			goto resumeCallFrame;
		DISPATCH();

	do_GREATER_THAN_EQ:
		if (!operate<Autolang::DefaultFunction::op_greater_than_eq, 2>())
			goto resumeCallFrame;
		DISPATCH();

	do_GREATER_THAN:
		if (!operate<Autolang::DefaultFunction::op_greater_than, 2>())
			goto resumeCallFrame;
		DISPATCH();

	do_INT_FROM_INT: {
		AObject *obj = stack.pop();
		auto newObj =
		    data.manager.createIntObject(static_cast<int64_t>(obj->i));
		newObj->retain();
		stack.push(newObj);
		data.manager.release(obj);
		DISPATCH();
	}

	do_FLOAT_TO_INT: {
		AObject *obj = stack.pop();
		auto newObj =
		    data.manager.createIntObject(static_cast<int64_t>(obj->f));
		newObj->retain();
		stack.push(newObj);
		data.manager.release(obj);
		DISPATCH();
	}

	do_FLOAT_FROM_FLOAT: {
		AObject *obj = stack.pop();
		auto newObj =
		    data.manager.createFloatObject(static_cast<double>(obj->f));
		newObj->retain();
		stack.push(newObj);
		data.manager.release(obj);
		DISPATCH();
	}

	do_INT_TO_FLOAT: {
		AObject *obj = stack.pop();
		auto newObj =
		    data.manager.createFloatObject(static_cast<double>(obj->i));
		newObj->retain();
		stack.push(newObj);
		data.manager.release(obj);
		DISPATCH();
	}

	do_BOOL_TO_INT: {
		AObject *obj = stack.pop();
		auto newObj = data.manager.createIntObject(static_cast<double>(obj->b));
		newObj->retain();
		stack.push(newObj);
		DISPATCH();
	}

	do_BOOL_TO_FLOAT: {
		AObject *obj = stack.pop();
		auto newObj =
		    data.manager.createFloatObject(static_cast<double>(obj->b));
		newObj->retain();
		stack.push(newObj);
		DISPATCH();
	}

	do_I_CAL_I: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->i += b->i;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createIntObject(a->i + b->i);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_I_CAL_F: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->type = DefaultClass::floatClassId;
			a->f = (double)a->i + b->f;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject((double)a->i + b->f);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_F_CAL_F: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->f += b->f;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject(a->f + b->f);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_F_CAL_I: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->f += (double)b->i;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject(a->f + (double)b->i);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_I_MINUS_I: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		// std::cerr << a->refCount << " " << b->refCount << "\n";
		// std::cerr << data.classes[a->type]->getName(compile) << "
		// "
		//           << data.classes[b->type]->getName(compile) <<
		//           "\n";
		// std::cerr << a->i << " " << b->i << "\n";
		if (a->refCount <= 1) {
			a->i -= b->i;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createIntObject(a->i - b->i);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_I_MINUS_F: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->type = DefaultClass::floatClassId;
			a->f = (double)a->i - b->f;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject((double)a->i - b->f);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_F_MINUS_F: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->f -= b->f;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject(a->f - b->f);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}

	do_F_MINUS_I: {
		AObject *b = stack.pop();
		AObject *a = stack.top();
		if (a->refCount <= 1) {
			a->f -= b->i;
			data.manager.release(b);
			DISPATCH();
		}
		stack.top() = data.manager.createFloatObject(a->f - b->i);
		++stack.top()->refCount;
		data.manager.release(a);
		data.manager.release(b);
		DISPATCH();
	}
#undef DISPATCH

	endFunction:;
		while (stack.getSize() > currentCallFrame->startStackCount) {
			auto obj = stack.pop();
			data.manager.release(obj);
		}
	doneReturnFunction:;
		while (data.allHandlers.size() > currentCallFrame->handlerIndex) {
			auto handler = data.allHandlers.back();
			data.allHandlers.pop_back();
			if (handler.type == HandlerEntry::FINALLY) {
				if (stack.getSize() > currentCallFrame->startStackCount) {
					auto retVal = stack.pop();
					data.allFinallyStates.push_back(
					    {FinallyState::RETURN_VALUE, retVal});
				} else {
					data.allFinallyStates.push_back(
					    {FinallyState::RETURN_VOID, nullptr});
				}
				currentCallFrame->i = handler.targetPos;
				goto resumeCallFrame;
			}
		}
		stackAllocator.clear(data.manager, currentCallFrame->fromStackAllocator,
		                     stackAllocator.getTop() +
		                         currentCallFrame->func->maxDeclaration - 1);
		pointerVariable = currentCallFrame->savedPointerVariable;
		pointerClassId = currentCallFrame->savedPointerClassId;
		if (callFrames.getSize() == topCallFrame) {
			callFrames.pop();
			stackAllocator.freeTo(callFrames.getSize() != 0
			                          ? callFrames.top()->fromStackAllocator
			                          : 0);
			state = VMState::HALTED;
			return;
		}
		callFrames.pop();
		currentCallFrame = callFrames.top();
		stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		goto resumeCallFrame;
	} catch (const std::exception &err) {
		if (allowDebug) {
			std::cerr << "Function " << currentFunction->getName(data)
			          << ", bytecode at position " << ip << ": "
			          << uint32_t(bytecodes[ip]) << "\n";
		}
		throw std::runtime_error(err.what());
	}
}

} // namespace Autolang

#endif
#undef ip
