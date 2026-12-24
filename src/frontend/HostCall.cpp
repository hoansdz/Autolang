#ifndef HOST_CALL_CPP
#define HOST_CALL_CPP

#include "frontend/HostCall.hpp"
#include "backend/vm/ANotifier.hpp"
#include "frontend/ACompiler.hpp"
#include "shared/FunctionObject.hpp"
#include <cstring>
#include <exception>
#include <stdexcept>

namespace Autolang {

namespace {

// Host -> program -> host -> ... recursion uses the native stack
constexpr uint32_t MAX_HOST_CALL_DEPTH = 64;

HostCallResult invalidCall(std::string error) {
	HostCallResult result;
	result.status = HostCallResult::Status::INVALID;
	result.error = std::move(error);
	return result;
}

std::string exceptionText(AObject *exception) {
	if (exception && exception->member && exception->member->data &&
	    exception->member->data[0] && exception->member->data[0]->str) {
		auto *s = exception->member->data[0]->str;
		return std::string(s->data, s->size);
	}
	return "";
}

std::string argumentCountError(const std::string &name, uint32_t expected,
                               uint32_t got) {
	return "Function '" + name + "' expects " + std::to_string(expected) +
	       " argument" + (expected == 1 ? "" : "s") + ", got " +
	       std::to_string(got);
}

} // namespace

ACompiler::ExecutionScope::ExecutionScope(ACompiler &compiler)
    : host(compiler.host) {
	if (host.depth == 0) {
		host.owner = std::this_thread::get_id();
	}
	++host.depth;
}

ACompiler::ExecutionScope::~ExecutionScope() {
	if (--host.depth == 0) {
		host.owner = std::thread::id();
	}
}

void ACompiler::requireIdle(const char *action) const {
	if (host.owner.load() != std::thread::id()) {
		throw HostCallError(std::string("Cannot ") + action +
		                       " while the program is running");
	}
}

void ACompiler::setException(std::optional<ExceptionInfo> info) {
	if (exceptionMessage) {
		delete[] exceptionMessage;
		exceptionMessage = nullptr;
	}
	if (info) {
		char *str = new char[info->message.size() + 1];
		memcpy(str, info->message.c_str(), info->message.size() + 1);
		exceptionMessage = str;
	}
	lastExceptionInfo = std::move(info);
}

void ACompiler::discardProgram() {
	// Objects are about to be destroyed: host destructors must not call back in
	host.alive = false;
	host.handles.clear();
	{
		std::lock_guard<std::mutex> lock(host.droppedMutex);
		host.dropped.clear();
	}
	vm.restart();
}

void ACompiler::releaseProgram() {
	requireIdle("release the program");
	if (host.alive) {
		discardProgram();
	}
}

void ACompiler::flushDroppedFunctions() {
	std::vector<HostFunctionHandle> dropped;
	{
		std::lock_guard<std::mutex> lock(host.droppedMutex);
		dropped.swap(host.dropped);
	}
	for (auto handle : dropped) {
		auto it = host.handles.find(handle);
		if (it == host.handles.end())
			continue;
		auto *object = it->second;
		host.handles.erase(it);
		vm.data.manager.release(object);
	}
}

HostFunctionHandle ACompiler::holdFunction(AObject *function) {
	if (!function || function->type != DefaultClass::functionClassId ||
	    (!host.alive && (!host.keepAliveAfterRun || host.depth == 0))) {
		return 0;
	}
	function->retain();
	auto handle = host.nextHandle++;
	host.handles.emplace(handle, function);
	return handle;
}

void ACompiler::dropFunction(HostFunctionHandle handle) {
	std::lock_guard<std::mutex> lock(host.droppedMutex);
	host.dropped.push_back(handle);
}

bool ACompiler::isFunctionHeld(HostFunctionHandle handle) const {
	return host.handles.find(handle) != host.handles.end();
}

int ACompiler::getHeldFunctionParamCount(HostFunctionHandle handle) const {
	auto it = host.handles.find(handle);
	if (it == host.handles.end())
		return -1;
	auto *object = it->second->function;
	return static_cast<int>(object->function->argSize - object->size);
}

size_t ACompiler::collectGarbage() {
	auto owner = host.owner.load();
	if (owner == std::thread::id()) {
		flushDroppedFunctions();
	} else if (owner != std::this_thread::get_id()) {
		requireIdle("collect garbage");
	}
	return vm.collectGarbage();
}

std::string ACompiler::checkHostCall() {
	auto owner = host.owner.load();
	if (owner != std::thread::id() && owner != std::this_thread::get_id()) {
		return "The program is running on another thread";
	}
	if (!host.keepAliveAfterRun && !host.alive) {
		return "The program is not kept alive. Turn on keepAliveAfterRun before "
		       "running it";
	}
	if (!host.alive && host.depth == 0) {
		return "No program is alive. Run one successfully first";
	}
	if (vm.data.manager.isCollectingGC) {
		return "Cannot call into the program while its garbage is being "
		       "collected";
	}
	if (host.depth != 0 &&
	    (vm.callFrames.getSize() == 0 ||
	     !(vm.callFrames.top()->func->functionFlags &
	       FunctionFlags::FUNC_IS_NATIVE))) {
		return "A running program can only be called from inside a native "
		       "function";
	}
	if (host.depth != 0 && vm.callFrames.top()->exception) {
		return "The program is already stopping because of an exception";
	}
	if (host.depth >= MAX_HOST_CALL_DEPTH) {
		return "Too many nested calls between the host and the program";
	}
	return "";
}

HostCallResult ACompiler::callFunction(const std::string &name,
                                       uint32_t argumentCount,
                                       const HostArgument &argument,
                                       const HostReturn &onReturn) {
	auto error = checkHostCall();
	if (!error.empty()) {
		return invalidCall(std::move(error));
	}
	auto itName = parserContext.lexerStringMap.find(name);
	if (name.empty() || itName == parserContext.lexerStringMap.end()) {
		return invalidCall("Function '" + name + "' not found");
	}
	auto nameId = itName->second;

	auto itGeneric = parserContext.genericFunctionMap.find(nameId);
	const bool isGeneric = itGeneric != parserContext.genericFunctionMap.end() &&
	                       !itGeneric->second.empty();
	auto genericCall = [&]() {
		return invalidCall("Function '" + name +
		                   "' is generic and cannot be called from the host");
	};
	auto itFunctions = parserContext.globalFunction.find(nameId);
	if (itFunctions != parserContext.globalFunction.end() &&
	    !itFunctions->second.empty()) {
		std::vector<Function *> matches;
		for (auto id : itFunctions->second) {
			auto *function = vm.data.functions[id];
			if (function->argSize == argumentCount && isHostCallable(function)) {
				matches.push_back(function);
			}
		}
		if (matches.size() > 1) {
			return invalidCall("Function '" + name + "' has " +
			                   std::to_string(matches.size()) + " overloads with " +
			                   std::to_string(argumentCount) +
			                   " arguments. Call it by function id");
		}
		if (matches.empty()) {
			if (isGeneric) {
				return genericCall();
			}
			if (itFunctions->second.size() > 1) {
				return invalidCall("No overload of function '" + name +
				                   "' accepts " + std::to_string(argumentCount) +
				                   " arguments");
			}
			auto *function = vm.data.functions[itFunctions->second.front()];
			if (function->argSize == argumentCount) {
				return invalidCall("Function '" + name +
				                   "' cannot be called from the host");
			}
			return invalidCall(
			    argumentCountError(name, function->argSize, argumentCount));
		}
		return invokeFromHost(matches.front(), nullptr, name, argumentCount,
		                      argument, onReturn);
	}

	// A global variable that holds a function object
	auto *mainInfo = parserContext.functionInfo[vm.data.mainFunctionId];
	if (mainInfo && !mainInfo->scopes.scopes.empty()) {
		const auto &fileScope = mainInfo->scopes.scopes.front();
		auto itVariable = fileScope.find(nameId);
		if (itVariable != fileScope.end() && itVariable->second &&
		    itVariable->second->isGlobal && vm.globalVariables && vm.data.main &&
		    itVariable->second->id < vm.data.main->maxDeclaration) {
			auto *value = vm.globalVariables[itVariable->second->id];
			if (value && value->type == DefaultClass::functionClassId) {
				return invokeFromHost(value->function->function, value, name,
				                      argumentCount, argument, onReturn);
			}
			return invalidCall("'" + name + "' is not a function");
		}
	}

	if (isGeneric) {
		return genericCall();
	}
	return invalidCall("Function '" + name + "' not found");
}

HostCallResult ACompiler::callFunctionById(uint32_t functionId,
                                           uint32_t argumentCount,
                                           const HostArgument &argument,
                                           const HostReturn &onReturn) {
	auto error = checkHostCall();
	if (!error.empty()) {
		return invalidCall(std::move(error));
	}
	if (functionId >= vm.data.functions.size() || !vm.data.functions[functionId]) {
		return invalidCall("Function id " + std::to_string(functionId) +
		                   " not found");
	}
	auto *function = vm.data.functions[functionId];
	auto name = std::string(vm.data.stringArena.get(function->nameStringOffset));
	auto itName = parserContext.lexerStringMap.find(name);
	bool isGlobal = false;
	if (itName != parserContext.lexerStringMap.end()) {
		auto it = parserContext.globalFunction.find(itName->second);
		if (it != parserContext.globalFunction.end()) {
			for (auto id : it->second) {
				isGlobal = isGlobal || id == functionId;
			}
		}
	}
	if (!isGlobal || !isHostCallable(function)) {
		return invalidCall("Function '" + name +
		                   "' cannot be called from the host");
	}
	return invokeFromHost(function, nullptr, name, argumentCount, argument,
	                      onReturn);
}

HostCallResult ACompiler::callHeldFunction(HostFunctionHandle handle,
                                           uint32_t argumentCount,
                                           const HostArgument &argument,
                                           const HostReturn &onReturn) {
	// Checked first: the usual mistake is a function kept from an old run
	if (host.owner.load() == std::thread::id() ||
	    host.owner.load() == std::this_thread::get_id()) {
		if (!isFunctionHeld(handle)) {
			return invalidCall("This function belongs to a program that has been "
			                   "released");
		}
	}
	auto error = checkHostCall();
	if (!error.empty()) {
		return invalidCall(std::move(error));
	}
	auto *object = host.handles[handle];
	return invokeFromHost(object->function->function, object, "<function>",
	                      argumentCount, argument, onReturn);
}

bool ACompiler::isHostCallable(Function *function) const {
	constexpr uint32_t refused =
	    FunctionFlags::FUNC_UNUSABLE | FunctionFlags::FUNC_SKIP_LOAD |
	    FunctionFlags::FUNC_IS_CONSTRUCTOR |
	    FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR |
	    FunctionFlags::FUNC_WAIT_INPUT;
	return !(function->functionFlags & refused) &&
	       function->id != vm.data.mainFunctionId;
}

HostCallResult ACompiler::invokeFromHost(Function *function, AObject *closure,
                                         const std::string &name,
                                         uint32_t argumentCount,
                                         const HostArgument &argument,
                                         const HostReturn &onReturn) {
	static Function hostFunction;

	const uint32_t captured = closure ? closure->function->size : 0;
	const uint32_t expectedCount = function->argSize - captured;
	if (expectedCount != argumentCount) {
		return invalidCall(argumentCountError(name, expectedCount, argumentCount));
	}
	if (vm.callFrames.getSize() == vm.callFrames.getMaxSize() ||
	    vm.stack.getSize() + argumentCount >= MAX_STACK_OBJECT) {
		return invalidCall("Stack overflow");
	}

	const bool nested = host.depth != 0;
	if (!nested) {
		flushDroppedFunctions();
		setException(std::nullopt);
	}
	// Kept until the end: the host may drop the last reference meanwhile
	if (closure) {
		closure->retain();
	}

	auto &notifier = *vm.notifier;
	auto *savedFrame = notifier.callFrame;
	auto *savedPointer = vm.pointerVariable;
	const auto savedPointerClass = vm.pointerClassId;
	const auto savedState = vm.state;
	const size_t savedTop = vm.stackAllocator.getTop();
	const uint32_t baseIndex = vm.callFrames.getSize();
	const uint32_t baseStack = vm.stack.getSize();
	const size_t baseHandlers = vm.data.allHandlers.size();
	const size_t baseFinally = vm.data.allFinallyStates.size();

	size_t baseTop = 0;
	if (nested) {
		auto *caller = vm.callFrames.top()->func;
		baseTop = savedTop + std::max(caller->maxDeclaration, caller->argSize);
	}
	// Frames left by earlier calls would otherwise leak into the stack trace
	for (uint32_t i = baseIndex; i < vm.callFrames.getMaxSize(); ++i) {
		vm.callFrames.objects[i].exception = nullptr;
	}
	auto *base = vm.callFrames.push();
	base->func = &hostFunction;
	base->i = 0;
	base->fromStackAllocator = static_cast<uint32_t>(baseTop);
	base->startStackCount = baseStack;
	base->handlerIndex = static_cast<uint32_t>(baseHandlers);
	base->savedPointerVariable = nullptr;
	base->savedPointerClassId = 0;
	notifier.callFrame = base;
	vm.pointerVariable = nullptr;
	vm.pointerClassId = 0;
	vm.stackAllocator.setTop(baseTop);
	vm.state = VMState::RUNNING;
	if (!nested) {
		vm.resetLimits();
	}

	const Parameter *parameter = nullptr;
	uint32_t parameterOffset = 0;
	if (function->id < parserContext.functionInfo.size() &&
	    parserContext.functionInfo[function->id]) {
		parameter = parserContext.functionInfo[function->id]->parameter;
		// The parser lists what the source declares, the VM also counts captures
		if (parameter && parameter->parameters.size() == function->argSize) {
			parameterOffset = captured;
		} else if (parameter && parameter->parameters.size() != expectedCount) {
			parameter = nullptr;
		}
	}

	HostCallResult result;
	std::string nativeError;
	bool nativeFailure = false;
	// An error raised by the host itself, passed on once the VM is clean again
	std::exception_ptr hostError;
	{
		ExecutionScope scope(*this);
		try {
			for (uint32_t i = 0; i < argumentCount; ++i) {
				auto *value = argument(notifier, i, function->args[captured + i]);
				if (base->exception) {
					if (!vm.isFatalException) {
						result = invalidCall("Argument " + std::to_string(i + 1) +
						                     " of '" + name + "': " +
						                     exceptionText(base->exception));
					}
					break;
				}
				if (!value) {
					value = DefaultClass::nullObject;
				}
				value->retain();
				vm.stack.push(value);
				if (value == DefaultClass::nullObject &&
				    !(parameter &&
				      parameter->parameters[parameterOffset + i]->nullable)) {
					result = invalidCall("Argument " + std::to_string(i + 1) +
					                     " of '" + name + "' must not be null");
					break;
				}
			}
		} catch (...) {
			hostError = std::current_exception();
		}

		if (result && !hostError && !base->exception) {
			try {
				closure ? vm.callFunctionObject(closure) : vm.callFunction(function);
			} catch (const std::exception &e) {
				nativeFailure = true;
				nativeError = e.what();
			}
			if (!nativeFailure && vm.state == VMState::WAITING) {
				nativeFailure = true;
				nativeError = "Waiting for input is not supported in a host call";
			}
			notifier.callFrame = base;
			if (!nativeFailure && !base->exception) {
				AObject *value = nullptr;
				if (function->returnId != DefaultClass::voidClassId &&
				    vm.stack.getSize() > baseStack) {
					value = vm.stack.pop();
					if (!value) {
						value = DefaultClass::nullObject;
					}
				}
				try {
					onReturn(notifier, value);
				} catch (...) {
					hostError = std::current_exception();
				}
				vm.data.manager.release(value);
			}
		}
	}

	auto *exception = base->exception;
	const bool fatal = nativeFailure || vm.isFatalException;
	if (nativeFailure) {
		ExceptionInfo info;
		info.message = nativeError;
		info.type = "VMException";
		result.info = std::move(info);
	} else if (exception && result) {
		result.info = vm.getExceptionInfo(baseIndex);
	}
	if (result.info) {
		result.status = HostCallResult::Status::EXCEPTION;
		result.error = result.info->message;
	}

	if (nativeFailure) {
		// The interpreter stopped half way, so nothing above the base frame can be
		// trusted. The whole program is discarded, which frees these objects
		vm.stack.index = baseStack;
		vm.stackAllocator.forget(baseTop);
	} else {
		while (vm.stack.getSize() > baseStack) {
			vm.data.manager.release(vm.stack.pop());
		}
	}
	for (uint32_t i = baseIndex; i < vm.callFrames.getMaxSize(); ++i) {
		vm.callFrames.objects[i].exception = nullptr;
	}
	auto &handlers = vm.data.allHandlers;
	handlers.erase(handlers.begin() + baseHandlers, handlers.end());
	auto &finallyStates = vm.data.allFinallyStates;
	while (finallyStates.size() > baseFinally) {
		if (!nativeFailure) {
			vm.data.manager.release(finallyStates.back().savedObj);
		}
		finallyStates.pop_back();
	}
	vm.callFrames.index = baseIndex;
	vm.stackAllocator.setTop(savedTop);
	vm.pointerVariable = savedPointer;
	vm.pointerClassId = savedPointerClass;
	vm.state = savedState;
	notifier.callFrame = savedFrame;

	if (nested) {
		if (exception) {
			vm.data.manager.release(exception);
		}
		if (closure && !nativeFailure) {
			vm.data.manager.release(closure);
		}
		if (fatal && !savedFrame->exception) {
			// A limit stops the outer program too, whatever the host does next
			notifier.throwFatalException(result.error);
		}
	} else {
		if (result.info) {
			setException(result.info);
		}
		if (fatal) {
			discardProgram();
		} else {
			if (exception) {
				vm.data.manager.release(exception);
			}
			if (closure) {
				vm.data.manager.release(closure);
			}
		}
	}
	if (hostError) {
		std::rethrow_exception(hostError);
	}
	return result;
}

} // namespace Autolang

#endif
