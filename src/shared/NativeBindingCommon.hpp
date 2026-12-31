#ifndef NATIVE_BINDING_COMMON_HPP
#define NATIVE_BINDING_COMMON_HPP

#include "backend/vm/ANotifier.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/FunctionFlags.hpp"
#include "shared/Type.hpp"
#include <string>

namespace Autolang {
namespace NativeBinding {

struct GenericArgInfo {
	ClassId classId = DefaultClass::anyClassId;
	bool nullable = false;
};

struct MapGenericArgs {
	GenericArgInfo key;
	GenericArgInfo value;
};

inline GenericArgInfo getSingleGenericArg(ANotifier &notifier, ClassId classId) {
	auto clazz = notifier.vm->data.classes[classId];
	return {notifier.vm->data.allGenericType[clazz->genericType.offset],
	        notifier.vm->data.allGenericTypeNullable[clazz->genericType.offset]};
}

inline MapGenericArgs getMapGenericArgs(ANotifier &notifier, ClassId classId) {
	auto clazz = notifier.vm->data.classes[classId];
	auto offset = clazz->genericType.offset;
	return {{notifier.vm->data.allGenericType[offset],
	         notifier.vm->data.allGenericTypeNullable[offset]},
	        {notifier.vm->data.allGenericType[offset + 1],
	         notifier.vm->data.allGenericTypeNullable[offset + 1]}};
}

inline bool validateArgCount(ANotifier &notifier, size_t actual,
                             size_t expected, const char *contextName) {
	if (actual != expected) {
		notifier.throwException(
		    std::string(contextName) + ": expected " +
		    std::to_string(expected) + " argument(s), got " +
		    std::to_string(actual));
		return false;
	}
	return true;
}

inline AObject *handleNullNativeReturn(ANotifier &notifier,
                                       const char *nullValueLabel) {
	ClassId classId = notifier.callFrame->func->returnId;
	auto flags = notifier.callFrame->func->functionFlags;

	if (classId == DefaultClass::voidClassId) {
		return nullptr;
	}
	if (flags & FunctionFlags::FUNC_RETURN_NULLABLE) {
		return DefaultClass::nullObject;
	}
	notifier.throwException("Expected non-null value (got " +
	                        std::string(nullValueLabel) + ", expected '" +
	                        notifier.getClassName(classId) + "')");
	return nullptr;
}

inline bool validateNonNullElement(ANotifier &notifier, AObject *elem,
                                   ClassId elemClassId, bool elemNullable,
                                   const char *containerName, size_t index) {
	if (elem == DefaultClass::nullObject && !elemNullable) {
		notifier.throwException(
		    std::string(containerName) +
		    " element cannot be null (element type is non-nullable: '" +
		    notifier.getClassName(elemClassId) + "' at index " +
		    std::to_string(index) + ")");
		return false;
	}
	return true;
}

inline bool isStaticNativeCall(ANotifier &notifier) {
	return (notifier.callFrame->func->functionFlags &
	        FunctionFlags::FUNC_IS_STATIC) != 0;
}

} // namespace NativeBinding
} // namespace Autolang

#endif
