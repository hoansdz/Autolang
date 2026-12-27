#ifndef AVM_CPP
#define AVM_CPP

#include "backend/vm/AVM.hpp"
#include "backend/libs/array.hpp"
#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "shared/DefaultOperator.hpp"
#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>

namespace Autolang {

std::optional<ExceptionInfo> AVM::getExceptionInfo(int64_t hostBase) {
	if (callFrames.getMaxSize() == 0) {
		return std::nullopt;
	}
	auto *mainCallFrame = &callFrames.objects[hostBase < 0 ? 0 : hostBase];
	if (!mainCallFrame->exception) {
		return std::nullopt;
	}
	ExceptionInfo info;
	if (mainCallFrame->exception->member &&
	    mainCallFrame->exception->member->data &&
	    mainCallFrame->exception->member->data[0] &&
	    mainCallFrame->exception->member->data[0]->str) {
		auto *s = mainCallFrame->exception->member->data[0]->str;
		info.message.assign(s->data, s->size);
	}
	info.type = isFatalException ? "VMException" : "Exception";

	std::vector<uint32_t> frameIndices;
	for (uint32_t i = static_cast<uint32_t>(hostBase + 1);
	     i < callFrames.getMaxSize(); ++i) {
		auto *currentCallFrame = &callFrames.objects[i];
		if (currentCallFrame->exception != mainCallFrame->exception ||
		    !currentCallFrame->func) {
			break;
		}
		frameIndices.push_back(i);
	}

	auto pushFrame = [&](uint32_t idx) {
		auto *frame = &callFrames.objects[idx];
		Function *func = frame->func;
		StackFrameInfo sf;
		if (hostBase < 0 && idx == 0) {
			sf.functionName = ".main";
			auto [line, path] = searchMainLine(func, frame->i);
			if (path && path[0] != '\0') {
				sf.file = path;
			}
			sf.line = line;
			sf.isNative = false;
		} else {
			sf.functionName = func->getName(data);
			sf.isNative = (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) != 0;
			if (!sf.isNative) {
				if (func->path && func->path[0] != '\0') {
					sf.file = func->path;
				}
				sf.line = searchLine(func, frame->i);
			}
		}
		if (info.file.empty() && !sf.isNative && !sf.file.empty()) {
			info.file = sf.file;
			info.line = sf.line;
		}
		info.stackTrace.push_back(std::move(sf));
	};

	if (frameIndices.size() > 64) {
		for (size_t k = frameIndices.size(); k-- > frameIndices.size() - 32;) {
			pushFrame(frameIndices[k]);
		}
		for (size_t k = 32; k-- > 1;) {
			pushFrame(frameIndices[k]);
		}
	} else {
		for (size_t k = frameIndices.size(); k-- > 1;) {
			pushFrame(frameIndices[k]);
		}
	}
	if (!frameIndices.empty()) {
		pushFrame(frameIndices[0]);
	}
	return info;
}

void AVM::resetLimits() {
#ifdef AUTOLANG_LIMIT_OPCODE
	currentLimitOpcodeCount = limitOpcodeCount;
#endif
	if (executionTimeoutMs > 0) {
		executionDeadline = std::chrono::steady_clock::now() +
		                    std::chrono::milliseconds(executionTimeoutMs);
		timeoutCheckCounter = TIMEOUT_CHECK_INTERVAL;
	}
}

void AVM::run() {
	// std::cerr << "----------------RUNTIME----------------" << '\n';
	// auto start = std::chrono::high_resolution_clock::now();
	stackAllocator.setTop(0);
	auto mainCallFrame = callFrames.push();
	mainCallFrame->func = data.main;
	mainCallFrame->fromStackAllocator = 0;
	mainCallFrame->exception = nullptr;
	mainCallFrame->startStackCount = 0;
	mainCallFrame->i = 0;
	mainCallFrame->handlerIndex = 0;
	mainCallFrame->savedPointerVariable = nullptr;
	mainCallFrame->savedPointerClassId = 0;
	pointerVariable = nullptr;
	pointerClassId = 0;
	resetLimits();
	resume();
	switch (state) {
		case VMState::ERR: {
			assert(mainCallFrame->exception);
			std::vector<Function *> funcs;
			std::cerr << (isFatalException ? std::string("VMException: ")
			                               : std::string("Exception: "))
			          << mainCallFrame->exception->member->data[0]->str->data
			          << "\n";
			for (uint32_t i = 0; i < callFrames.getMaxSize(); ++i) {
				auto currentCallFrame = &callFrames.objects[i];
				if (currentCallFrame->exception != mainCallFrame->exception)
					break;
				funcs.push_back(currentCallFrame->func);
			}
			if (funcs.size() > 16) {
				for (size_t i = funcs.size(); i-- > funcs.size() - 8;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
				std::cerr << "  ... (" << funcs.size() - 16
				          << " frames omitted) \n";
				for (size_t i = 8; i-- > 1;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
			} else {
				for (size_t i = funcs.size(); i-- > 1;) {
					std::cerr
					    << "  At " << funcs[i]->getName(data) << " ("
					    << (funcs[i]->functionFlags &
					                FunctionFlags::FUNC_IS_NATIVE
					            ? "Native"
					            : std::string(funcs[i]->path) + ":" +
					                  std::to_string(searchLine(
					                      funcs[i], callFrames.objects[i].i)))
					    << ")\n";
				}
			}
			auto [line, path] =
			    searchMainLine(funcs[0], callFrames.objects[0].i);
			std::cerr << "  At .main ("
			          << std::string(path) + ":" + std::to_string(line)
			          << ")\n";
			break;
		}
		case VMState::WAITING: {

			break;
		}
	}
	// auto end = std::chrono::high_resolution_clock::now();
	// auto duration =
	//     std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
	// std::cerr << '\n' << "Total runtime : " << duration.count() << " ms\n";
}

void AVM::input(AObject *inputData) {
	switch (state) {
		case VMState::WAITING: {
			break;
		}
		default: {
			throw std::logic_error(
			    "VM isn't required waiting, call restart() to restart");
		}
	}
	stack.push(inputData);
	inputData->retain();
	state = VMState::RUNNING;
}

template <bool loadVirtual, bool hasValue, bool isConstructor>
bool AVM::callFunction(CallFrame *&currentCallFrame, Function *currentFunction,
                       uint8_t *bytecodes, uint32_t &i) {
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		notifier->throwFatalException(
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		    std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	currentCallFrame = callFrames.push();
	currentCallFrame->fromStackAllocator =
	    stackAllocator.getTop() + currentFunction->maxDeclaration;
	currentCallFrame->exception = nullptr;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(currentCallFrame->fromStackAllocator);
	uint32_t argumentCount;
	if constexpr (loadVirtual) {
		uint32_t funcPos = get_u32(bytecodes, i);
		argumentCount = get_u32(bytecodes, i);
		// std::cerr<<"Pos: "<<funcPos<<" & "<<argumentCount<<"\n";
		// Ensure
		stackAllocator.ensure(argumentCount);
		for (size_t size = argumentCount; size-- > 0;) {
			auto object = stack.pop();
			assert(object != nullptr);
			stackAllocator[size] = object;
		}
		// std::cerr<<data.classes[stackAllocator[0]->type]->getName(compile)<<"
		// type\n";
		currentCallFrame->func =
		    data.functions[data.classes[stackAllocator[0]->type]
		                       ->vtable[funcPos]];
	} else {
		uint32_t funcPos = get_u32(bytecodes, i);
		currentCallFrame->func = data.functions[funcPos];
		// Ensure
		argumentCount = currentCallFrame->func->argSize;
		stackAllocator.ensure(argumentCount);
		for (size_t size = argumentCount; size-- > 0;) {
			auto object = stack.pop();
			assert(object != nullptr);
			stackAllocator[size] = object;
		}
	}

	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();
	stackAllocator.ensure(currentCallFrame->func->maxDeclaration);

	notifier->callFrame = currentCallFrame;

	if (currentCallFrame->func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		auto obj =
		    (*currentCallFrame->func->native)(*notifier, argsPtr, argumentCount);
		uint32_t clearCount =
		    std::max(argumentCount, currentCallFrame->func->maxDeclaration);
		if (currentCallFrame->exception) {
			if (clearCount > 0) {
				stackAllocator.clear(data.manager,
				                     currentCallFrame->fromStackAllocator,
				                     currentCallFrame->fromStackAllocator +
				                         clearCount - 1);
			}
			return false;
		}
		if constexpr (hasValue) {
			if (obj) {
				obj->retain();
			}
		} else {
			if (obj) {
				data.manager.tryRelease(obj);
			}
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " & "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";
		if (clearCount > 0) {
			stackAllocator.clear(data.manager,
			                     currentCallFrame->fromStackAllocator,
			                     currentCallFrame->fromStackAllocator +
			                         clearCount - 1);
		}
		if constexpr (hasValue) {
			stack.push(obj);
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";
		pointerVariable = currentCallFrame->savedPointerVariable;
		pointerClassId = currentCallFrame->savedPointerClassId;
		callFrames.pop();
		currentCallFrame = callFrames.top();
		notifier->callFrame = currentCallFrame;
		stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		return true;
	}
	if constexpr (isConstructor) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		Autolang::DefaultFunction::data_constructor(*notifier, argsPtr,
		                                            argumentCount);
	}
	currentCallFrame->i = 0;
	return false;
}

// template <bool hasValue>
// bool AVM::callNativeFunction(CallFrame *&currentCallFrame,
//                              Function *currentFunction, uint8_t *bytecodes,
//                              uint32_t &i) {
// 	uint32_t fromStackAllocator =
// 	    stackAllocator.getTop() + currentFunction->maxDeclaration;
// 	stackAllocator.setTop(fromStackAllocator);
// 	auto *func = data.functions[get_u32(bytecodes, i)];
// 	stackAllocator.ensure(func->argSize);
// 	currentCallFrame->func = func;
// 	for (size_t size = func->argSize; size-- > 0;) {
// 		auto object = stack.pop();
// 		assert(object != nullptr);
// 		stackAllocator[size] = object;
// 	}

// 	auto obj =
// 	    (*func->native)(*notifier, stackAllocator.currentPtr, func->argSize);
// 	currentCallFrame->func = currentFunction;
// 	stackAllocator.clear(data.manager, fromStackAllocator,
// 	                     fromStackAllocator + func->argSize - 1);
// 	if (currentCallFrame->exception) {
// 		if (callFrames.getSize() == callFrames.getMaxSize()) {
// 			notifier->throwException("Runtime Error: Stack Overflow.\nDetails: "
// 			                         "Maximum call frame limit of " +
// 			                         std::to_string(callFrames.getMaxSize()) +
// 			                         " exceeded.");
// 			return false;
// 		}
// 		auto callFrame = callFrames.push();
// 		callFrame->fromStackAllocator = fromStackAllocator;
// 		callFrame->func = func;
// 		callFrame->startStackCount = stack.getSize();
// 		callFrame->exception = currentCallFrame->exception;
// 		callFrame->catchPosition.clear();
// 		currentCallFrame->exception = nullptr;
// 		return false;
// 	}
// 	if constexpr (hasValue) {
// 		assert(obj != nullptr);
// 		obj->retain();
// 		stack.push(obj);
// 	}
// 	stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
// 	return true;
// }

bool AVM::callFunctionObject(AObject *obj) {
	auto funcObj = obj->function;
	uint32_t argumentCount = funcObj->function->argSize;
	uint32_t fromStackAllocator =
	    stackAllocator.getTop() +
	    ((callFrames.index != 0) ? callFrames.top()->func->maxDeclaration : 0);
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		notifier->throwFatalException(
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		    std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	auto currentCallFrame = callFrames.push();
	currentCallFrame->fromStackAllocator = fromStackAllocator;
	currentCallFrame->exception = nullptr;
	currentCallFrame->func = funcObj->function;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(fromStackAllocator);

	stackAllocator.ensure(
	    std::max(argumentCount, currentCallFrame->func->maxDeclaration));
	for (uint32_t i = argumentCount; i-- > funcObj->size;) {
		stackAllocator[i] = stack.pop();
	}
	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();
	for (uint32_t i = 0; i < funcObj->size; ++i) {
		auto object = funcObj->args[i];
		stackAllocator[i] = object;
		object->retain();
	}
	return callFunction(currentCallFrame, argumentCount);
}

bool AVM::callFunction(Function *currentFunction) {
	if (callFrames.getSize() == callFrames.getMaxSize()) {
		notifier->throwFatalException(
		    "Runtime Error: Stack Overflow.\nDetails: "
		    "Maximum call frame limit of " +
		    std::to_string(callFrames.getMaxSize()) + " exceeded.");
		return false;
	}
	auto currentCallFrame = callFrames.push();
	currentCallFrame->fromStackAllocator =
	    stackAllocator.getTop() + currentFunction->maxDeclaration;
	currentCallFrame->exception = nullptr;
	currentCallFrame->func = currentFunction;
	currentCallFrame->handlerIndex = data.allHandlers.size();
	currentCallFrame->savedPointerVariable = pointerVariable;
	currentCallFrame->savedPointerClassId = pointerClassId;
	pointerVariable = nullptr;
	pointerClassId = 0;
	stackAllocator.setTop(currentCallFrame->fromStackAllocator);
	uint32_t argumentCount = currentFunction->argSize;

	stackAllocator.ensure(
	    std::max(argumentCount, currentFunction->maxDeclaration));

	for (uint32_t i = argumentCount; i-- > 0;) {
		stackAllocator[i] = stack.pop();
	}
	// Arguments are no longer on the stack: a return drops everything above this
	currentCallFrame->startStackCount = stack.getSize();

	return callFunction(currentCallFrame, argumentCount);
}

bool AVM::callFunction(CallFrame *currentCallFrame, uint32_t argumentCount) {
	notifier->callFrame = currentCallFrame;

	if (currentCallFrame->func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		auto obj =
		    (*currentCallFrame->func->native)(*notifier, argsPtr, argumentCount);
		uint32_t clearCount =
		    std::max(argumentCount, currentCallFrame->func->maxDeclaration);
		if (currentCallFrame->exception) {
			AObject *ex = currentCallFrame->exception;
			if (clearCount > 0) {
				stackAllocator.clear(data.manager,
				                     currentCallFrame->fromStackAllocator,
				                     currentCallFrame->fromStackAllocator +
				                         clearCount - 1);
			}
			pointerVariable = currentCallFrame->savedPointerVariable;
			pointerClassId = currentCallFrame->savedPointerClassId;
			callFrames.pop();
			if (callFrames.getSize() != 0) {
				auto oldCallFrame = callFrames.top();
				oldCallFrame->exception = ex;
				notifier->callFrame = oldCallFrame;
				stackAllocator.freeTo(oldCallFrame->fromStackAllocator);
			} else {
				stackAllocator.freeTo(0);
			}
			return false;
		}
		if (currentCallFrame->func->returnId != DefaultClass::voidClassId) {
			if (obj) {
				obj->retain();
			}
			stack.push(obj);
		} else if (obj) {
			data.manager.tryRelease(obj);
		}
		// std::cerr << currentCallFrame->fromStackAllocator << " "
		//           << stackAllocator.getTop() +
		//                  currentCallFrame->func->maxDeclaration - 1
		//           << "\n";

		if (clearCount > 0) {
			stackAllocator.clear(data.manager,
			                     currentCallFrame->fromStackAllocator,
			                     currentCallFrame->fromStackAllocator +
			                         clearCount - 1);
		}
		pointerVariable = currentCallFrame->savedPointerVariable;
		pointerClassId = currentCallFrame->savedPointerClassId;
		callFrames.pop();
		if (callFrames.getSize() != 0) {
			currentCallFrame = callFrames.top();
			notifier->callFrame = currentCallFrame;
			stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		} else {
			stackAllocator.freeTo(0);
		}
		return true;
	}
	if (currentCallFrame->func->functionFlags &
	    FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR) {
		SmallVector<AObject *, 16> contigArgs;
		AObject **argsPtr =
		    stackAllocator.getContiguousArgs(argumentCount, contigArgs);
		Autolang::DefaultFunction::data_constructor(*notifier, argsPtr,
		                                            argumentCount);
		// if (currentCallFrame->func->)
		// stack.push(stackAllocator[0]);
		// stackAllocator[0] = nullptr;
		// stackAllocator.clear(
		//     data.manager, currentCallFrame->fromStackAllocator + 1,
		//     stackAllocator.getTop() + currentCallFrame->func->maxDeclaration
		//     -
		//         1);
		// callFrames.pop();
		// currentCallFrame = callFrames.top();
		// notifier->callFrame = currentCallFrame;
		// stackAllocator.freeTo(currentCallFrame->fromStackAllocator);
		// return true;
	}
	currentCallFrame->i = 0;
	resume();
	// The caller may still throw: its exception must land on its own frame
	if (callFrames.getSize() != 0) {
		notifier->callFrame = callFrames.top();
	}

	return !(currentCallFrame->exception);
}

AObject *AVM::getConstObject(uint32_t id) {
	AObject *obj = data.constPool[id];
	switch (obj->type) {
		case Autolang::DefaultClass::intClassId: {
			auto newObj = data.manager.create(obj->i);
			newObj->refCount = 1;
			return newObj;
		}
		case Autolang::DefaultClass::floatClassId: {
			auto newObj = data.manager.create(obj->f);
			newObj->refCount = 1;
			return newObj;
		}
		default:
			return obj;
	}
}

void AVM::initGlobalVariables() {
	if (globalVariables) {
		delete[] globalVariables;
	}
	globalVariables = new AObject *[data.main->maxDeclaration] {};
}

void AVM::setGlobalVariables(uint32_t i, AObject *object) {
	AObject **last = &globalVariables[i];
	if (*last != nullptr) {
		data.manager.release(*last);
	}
	*last = object;
}

template <ANativeFunction native, size_t size, bool push> bool AVM::operate() {
	inputTempAllocateArea<size>();
	if constexpr (push) {
		auto obj = native(*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			clearTempAllocateArea<size>();
			return false;
		} else {
			stack.push(obj);
			obj->retain();
		}
	} else {
		native(*notifier, tempAllocateArea, size);
		if (notifier->callFrame->exception) {
			clearTempAllocateArea<size>();
			return false;
		}
	}
	clearTempAllocateArea<size>();
	return true;
}

template <size_t size> inline bool AVM::fastOperate(ANativeFunction native) {
	auto obj = native(*notifier, tempAllocateArea, size);
	if (notifier->callFrame->exception) {
		return false;
	}
	if (obj != nullptr) {
		stack.push(obj);
		obj->retain();
	}
	return true;
}

uint32_t AVM::get_u32(uint8_t *code, uint32_t &ip) {
	// uint32_t val = *reinterpret_cast<uint32_t *>(code + ip);
	uint32_t val;
	memcpy(&val, code + ip, 4);
	ip += 4;
	return val;
}

} // namespace Autolang

#ifdef AUTOLANG_USE_COMPUTED_GOTO
#include "backend/vm/AVM_run_computed_goto.cpp"
#else
#include "backend/vm/AVM_run_switch.cpp"
#endif

#endif