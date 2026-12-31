#ifndef JS_FUNCTION_HPP
#define JS_FUNCTION_HPP

#include "DefaultClass.hpp"
#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/AObject.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/NativeBindingCommon.hpp"
#include "shared/Type.hpp"
#include <cmath>
#include <emscripten.h>
#include <emscripten/bind.h>
#include <stdexcept>

using namespace emscripten;
using namespace Autolang::Libs::set;
using namespace Autolang::Libs::map;

namespace Autolang {

inline emscripten::val aobjectToJs(ANotifier &notifier, AObject *obj);
inline AObject *jsValueToAObject(ANotifier &notifier, const val &value,
                                 ClassId elemClassId);
inline AObject *jsSetToAObject(ANotifier &notifier, const val &jsSet,
                               ClassId setClassId, ClassId elemClassId,
                               bool elemNullable);
inline AObject *jsArrayToAObject(ANotifier &notifier, const val &jsArray,
                                 ClassId arrayClassId, ClassId elemClassId,
                                 bool elemNullable);

// Turns a function object into something JS can call. Set by the module,
// returns undefined when the program is not kept alive
inline emscripten::val (*jsFunctionExporter)(ANotifier &notifier, AObject *obj) = nullptr;

inline emscripten::val aobjectSetToJS(ANotifier &notifier, AObject *obj) {
	using namespace emscripten;

	val arr = val::array();

	auto unorderedSetData = static_cast<AUnorderedSet *>(obj->data->data);
	int idx = 0;

	switch (unorderedSetData->type) {

		case DefaultClass::intClassId: {
			auto set = static_cast<IntHashSet *>(unorderedSetData->data);
			for (int64_t v : *set) {
				arr.set(idx++, static_cast<double>(v));
			}
			break;
		}

		case DefaultClass::floatClassId: {
			auto set = static_cast<FloatHashSet *>(unorderedSetData->data);
			for (double v : *set) {
				arr.set(idx++, v);
			}
			break;
		}

		case DefaultClass::stringClassId: {
			auto set = static_cast<StringHashSet *>(unorderedSetData->data);
			for (AObject *v : *set) {
				arr.set(idx++, std::string(v->str->data, v->str->size));
			}
			break;
		}

		default: {
			auto set = static_cast<ObjectHashSet *>(unorderedSetData->data);
			for (AObject *v : *set) {
				arr.set(idx++, aobjectToJs(notifier, v));
			}
			break;
		}
	}

	return val::global("Set").new_(arr);
}

inline emscripten::val aobjectMapToJS(ANotifier &notifier, AObject *obj) {
	using namespace emscripten;

	val entries = val::array();
	int idx = 0;

	auto hashMapData = static_cast<AHashMap *>(obj->data->data);

	switch (hashMapData->type) {

		case DefaultClass::intClassId: {
			auto map = static_cast<IntHashMap *>(hashMapData->data);
			for (auto &[k, v] : *map) {
				val pair = val::array();
				pair.set(0, static_cast<double>(k));
				pair.set(1, aobjectToJs(notifier, v));
				entries.set(idx++, pair);
			}
			break;
		}

		case DefaultClass::floatClassId: {
			auto map = static_cast<FloatHashMap *>(hashMapData->data);
			for (auto &[k, v] : *map) {
				val pair = val::array();
				pair.set(0, k);
				pair.set(1, aobjectToJs(notifier, v));
				entries.set(idx++, pair);
			}
			break;
		}

		case DefaultClass::stringClassId: {
			auto map = static_cast<StringHashMap *>(hashMapData->data);
			for (auto &[k, v] : *map) {
				val pair = val::array();
				pair.set(0, std::string(k->str->data, k->str->size));
				pair.set(1, aobjectToJs(notifier, v));
				entries.set(idx++, pair);
			}
			break;
		}

		default: {
			auto map = static_cast<ObjectHashMap *>(hashMapData->data);
			for (auto &[k, v] : *map) {
				val pair = val::array();
				pair.set(0, aobjectToJs(notifier, k));
				pair.set(1, aobjectToJs(notifier, v));
				entries.set(idx++, pair);
			}
			break;
		}
	}

	return val::global("Map").new_(entries);
}

inline val aobjectToJs(ANotifier &notifier, AObject *obj) {
	if (!obj)
		return val::null();

	switch (obj->type) {
		case DefaultClass::intClassId: {
			// Preserve full 64-bit integer precision outside JS Number safe range.
			static constexpr int64_t kMaxSafeInt = 9007199254740991LL;
			static constexpr int64_t kMinSafeInt = -9007199254740991LL;
			if (obj->i > kMaxSafeInt || obj->i < kMinSafeInt) {
				return val::global("BigInt")(std::to_string(obj->i));
			}
			return val(static_cast<double>(obj->i));
		}
		case DefaultClass::floatClassId: {
			return val(obj->f);
		}
		case DefaultClass::stringClassId: {
			return val(std::string(obj->str->data, obj->str->size));
		}
		case DefaultClass::boolClassId: {
			return val((bool)obj->b);
		}
		case DefaultClass::nullClassId: {
			return val::null();
		}
		case DefaultClass::functionClassId: {
			if (jsFunctionExporter) {
				val exported = jsFunctionExporter(notifier, obj);
				if (!exported.isUndefined()) {
					return exported;
				}
			}
			notifier.throwException(
			    "Unsupported JS conversion: Cannot cast Function to JS Object");
			return val::undefined();
		}
		case DefaultClass::bytesClassId: {
			if (obj->bytes->size == 0) {
				return val::global("Uint8Array").new_();
			}
			val view = emscripten::val(emscripten::typed_memory_view(
			    obj->bytes->size, obj->bytes->data));
			return val::global("Uint8Array").new_(view);
		}
#ifdef __EMSCRIPTEN__
		case DefaultClass::jsObjectClassId: {
			return *obj->jsObject;
		}
#endif
		case DefaultClass::jsonClassId: {
			if (!obj->json)
				return val::null();
			std::string dumpStr = obj->json->dump(-1);
			return val::global("JSON").call<val>("parse", dumpStr);
		}
		default: {
			if (obj->flags & AObject::Flags::OBJ_IS_ARRAY) {
				val arr = val::array();
				auto array = obj->array;
				switch (array->key) {
					case DefaultClass::intClassId:
						for (size_t i = 0; i < array->size; ++i) {
							arr.call<void>("push", static_cast<double>(array->intData[i]));
						}
						break;
					case DefaultClass::floatClassId:
						for (size_t i = 0; i < array->size; ++i) {
							arr.call<void>("push", array->floatData[i]);
						}
						break;
					default:
						for (size_t i = 0; i < array->size; ++i) {
							arr.call<void>(
							    "push",
							    aobjectToJs(notifier, array->objData[i]));
							if (notifier.hasException())
								return val::undefined();
						}
						break;
				}
				return arr;
			}
			if (obj->flags & AObject::Flags::OBJ_IS_SET) {
				return aobjectSetToJS(notifier, obj);
			}
			if (obj->flags & AObject::Flags::OBJ_IS_MAP) {
				return aobjectMapToJS(notifier, obj);
			}
#ifdef __EMSCRIPTEN__
			if (obj->flags & AObject::Flags::OBJ_IS_JS_OBJECT) {
				return *obj->jsObject;
			}
#endif

			auto clazz = notifier.vm->data.classes[obj->type];

			if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
				for (const auto &[entryName, constId] : clazz->enumEntries) {
					if (constId < notifier.vm->data.constPool.size() &&
					    notifier.vm->data.constPool[constId] == obj) {
						return val(std::string(entryName));
					}
				}
				notifier.throwException(
				    "Unsupported JS conversion: Cannot resolve Enum member name "
				    "(type: '" +
				    notifier.getClassName(obj->type) + "')");
				return val::undefined();
			}

			val jsObj = val::object();

			for (const auto &[memberName, memberPos] : clazz->memberMap) {
				AObject *memberVal = obj->member->data[memberPos];
				jsObj.set(std::string(memberName), aobjectToJs(notifier, memberVal));

				if (notifier.hasException()) {
					return val::undefined();
				}
			}
			return jsObj;
		}
	}
}

inline AObject *jsArrayToAObject(ANotifier &notifier, const val &jsArray,
                                 ClassId arrayClassId, ClassId elemClassId,
                                 bool elemNullable) {
	if (!jsArray.instanceof(val::global("Array"))) {
		notifier.throwException(
		    "Expected JS Array (got " +
		    (jsArray.isNull()
		         ? std::string("null")
		         : (jsArray.isUndefined()
		                ? std::string("undefined")
		                : jsArray.typeOf().as<std::string>())) +
		    " for target type '" + notifier.getClassName(arrayClassId) + "')");
		return nullptr;
	}

	unsigned len = jsArray["length"].as<unsigned>();

	ClassId storageKey = elemNullable ? DefaultClass::anyClassId : elemClassId;
	AObject *newArr = notifier.createArray(arrayClassId, storageKey);

	for (unsigned i = 0; i < len; ++i) {
		val item = jsArray[i];
		AObject *elem = jsValueToAObject(notifier, item, elemClassId);

		if (notifier.hasException()) {
			notifier.release(newArr);
			return nullptr;
		}

		if (elem == DefaultClass::nullObject && !elemNullable) {
			notifier.throwException(
			    "Array element cannot be null (element type is non-nullable: '" +
			    notifier.getClassName(elemClassId) + "' at index " +
			    std::to_string(i) + ")");
			notifier.release(newArr);
			return nullptr;
		}

		notifier.arrayAdd(newArr, elem);
	}

	return newArr;
}

inline AObject *jsSetToAObject(ANotifier &notifier, const val &jsSet,
                               ClassId setClassId, ClassId elemClassId,
                               bool elemNullable) {
	if (!jsSet.instanceof(val::global("Set"))) {
		notifier.throwException(
		    "Expected JS Set (got " +
		    (jsSet.isNull()
		         ? std::string("null")
		         : (jsSet.isUndefined()
		                ? std::string("undefined")
		                : jsSet.typeOf().as<std::string>())) +
		    " for target type '" + notifier.getClassName(setClassId) + "')");
		return nullptr;
	}

	ClassId storageKeyId =
	    elemNullable ? DefaultClass::anyClassId : elemClassId;

	AObject *newSet =
	    Autolang::Libs::set::constructor(notifier, setClassId, storageKeyId);
	auto unorderedSetData = static_cast<AUnorderedSet *>(newSet->data->data);

	val iterator = jsSet.call<val>("values");
	val next = iterator.call<val>("next");

	while (!next["done"].as<bool>()) {
		val item = next["value"];
		AObject *elem = jsValueToAObject(notifier, item, elemClassId);

		if (notifier.hasException()) {
			notifier.release(newSet);
			return nullptr;
		}

		if (elem == DefaultClass::nullObject && !elemNullable) {
			// Null, Bool value won't never be changed although call retain() or
			// release()
			notifier.throwException(
			    "Set element cannot be null (element type is non-nullable: '" +
			    notifier.getClassName(elemClassId) + "')");
			notifier.release(newSet);
			return nullptr;
		}

		switch (storageKeyId) {
			case DefaultClass::intClassId: {
				auto set = static_cast<IntHashSet *>(unorderedSetData->data);
				set->insert(elem->i);
				notifier.release(elem);
				break;
			}
			case DefaultClass::floatClassId: {
				auto set = static_cast<FloatHashSet *>(unorderedSetData->data);
				set->insert(elem->f);
				notifier.release(elem);
				break;
			}
			case DefaultClass::stringClassId: {
				auto set = static_cast<StringHashSet *>(unorderedSetData->data);
				set->insert(elem);
				elem->retain();
				break;
			}
			default: {
				auto obj = static_cast<ObjectHashSet *>(unorderedSetData->data);
				obj->insert(elem); // HashSet won't never call retain()
				elem->retain();
				break;
			}
		}
		next = iterator.call<val>("next");
	}

	return newSet;
}

inline AObject *jsMapToAObject(ANotifier &notifier, const val &jsMap,
                               ClassId mapClassId, ClassId keyClassId,
                               bool keyNullable, ClassId valueClassId,
                               bool valueNullable) {
	if (!jsMap.instanceof(val::global("Map"))) {
		notifier.throwException(
		    "Expected JS Map (got " +
		    (jsMap.isNull()
		         ? std::string("null")
		         : (jsMap.isUndefined()
		                ? std::string("undefined")
		                : jsMap.typeOf().as<std::string>())) +
		    " for target type '" + notifier.getClassName(mapClassId) + "')");
		return nullptr;
	}

	ClassId storageKeyId = keyNullable ? DefaultClass::anyClassId : keyClassId;

	AObject *newMap =
	    Autolang::Libs::map::constructor(notifier, mapClassId, storageKeyId);
	auto hashMapData = static_cast<AHashMap *>(newMap->data->data);

	val iterator = jsMap.call<val>("entries");
	val next = iterator.call<val>("next");

	while (!next["done"].as<bool>()) {
		val entry = next["value"];
		val jsKey = entry[0];
		val jsVal = entry[1];

		AObject *keyObj = jsValueToAObject(notifier, jsKey, keyClassId);
		if (notifier.hasException()) {
			notifier.release(newMap);
			return nullptr;
		}

		if (keyObj == DefaultClass::nullObject && !keyNullable) {
			notifier.throwException(
			    "Map key cannot be null (key type is non-nullable: '" +
			    notifier.getClassName(keyClassId) + "')");
			notifier.release(newMap);
			return nullptr;
		}

		AObject *valObj = jsValueToAObject(notifier, jsVal, valueClassId);
		if (notifier.hasException()) {
			notifier.release(keyObj);
			notifier.release(newMap);
			return nullptr;
		}

		if (valObj == DefaultClass::nullObject && !valueNullable) {
			notifier.throwException(
			    "Map value cannot be null (value type is non-nullable: '" +
			    notifier.getClassName(valueClassId) + "')");
			notifier.release(keyObj);
			notifier.release(newMap);
			return nullptr;
		}

		switch (storageKeyId) {
			case DefaultClass::intClassId: {
				auto map = static_cast<IntHashMap *>(hashMapData->data);
				(*map)[keyObj->i] = valObj;
				valObj->retain();
				notifier.release(keyObj);
				break;
			}
			case DefaultClass::floatClassId: {
				auto map = static_cast<FloatHashMap *>(hashMapData->data);
				(*map)[keyObj->f] = valObj;
				valObj->retain();
				notifier.release(keyObj);
				break;
			}
			case DefaultClass::stringClassId: {
				auto map = static_cast<StringHashMap *>(hashMapData->data);
				(*map)[keyObj] = valObj;
				keyObj->retain();
				valObj->retain();
				break;
			}
			default: {
				auto map = static_cast<ObjectHashMap *>(hashMapData->data);
				(*map)[keyObj] = valObj;
				keyObj->retain();
				valObj->retain();
				break;
			}
		}

		next = iterator.call<val>("next");
	}

	return newMap;
}

inline AObject *jsObjectToAObject(ANotifier &notifier, const val &jsObj,
                                  ClassId classId) {
	if (jsObj.isNull() || jsObj.isUndefined() ||
	    jsObj.typeOf().as<std::string>() != "object") {
		notifier.throwException(
		    "Expected JS Object (got " +
		    (jsObj.isNull()
		         ? std::string("null")
		         : (jsObj.isUndefined()
		                ? std::string("undefined")
		                : jsObj.typeOf().as<std::string>())) +
		    " for target type '" + notifier.getClassName(classId) + "')");
		return nullptr;
	}

	auto clazz = notifier.vm->data.classes[classId];
	auto newObj = notifier.createMemberObject(classId, clazz->memberMap.size());
	ClassId *memberId = notifier.vm->data.getMemberRef(clazz->memberIdOffset);
	size_t nullableOffset = clazz->memberIdOffset;

	for (const auto &[memberName, memberPos] : clazz->memberMap) {
		ClassId memberClassId = memberId[memberPos];
		bool isNullable =
		    notifier.vm->data.allMemberNullable[nullableOffset + memberPos];

		std::string memberStr(memberName);
		val fieldVal = jsObj[memberStr];

		if (fieldVal.isUndefined() || fieldVal.isNull()) {
			if (isNullable) {
				newObj->member->data[memberPos] = notifier.createNull();
			} else {
				notifier.throwException(
				    "JS Object missing required non-nullable field: " +
				    memberStr + " (in class '" +
				    notifier.getClassName(classId) + "', expected '" +
				    notifier.getClassName(memberClassId) + "')");
				notifier.release(newObj);
				return nullptr;
			}
		} else {
			AObject *val = jsValueToAObject(notifier, fieldVal, memberClassId);

			if (notifier.hasException() || !val) {
				notifier.release(newObj);
				return nullptr;
			}

			if (val == DefaultClass::nullObject && !isNullable) {
				notifier.throwException(
				    "JS Object field cannot be null (field is non-nullable): " +
				    std::string(memberName) + " (in class '" +
				    notifier.getClassName(classId) + "', expected '" +
				    notifier.getClassName(memberClassId) + "')");
				notifier.release(newObj);
				return nullptr;
			}

			val->retain();
			newObj->member->data[memberPos] = val;
		}
	}
	return newObj;
}

inline AObject *jsObjectToJson(ANotifier &notifier, const val &jsObj) {
	if (jsObj.isNull() || jsObj.isUndefined()) {
		auto newObj = notifier.createObject(DefaultClass::jsonClassId);
		newObj->json = new nlohmann::json(nullptr);
		return newObj;
	}

	val JSON = val::global("JSON");
	val jsonStringVal = JSON.call<val>("stringify", jsObj);

	if (jsonStringVal.isUndefined()) {
		notifier.throwException(
		    "Cannot stringify JS Object to JSON (got JS type '" +
		    jsObj.typeOf().as<std::string>() + "')");
		return nullptr;
	}

	std::string jsonStr = jsonStringVal.as<std::string>();

	try {
		auto parsed = new nlohmann::json(nlohmann::json::parse(jsonStr));
		auto newObj = notifier.createObject(DefaultClass::jsonClassId);
		newObj->json = parsed;
		return newObj;
	} catch (const nlohmann::json::exception &e) {
		notifier.throwException(
		    std::string("JSON Parse Error from JS Object: ") + e.what());
		return nullptr;
	}
}

inline AObject *jsValueToAObject(ANotifier &notifier, const val &value,
                                 ClassId elemClassId) {
	if (value.isNull() || value.isUndefined()) {
		return DefaultClass::nullObject;
	}

	switch (elemClassId) {
		case DefaultClass::intClassId: {
			if (value.typeOf().as<std::string>() == "bigint") {
				std::string raw = value.call<std::string>("toString");
				try {
					size_t idx = 0;
					long long parsed = std::stoll(raw, &idx, 10);
					if (idx != raw.size()) {
						throw std::invalid_argument("trailing characters");
					}
					return notifier.createInt(static_cast<int64_t>(parsed));
				} catch (...) {
					notifier.throwException(
					    "Expected Int64 in range but BigInt overflows (value: " +
					    raw + ")");
					return nullptr;
				}
			}
			if (!value.isNumber()) {
				notifier.throwException(
				    "Expected Int (number or bigint) (got JS type '" +
				    value.typeOf().as<std::string>() + "')");
				return nullptr;
			}
			double v = value.as<double>();
			if (!std::isfinite(v) || std::floor(v) != v) {
				notifier.throwException(
				    "Expected Int but got non-integer Float (value: " +
				    std::to_string(v) + ")");
				return nullptr;
			}
			static constexpr double kMaxSafeDouble = 9007199254740991.0;
			if (v > kMaxSafeDouble || v < -kMaxSafeDouble) {
				notifier.throwException(
				    "JS number exceeds safe integer precision for Int64; pass a BigInt instead");
				return nullptr;
			}
			return notifier.createInt(static_cast<int64_t>(v));
		}
		case DefaultClass::floatClassId: {
			if (!value.isNumber()) {
				notifier.throwException(
				    "Expected Float (number) (got JS type '" +
				    value.typeOf().as<std::string>() + "')");
				return nullptr;
			}
			return notifier.createFloat(value.as<double>());
		}
		case DefaultClass::stringClassId: {
			if (!value.isString()) {
				notifier.throwException(
				    "Expected String (got JS type '" +
				    value.typeOf().as<std::string>() + "')");
				return nullptr;
			}
			return notifier.createString(value.as<std::string>());
		}
		case DefaultClass::boolClassId: {
			if (!(value.isTrue() || value.isFalse())) {
				notifier.throwException(
				    "Expected Bool (got JS type '" +
				    value.typeOf().as<std::string>() + "')");
				return nullptr;
			}
			return notifier.createBool(value.as<bool>());
		}
		case DefaultClass::jsonClassId: {
			return jsObjectToJson(notifier, value);
		}
		case DefaultClass::nullClassId: {
			notifier.throwException(
			    "Expected null (got JS type '" +
			    value.typeOf().as<std::string>() + "')");
			return nullptr;
		}
		case DefaultClass::functionClassId:
		case DefaultClass::anyClassId: {
			notifier.throwException(
			    "Unsupported Js Object to '" +
			    notifier.getClassName(elemClassId) + "' (got JS type '" +
			    value.typeOf().as<std::string>() + "')");
			return nullptr;
		}
		case DefaultClass::bytesClassId: {
			if (!value.instanceof(val::global("Uint8Array"))) {
				notifier.throwException(
				    "Expected Uint8Array (got JS type '" +
				    value.typeOf().as<std::string>() + "')");
				return nullptr;
			}

			size_t size = value["length"].as<size_t>();
			AObject *bytesObj = notifier.createBytes(size);

			if (size > 0) {
				val heap = val::module_property("HEAPU8");
				heap.call<void>(
				    "set", value,
				    val(reinterpret_cast<uintptr_t>(bytesObj->bytes->data)));
				bytesObj->bytes->size = size;
			}

			return bytesObj;
		}
		default: {
			auto clazz = notifier.vm->data.classes[elemClassId];
			if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
				if (!value.isString()) {
					notifier.throwException(
					    "Expected Enum member name string for '" +
					    notifier.getClassName(elemClassId) + "' (got JS type '" +
					    value.typeOf().as<std::string>() + "')");
					return nullptr;
				}
				std::string memberName = value.as<std::string>();
				std::string className = notifier.getClassName(elemClassId);
				const std::string prefix = className + ".";
				if (memberName.rfind(prefix, 0) == 0) {
					memberName = memberName.substr(prefix.size());
				}
				Offset constId = clazz->findEnumEntry(memberName);
				if (constId == UINT32_MAX || constId >= notifier.vm->data.constPool.size()) {
					notifier.throwException(
					    "Unknown Enum member '" + memberName + "' for '" +
					    className + "'");
					return nullptr;
				}
				return notifier.vm->data.constPool[constId];
			}

#ifdef __EMSCRIPTEN__
			if (clazz->classFlags & ClassFlags::CLASS_JS_OBJECT) {
				return notifier.getJsObject(elemClassId,
				                            new val(value));
			}
#endif
			switch (clazz->genericBaseClassId) {
				case DefaultClass::arrayClassId: {
					auto arg = NativeBinding::getSingleGenericArg(notifier,
					                                              elemClassId);
					return jsArrayToAObject(notifier, value, elemClassId,
					                        arg.classId, arg.nullable);
				}
				case DefaultClass::setClassId: {
					auto arg = NativeBinding::getSingleGenericArg(notifier,
					                                              elemClassId);
					return jsSetToAObject(notifier, value, elemClassId,
					                      arg.classId, arg.nullable);
				}
				case DefaultClass::mapClassId: {
					auto mapArgs = NativeBinding::getMapGenericArgs(notifier,
					                                                elemClassId);
					return jsMapToAObject(
					    notifier, value, elemClassId, mapArgs.key.classId,
					    mapArgs.key.nullable, mapArgs.value.classId,
					    mapArgs.value.nullable);
				}
				default: {
					return jsObjectToAObject(notifier, value, elemClassId);
					// notifier.throwException("Unsupported JS return type");
					// return nullptr;
				}
			}
			notifier.throwException(
			    "Unsupported Js Object to '" +
			    notifier.getClassName(elemClassId) + "' (got JS type '" +
			    value.typeOf().as<std::string>() + "')");
			return nullptr;
		}
	}
}

inline AObject *returnJsObjectToAObject(ANotifier &notifier, val value) {

	ClassId classId = notifier.callFrame->func->returnId;
	auto flags = notifier.callFrame->func->functionFlags;

	if (value.isUndefined()) {
		if (classId == DefaultClass::voidClassId) {
			return nullptr;
		}
		if (flags & FunctionFlags::FUNC_RETURN_NULLABLE) {
			return DefaultClass::nullObject;
		}
		notifier.throwException(
		    "JS function returned undefined (missing return?, expected '" +
		    notifier.getClassName(classId) + "')");
		return nullptr;
	}

	if (value.isNull()) {
		if (classId == DefaultClass::voidClassId) {
			notifier.throwException(
			    "Void function should not return a value (got null)");
			return nullptr;
		}
		return NativeBinding::handleNullNativeReturn(notifier, "null");
	}

	switch (classId) {

		case DefaultClass::voidClassId: {
			notifier.throwException(
			    "Void function should not return a value (got JS type '" +
			    value.typeOf().as<std::string>() + "')");
			return nullptr;
		}

		default: {
			return jsValueToAObject(notifier, value, classId);
		}
	}
}

// Calls a JS function, returns {success, value} or {success, error}. Defined in
// ANativeFunctionData.cpp: EM_JS functions must live in one .cpp file only
emscripten::val callAndAwaitJs(const val &func, const val &self, const val &args);

inline AObject *callJSFunction(val *jsFunction, NativeFuncInData) {
	val jsArgsArray = val::array();

	if (NativeBinding::isStaticNativeCall(notifier)) {
		for (size_t i = 0; i < argSize; ++i) {
			jsArgsArray.set(i, aobjectToJs(notifier, args[i]));
			if (notifier.hasException())
				return nullptr;
		}

		val jsUndefined = val::undefined();

		val response = callAndAwaitJs(*jsFunction, jsUndefined, jsArgsArray);

		if (!response["success"].as<bool>()) {
			notifier.throwException("JSException: " +
			                        response["error"].as<std::string>());
			return nullptr;
		}

		return returnJsObjectToAObject(notifier, response["value"]);
	}

	for (size_t i = 1; i < argSize; ++i) {
		jsArgsArray.set(i - 1, aobjectToJs(notifier, args[i]));
		if (notifier.hasException())
			return nullptr;
	}

	val jsThis = aobjectToJs(notifier, args[0]);
	if (notifier.hasException())
		return nullptr;

	val response = callAndAwaitJs(*jsFunction, jsThis, jsArgsArray);

	if (!response["success"].as<bool>()) {
		notifier.throwException("JSException: " +
		                        response["error"].as<std::string>());
		return nullptr;
	}

	return returnJsObjectToAObject(notifier, response["value"]);
}

} // namespace Autolang

#endif