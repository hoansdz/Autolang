#ifndef ANOTIFIER_HPP
#define ANOTIFIER_HPP

#include "backend/libs/array.hpp"
#include "backend/vm/AVM.hpp"
#include <sstream>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/bind.h>
#elif __PYBIND11__
#include <pybind11/embed.h>
#endif

namespace Autolang {

class ANotifier {
  public:
	AVM *vm;
	CallFrame *callFrame;

	[[nodiscard]] inline AObject *createInt(int64_t value) {
		return vm->data.manager.createIntObject(value);
	}
	[[nodiscard]] inline AObject *createChar(AChar value) {
		return vm->data.manager.createCharObject(value);
	}
	[[nodiscard]] inline AObject *createFloat(double value) {
		return vm->data.manager.createFloatObject(value);
	}
	[[nodiscard]] inline AObject *createBool(bool value) {
		return vm->data.manager.createBoolObject(value);
	}
	[[nodiscard]] inline AObject *createNull() {
		return DefaultClass::nullObject;
	}
	template <typename T> [[nodiscard]] inline AObject *createString(T value) {
		return vm->data.manager.createString(value);
	}
	[[nodiscard]] inline AObject *createString(AString *value) {
		return vm->data.manager.createStringObject(value);
	}
	[[nodiscard]] inline AObject *getTrueObject() {
		return DefaultClass::trueObject;
	}
	[[nodiscard]] inline AObject *getFalseObject() {
		return DefaultClass::falseObject;
	}
	[[nodiscard]] inline AObject *getNullObject() {
		return DefaultClass::nullObject;
	}
	[[nodiscard]] inline AObject *
	createNativeData(ClassId classId, void *data,
	                 DestructorParameters destructor = nullptr) {
		auto obj =
		    vm->data.manager.get(classId, new ANativeData{data, destructor});
		return obj;
	}
	[[nodiscard]] inline AObject *createObject(ClassId classId) {
		auto obj = vm->data.manager.getEmptyObject();
		obj->type = classId;
		return obj;
	}
	[[nodiscard]] inline AObject *createBox(AObject *val) {
		auto obj = vm->data.manager.getEmptyObject();
		obj->flags = AObject::Flags::OBJ_IS_BOX;
		obj->type = DefaultClass::anyClassId;
		obj->boxedValue = val;
		if (val) val->retain();
		return obj;
	}
	[[nodiscard]] inline AObject *createBytes(uint32_t size) {
		return vm->data.manager.getBytes(size);
	}
#ifdef __EMSCRIPTEN__
	[[nodiscard]] inline AObject *getJsObject(ClassId classId,
	                                          emscripten::val *jsObject) {
		return vm->data.manager.getJsObject(classId, jsObject);
	}
#elif __PYBIND11__
	[[nodiscard]] inline AObject *getPyObject(ClassId classId,
	                                          pybind11::object *pyObject) {
		return vm->data.manager.getPyObject(classId, pyObject);
	}
#endif
	[[nodiscard]] inline AObject *getHostObject(ClassId classId,
	                                            uintptr_t handle) {
		return vm->data.manager.getHostObject(classId, handle);
	}
	[[nodiscard]] inline AObject *createMemberObject(uint32_t type,
	                                                 size_t memberCount) {
		auto obj = vm->data.manager.get(type, memberCount);
		return obj;
	}
	template <typename T>
	[[nodiscard]] inline AObject *createException(T message) {
		auto obj = vm->data.manager.get(DefaultClass::exceptionClassId, 1);
		auto str = createString(message);
		str->retain();
		obj->member->data[0] = str;
		return obj;
	}
	[[nodiscard]] inline AObject *
	createArray(ClassId classId, ClassId key = DefaultClass::anyClassId,
	            uint32_t initialCapacity = 0) {
		auto obj = vm->data.manager.createEmptyObject();
		obj->type = classId;
		obj->array = new AArray(key, initialCapacity);
		obj->flags |= AObject::Flags::OBJ_IS_ARRAY;
		if (initialCapacity > 0) {
			addManagedMemory(static_cast<int64_t>(initialCapacity) * 8);
		}
		return obj;
	}
	inline void arrayAdd(AObject *arr, AObject *obj) {
		auto array = arr->array;
		if (array->size == array->maxSize) {
			uint32_t oldMax = array->maxSize;
			size_t newMax =
			    (array->maxSize == 0) ? 1 : array->maxSize * 2;
			array->reallocate(newMax);
			addManagedMemory(
			    (static_cast<int64_t>(newMax) - static_cast<int64_t>(oldMax)) *
			    8);
		}

		switch (array->key) {
			case DefaultClass::intClassId: {
				array->intData[array->size++] =
				    (obj->type == DefaultClass::floatClassId)
				        ? static_cast<int64_t>(obj->f)
				        : obj->i;
				vm->data.manager.tryRelease(obj);
				break;
			}
			case DefaultClass::floatClassId: {
				array->floatData[array->size++] =
				    (obj->type == DefaultClass::intClassId)
				        ? static_cast<double>(obj->i)
			        : obj->f;
				vm->data.manager.tryRelease(obj);
				break;
			}
			default: {
				obj->retain();
				array->objData[array->size++] = obj;
				break;
			}
		}
	}
	inline size_t getArraySize(AObject *arr) { return arr->array->size; }
	inline bool hasException() {
		return vm->callFrames.index && vm->callFrames.top()->exception;
	}
	template <typename T> inline void throwException(T message) {
		callFrame->exception = createException(message);
		callFrame->exception->retain();
		if (vm && vm->terminationErrorCode == ErrorCode::None) {
			const bool inHostNative = callFrame && callFrame->func &&
			                          (callFrame->func->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE);
			vm->terminationErrorCode = inHostNative ? ErrorCode::NativeError : ErrorCode::RuntimeError;
		}
	}
	template <typename T> inline void throwException(ErrorCode code, T message) {
		if (vm && code != ErrorCode::None) {
			vm->terminationErrorCode = code;
		}
		callFrame->exception = createException(message);
		callFrame->exception->retain();
	}
	template <typename T> inline void throwFatalException(T message) {
		throwException(message);
		vm->isFatalException = true;
	}
	template <typename T> inline void throwFatalException(ErrorCode code, T message) {
		throwException(code, message);
		vm->isFatalException = true;
	}
	template <typename... Args>
	[[nodiscard]] inline AObject *callFunctionObject(AObject *funcObject,
	                                                 Args &&...args) {
		((std::forward<Args>(args)->retain(),
		  vm->stack.push(std::forward<Args>(args))),
		 ...);
		vm->callFunctionObject(funcObject);
		if (hasException()) {
			return nullptr;
		}
		if (funcObject->function->function->returnId ==
		    DefaultClass::voidClassId) {
			return nullptr;
		}
		return vm->stack.pop();
	}
	template <typename... Args>
	[[nodiscard]] inline AObject *callFunction(Function *func, Args &&...args) {
		((std::forward<Args>(args)->retain(),
		  vm->stack.push(std::forward<Args>(args))),
		 ...);
		vm->callFunction(func);
		if (hasException()) {
			return nullptr;
		}
		if (func->returnId == DefaultClass::voidClassId) {
			return nullptr;
		}
		return vm->stack.pop();
	}
	// Turns an owned reference (such as the result of callFunctionObject)
	// into the unowned one a native function returns
	static inline AObject *returnOwned(AObject *obj) {
		if (obj && !(obj->flags & AObject::Flags::OBJ_IS_CONST) &&
		    obj->refCount > 0)
			--obj->refCount;
		return obj;
	}
	inline std::string getClassName(ClassId classId) {
		return vm->data.classes[classId]->getName(vm->data);
	}
	inline std::string getMemberName(ClassId classId, uint32_t index) {
		auto clazz = vm->data.classes[classId];
		for (auto &[name, memberIndex] : clazz->memberMap) {
			if (memberIndex != index)
				continue;
			return std::string(name);
		}
		return "";
	}
	inline bool instanceof(AObject *obj, ClassId classId) {
		return obj->type == classId ||
		       vm->data.classes[obj->type]->inheritance.get(classId);
	}
	std::string toString(AObject *obj);
	inline void input(AObject *obj) { vm->input(obj); }
	inline void setMaxManagedMemory(size_t limit) {
		vm->data.manager.setMaxManagedMemory(limit);
	}
	inline size_t getMaxManagedMemory() const {
		return vm->data.manager.getMaxManagedMemory();
	}
	inline size_t getCurrentManagedMemory() const {
		return vm->data.manager.getCurrentManagedMemory();
	}
	inline void addManagedMemory(int64_t delta) {
		vm->data.manager.addManagedMemory(delta);
	}
	inline bool ensureManagedMemory(size_t extraBytes = 0) {
		return vm->data.manager.checkAndCollectIfNeeded(extraBytes);
	}
	static inline std::string formatMemorySize(double bytes) {
		constexpr double KB = 1024.0;
		constexpr double MB = 1024.0 * 1024.0;
		constexpr double GB = 1024.0 * 1024.0 * 1024.0;

		std::ostringstream ss;
		ss.precision(2);
		ss << std::fixed;

		if (bytes >= GB) {
			ss << (bytes / GB) << " GB";
		} else if (bytes >= MB) {
			ss << (bytes / MB) << " MB";
		} else if (bytes >= KB) {
			ss << (bytes / KB) << " KB";
		} else if (bytes == 1.0) {
			return "1 byte";
		} else {
			return std::to_string(static_cast<uint64_t>(bytes)) + " bytes";
		}

		return ss.str();
	}
	inline void throwMemoryLimitExceeded(int64_t projectedMemory = 0) {
		if (vm && vm->isCancellationRequested()) {
			vm->stopWithReason(TerminationReason::Cancelled, ErrorCode::Cancelled,
			                   "Execution cancelled");
			return;
		}
		if (vm && terminationReasonPriority(TerminationReason::MemoryLimitExceeded) >=
		              terminationReasonPriority(vm->terminationReason)) {
			vm->terminationReason = TerminationReason::MemoryLimitExceeded;
			vm->terminationErrorCode = ErrorCode::MemoryLimitExceeded;
			vm->terminationLimit = getMaxManagedMemory();
		}
		int64_t current = projectedMemory > 0
		                      ? static_cast<int64_t>(projectedMemory)
		                      : getCurrentManagedMemory();
		std::string msg =
		    "Memory limit exceeded: " + formatMemorySize(current) +
		    " used (max limit: " + formatMemorySize(getMaxManagedMemory()) +
		    ")";
		throwFatalException(ErrorCode::MemoryLimitExceeded, msg);
	}
	inline void release(AObject *obj) { vm->data.manager.release(obj); }
	ANotifier(AVM *vm) : vm(vm) {}
};

} // namespace Autolang

#endif