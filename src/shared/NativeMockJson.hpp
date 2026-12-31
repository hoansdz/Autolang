#ifndef AUTOLANG_NATIVE_MOCK_JSON_HPP
#define AUTOLANG_NATIVE_MOCK_JSON_HPP

#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/NativeBindingCommon.hpp"
#include "shared/NativeMock.hpp"
#include <third_party/nlohmann/json.hpp>

namespace Autolang {
namespace NativeMockJson {

inline AObject *jsonToAObject(ANotifier &notifier, const nlohmann::json &val,
                              ClassId expectedClassId, bool isNullable,
                              const std::string &fnName) {
	if (val.is_null()) {
		if (expectedClassId == DefaultClass::nullClassId || isNullable ||
		    expectedClassId == DefaultClass::anyClassId ||
		    expectedClassId == DefaultClass::jsonClassId) {
			if (expectedClassId == DefaultClass::jsonClassId) {
				auto *obj = notifier.createObject(DefaultClass::jsonClassId);
				obj->json = new nlohmann::json(nullptr);
				return obj;
			}
			return notifier.createNull();
		}
		notifier.throwException(
		    ErrorCode::DryRunInvalidMock,
		    "Invalid mock for '" + fnName + "': got null for non-nullable type '" +
		        notifier.getClassName(expectedClassId) + "'");
		return nullptr;
	}

	switch (expectedClassId) {
		case DefaultClass::intClassId:
			if (!val.is_number_integer() && !val.is_number_unsigned()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected Int");
				return nullptr;
			}
			return notifier.createInt(val.get<int64_t>());

		case DefaultClass::floatClassId:
			if (!val.is_number()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected Float");
				return nullptr;
			}
			return notifier.createFloat(val.get<double>());

		case DefaultClass::boolClassId:
			if (!val.is_boolean()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected Bool");
				return nullptr;
			}
			return notifier.createBool(val.get<bool>());

		case DefaultClass::stringClassId:
			if (!val.is_string()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected String");
				return nullptr;
			}
			return notifier.createString(val.get<std::string>());

		case DefaultClass::charClassId: {
			if (val.is_string()) {
				std::string s = val.get<std::string>();
				if (s.size() == 1) {
					return notifier.createChar(static_cast<AChar>(static_cast<unsigned char>(s[0])));
				}
			} else if (val.is_number_unsigned() || val.is_number_integer()) {
				return notifier.createChar(static_cast<AChar>(val.get<uint32_t>()));
			}
			notifier.throwException(
			    ErrorCode::DryRunInvalidMock,
			    "Invalid mock for '" + fnName + "': expected Char");
			return nullptr;
		}

		case DefaultClass::jsonClassId: {
			auto *obj = notifier.createObject(DefaultClass::jsonClassId);
			obj->json = new nlohmann::json(val);
			return obj;
		}

		case DefaultClass::voidClassId:
			notifier.throwException(
			    ErrorCode::DryRunInvalidMock,
			    "Invalid mock for '" + fnName + "': Void function cannot return a value");
			return nullptr;

		case DefaultClass::anyClassId: {
			if (val.is_boolean()) return notifier.createBool(val.get<bool>());
			if (val.is_number_integer()) return notifier.createInt(val.get<int64_t>());
			if (val.is_number_unsigned()) return notifier.createInt(static_cast<int64_t>(val.get<uint64_t>()));
			if (val.is_number_float()) return notifier.createFloat(val.get<double>());
			if (val.is_string()) return notifier.createString(val.get<std::string>());
			auto *obj = notifier.createObject(DefaultClass::jsonClassId);
			obj->json = new nlohmann::json(val);
			return obj;
		}

		default:
			break;
	}

	if (expectedClassId >= notifier.vm->data.classes.size() ||
	    !notifier.vm->data.classes[expectedClassId]) {
		notifier.throwException(
		    ErrorCode::DryRunInvalidMock,
		    "Invalid mock for '" + fnName + "': unresolved target class");
		return nullptr;
	}

	auto *clazz = notifier.vm->data.classes[expectedClassId];
	if (clazz->classFlags & ClassFlags::CLASS_HOST_OBJECT) {
		notifier.throwException(
		    ErrorCode::DryRunUnsupportedOperation,
		    "Cannot construct mock host object for '" + fnName + "' (type '" +
		        notifier.getClassName(expectedClassId) + "')");
		return nullptr;
	}
	if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
		if (!val.is_string()) {
			notifier.throwException(
			    ErrorCode::DryRunInvalidMock,
			    "Invalid mock for '" + fnName + "': expected Enum member name string for '" +
			        notifier.getClassName(expectedClassId) + "'");
			return nullptr;
		}
		std::string memberName = val.get<std::string>();
		std::string className = notifier.getClassName(expectedClassId);
		const std::string prefix = className + ".";
		if (memberName.rfind(prefix, 0) == 0) {
			memberName = memberName.substr(prefix.size());
		}
		Offset constId = clazz->findEnumEntry(memberName);
		if (constId == UINT32_MAX || constId >= notifier.vm->data.constPool.size()) {
			std::string valid;
			for (size_t idx = 0; idx < clazz->enumEntries.size(); ++idx) {
				if (idx > 0) valid += ", ";
				valid += clazz->enumEntries[idx].first;
			}
			notifier.throwException(
			    ErrorCode::DryRunInvalidMock,
			    "Invalid mock for '" + fnName + "': unknown Enum member '" + memberName +
			        "' for '" + className + "'" +
			        (valid.empty() ? std::string() : " (valid: " + valid + ")"));
			return nullptr;
		}
		return notifier.vm->data.constPool[constId];
	}

	switch (clazz->genericBaseClassId) {
		case DefaultClass::arrayClassId: {
			if (!val.is_array()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected Array");
				return nullptr;
			}
			auto arg = NativeBinding::getSingleGenericArg(notifier, expectedClassId);
			ClassId storageKey = arg.nullable ? DefaultClass::anyClassId : arg.classId;
			AObject *arr = notifier.createArray(expectedClassId, storageKey);
			if (!val.empty()) {
				arr->array->reallocate(static_cast<uint32_t>(val.size()));
				notifier.addManagedMemory(static_cast<int64_t>(val.size()) * 8);
			}
			for (const auto &item : val) {
				AObject *elem = jsonToAObject(notifier, item, arg.classId, arg.nullable, fnName);
				if (notifier.hasException() || !elem) {
					notifier.release(arr);
					return nullptr;
				}
				notifier.arrayAdd(arr, elem);
			}
			return arr;
		}

		case DefaultClass::setClassId: {
			if (!val.is_array()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected JSON array for Set");
				return nullptr;
			}
			auto arg = NativeBinding::getSingleGenericArg(notifier, expectedClassId);
			ClassId storageKey = arg.nullable ? DefaultClass::anyClassId : arg.classId;
			AObject *newSet = Libs::set::constructor(notifier, expectedClassId, storageKey);
			auto *setData = static_cast<Libs::set::AUnorderedSet *>(newSet->data->data);
			for (const auto &item : val) {
				AObject *elem = jsonToAObject(notifier, item, arg.classId, arg.nullable, fnName);
				if (notifier.hasException() || !elem) {
					notifier.release(newSet);
					return nullptr;
				}
				switch (storageKey) {
					case DefaultClass::intClassId:
						static_cast<Libs::set::IntHashSet *>(setData->data)->insert(elem->i);
						notifier.release(elem);
						break;
					case DefaultClass::floatClassId:
						static_cast<Libs::set::FloatHashSet *>(setData->data)->insert(elem->f);
						notifier.release(elem);
						break;
					case DefaultClass::stringClassId:
						static_cast<Libs::set::StringHashSet *>(setData->data)->insert(elem);
						elem->retain();
						break;
					default:
						static_cast<Libs::set::ObjectHashSet *>(setData->data)->insert(elem);
						elem->retain();
						break;
				}
			}
			return newSet;
		}

		case DefaultClass::mapClassId: {
			if (!val.is_object()) {
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': expected JSON object for Map");
				return nullptr;
			}
			auto mapArgs = NativeBinding::getMapGenericArgs(notifier, expectedClassId);
			ClassId storageKey = mapArgs.key.nullable ? DefaultClass::anyClassId : mapArgs.key.classId;
			AObject *newMap = Libs::map::constructor(notifier, expectedClassId, storageKey);
			auto *mapData = static_cast<Libs::map::AHashMap *>(newMap->data->data);
			for (auto it = val.begin(); it != val.end(); ++it) {
				nlohmann::json keyJson = it.key();
				if (mapArgs.key.classId == DefaultClass::intClassId) {
					try {
						keyJson = std::stoll(it.key());
					} catch (...) {
						notifier.release(newMap);
						notifier.throwException(
						    ErrorCode::DryRunInvalidMock,
						    "Invalid mock for '" + fnName + "': invalid integer Map key '" + it.key() + "'");
						return nullptr;
					}
				} else if (mapArgs.key.classId == DefaultClass::floatClassId) {
					try {
						keyJson = std::stod(it.key());
					} catch (...) {
						notifier.release(newMap);
						notifier.throwException(
						    ErrorCode::DryRunInvalidMock,
						    "Invalid mock for '" + fnName + "': invalid float Map key '" + it.key() + "'");
						return nullptr;
					}
				}
				AObject *kObj = jsonToAObject(notifier, keyJson, mapArgs.key.classId, mapArgs.key.nullable, fnName);
				if (notifier.hasException() || !kObj) {
					notifier.release(newMap);
					return nullptr;
				}
				AObject *vObj = jsonToAObject(notifier, it.value(), mapArgs.value.classId, mapArgs.value.nullable, fnName);
				if (notifier.hasException() || !vObj) {
					notifier.release(kObj);
					notifier.release(newMap);
					return nullptr;
				}
				switch (storageKey) {
					case DefaultClass::intClassId:
						(*static_cast<Libs::map::IntHashMap *>(mapData->data))[kObj->i] = vObj;
						vObj->retain();
						notifier.release(kObj);
						break;
					case DefaultClass::floatClassId:
						(*static_cast<Libs::map::FloatHashMap *>(mapData->data))[kObj->f] = vObj;
						vObj->retain();
						notifier.release(kObj);
						break;
					case DefaultClass::stringClassId:
						(*static_cast<Libs::map::StringHashMap *>(mapData->data))[kObj] = vObj;
						kObj->retain();
						vObj->retain();
						break;
					default:
						(*static_cast<Libs::map::ObjectHashMap *>(mapData->data))[kObj] = vObj;
						kObj->retain();
						vObj->retain();
						break;
				}
			}
			return newMap;
		}

		default:
			break;
	}

	// Concrete class object: construct directly via ANotifier without invoking native constructor!
	if (!val.is_object()) {
		notifier.throwException(
		    ErrorCode::DryRunInvalidMock,
		    "Invalid mock for '" + fnName + "': expected JSON object for class '" +
		        notifier.getClassName(expectedClassId) + "'");
		return nullptr;
	}

	AObject *obj = notifier.createMemberObject(expectedClassId, clazz->memberMap.size());
	ClassId *memberIds = notifier.vm->data.getMemberRef(clazz->memberIdOffset);
	const size_t nullableOffset = clazz->memberIdOffset;
	for (const auto &[memberName, memberPos] : clazz->memberMap) {
		ClassId mClassId = memberIds[memberPos];
		bool mNullable = notifier.vm->data.allMemberNullable[nullableOffset + memberPos];
		std::string key(memberName);
		if (!val.contains(key) || val[key].is_null()) {
			if (mNullable) {
				obj->member->data[memberPos] = notifier.createNull();
			} else {
				notifier.release(obj);
				notifier.throwException(
				    ErrorCode::DryRunInvalidMock,
				    "Invalid mock for '" + fnName + "': missing required non-nullable field '" +
				        key + "' on class '" + notifier.getClassName(expectedClassId) + "'");
				return nullptr;
			}
		} else {
			AObject *fieldVal = jsonToAObject(notifier, val[key], mClassId, mNullable, fnName);
			if (notifier.hasException() || !fieldVal) {
				notifier.release(obj);
				return nullptr;
			}
			fieldVal->retain();
			obj->member->data[memberPos] = fieldVal;
		}
	}
	return obj;
}

} // namespace NativeMockJson
} // namespace Autolang

#endif
