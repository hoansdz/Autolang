#ifndef LIBS_MAP_CPP
#define LIBS_MAP_CPP

#include "map.hpp"
#include "backend/libs/collection_cursor.hpp"
#include "backend/vm/ANotifier.hpp"
#include "frontend/ACompiler.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/DefaultOperator.hpp"
#include "shared/Type.hpp"
#include <type_traits>

namespace Autolang {
class ACompiler;
namespace Libs {
namespace map {

namespace {

template <typename MapT>
inline constexpr bool kIsRefKey =
    std::is_same_v<typename MapT::key_type, AObject *>;

template <typename Fn>
inline decltype(auto) visitMap(AHashMap *hashMapData, Fn &&fn) {
	switch (hashMapData->type) {
		case DefaultClass::intClassId:
			return fn(static_cast<IntHashMap *>(hashMapData->data));
		case DefaultClass::floatClassId:
			return fn(static_cast<FloatHashMap *>(hashMapData->data));
		case DefaultClass::stringClassId:
			return fn(static_cast<StringHashMap *>(hashMapData->data));
		default:
			return fn(static_cast<ObjectHashMap *>(hashMapData->data));
	}
}

template <typename Fn>
inline decltype(auto) visitMapPair(AHashMap *first, AHashMap *second, Fn &&fn) {
	switch (first->type) {
		case DefaultClass::intClassId:
			return fn(static_cast<IntHashMap *>(first->data),
			          static_cast<IntHashMap *>(second->data));
		case DefaultClass::floatClassId:
			return fn(static_cast<FloatHashMap *>(first->data),
			          static_cast<FloatHashMap *>(second->data));
		case DefaultClass::stringClassId:
			return fn(static_cast<StringHashMap *>(first->data),
			          static_cast<StringHashMap *>(second->data));
		default:
			return fn(static_cast<ObjectHashMap *>(first->data),
			          static_cast<ObjectHashMap *>(second->data));
	}
}

struct MapTransformSignature {
	bool expectsTwo = false;
	bool expectsEntry = false;
	ClassId entryClassId = DefaultClass::nullClassId;
};

inline MapTransformSignature detectMapTransformSignature(ANotifier &notifier,
                                                         AObject *transform,
                                                         bool fallbackToEntry) {
	MapTransformSignature sig;
	if (transform->type == DefaultClass::functionClassId &&
	    transform->function && transform->function->function) {
		auto *fn = transform->function->function;
		if (fn->argSize >= 2) {
			sig.expectsTwo = true;
		} else if (fn->argSize == 1 && fn->args) {
			ClassId pId = fn->args[0];
			if (pId < notifier.vm->data.classes.size() &&
			    notifier.vm->data.classes[pId]) {
				auto name =
				    notifier.vm->data.classes[pId]->getName(notifier.vm->data);
				if (name == "MapEntry" || name.rfind("MapEntry<", 0) == 0 ||
				    name == "Pair" || name.rfind("Pair<", 0) == 0) {
					sig.expectsEntry = true;
					sig.entryClassId = pId;
				}
			}
		}
	}
	if (fallbackToEntry && !sig.expectsTwo &&
	    sig.entryClassId == DefaultClass::nullClassId) {
		ClassId found =
		    collection::findMapEntryOrPairClassId(notifier, 0, false);
		if (found != DefaultClass::nullClassId) {
			sig.entryClassId = found;
			sig.expectsEntry = true;
		}
	}
	return sig;
}

inline AObject *callTransformWithEntry(ANotifier &notifier, AObject *transform,
                                       ClassId entryClassId, AObject *keyObj,
                                       AObject *valObj) {
	auto entryObj = notifier.createMemberObject(entryClassId, 2);
	keyObj->retain();
	entryObj->member->data[0] = keyObj;
	valObj->retain();
	entryObj->member->data[1] = valObj;
	entryObj->retain();
	auto res = notifier.callFunctionObject(transform, entryObj);
	notifier.release(entryObj);
	return res;
}

inline bool isFunctionTwoArg(AObject *func) {
	return func->type == DefaultClass::functionClassId && func->function &&
	       func->function->function && func->function->function->argSize >= 2;
}

inline bool testMapEntryPredicate(ANotifier &notifier, AObject *func,
                                  AObject *k, AObject *v, bool expectsTwo) {
	AObject *res = expectsTwo ? notifier.callFunctionObject(func, k, v)
	                          : notifier.callFunctionObject(func, k);
	if (notifier.hasException())
		return false;
	bool match = (res == notifier.getTrueObject());
	notifier.release(res);
	return match;
}

inline bool valuesEqual(AObject *v, AObject *target) {
	if (v == target)
		return true;
	if (!v || !target)
		return false;
	if (v->type == target->type) {
		switch (v->type) {
			case DefaultClass::intClassId:
				return v->i == target->i;
			case DefaultClass::floatClassId:
				return v->f == target->f;
			case DefaultClass::boolClassId:
				return v->b == target->b;
			case DefaultClass::stringClassId:
				return v->str->size == target->str->size &&
				       memcmp(v->str->data, target->str->data, v->str->size) ==
				           0;
			default:
				return DefaultFunction::op_eqeq(v, target);
		}
	}
	return false;
}

template <typename KeyT>
inline std::string formatMapKey(ANotifier &notifier, const KeyT &key) {
	if constexpr (std::is_same_v<std::decay_t<KeyT>, int64_t> ||
	              std::is_same_v<std::decay_t<KeyT>, double>) {
		return std::to_string(key);
	} else {
		if (key->type == DefaultClass::stringClassId) {
			return std::string(key->str->data);
		}
		return DefaultFunction::to_string(notifier, key);
	}
}

template <typename MapT>
inline void releaseMapEntries(ANotifier &notifier, MapT *map) {
	size_t mapSize = map->size();
	for (auto &[key, value] : *map) {
		if constexpr (kIsRefKey<MapT>)
			notifier.release(key);
		notifier.release(value);
	}
	notifier.addManagedMemory(-static_cast<int64_t>(mapSize * 32));
}

template <typename MapType, bool ReleaseKey>
static void destroyMap(ANotifier &notifier, void *hashMapData) {
	auto hashMapData_ = static_cast<AHashMap *>(hashMapData);
	auto map = static_cast<MapType *>(hashMapData_->data);
	size_t mapSize = map->size();
	for (auto &[key, value] : *map) {
		if constexpr (ReleaseKey)
			notifier.release(key);
		notifier.release(value);
	}
	notifier.addManagedMemory(-static_cast<int64_t>(mapSize * 32));
	delete map;
	delete hashMapData_;
}

} // namespace

AObject *constructor(ANotifier &notifier, ClassId classId, ClassId keyId) {
	AObject *obj = nullptr;
	switch (keyId) {
		case DefaultClass::intClassId:
			obj = notifier.createNativeData(
			    classId, new AHashMap{keyId, new IntHashMap()},
			    destroyMap<IntHashMap, false>);
			break;
		case DefaultClass::floatClassId:
			obj = notifier.createNativeData(
			    classId, new AHashMap{keyId, new FloatHashMap()},
			    destroyMap<FloatHashMap, false>);
			break;
		case DefaultClass::stringClassId:
			obj = notifier.createNativeData(
			    classId, new AHashMap{keyId, new StringHashMap()},
			    destroyMap<StringHashMap, true>);
			break;
		default:
			obj = notifier.createNativeData(
			    classId, new AHashMap{keyId, new ObjectHashMap()},
			    destroyMap<ObjectHashMap, true>);
			break;
	}
	obj->flags |= AObject::Flags::OBJ_IS_MAP;
	return obj;
}

AObject *constructor(NativeFuncInData) {
	ClassId classId = args[0]->i;
	ClassId keyId = args[1]->i;
	auto obj = constructor(notifier, classId, keyId);
	obj->flags |= AObject::Flags::OBJ_IS_MAP;
	return obj;
}

AObject *is_empty(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	bool empty = visitMap(hashMapData, [](auto *map) { return map->empty(); });
	return notifier.createBool(empty);
}

AObject *is_null_or_empty(NativeFuncInData) {
	if (collection::isNullOrMissingNativeData(args, argSize)) {
		return notifier.createBool(true);
	}
	return is_empty(notifier, args, argSize);
}

AObject *contains_key(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *key = args[1];
	bool found = false;

	switch (hashMapData->type) {
		case DefaultClass::intClassId:
			if (key->type == DefaultClass::intClassId) {
				auto map = static_cast<IntHashMap *>(hashMapData->data);
				found = map->find(key->i) != map->end();
			}
			break;
		case DefaultClass::floatClassId:
			if (key->type == DefaultClass::floatClassId) {
				auto map = static_cast<FloatHashMap *>(hashMapData->data);
				found = map->find(key->f) != map->end();
			}
			break;
		case DefaultClass::stringClassId:
			if (key->type == DefaultClass::stringClassId) {
				auto map = static_cast<StringHashMap *>(hashMapData->data);
				found = map->find(key) != map->end();
			}
			break;
		default: {
			auto map = static_cast<ObjectHashMap *>(hashMapData->data);
			found = map->find(key) != map->end();
			break;
		}
	}
	return notifier.createBool(found);
}

AObject *for_each(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	auto funcObject = args[1];

	visitMap(hashMapData, [&](auto *map) {
		for (auto &[k, v] : safeEntries(notifier, args[0], *map)) {
			auto keyObj = collection::makeTemporaryKeyObject(notifier, k);
			auto value = notifier.callFunctionObject(funcObject, keyObj, v);
			if (notifier.hasException())
				return;
			notifier.release(value);
		}
	});
	return nullptr;
}

AObject *keys(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	auto classId = notifier.callFrame->func->returnId;
	auto newArr = notifier.createArray(classId);

	visitMap(hashMapData, [&](auto *map) {
		for (auto &[k, v] : *map) {
			notifier.arrayAdd(newArr,
			                  collection::makeTemporaryKeyObject(notifier, k));
		}
	});
	return newArr;
}

AObject *values(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	auto classId = notifier.callFrame->func->returnId;
	auto newArr = notifier.createArray(classId);

	visitMap(hashMapData, [&](auto *map) {
		for (auto &[k, v] : *map) {
			notifier.arrayAdd(newArr, v);
		}
	});
	return newArr;
}

AObject *remove(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *key = args[1];

	visitMap(hashMapData, [&](auto *map) {
		using MapT = std::decay_t<decltype(*map)>;
		auto it = map->find(collection::extractKey<MapT>(key));
		if (it == map->end())
			return;
		if constexpr (kIsRefKey<MapT>)
			notifier.release(it->first);
		notifier.release(it->second);
		map->erase(it);
		notifier.addManagedMemory(-32);
	});
	return nullptr;
}

AObject *size(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	return notifier.createInt(
	    visitMap(hashMapData, [](auto *map) { return map->size(); }));
}

AObject *get(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *key = args[1];
	if (!collection::validateTypedKey(notifier, hashMapData->type, key,
	                                  "Map.get", "key")) {
		return nullptr;
	}
	return visitMap(hashMapData, [&](auto *map) -> AObject * {
		using MapT = std::decay_t<decltype(*map)>;
		auto it = map->find(collection::extractKey<MapT>(key));
		if (it == map->end()) {
			return DefaultClass::nullObject;
		}
		return collection::unboxIfPrimitive(notifier, it->second);
	});
}

AObject *get_or_default(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *key = args[1];
	if (!collection::validateTypedKey(notifier, hashMapData->type, key,
	                                  "Map.get", "key")) {
		return nullptr;
	}
	return visitMap(hashMapData, [&](auto *map) -> AObject * {
		using MapT = std::decay_t<decltype(*map)>;
		auto it = map->find(collection::extractKey<MapT>(key));
		return it == map->end() ? args[2] : it->second;
	});
}

AObject *set(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *key = args[1];
	AObject *value = args[2];
	if (!collection::validateTypedKey(notifier, hashMapData->type, key,
	                                  "Map.set", "key")) {
		return nullptr;
	}
	visitMap(hashMapData, [&](auto *map) {
		using MapT = std::decay_t<decltype(*map)>;
		auto k = collection::extractKey<MapT>(key);
		auto it = map->find(k);
		if (it != map->end()) {
			value->retain();
			notifier.release(it->second);
			it->second = value;
		} else {
			value->retain();
			if constexpr (kIsRefKey<MapT>)
				key->retain();
			(*map)[k] = value;
			notifier.addManagedMemory(32);
		}
	});
	return nullptr;
}

AObject *clear(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	visitMap(hashMapData, [&](auto *map) {
		releaseMapEntries(notifier, map);
		map->clear();
	});
	return nullptr;
}

std::string to_string(ANotifier &notifier, AObject *obj) {
	auto hashMapData = static_cast<AHashMap *>(obj->data->data);
	return visitMap(hashMapData, [&](auto *map) -> std::string {
		if (map->empty()) {
			return "{}";
		}
		std::string str = "{";
		bool isFirst = true;
		for (auto &[key, value] : safeEntries(notifier, obj, *map)) {
			if (!isFirst) {
				str += ", ";
			}
			isFirst = false;
			str += formatMapKey(notifier, key) + ": " +
			       DefaultFunction::to_string(notifier, value);
		}
		str += '}';
		return str;
	});
}

AObject *to_string(NativeFuncInData) {
	return notifier.createString(to_string(notifier, args[0]));
}

AObject *clone(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *newObj = constructor(notifier, args[0]->type, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : *m1) {
			if constexpr (kIsRefKey<MapT>)
				k->retain();
			v->retain();
			m2->insert({k, v});
		}
		notifier.addManagedMemory(m1->size() * 32);
	});
	return newObj;
}

AObject *filter(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	auto funcObject = args[1];

	AObject *newObj = constructor(notifier, args[0]->type, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	bool failed = false;
	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			AObject *res = collection::withKeyObject(
			    notifier, k, [&](AObject *keyObj) {
				    return notifier.callFunctionObject(funcObject, keyObj, v);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if (res == notifier.getTrueObject()) {
				if constexpr (kIsRefKey<MapT>)
					k->retain();
				v->retain();
				m2->insert({k, v});
				notifier.addManagedMemory(32);
			}
			notifier.release(res);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *plus(NativeFuncInData) {
	auto map1Obj = args[0];
	auto map2Obj = args[1];
	auto h1 = static_cast<AHashMap *>(map1Obj->data->data);
	auto h2 = static_cast<AHashMap *>(map2Obj->data->data);
	AObject *newObj = constructor(notifier, map1Obj->type, h1->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	visitMapPair(h1, newMapData, [&](auto *m1, auto *res) {
		using MapT = std::decay_t<decltype(*m1)>;
		auto m2 = static_cast<MapT *>(h2->data);
		for (auto &[k, v] : *m1) {
			if constexpr (kIsRefKey<MapT>)
				k->retain();
			v->retain();
			res->insert({k, v});
		}
		for (auto &[k, v] : *m2) {
			auto it = res->find(k);
			if (it != res->end()) {
				v->retain();
				notifier.release(it->second);
				it->second = v;
			} else {
				if constexpr (kIsRefKey<MapT>)
					k->retain();
				v->retain();
				res->insert({k, v});
			}
		}
		notifier.addManagedMemory(res->size() * 32);
	});
	return newObj;
}

AObject *minus(NativeFuncInData) {
	auto mapObj = args[0];
	auto key = args[1];
	auto h = static_cast<AHashMap *>(mapObj->data->data);
	AObject *newObj = constructor(notifier, mapObj->type, h->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	switch (h->type) {
		case DefaultClass::intClassId: {
			auto m = static_cast<IntHashMap *>(h->data);
			auto res = static_cast<IntHashMap *>(newMapData->data);
			int64_t targetKey = key->i;
			for (auto &[k, v] : *m) {
				if (k != targetKey) {
					v->retain();
					res->insert({k, v});
				}
			}
			notifier.addManagedMemory(res->size() * 32);
			break;
		}
		case DefaultClass::floatClassId: {
			auto m = static_cast<FloatHashMap *>(h->data);
			auto res = static_cast<FloatHashMap *>(newMapData->data);
			double targetKey = (key->type == DefaultClass::intClassId)
			                       ? static_cast<double>(key->i)
			                       : key->f;
			for (auto &[k, v] : *m) {
				if (k != targetKey) {
					v->retain();
					res->insert({k, v});
				}
			}
			notifier.addManagedMemory(res->size() * 32);
			break;
		}
		case DefaultClass::stringClassId: {
			auto m = static_cast<StringHashMap *>(h->data);
			auto res = static_cast<StringHashMap *>(newMapData->data);
			ObjStringEqualable eq;
			for (auto &[k, v] : *m) {
				if (!eq(k, key)) {
					k->retain();
					v->retain();
					res->insert({k, v});
				}
			}
			notifier.addManagedMemory(res->size() * 32);
			break;
		}
		default: {
			auto m = static_cast<ObjectHashMap *>(h->data);
			auto res = static_cast<ObjectHashMap *>(newMapData->data);
			for (auto &[k, v] : *m) {
				if (!DefaultFunction::op_eqeq(k, key)) {
					k->retain();
					v->retain();
					res->insert({k, v});
				}
			}
			notifier.addManagedMemory(res->size() * 32);
			break;
		}
	}
	return newObj;
}

AObject *is_not_empty(NativeFuncInData) {
	auto res = is_empty(notifier, args, argSize);
	return notifier.createBool(res == DefaultClass::falseObject);
}

AObject *contains_value(NativeFuncInData) {
	auto hashMapData = static_cast<AHashMap *>(args[0]->data->data);
	AObject *target = args[1];
	bool found = visitMap(hashMapData, [&](auto *map) {
		for (auto &[k, v] : *map) {
			if (valuesEqual(v, target))
				return true;
		}
		return false;
	});
	return notifier.createBool(found);
}

AObject *get_or_put(NativeFuncInData) {
	auto mapObj = args[0];
	auto key = args[1];
	auto defaultFunc = args[2];
	AObject *getArgs[2] = {mapObj, key};
	auto existing = get(notifier, getArgs, 2);
	if (existing && existing != DefaultClass::nullObject) {
		return existing;
	}
	auto newVal = notifier.callFunctionObject(defaultFunc);
	if (notifier.hasException())
		return nullptr;
	AObject *setArgs[3] = {mapObj, key, newVal};
	set(notifier, setArgs, 3);
	if (notifier.hasException()) {
		notifier.release(newVal);
		return nullptr;
	}
	return notifier.returnOwned(newVal);
}

AObject *get_or_else(NativeFuncInData) {
	auto mapObj = args[0];
	auto key = args[1];
	auto defaultBlock = args[2];
	AObject *gArgs[2] = {mapObj, key};
	auto v = get(notifier, gArgs, 2);
	if (v && v != DefaultClass::nullObject) {
		return v;
	}
	return notifier.returnOwned(notifier.callFunctionObject(defaultBlock));
}

AObject *filter_keys(NativeFuncInData) {
	auto mapObj = args[0];
	auto funcObject = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	AObject *newObj = constructor(notifier, mapObj->type, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	bool failed = false;
	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			AObject *res = collection::withKeyObject(
			    notifier, k, [&](AObject *keyObj) {
				    return notifier.callFunctionObject(funcObject, keyObj);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if (res == notifier.getTrueObject()) {
				if constexpr (kIsRefKey<MapT>)
					k->retain();
				v->retain();
				m2->insert({k, v});
				notifier.addManagedMemory(32);
			}
			notifier.release(res);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *filter_values(NativeFuncInData) {
	auto mapObj = args[0];
	auto funcObject = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	AObject *newObj = constructor(notifier, mapObj->type, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);

	bool failed = false;
	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			v->retain();
			auto res = notifier.callFunctionObject(funcObject, v);
			if (notifier.hasException()) {
				notifier.release(v);
				failed = true;
				return;
			}
			if (res == notifier.getTrueObject()) {
				if constexpr (kIsRefKey<MapT>)
					k->retain();
				m2->insert({k, v});
				notifier.addManagedMemory(32);
			} else {
				notifier.release(v);
			}
			notifier.release(res);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *map_values(NativeFuncInData) {
	auto mapObj = args[0];
	auto transform = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	ClassId returnId = notifier.callFrame->func->returnId;
	AObject *newObj = constructor(notifier, returnId, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);
	auto sig = detectMapTransformSignature(notifier, transform, false);

	bool failed = false;
	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			v->retain();
			AObject *newV = nullptr;
			if (sig.expectsTwo || sig.expectsEntry) {
				newV = collection::withKeyObject(
				    notifier, k, [&](AObject *keyObj) {
					    return sig.expectsTwo
					               ? notifier.callFunctionObject(transform,
					                                             keyObj, v)
					               : callTransformWithEntry(notifier, transform,
					                                        sig.entryClassId,
					                                        keyObj, v);
				    });
			} else {
				newV = notifier.callFunctionObject(transform, v);
			}
			notifier.release(v);
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if constexpr (kIsRefKey<MapT>)
				k->retain();
			m2->insert({k, newV});
			notifier.addManagedMemory(32);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *map_keys(NativeFuncInData) {
	auto mapObj = args[0];
	auto transform = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	ClassId returnId = notifier.callFrame->func->returnId;
	ClassId keyId = collection::getFirstGenericType(notifier, returnId);
	AObject *newObj = constructor(notifier, returnId, keyId);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto sig = detectMapTransformSignature(notifier, transform, false);

	auto setIntoNew = [&](AObject *newK, AObject *v) {
		AObject *sArgs[3] = {newObj, newK, v};
		set(notifier, sArgs, 3);
	};

	bool failed = false;
	visitMap(hashMapData, [&](auto *m1) {
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			AObject *newK =
			    collection::withKeyObject(notifier, k, [&](AObject *keyObj) {
				    if (sig.expectsTwo)
					    return notifier.callFunctionObject(transform, keyObj,
					                                       v);
				    if (sig.expectsEntry)
					    return callTransformWithEntry(
					        notifier, transform, sig.entryClassId, keyObj, v);
				    return notifier.callFunctionObject(transform, keyObj);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			setIntoNew(newK, v);
			notifier.release(newK);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *map(NativeFuncInData) {
	auto mapObj = args[0];
	auto transform = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	ClassId returnId = notifier.callFrame->func->returnId;
	ClassId elemKey = collection::getFirstGenericType(notifier, returnId);
	auto newArr = notifier.createArray(returnId, elemKey);
	auto sig = detectMapTransformSignature(notifier, transform, true);

	auto doTransform = [&](AObject *keyObj, AObject *valObj) -> AObject * {
		if (sig.expectsTwo) {
			keyObj->retain();
			valObj->retain();
			auto res = notifier.callFunctionObject(transform, keyObj, valObj);
			notifier.release(keyObj);
			notifier.release(valObj);
			return res;
		}
		return callTransformWithEntry(notifier, transform, sig.entryClassId,
		                              keyObj, valObj);
	};

	bool failed = false;
	visitMap(hashMapData, [&](auto *m1) {
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			AObject *res = collection::withKeyObject(
			    notifier, k,
			    [&](AObject *keyObj) { return doTransform(keyObj, v); });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			notifier.arrayAdd(newArr, res);
			notifier.release(res);
		}
	});
	return failed ? nullptr : newArr;
}

AObject *plus_pair(NativeFuncInData) {
	auto newMap = clone(notifier, args, 1);
	if (!newMap)
		return nullptr;
	auto pairObj = args[1];
	if (pairObj && (pairObj->flags & AObject::Flags::OBJ_HAS_MEMBER_DATA)) {
		auto clazz = notifier.vm->data.classes[pairObj->type];
		auto itFirst = clazz->memberMap.find("first");
		auto itSecond = clazz->memberMap.find("second");
		if (itFirst != clazz->memberMap.end() &&
		    itSecond != clazz->memberMap.end()) {
			AObject *sArgs[3] = {newMap, pairObj->member->data[itFirst->second],
			                     pairObj->member->data[itSecond->second]};
			set(notifier, sArgs, 3);
		}
	}
	return newMap;
}

static inline AObject *mapToPairsArray(ANotifier &notifier, AObject *mapObj,
                                       ClassId returnId) {
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	ClassId pairClassId =
	    collection::findMapEntryOrPairClassId(notifier, returnId, true);
	if (pairClassId == DefaultClass::nullClassId) {
		pairClassId = DefaultClass::anyClassId;
	}
	auto newArr = notifier.createArray(returnId, pairClassId);

	auto addPair = [&](AObject *k, AObject *v) {
		auto pairObj = notifier.createMemberObject(pairClassId, 2);
		k->retain();
		pairObj->member->data[0] = k;
		v->retain();
		pairObj->member->data[1] = v;
		notifier.arrayAdd(newArr, pairObj);
	};

	visitMap(hashMapData, [&](auto *m) {
		for (auto &[k, v] : *m) {
			collection::withKeyObject(notifier, k, [&](AObject *keyObj) {
				addPair(keyObj, v);
				return 0;
			});
		}
	});
	return newArr;
}

AObject *entries(NativeFuncInData) {
	return mapToPairsArray(notifier, args[0],
	                       notifier.callFrame->func->returnId);
}

AObject *to_list(NativeFuncInData) {
	return mapToPairsArray(notifier, args[0],
	                       notifier.callFrame->func->returnId);
}

AObject *put_all(NativeFuncInData) {
	auto thisMap = args[0];
	auto fromMap = args[1];
	auto hFrom = static_cast<AHashMap *>(fromMap->data->data);
	visitMap(hFrom, [&](auto *m) {
		for (auto &[k, v] : *m) {
			collection::withKeyObject(notifier, k, [&](AObject *keyObj) {
				AObject *sArgs[3] = {thisMap, keyObj, v};
				set(notifier, sArgs, 3);
				return 0;
			});
		}
	});
	return notifier.getNullObject();
}

AObject *remove_pair(NativeFuncInData) {
	auto mapObj = args[0];
	auto key = args[1];
	auto val = args[2];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);

	auto eraseIfMatch = [&](auto *map, auto targetKey) {
		using MapT = std::decay_t<decltype(*map)>;
		auto it = map->find(targetKey);
		if (it != map->end() && DefaultFunction::op_eqeq(it->second, val)) {
			if constexpr (kIsRefKey<MapT>)
				notifier.release(it->first);
			notifier.release(it->second);
			map->erase(it);
			notifier.addManagedMemory(-32);
			return true;
		}
		return false;
	};

	bool removed = false;
	switch (hashMapData->type) {
		case DefaultClass::intClassId:
			if (key->type == DefaultClass::intClassId) {
				removed = eraseIfMatch(
				    static_cast<IntHashMap *>(hashMapData->data), key->i);
			}
			break;
		case DefaultClass::floatClassId: {
			double fKey = (key->type == DefaultClass::intClassId)
			                  ? static_cast<double>(key->i)
			                  : key->f;
			removed = eraseIfMatch(
			    static_cast<FloatHashMap *>(hashMapData->data), fKey);
			break;
		}
		case DefaultClass::stringClassId:
			if (key->type == DefaultClass::stringClassId) {
				removed = eraseIfMatch(
				    static_cast<StringHashMap *>(hashMapData->data), key);
			}
			break;
		default:
			removed = eraseIfMatch(
			    static_cast<ObjectHashMap *>(hashMapData->data), key);
			break;
	}
	return notifier.createBool(removed);
}

template <bool ReturnOnMatch, bool DefaultResult>
static inline AObject *mapQuantifier(ANotifier &notifier, AObject *mapObj,
                                     AObject *func) {
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	bool expectsTwo = isFunctionTwoArg(func);
	bool decided = false;
	bool failed = false;
	bool result = DefaultResult;

	visitMap(hashMapData, [&](auto *m) {
		for (auto &[k, v] : safeEntries(notifier, mapObj, *m)) {
			bool match = collection::withKeyObject(
			    notifier, k, [&](AObject *keyObj) {
				    return testMapEntryPredicate(notifier, func, keyObj, v,
				                                 expectsTwo);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if (match == ReturnOnMatch) {
				decided = true;
				result = !DefaultResult;
				return;
			}
		}
	});
	(void)decided;
	if (failed)
		return nullptr;
	return notifier.createBool(result);
}

AObject *any_fn(NativeFuncInData) {
	if (argSize <= 1) {
		return is_not_empty(notifier, args, argSize);
	}
	return mapQuantifier<true, false>(notifier, args[0], args[1]);
}

AObject *all_fn(NativeFuncInData) {
	return mapQuantifier<false, true>(notifier, args[0], args[1]);
}

AObject *none_fn(NativeFuncInData) {
	if (argSize <= 1) {
		return is_empty(notifier, args, argSize);
	}
	auto res = any_fn(notifier, args, argSize);
	if (!res)
		return nullptr;
	return notifier.createBool(res != notifier.getTrueObject());
}

AObject *filter_not(NativeFuncInData) {
	auto mapObj = args[0];
	auto funcObject = args[1];
	auto hashMapData = static_cast<AHashMap *>(mapObj->data->data);
	ClassId returnId = notifier.callFrame->func->returnId;
	AObject *newObj = constructor(notifier, returnId, hashMapData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_MAP;
	auto newMapData = static_cast<AHashMap *>(newObj->data->data);
	bool expectsTwo = isFunctionTwoArg(funcObject);

	bool failed = false;
	visitMapPair(hashMapData, newMapData, [&](auto *m1, auto *m2) {
		using MapT = std::decay_t<decltype(*m1)>;
		for (auto &[k, v] : safeEntries(notifier, args[0], *m1)) {
			bool match = collection::withKeyObject(
			    notifier, k, [&](AObject *keyObj) {
				    return testMapEntryPredicate(notifier, funcObject, keyObj,
				                                 v, expectsTwo);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if (!match) {
				if constexpr (kIsRefKey<MapT>)
					k->retain();
				v->retain();
				m2->insert({k, v});
				notifier.addManagedMemory(32);
			}
		}
	});
	return failed ? nullptr : newObj;
}

} // namespace map
} // namespace Libs
} // namespace Autolang

#endif
