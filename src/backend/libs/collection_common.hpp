#ifndef LIBS_COLLECTION_COMMON_HPP
#define LIBS_COLLECTION_COMMON_HPP

#include "backend/vm/ANotifier.hpp"
#include "shared/AObject.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/Type.hpp"
#include <cstring>
#include <type_traits>

namespace Autolang {
namespace Libs {
namespace collection {

struct ObjStringHashable {
	inline size_t operator()(const AObject *s) const {
		uint64_t h = 14695981039346656037ULL;
		for (size_t i = 0; i < s->str->size; ++i) {
			h ^= static_cast<unsigned char>(s->str->data[i]);
			h *= 1099511628211ULL;
		}
		return static_cast<size_t>(h);
	}
};

struct ObjStringEqualable {
	inline bool operator()(const AObject *a, const AObject *b) const {
		return a->str->size == b->str->size &&
		       memcmp(a->str->data, b->str->data, a->str->size) == 0;
	}
};

inline bool isNullOrMissingNativeData(AObject **args, size_t argSize) {
	return argSize == 0 || !args[0] ||
	       args[0]->type == DefaultClass::nullClassId || !args[0]->data ||
	       !args[0]->data->data;
}

inline ClassId getFirstGenericType(ANotifier &notifier, ClassId classId) {
	if (classId < notifier.vm->data.classes.size()) {
		auto clazz = notifier.vm->data.classes[classId];
		if (clazz && clazz->genericType.size > 0) {
			return notifier.vm->data.allGenericType[clazz->genericType.offset];
		}
	}
	return DefaultClass::anyClassId;
}

inline ClassId findMapEntryOrPairClassId(ANotifier &notifier,
                                         ClassId returnId,
                                         bool checkGenericArg) {
	if (checkGenericArg) {
		ClassId argId = getFirstGenericType(notifier, returnId);
		if (argId != DefaultClass::anyClassId) {
			return argId;
		}
	}
	for (ClassId c = 0; c < notifier.vm->data.classes.size(); ++c) {
		auto clazz = notifier.vm->data.classes[c];
		if (clazz) {
			auto name = clazz->getName(notifier.vm->data);
			if (name == "MapEntry" || name.rfind("MapEntry<", 0) == 0 ||
			    name == "Pair" || name.rfind("Pair<", 0) == 0) {
				return c;
			}
		}
	}
	return DefaultClass::nullClassId;
}

inline AObject *unboxIfPrimitive(ANotifier &notifier, AObject *value) {
	if (!value)
		return notifier.getNullObject();
	switch (value->type) {
		case DefaultClass::intClassId:
			return notifier.createInt(value->i);
		case DefaultClass::floatClassId:
			return notifier.createFloat(value->f);
		default:
			return value;
	}
}

template <typename KeyT>
inline AObject *makeTemporaryKeyObject(ANotifier &notifier, const KeyT &key) {
	if constexpr (std::is_same_v<std::decay_t<KeyT>, int64_t>) {
		return notifier.createInt(key);
	} else if constexpr (std::is_same_v<std::decay_t<KeyT>, double>) {
		return notifier.createFloat(key);
	} else {
		return key;
	}
}

template <typename KeyT, typename Fn>
inline auto withKeyObject(ANotifier &notifier, const KeyT &key, Fn &&fn) {
	if constexpr (std::is_same_v<std::decay_t<KeyT>, AObject *>) {
		return fn(key);
	} else {
		AObject *keyObj = makeTemporaryKeyObject(notifier, key);
		keyObj->retain();
		auto res = fn(keyObj);
		notifier.release(keyObj);
		return res;
	}
}

inline bool validateTypedKey(ANotifier &notifier, ClassId expectedType,
                             AObject *key, const char *opName,
                             const char *roleName) {
	switch (expectedType) {
		case DefaultClass::intClassId:
			if (key->type != DefaultClass::intClassId) {
				notifier.throwException(std::string(opName) + ": " + roleName +
				                        " must be Int, got " +
				                        notifier.getClassName(key->type));
				return false;
			}
			return true;
		case DefaultClass::floatClassId:
			if (key->type != DefaultClass::floatClassId) {
				notifier.throwException(std::string(opName) + ": " + roleName +
				                        " must be Float, got " +
				                        notifier.getClassName(key->type));
				return false;
			}
			return true;
		case DefaultClass::stringClassId:
			if (key->type != DefaultClass::stringClassId) {
				notifier.throwException(std::string(opName) + ": " + roleName +
				                        " must be String, got " +
				                        notifier.getClassName(key->type));
				return false;
			}
			return true;
		default:
			return true;
	}
}

template <typename MapT>
inline auto extractKey(AObject *key) {
	if constexpr (std::is_same_v<typename MapT::key_type, int64_t>) {
		return key->i;
	} else if constexpr (std::is_same_v<typename MapT::key_type, double>) {
		return key->f;
	} else {
		return key;
	}
}

} // namespace collection
} // namespace Libs
} // namespace Autolang

#endif
