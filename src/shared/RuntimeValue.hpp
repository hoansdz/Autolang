#ifndef AUTOLANG_RUNTIME_VALUE_HPP
#define AUTOLANG_RUNTIME_VALUE_HPP

#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/ErrorCodes.hpp"
#include "shared/NativeBindingCommon.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Autolang {

enum class RuntimeValueKind : uint8_t {
	Void = 0,
	Null,
	Int,
	Float,
	Bool,
	Char,
	String,
	Bytes,
	Enum,
	Array,
	Set,
	Map,
	Object,
	Json
};

inline const char *runtimeValueKindToString(RuntimeValueKind kind) noexcept {
	switch (kind) {
		case RuntimeValueKind::Void: return "void";
		case RuntimeValueKind::Null: return "null";
		case RuntimeValueKind::Int: return "int";
		case RuntimeValueKind::Float: return "float";
		case RuntimeValueKind::Bool: return "bool";
		case RuntimeValueKind::Char: return "char";
		case RuntimeValueKind::String: return "string";
		case RuntimeValueKind::Bytes: return "bytes";
		case RuntimeValueKind::Enum: return "enum";
		case RuntimeValueKind::Array: return "array";
		case RuntimeValueKind::Set: return "set";
		case RuntimeValueKind::Map: return "map";
		case RuntimeValueKind::Object: return "object";
		case RuntimeValueKind::Json: return "json";
	}
	return "void";
}

// Host-owned typed value completely independent of VM, AObject*, and CompiledProgram lifetimes.
struct RuntimeValue {
	RuntimeValueKind kind = RuntimeValueKind::Void;
	int64_t intVal = 0;
	double floatVal = 0.0;
	bool boolVal = false;
	char32_t charVal = 0;
	std::string stringVal;
	std::vector<uint8_t> bytesVal;
	std::string typeName; // Class name for Enum / Object
	std::vector<RuntimeValue> arrayVal; // Also stores Set elements
	std::vector<std::pair<RuntimeValue, RuntimeValue>> mapVal; // Preserves insertion order & non-string keys
	std::map<std::string, RuntimeValue> objectVal;
	nlohmann::json jsonVal;

	static RuntimeValue makeVoid() { return RuntimeValue{}; }
	static RuntimeValue makeNull() {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Null;
		return v;
	}
	static RuntimeValue makeInt(int64_t x) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Int;
		v.intVal = x;
		return v;
	}
	static RuntimeValue makeFloat(double x) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Float;
		v.floatVal = x;
		return v;
	}
	static RuntimeValue makeBool(bool x) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Bool;
		v.boolVal = x;
		return v;
	}
	static RuntimeValue makeChar(char32_t c) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Char;
		v.charVal = c;
		return v;
	}
	static RuntimeValue makeString(std::string s) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::String;
		v.stringVal = std::move(s);
		return v;
	}
	static RuntimeValue makeBytes(std::vector<uint8_t> b) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Bytes;
		v.bytesVal = std::move(b);
		return v;
	}
	static RuntimeValue makeEnum(std::string enumType, std::string member) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Enum;
		v.typeName = std::move(enumType);
		v.stringVal = std::move(member);
		return v;
	}
	static RuntimeValue makeArray(std::vector<RuntimeValue> items) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Array;
		v.arrayVal = std::move(items);
		return v;
	}
	static RuntimeValue makeSet(std::vector<RuntimeValue> items) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Set;
		v.arrayVal = std::move(items);
		return v;
	}
	static RuntimeValue makeMap(std::vector<std::pair<RuntimeValue, RuntimeValue>> entries) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Map;
		v.mapVal = std::move(entries);
		return v;
	}
	static RuntimeValue makeObject(std::string className, std::map<std::string, RuntimeValue> fields) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Object;
		v.typeName = std::move(className);
		v.objectVal = std::move(fields);
		return v;
	}
	static RuntimeValue makeJson(nlohmann::json j) {
		RuntimeValue v;
		v.kind = RuntimeValueKind::Json;
		v.jsonVal = std::move(j);
		return v;
	}

	bool isVoid() const noexcept { return kind == RuntimeValueKind::Void; }
	bool isNull() const noexcept { return kind == RuntimeValueKind::Null; }
	bool isInt() const noexcept { return kind == RuntimeValueKind::Int; }
	bool isFloat() const noexcept { return kind == RuntimeValueKind::Float; }
	bool isBool() const noexcept { return kind == RuntimeValueKind::Bool; }
	bool isString() const noexcept { return kind == RuntimeValueKind::String; }
};

struct RuntimeValueConvertOptions {
	uint32_t maxDepth = 64;
	size_t maxCollectionItems = 100000;
};

namespace RuntimeValueConv {

static constexpr int64_t kJsMaxSafeInt = 9007199254740991LL;
static constexpr int64_t kJsMinSafeInt = -9007199254740991LL;

inline RuntimeValue aobjectToRuntimeValueImpl(ANotifier &notifier, AObject *obj,
                                              uint32_t depth,
                                              const RuntimeValueConvertOptions &opts,
                                              std::unordered_set<const AObject *> &visiting,
                                              std::string &outError) {
	if (!obj) {
		return RuntimeValue::makeNull();
	}
	if (depth > opts.maxDepth) {
		outError = "Value conversion exceeded maximum nesting depth (" +
		           std::to_string(opts.maxDepth) + ")";
		return RuntimeValue::makeNull();
	}

	switch (obj->type) {
		case DefaultClass::voidClassId:
			return RuntimeValue::makeVoid();
		case DefaultClass::nullClassId:
			return RuntimeValue::makeNull();
		case DefaultClass::intClassId:
			return RuntimeValue::makeInt(obj->i);
		case DefaultClass::floatClassId:
			return RuntimeValue::makeFloat(obj->f);
		case DefaultClass::boolClassId:
			return RuntimeValue::makeBool(obj->b != 0);
		case DefaultClass::charClassId:
			return RuntimeValue::makeChar(obj->chr);
		case DefaultClass::stringClassId:
			return RuntimeValue::makeString(
			    obj->str ? std::string(obj->str->data, obj->str->size) : std::string{});
		case DefaultClass::bytesClassId: {
			std::vector<uint8_t> out;
			if (obj->bytes && obj->bytes->data && obj->bytes->size > 0) {
				out.assign(obj->bytes->data, obj->bytes->data + obj->bytes->size);
			}
			return RuntimeValue::makeBytes(std::move(out));
		}
#ifndef NO_INCLUDE_LIBS_JSON
		case DefaultClass::jsonClassId:
			return RuntimeValue::makeJson(obj->json ? *obj->json : nlohmann::json(nullptr));
#endif
		case DefaultClass::functionClassId:
			outError = "Cannot convert function object to host-owned RuntimeValue";
			return RuntimeValue::makeNull();
		default:
			break;
	}

	if (obj->flags & AObject::Flags::OBJ_IS_BOX) {
		return aobjectToRuntimeValueImpl(notifier, obj->boxedValue, depth + 1, opts, visiting, outError);
	}
	if (obj->flags & AObject::Flags::OBJ_IS_HOST_OBJECT) {
		outError = "Cannot convert opaque host object to host-owned RuntimeValue";
		return RuntimeValue::makeNull();
	}

	if (obj->type >= notifier.vm->data.classes.size() || !notifier.vm->data.classes[obj->type]) {
		outError = "Cannot convert object with invalid class id";
		return RuntimeValue::makeNull();
	}
	auto *clazz = notifier.vm->data.classes[obj->type];

	if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
		for (const auto &[entryName, constId] : clazz->enumEntries) {
			if (constId < notifier.vm->data.constPool.size() &&
			    notifier.vm->data.constPool[constId] == obj) {
				return RuntimeValue::makeEnum(clazz->getName(notifier.vm->data),
				                              std::string(entryName));
			}
		}
		outError = "Cannot resolve enum member for type '" + clazz->getName(notifier.vm->data) + "'";
		return RuntimeValue::makeNull();
	}

	if (!visiting.insert(obj).second) {
		outError = "Circular reference detected while converting return value";
		return RuntimeValue::makeNull();
	}
	struct Guard {
		std::unordered_set<const AObject *> &set;
		const AObject *ptr;
		~Guard() { set.erase(ptr); }
	} guard{visiting, obj};

	if (obj->flags & AObject::Flags::OBJ_IS_ARRAY) {
		std::vector<RuntimeValue> items;
		if (obj->array) {
			if (obj->array->size > opts.maxCollectionItems) {
				outError = "Array size exceeds conversion limit (" +
				           std::to_string(opts.maxCollectionItems) + ")";
				return RuntimeValue::makeNull();
			}
			items.reserve(obj->array->size);
			if (obj->array->key == DefaultClass::intClassId) {
				for (uint32_t i = 0; i < obj->array->size; ++i) {
					items.push_back(RuntimeValue::makeInt(obj->array->intData[i]));
				}
			} else if (obj->array->key == DefaultClass::floatClassId) {
				for (uint32_t i = 0; i < obj->array->size; ++i) {
					items.push_back(RuntimeValue::makeFloat(obj->array->floatData[i]));
				}
			} else {
				for (uint32_t i = 0; i < obj->array->size; ++i) {
					auto elem = aobjectToRuntimeValueImpl(
					    notifier, obj->array->objData[i], depth + 1, opts, visiting, outError);
					if (!outError.empty()) return RuntimeValue::makeNull();
					items.push_back(std::move(elem));
				}
			}
		}
		return RuntimeValue::makeArray(std::move(items));
	}

	if (obj->flags & AObject::Flags::OBJ_IS_SET) {
		std::vector<RuntimeValue> items;
		if (obj->data && obj->data->data) {
			auto *setData = static_cast<Libs::set::AUnorderedSet *>(obj->data->data);
			size_t count = 0;
			auto checkCap = [&]() -> bool {
				if (++count > opts.maxCollectionItems) {
					outError = "Set size exceeds conversion limit (" +
					           std::to_string(opts.maxCollectionItems) + ")";
					return false;
				}
				return true;
			};
			switch (setData->type) {
				case DefaultClass::intClassId:
					for (int64_t v : *static_cast<Libs::set::IntHashSet *>(setData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						items.push_back(RuntimeValue::makeInt(v));
					}
					break;
				case DefaultClass::floatClassId:
					for (double v : *static_cast<Libs::set::FloatHashSet *>(setData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						items.push_back(RuntimeValue::makeFloat(v));
					}
					break;
				case DefaultClass::stringClassId:
					for (AObject *v : *static_cast<Libs::set::StringHashSet *>(setData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						items.push_back(RuntimeValue::makeString(
						    v && v->str ? std::string(v->str->data, v->str->size) : std::string{}));
					}
					break;
				default:
					for (AObject *v : *static_cast<Libs::set::ObjectHashSet *>(setData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						auto elem = aobjectToRuntimeValueImpl(notifier, v, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						items.push_back(std::move(elem));
					}
					break;
			}
		}
		return RuntimeValue::makeSet(std::move(items));
	}

	if (obj->flags & AObject::Flags::OBJ_IS_MAP) {
		std::vector<std::pair<RuntimeValue, RuntimeValue>> entries;
		if (obj->data && obj->data->data) {
			auto *mapData = static_cast<Libs::map::AHashMap *>(obj->data->data);
			size_t count = 0;
			auto checkCap = [&]() -> bool {
				if (++count > opts.maxCollectionItems) {
					outError = "Map size exceeds conversion limit (" +
					           std::to_string(opts.maxCollectionItems) + ")";
					return false;
				}
				return true;
			};
			switch (mapData->type) {
				case DefaultClass::intClassId:
					for (const auto &[k, v] : *static_cast<Libs::map::IntHashMap *>(mapData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						auto val = aobjectToRuntimeValueImpl(notifier, v, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						entries.emplace_back(RuntimeValue::makeInt(k), std::move(val));
					}
					break;
				case DefaultClass::floatClassId:
					for (const auto &[k, v] : *static_cast<Libs::map::FloatHashMap *>(mapData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						auto val = aobjectToRuntimeValueImpl(notifier, v, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						entries.emplace_back(RuntimeValue::makeFloat(k), std::move(val));
					}
					break;
				case DefaultClass::stringClassId:
					for (const auto &[k, v] : *static_cast<Libs::map::StringHashMap *>(mapData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						auto val = aobjectToRuntimeValueImpl(notifier, v, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						entries.emplace_back(
						    RuntimeValue::makeString(
						        k && k->str ? std::string(k->str->data, k->str->size) : std::string{}),
						    std::move(val));
					}
					break;
				default:
					for (const auto &[k, v] : *static_cast<Libs::map::ObjectHashMap *>(mapData->data)) {
						if (!checkCap()) return RuntimeValue::makeNull();
						auto key = aobjectToRuntimeValueImpl(notifier, k, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						auto val = aobjectToRuntimeValueImpl(notifier, v, depth + 1, opts, visiting, outError);
						if (!outError.empty()) return RuntimeValue::makeNull();
						entries.emplace_back(std::move(key), std::move(val));
					}
					break;
			}
		}
		return RuntimeValue::makeMap(std::move(entries));
	}

	if ((obj->flags & AObject::Flags::OBJ_HAS_MEMBER_DATA) && obj->member) {
		std::map<std::string, RuntimeValue> fields;
		for (const auto &[memberName, memberPos] : clazz->memberMap) {
			if (memberPos >= obj->member->size) continue;
			auto val = aobjectToRuntimeValueImpl(
			    notifier, obj->member->data[memberPos], depth + 1, opts, visiting, outError);
			if (!outError.empty()) return RuntimeValue::makeNull();
			fields.emplace(std::string(memberName), std::move(val));
		}
		return RuntimeValue::makeObject(clazz->getName(notifier.vm->data), std::move(fields));
	}

	outError = "Unsupported object type '" + clazz->getName(notifier.vm->data) +
	           "' for RuntimeValue conversion";
	return RuntimeValue::makeNull();
}

inline RuntimeValue aobjectToRuntimeValue(ANotifier &notifier, AObject *obj,
                                          std::string &outError,
                                          const RuntimeValueConvertOptions &opts = {}) {
	outError.clear();
	// Fast path for primitives & leaf values: avoid allocating visiting set on the hot path.
	if (!obj) {
		return RuntimeValue::makeNull();
	}
	switch (obj->type) {
		case DefaultClass::voidClassId:
			return RuntimeValue::makeVoid();
		case DefaultClass::nullClassId:
			return RuntimeValue::makeNull();
		case DefaultClass::intClassId:
			return RuntimeValue::makeInt(obj->i);
		case DefaultClass::floatClassId:
			return RuntimeValue::makeFloat(obj->f);
		case DefaultClass::boolClassId:
			return RuntimeValue::makeBool(obj->b != 0);
		case DefaultClass::charClassId:
			return RuntimeValue::makeChar(obj->chr);
		case DefaultClass::stringClassId:
			return RuntimeValue::makeString(
			    obj->str ? std::string(obj->str->data, obj->str->size) : std::string{});
		case DefaultClass::bytesClassId: {
			std::vector<uint8_t> out;
			if (obj->bytes && obj->bytes->data && obj->bytes->size > 0) {
				out.assign(obj->bytes->data, obj->bytes->data + obj->bytes->size);
			}
			return RuntimeValue::makeBytes(std::move(out));
		}
#ifndef NO_INCLUDE_LIBS_JSON
		case DefaultClass::jsonClassId:
			return RuntimeValue::makeJson(obj->json ? *obj->json : nlohmann::json(nullptr));
#endif
		case DefaultClass::functionClassId:
			outError = "Cannot convert function object to host-owned RuntimeValue";
			return RuntimeValue::makeNull();
		default:
			break;
	}
	std::unordered_set<const AObject *> visiting;
	return aobjectToRuntimeValueImpl(notifier, obj, 0, opts, visiting, outError);
}

inline AObject *runtimeValueToAObject(ANotifier &notifier,
                                      const RuntimeValue &val,
                                      ClassId expectedClassId,
                                      bool isNullable,
                                      const std::string &label,
                                      uint32_t depth = 0,
                                      const RuntimeValueConvertOptions &opts = {}) {
	if (depth > opts.maxDepth) {
		notifier.throwException(
		    ErrorCode::InputValidationError,
		    "Input '" + label + "' exceeded maximum nesting depth (" +
		        std::to_string(opts.maxDepth) + ")");
		return nullptr;
	}

	if (val.kind == RuntimeValueKind::Void) {
		notifier.throwException(
		    ErrorCode::InputTypeMismatch,
		    "Input '" + label + "' cannot be void");
		return nullptr;
	}

	if (val.kind == RuntimeValueKind::Null) {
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
		    ErrorCode::InputTypeMismatch,
		    "Input '" + label + "' cannot be null (expected non-nullable '" +
		        notifier.getClassName(expectedClassId) + "')");
		return nullptr;
	}

	switch (expectedClassId) {
		case DefaultClass::intClassId:
			if (val.kind != RuntimeValueKind::Int) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Int, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			return notifier.createInt(val.intVal);

		case DefaultClass::floatClassId:
			if (val.kind == RuntimeValueKind::Float) {
				return notifier.createFloat(val.floatVal);
			}
			if (val.kind == RuntimeValueKind::Int) {
				return notifier.createFloat(static_cast<double>(val.intVal));
			}
			notifier.throwException(
			    ErrorCode::InputTypeMismatch,
			    "Input '" + label + "': expected Float, got " +
			        std::string(runtimeValueKindToString(val.kind)));
			return nullptr;

		case DefaultClass::boolClassId:
			if (val.kind != RuntimeValueKind::Bool) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Bool, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			return notifier.createBool(val.boolVal);

		case DefaultClass::charClassId:
			if (val.kind == RuntimeValueKind::Char) {
				return notifier.createChar(val.charVal);
			}
			if (val.kind == RuntimeValueKind::String && val.stringVal.size() == 1) {
				return notifier.createChar(static_cast<AChar>(static_cast<unsigned char>(val.stringVal[0])));
			}
			notifier.throwException(
			    ErrorCode::InputTypeMismatch,
			    "Input '" + label + "': expected Char, got " +
			        std::string(runtimeValueKindToString(val.kind)));
			return nullptr;

		case DefaultClass::stringClassId:
			if (val.kind != RuntimeValueKind::String) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected String, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			return notifier.createString(val.stringVal);

		case DefaultClass::bytesClassId: {
			if (val.kind != RuntimeValueKind::Bytes) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Bytes, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			AObject *bytesObj = notifier.createBytes(static_cast<uint32_t>(val.bytesVal.size()));
			if (!val.bytesVal.empty()) {
				std::memcpy(bytesObj->bytes->data, val.bytesVal.data(), val.bytesVal.size());
				bytesObj->bytes->size = static_cast<int32_t>(val.bytesVal.size());
			}
			return bytesObj;
		}

#ifndef NO_INCLUDE_LIBS_JSON
		case DefaultClass::jsonClassId: {
			auto *obj = notifier.createObject(DefaultClass::jsonClassId);
			if (val.kind == RuntimeValueKind::Json) {
				obj->json = new nlohmann::json(val.jsonVal);
			} else if (val.kind == RuntimeValueKind::Int) {
				obj->json = new nlohmann::json(val.intVal);
			} else if (val.kind == RuntimeValueKind::Float) {
				obj->json = new nlohmann::json(val.floatVal);
			} else if (val.kind == RuntimeValueKind::Bool) {
				obj->json = new nlohmann::json(val.boolVal);
			} else if (val.kind == RuntimeValueKind::String) {
				obj->json = new nlohmann::json(val.stringVal);
			} else {
				notifier.release(obj);
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Json value, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			return obj;
		}
#endif

		case DefaultClass::anyClassId: {
			switch (val.kind) {
				case RuntimeValueKind::Int: return notifier.createInt(val.intVal);
				case RuntimeValueKind::Float: return notifier.createFloat(val.floatVal);
				case RuntimeValueKind::Bool: return notifier.createBool(val.boolVal);
				case RuntimeValueKind::Char: return notifier.createChar(val.charVal);
				case RuntimeValueKind::String: return notifier.createString(val.stringVal);
				case RuntimeValueKind::Null: return notifier.createNull();
#ifndef NO_INCLUDE_LIBS_JSON
				case RuntimeValueKind::Json: {
					auto *obj = notifier.createObject(DefaultClass::jsonClassId);
					obj->json = new nlohmann::json(val.jsonVal);
					return obj;
				}
#endif
				default:
					notifier.throwException(
					    ErrorCode::InputTypeMismatch,
					    "Input '" + label + "': unsupported value kind '" +
					        std::string(runtimeValueKindToString(val.kind)) + "' for Any");
					return nullptr;
			}
		}

		default:
			break;
	}

	if (expectedClassId >= notifier.vm->data.classes.size() ||
	    !notifier.vm->data.classes[expectedClassId]) {
		notifier.throwException(
		    ErrorCode::InputValidationError,
		    "Input '" + label + "': unresolved target class");
		return nullptr;
	}

	auto *clazz = notifier.vm->data.classes[expectedClassId];
	const std::string className = clazz->getName(notifier.vm->data);

	if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
		std::string memberName;
		if (val.kind == RuntimeValueKind::Enum || val.kind == RuntimeValueKind::String) {
			memberName = val.stringVal;
		} else {
			notifier.throwException(
			    ErrorCode::InputTypeMismatch,
			    "Input '" + label + "': expected Enum '" + className + "', got " +
			        std::string(runtimeValueKindToString(val.kind)));
			return nullptr;
		}
		const std::string prefix = className + ".";
		if (memberName.rfind(prefix, 0) == 0) {
			memberName = memberName.substr(prefix.size());
		}
		Offset constId = clazz->findEnumEntry(memberName);
		if (constId == UINT32_MAX || constId >= notifier.vm->data.constPool.size()) {
			notifier.throwException(
			    ErrorCode::InputValidationError,
			    "Input '" + label + "': unknown Enum member '" + memberName +
			        "' for '" + className + "'");
			return nullptr;
		}
		return notifier.vm->data.constPool[constId];
	}

	switch (clazz->genericBaseClassId) {
		case DefaultClass::arrayClassId: {
			if (val.kind != RuntimeValueKind::Array) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Array, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			if (val.arrayVal.size() > opts.maxCollectionItems) {
				notifier.throwException(
				    ErrorCode::InputValidationError,
				    "Input '" + label + "': array size exceeds limit (" +
				        std::to_string(opts.maxCollectionItems) + ")");
				return nullptr;
			}
			auto arg = NativeBinding::getSingleGenericArg(notifier, expectedClassId);
			ClassId storageKey = arg.nullable ? DefaultClass::anyClassId : arg.classId;
			AObject *arr = notifier.createArray(expectedClassId, storageKey);
			if (!val.arrayVal.empty()) {
				arr->array->reallocate(static_cast<uint32_t>(val.arrayVal.size()));
				notifier.addManagedMemory(static_cast<int64_t>(val.arrayVal.size()) * 8);
			}
			for (size_t i = 0; i < val.arrayVal.size(); ++i) {
				AObject *elem = runtimeValueToAObject(
				    notifier, val.arrayVal[i], arg.classId, arg.nullable,
				    label + "[" + std::to_string(i) + "]", depth + 1, opts);
				if (notifier.hasException() || !elem) {
					notifier.release(arr);
					return nullptr;
				}
				notifier.arrayAdd(arr, elem);
			}
			return arr;
		}

		case DefaultClass::setClassId: {
			if (val.kind != RuntimeValueKind::Set && val.kind != RuntimeValueKind::Array) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Set, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			if (val.arrayVal.size() > opts.maxCollectionItems) {
				notifier.throwException(
				    ErrorCode::InputValidationError,
				    "Input '" + label + "': set size exceeds limit (" +
				        std::to_string(opts.maxCollectionItems) + ")");
				return nullptr;
			}
			auto arg = NativeBinding::getSingleGenericArg(notifier, expectedClassId);
			ClassId storageKey = arg.nullable ? DefaultClass::anyClassId : arg.classId;
			AObject *newSet = Libs::set::constructor(notifier, expectedClassId, storageKey);
			auto *setData = static_cast<Libs::set::AUnorderedSet *>(newSet->data->data);
			for (size_t i = 0; i < val.arrayVal.size(); ++i) {
				AObject *elem = runtimeValueToAObject(
				    notifier, val.arrayVal[i], arg.classId, arg.nullable,
				    label + "[" + std::to_string(i) + "]", depth + 1, opts);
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
			if (val.kind != RuntimeValueKind::Map && val.kind != RuntimeValueKind::Object) {
				notifier.throwException(
				    ErrorCode::InputTypeMismatch,
				    "Input '" + label + "': expected Map, got " +
				        std::string(runtimeValueKindToString(val.kind)));
				return nullptr;
			}
			auto mapArgs = NativeBinding::getMapGenericArgs(notifier, expectedClassId);
			ClassId storageKey = mapArgs.key.nullable ? DefaultClass::anyClassId : mapArgs.key.classId;
			AObject *newMap = Libs::map::constructor(notifier, expectedClassId, storageKey);
			auto *mapData = static_cast<Libs::map::AHashMap *>(newMap->data->data);

			auto insertEntry = [&](const RuntimeValue &kVal, const RuntimeValue &vVal) -> bool {
				AObject *kObj = runtimeValueToAObject(
				    notifier, kVal, mapArgs.key.classId, mapArgs.key.nullable,
				    label + ".<key>", depth + 1, opts);
				if (notifier.hasException() || !kObj) return false;
				AObject *vObj = runtimeValueToAObject(
				    notifier, vVal, mapArgs.value.classId, mapArgs.value.nullable,
				    label + ".<value>", depth + 1, opts);
				if (notifier.hasException() || !vObj) {
					notifier.release(kObj);
					return false;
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
				return true;
			};

			if (val.kind == RuntimeValueKind::Map) {
				if (val.mapVal.size() > opts.maxCollectionItems) {
					notifier.release(newMap);
					notifier.throwException(
					    ErrorCode::InputValidationError,
					    "Input '" + label + "': map size exceeds limit");
					return nullptr;
				}
				for (const auto &[kVal, vVal] : val.mapVal) {
					if (!insertEntry(kVal, vVal)) {
						notifier.release(newMap);
						return nullptr;
					}
				}
			} else {
				if (val.objectVal.size() > opts.maxCollectionItems) {
					notifier.release(newMap);
					notifier.throwException(
					    ErrorCode::InputValidationError,
					    "Input '" + label + "': map size exceeds limit");
					return nullptr;
				}
				for (const auto &[kStr, vVal] : val.objectVal) {
					RuntimeValue kVal;
					if (mapArgs.key.classId == DefaultClass::intClassId) {
						try {
							size_t idx = 0;
							int64_t parsed = std::stoll(kStr, &idx, 10);
							if (idx != kStr.size()) throw std::invalid_argument("trailing");
							kVal = RuntimeValue::makeInt(parsed);
						} catch (...) {
							notifier.release(newMap);
							notifier.throwException(
							    ErrorCode::InputTypeMismatch,
							    "Input '" + label + "': invalid Int map key '" + kStr + "'");
							return nullptr;
						}
					} else if (mapArgs.key.classId == DefaultClass::floatClassId) {
						try {
							size_t idx = 0;
							double parsed = std::stod(kStr, &idx);
							if (idx != kStr.size()) throw std::invalid_argument("trailing");
							kVal = RuntimeValue::makeFloat(parsed);
						} catch (...) {
							notifier.release(newMap);
							notifier.throwException(
							    ErrorCode::InputTypeMismatch,
							    "Input '" + label + "': invalid Float map key '" + kStr + "'");
							return nullptr;
						}
					} else {
						kVal = RuntimeValue::makeString(kStr);
					}
					if (!insertEntry(kVal, vVal)) {
						notifier.release(newMap);
						return nullptr;
					}
				}
			}
			return newMap;
		}

		default:
			break;
	}

	if (val.kind != RuntimeValueKind::Object && val.kind != RuntimeValueKind::Map) {
		notifier.throwException(
		    ErrorCode::InputTypeMismatch,
		    "Input '" + label + "': expected object of class '" + className + "', got " +
		        std::string(runtimeValueKindToString(val.kind)));
		return nullptr;
	}

	AObject *obj = notifier.createMemberObject(expectedClassId, clazz->memberMap.size());
	ClassId *memberIds = notifier.vm->data.getMemberRef(clazz->memberIdOffset);
	const size_t nullableOffset = clazz->memberIdOffset;

	auto findField = [&](const std::string &name) -> const RuntimeValue * {
		if (val.kind == RuntimeValueKind::Object) {
			auto it = val.objectVal.find(name);
			return it != val.objectVal.end() ? &it->second : nullptr;
		}
		for (const auto &[k, v] : val.mapVal) {
			if (k.kind == RuntimeValueKind::String && k.stringVal == name) return &v;
		}
		return nullptr;
	};

	for (const auto &[memberName, memberPos] : clazz->memberMap) {
		ClassId mClassId = memberIds[memberPos];
		bool mNullable = notifier.vm->data.allMemberNullable[nullableOffset + memberPos];
		std::string key(memberName);
		const RuntimeValue *fieldVal = findField(key);
		if (!fieldVal || fieldVal->kind == RuntimeValueKind::Null) {
			if (mNullable) {
				obj->member->data[memberPos] = notifier.createNull();
			} else {
				notifier.release(obj);
				notifier.throwException(
				    ErrorCode::InputValidationError,
				    "Input '" + label + "': missing required non-nullable field '" +
				        key + "' on class '" + className + "'");
				return nullptr;
			}
		} else {
			AObject *converted = runtimeValueToAObject(
			    notifier, *fieldVal, mClassId, mNullable,
			    label + "." + key, depth + 1, opts);
			if (notifier.hasException() || !converted) {
				notifier.release(obj);
				return nullptr;
			}
			converted->retain();
			obj->member->data[memberPos] = converted;
		}
	}
	return obj;
}

// Lossless tagged JSON representation (preserves Int64 precision, Void vs Null, Set, non-string Map keys).
inline nlohmann::json runtimeValueToPlainJson(const RuntimeValue &v) {
	switch (v.kind) {
		case RuntimeValueKind::Void:
		case RuntimeValueKind::Null:
			return nullptr;
		case RuntimeValueKind::Int:
			if (v.intVal > kJsMaxSafeInt || v.intVal < kJsMinSafeInt) {
				return nlohmann::json{{"__autolang_type", "int64"},
				                      {"value", std::to_string(v.intVal)}};
			}
			return v.intVal;
		case RuntimeValueKind::Float:
			if (!std::isfinite(v.floatVal)) {
				return nlohmann::json{{"__autolang_type", "float"},
				                      {"value", std::isnan(v.floatVal) ? "NaN" : (v.floatVal > 0 ? "Infinity" : "-Infinity")}};
			}
			return v.floatVal;
		case RuntimeValueKind::Bool:
			return v.boolVal;
		case RuntimeValueKind::Char: {
			if (v.charVal < 128) return std::string(1, static_cast<char>(v.charVal));
			return static_cast<uint32_t>(v.charVal);
		}
		case RuntimeValueKind::String:
			return v.stringVal;
		case RuntimeValueKind::Bytes:
			return nlohmann::json{{"__autolang_type", "bytes"}, {"value", v.bytesVal}};
		case RuntimeValueKind::Enum:
			return v.stringVal;
		case RuntimeValueKind::Array: {
			nlohmann::json arr = nlohmann::json::array();
			for (const auto &item : v.arrayVal) arr.push_back(runtimeValueToPlainJson(item));
			return arr;
		}
		case RuntimeValueKind::Set: {
			nlohmann::json arr = nlohmann::json::array();
			for (const auto &item : v.arrayVal) arr.push_back(runtimeValueToPlainJson(item));
			return nlohmann::json{{"__autolang_type", "set"}, {"items", std::move(arr)}};
		}
		case RuntimeValueKind::Map: {
			bool allStringKeys = true;
			for (const auto &[k, _] : v.mapVal) {
				if (k.kind != RuntimeValueKind::String) { allStringKeys = false; break; }
			}
			if (allStringKeys) {
				nlohmann::json obj = nlohmann::json::object();
				for (const auto &[k, val] : v.mapVal) obj[k.stringVal] = runtimeValueToPlainJson(val);
				return nlohmann::json{{"__autolang_type", "map"}, {"entries", std::move(obj)}};
			}
			nlohmann::json pairs = nlohmann::json::array();
			for (const auto &[k, val] : v.mapVal) {
				pairs.push_back(nlohmann::json::array(
				    {runtimeValueToPlainJson(k), runtimeValueToPlainJson(val)}));
			}
			return nlohmann::json{{"__autolang_type", "map_entries"}, {"entries", std::move(pairs)}};
		}
		case RuntimeValueKind::Object: {
			nlohmann::json obj = nlohmann::json::object();
			for (const auto &[k, val] : v.objectVal) obj[k] = runtimeValueToPlainJson(val);
			return obj;
		}
		case RuntimeValueKind::Json:
			return v.jsonVal;
	}
	return nullptr;
}

inline RuntimeValue jsonToRuntimeValue(const nlohmann::json &j) {
	if (j.is_null()) return RuntimeValue::makeNull();
	if (j.is_boolean()) return RuntimeValue::makeBool(j.get<bool>());
	if (j.is_number_integer()) return RuntimeValue::makeInt(j.get<int64_t>());
	if (j.is_number_unsigned()) {
		uint64_t u = j.get<uint64_t>();
		if (u > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
			return RuntimeValue::makeFloat(static_cast<double>(u));
		}
		return RuntimeValue::makeInt(static_cast<int64_t>(u));
	}
	if (j.is_number_float()) return RuntimeValue::makeFloat(j.get<double>());
	if (j.is_string()) return RuntimeValue::makeString(j.get<std::string>());
	if (j.is_array()) {
		std::vector<RuntimeValue> items;
		items.reserve(j.size());
		for (const auto &el : j) items.push_back(jsonToRuntimeValue(el));
		return RuntimeValue::makeArray(std::move(items));
	}
	if (j.is_object()) {
		if (j.contains("__autolang_type") && j["__autolang_type"].is_string()) {
			const std::string tag = j["__autolang_type"].get<std::string>();
			if (tag == "int64" && j.contains("value") && j["value"].is_string()) {
				return RuntimeValue::makeInt(std::stoll(j["value"].get<std::string>()));
			}
			if (tag == "float" && j.contains("value") && j["value"].is_string()) {
				const std::string s = j["value"].get<std::string>();
				if (s == "NaN") return RuntimeValue::makeFloat(std::numeric_limits<double>::quiet_NaN());
				if (s == "Infinity") return RuntimeValue::makeFloat(std::numeric_limits<double>::infinity());
				if (s == "-Infinity") return RuntimeValue::makeFloat(-std::numeric_limits<double>::infinity());
			}
			if (tag == "bytes" && j.contains("value") && j["value"].is_array()) {
				std::vector<uint8_t> b;
				b.reserve(j["value"].size());
				for (const auto &el : j["value"]) b.push_back(el.get<uint8_t>());
				return RuntimeValue::makeBytes(std::move(b));
			}
			if (tag == "set" && j.contains("items") && j["items"].is_array()) {
				std::vector<RuntimeValue> items;
				items.reserve(j["items"].size());
				for (const auto &el : j["items"]) items.push_back(jsonToRuntimeValue(el));
				return RuntimeValue::makeSet(std::move(items));
			}
			if (tag == "map" && j.contains("entries") && j["entries"].is_object()) {
				std::vector<std::pair<RuntimeValue, RuntimeValue>> entries;
				for (auto it = j["entries"].begin(); it != j["entries"].end(); ++it) {
					entries.emplace_back(RuntimeValue::makeString(it.key()),
					                     jsonToRuntimeValue(it.value()));
				}
				return RuntimeValue::makeMap(std::move(entries));
			}
			if (tag == "map_entries" && j.contains("entries") && j["entries"].is_array()) {
				std::vector<std::pair<RuntimeValue, RuntimeValue>> entries;
				for (const auto &pair : j["entries"]) {
					if (pair.is_array() && pair.size() == 2) {
						entries.emplace_back(jsonToRuntimeValue(pair[0]),
						                     jsonToRuntimeValue(pair[1]));
					}
				}
				return RuntimeValue::makeMap(std::move(entries));
			}
			if (tag == "enum" && j.contains("value") && j["value"].is_string()) {
				return RuntimeValue::makeEnum(j.value("type", ""), j["value"].get<std::string>());
			}
		}
		std::map<std::string, RuntimeValue> fields;
		for (auto it = j.begin(); it != j.end(); ++it) {
			fields.emplace(it.key(), jsonToRuntimeValue(it.value()));
		}
		return RuntimeValue::makeObject("", std::move(fields));
	}
	return RuntimeValue::makeNull();
}

} // namespace RuntimeValueConv
} // namespace Autolang

#endif
