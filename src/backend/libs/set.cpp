#ifndef LIBS_SET_CPP
#define LIBS_SET_CPP

#include "set.hpp"
#include "array.hpp"
#include "backend/libs/collection_cursor.hpp"
#include "backend/vm/ANotifier.hpp"
#include "frontend/ACompiler.hpp"
#include "map.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/DefaultOperator.hpp"
#include "shared/Type.hpp"
#include <type_traits>

namespace Autolang {
namespace Libs {
namespace set {

namespace {

template <typename SetT>
inline constexpr bool kIsRefSetKey =
    std::is_same_v<typename SetT::key_type, AObject *>;

template <typename Fn>
inline decltype(auto) visitSet(AUnorderedSet *data, Fn &&fn) {
	switch (data->type) {
		case DefaultClass::intClassId:
			return fn(static_cast<IntHashSet *>(data->data));
		case DefaultClass::floatClassId:
			return fn(static_cast<FloatHashSet *>(data->data));
		case DefaultClass::stringClassId:
			return fn(static_cast<StringHashSet *>(data->data));
		default:
			return fn(static_cast<ObjectHashSet *>(data->data));
	}
}

template <typename Fn>
inline decltype(auto) visitSetPair(AUnorderedSet *first, AUnorderedSet *second,
                                   Fn &&fn) {
	switch (first->type) {
		case DefaultClass::intClassId:
			return fn(static_cast<IntHashSet *>(first->data),
			          static_cast<IntHashSet *>(second->data));
		case DefaultClass::floatClassId:
			return fn(static_cast<FloatHashSet *>(first->data),
			          static_cast<FloatHashSet *>(second->data));
		case DefaultClass::stringClassId:
			return fn(static_cast<StringHashSet *>(first->data),
			          static_cast<StringHashSet *>(second->data));
		default:
			return fn(static_cast<ObjectHashSet *>(first->data),
			          static_cast<ObjectHashSet *>(second->data));
	}
}

template <typename KeyT>
inline std::string formatSetKey(ANotifier &notifier, const KeyT &key) {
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

template <typename SetType, bool ReleaseKey>
static void destroySet(ANotifier &notifier, void *unorderedSetData) {
	auto unorderedSetData_ = static_cast<AUnorderedSet *>(unorderedSetData);
	auto set = static_cast<SetType *>(unorderedSetData_->data);
	size_t setSize = set->size();

	if constexpr (ReleaseKey) {
		for (auto &key : *set) {
			notifier.release(key);
		}
	}
	notifier.addManagedMemory(-static_cast<int64_t>(setSize * 32));

	delete set;
	delete unorderedSetData_;
}

static inline AObject *setToArrayHelper(ANotifier &notifier, AObject *setObj,
                                        ClassId returnId = DefaultClass::anyClassId) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(setObj->data->data);
	auto newArr = notifier.createArray(returnId, unorderedSetData->type);

	visitSet(unorderedSetData, [&](auto *s) {
		for (auto value : *s) {
			notifier.arrayAdd(
			    newArr, collection::makeTemporaryKeyObject(notifier, value));
		}
	});
	return newArr;
}

template <typename Fn>
static inline AObject *withSetAsArray(ANotifier &notifier, AObject *setObj,
                                      Fn &&fn) {
	auto arr = setToArrayHelper(notifier, setObj);
	arr->retain();
	auto res = fn(arr);
	notifier.release(arr);
	return res;
}

static inline AObject *getArrayItem(ANotifier &notifier, AArray *array,
                                    size_t index) {
	switch (array->key) {
		case DefaultClass::intClassId:
			return notifier.createInt(array->intData[index]);
		case DefaultClass::floatClassId:
			return notifier.createFloat(array->floatData[index]);
		default:
			return array->objData[index];
	}
}

static inline void getElementsFromCollection(ANotifier &notifier,
                                             AObject *collectionObj,
                                             std::vector<AObject *> &outList) {
	if (!collectionObj)
		return;
	if (collectionObj->flags & AObject::Flags::OBJ_IS_ARRAY) {
		auto array = collectionObj->array;
		for (size_t i = 0; i < array->size; ++i) {
			outList.push_back(getArrayItem(notifier, array, i));
		}
	} else if (collectionObj->flags & AObject::Flags::OBJ_IS_SET) {
		auto unorderedSetData =
		    static_cast<AUnorderedSet *>(collectionObj->data->data);
		visitSet(unorderedSetData, [&](auto *s) {
			for (auto val : *s) {
				outList.push_back(
				    collection::makeTemporaryKeyObject(notifier, val));
			}
		});
	}
}

template <bool ReturnOnMatch, bool DefaultResult>
static inline AObject *setQuantifier(ANotifier &notifier, AObject *setObj,
                                     AObject *func) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(setObj->data->data);
	bool failed = false;
	bool result = DefaultResult;

	visitSet(unorderedSetData, [&](auto *s) {
		for (auto val : safeEntries(notifier, setObj, *s)) {
			auto res = collection::withKeyObject(
			    notifier, val, [&](AObject *item) {
				    return notifier.callFunctionObject(func, item);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			bool ok = (res == notifier.getTrueObject());
			notifier.release(res);
			if (ok == ReturnOnMatch) {
				result = !DefaultResult;
				return;
			}
		}
	});
	if (failed)
		return nullptr;
	return notifier.createBool(result);
}

template <bool KeepIfInOther>
static inline AObject *setBinaryFilter(ANotifier &notifier, AObject *set1Obj,
                                       AObject *set2Obj) {
	auto set1Data = static_cast<AUnorderedSet *>(set1Obj->data->data);
	auto set2Data = static_cast<AUnorderedSet *>(set2Obj->data->data);

	AObject *newObj = constructor(notifier, set1Obj->type, set1Data->type);
	auto newSetData = static_cast<AUnorderedSet *>(newObj->data->data);

	visitSetPair(set1Data, newSetData, [&](auto *s1, auto *s3) {
		using SetT = std::decay_t<decltype(*s1)>;
		auto s2 = static_cast<SetT *>(set2Data->data);
		for (auto item : *s1) {
			bool inOther = (s2->find(item) != s2->end());
			if (inOther == KeepIfInOther) {
				if constexpr (kIsRefSetKey<SetT>)
					item->retain();
				s3->insert(item);
			}
		}
		notifier.addManagedMemory(s3->size() * 32);
	});
	return newObj;
}

} // namespace

AObject *constructor(ANotifier &notifier, ClassId classId, ClassId keyId) {
	AObject *obj = nullptr;
	switch (keyId) {
		case DefaultClass::intClassId:
			obj = notifier.createNativeData(
			    classId, new AUnorderedSet{keyId, new IntHashSet()},
			    destroySet<IntHashSet, false>);
			break;
		case DefaultClass::floatClassId:
			obj = notifier.createNativeData(
			    classId, new AUnorderedSet{keyId, new FloatHashSet()},
			    destroySet<FloatHashSet, false>);
			break;
		case DefaultClass::stringClassId:
			obj = notifier.createNativeData(
			    classId, new AUnorderedSet{keyId, new StringHashSet()},
			    destroySet<StringHashSet, true>);
			break;
		default:
			obj = notifier.createNativeData(
			    classId, new AUnorderedSet{keyId, new ObjectHashSet()},
			    destroySet<ObjectHashSet, true>);
			break;
	}
	obj->flags |= AObject::Flags::OBJ_IS_SET;
	return obj;
}

AObject *constructor(NativeFuncInData) {
	ClassId classId = args[0]->i;
	ClassId keyId = args[1]->i;
	auto obj = constructor(notifier, classId, keyId);
	obj->flags |= AObject::Flags::OBJ_IS_SET;
	return obj;
}

AObject *add(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	AObject *element = args[1];
	if (!collection::validateTypedKey(notifier, unorderedSetData->type, element,
	                                  "Set.add", "element")) {
		return nullptr;
	}
	visitSet(unorderedSetData, [&](auto *s) {
		using SetT = std::decay_t<decltype(*s)>;
		auto k = collection::extractKey<SetT>(element);
		if constexpr (kIsRefSetKey<SetT>) {
			if (s->find(k) == s->end()) {
				element->retain();
				s->insert(k);
				notifier.addManagedMemory(32);
			}
		} else {
			if (s->insert(k).second) {
				notifier.addManagedMemory(32);
			}
		}
	});
	return nullptr;
}

AObject *contains(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	AObject *element = args[1];
	if (!collection::validateTypedKey(notifier, unorderedSetData->type, element,
	                                  "Set.contains", "element")) {
		return nullptr;
	}
	bool found = visitSet(unorderedSetData, [&](auto *s) {
		using SetT = std::decay_t<decltype(*s)>;
		return s->find(collection::extractKey<SetT>(element)) != s->end();
	});
	return notifier.createBool(found);
}

AObject *remove(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	AObject *element = args[1];
	visitSet(unorderedSetData, [&](auto *s) {
		using SetT = std::decay_t<decltype(*s)>;
		auto it = s->find(collection::extractKey<SetT>(element));
		if (it != s->end()) {
			if constexpr (kIsRefSetKey<SetT>)
				notifier.release(*it);
			s->erase(it);
			notifier.addManagedMemory(-32);
		}
	});
	return nullptr;
}

AObject *size(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	return notifier.createInt(
	    visitSet(unorderedSetData, [](auto *s) { return s->size(); }));
}

AObject *is_empty(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	return notifier.createBool(
	    visitSet(unorderedSetData, [](auto *s) { return s->empty(); }));
}

AObject *is_null_or_empty(NativeFuncInData) {
	if (collection::isNullOrMissingNativeData(args, argSize)) {
		return notifier.createBool(true);
	}
	return is_empty(notifier, args, argSize);
}

AObject *for_each(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	auto funcObject = args[1];
	visitSet(unorderedSetData, [&](auto *s) {
		for (auto value : safeEntries(notifier, args[0], *s)) {
			auto obj = collection::makeTemporaryKeyObject(notifier, value);
			auto v = notifier.callFunctionObject(funcObject, obj);
			if (notifier.hasException())
				return;
			notifier.release(v);
		}
	});
	return nullptr;
}

AObject *to_array(NativeFuncInData) {
	return setToArrayHelper(notifier, args[0],
	                        notifier.callFrame->func->returnId);
}

AObject *set_union(NativeFuncInData) {
	auto set1Data = static_cast<AUnorderedSet *>(args[0]->data->data);
	auto set2Data = static_cast<AUnorderedSet *>(args[1]->data->data);

	AObject *newObj = constructor(notifier, args[0]->type, set1Data->type);
	auto newSetData = static_cast<AUnorderedSet *>(newObj->data->data);

	visitSetPair(set1Data, newSetData, [&](auto *s1, auto *s3) {
		using SetT = std::decay_t<decltype(*s1)>;
		auto s2 = static_cast<SetT *>(set2Data->data);
		if constexpr (kIsRefSetKey<SetT>) {
			for (auto item : *s1) {
				if (s3->insert(item).second)
					item->retain();
			}
			for (auto item : *s2) {
				if (s3->insert(item).second)
					item->retain();
			}
		} else {
			s3->insert(s1->begin(), s1->end());
			s3->insert(s2->begin(), s2->end());
		}
		notifier.addManagedMemory(s3->size() * 32);
	});
	return newObj;
}

AObject *intersect(NativeFuncInData) {
	return setBinaryFilter<true>(notifier, args[0], args[1]);
}

AObject *difference(NativeFuncInData) {
	return setBinaryFilter<false>(notifier, args[0], args[1]);
}

AObject *clear(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	visitSet(unorderedSetData, [&](auto *s) {
		using SetT = std::decay_t<decltype(*s)>;
		size_t setSize = s->size();
		if constexpr (kIsRefSetKey<SetT>) {
			for (auto &key : *s) {
				notifier.release(key);
			}
		}
		s->clear();
		notifier.addManagedMemory(-static_cast<int64_t>(setSize * 32));
	});
	return nullptr;
}

std::string to_string(ANotifier &notifier, AObject *obj) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(obj->data->data);
	return visitSet(unorderedSetData, [&](auto *s) -> std::string {
		if (s->empty()) {
			return "{}";
		}
		std::string str = "{";
		bool isFirst = true;
		for (auto value : safeEntries(notifier, obj, *s)) {
			if (!isFirst) {
				str += ", ";
			}
			isFirst = false;
			str += formatSetKey(notifier, value);
		}
		str += '}';
		return str;
	});
}

AObject *to_string(NativeFuncInData) {
	return notifier.createString(to_string(notifier, args[0]));
}

AObject *clone(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	AObject *newObj =
	    constructor(notifier, args[0]->type, unorderedSetData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_SET;
	auto newSetData = static_cast<AUnorderedSet *>(newObj->data->data);

	visitSetPair(unorderedSetData, newSetData, [&](auto *s1, auto *s2) {
		using SetT = std::decay_t<decltype(*s1)>;
		if constexpr (kIsRefSetKey<SetT>) {
			for (auto item : *s1) {
				item->retain();
				s2->insert(item);
			}
		} else {
			s2->insert(s1->begin(), s1->end());
		}
		notifier.addManagedMemory(s1->size() * 32);
	});
	return newObj;
}

AObject *filter(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	auto funcObject = args[1];

	AObject *newObj =
	    constructor(notifier, args[0]->type, unorderedSetData->type);
	newObj->flags |= AObject::Flags::OBJ_IS_SET;
	auto newSetData = static_cast<AUnorderedSet *>(newObj->data->data);

	bool failed = false;
	visitSetPair(unorderedSetData, newSetData, [&](auto *s1, auto *s2) {
		using SetT = std::decay_t<decltype(*s1)>;
		for (auto val : safeEntries(notifier, args[0], *s1)) {
			auto res = collection::withKeyObject(
			    notifier, val, [&](AObject *item) {
				    return notifier.callFunctionObject(funcObject, item);
			    });
			if (notifier.hasException()) {
				failed = true;
				return;
			}
			if (res == notifier.getTrueObject()) {
				if constexpr (kIsRefSetKey<SetT>)
					val->retain();
				s2->insert(val);
				notifier.addManagedMemory(32);
			}
			notifier.release(res);
		}
	});
	return failed ? nullptr : newObj;
}

AObject *map(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	auto funcObject = args[1];
	ClassId returnId = notifier.callFrame->func->returnId;
	ClassId elemKey = collection::getFirstGenericType(notifier, returnId);
	auto newArr = notifier.createArray(returnId, elemKey);

	bool failed = false;
	visitSet(unorderedSetData, [&](auto *s) {
		for (auto val : safeEntries(notifier, args[0], *s)) {
			auto res = collection::withKeyObject(
			    notifier, val, [&](AObject *item) {
				    return notifier.callFunctionObject(funcObject, item);
			    });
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

AObject *first(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	return visitSet(unorderedSetData, [&](auto *s) -> AObject * {
		if (s->empty()) {
			notifier.throwException("Set is empty");
			return nullptr;
		}
		auto val = *s->begin();
		if constexpr (kIsRefSetKey<std::decay_t<decltype(*s)>>) {
			return collection::unboxIfPrimitive(notifier, val);
		} else {
			return collection::makeTemporaryKeyObject(notifier, val);
		}
	});
}

AObject *first_or_null(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	return visitSet(unorderedSetData, [&](auto *s) -> AObject * {
		if (s->empty())
			return notifier.getNullObject();
		auto val = *s->begin();
		if constexpr (kIsRefSetKey<std::decay_t<decltype(*s)>>) {
			return collection::unboxIfPrimitive(notifier, val);
		} else {
			return collection::makeTemporaryKeyObject(notifier, val);
		}
	});
}

AObject *any(NativeFuncInData) {
	return is_not_empty(notifier, args, argSize);
}

AObject *none(NativeFuncInData) {
	return is_empty(notifier, args, argSize);
}

AObject *any_fn(NativeFuncInData) {
	return setQuantifier<true, false>(notifier, args[0], args[1]);
}

AObject *all_fn(NativeFuncInData) {
	return setQuantifier<false, true>(notifier, args[0], args[1]);
}

AObject *none_fn(NativeFuncInData) {
	return setQuantifier<true, true>(notifier, args[0], args[1]);
}

AObject *is_not_empty(NativeFuncInData) {
	auto unorderedSetData = static_cast<AUnorderedSet *>(args[0]->data->data);
	return notifier.createBool(
	    visitSet(unorderedSetData, [](auto *s) { return !s->empty(); }));
}

AObject *plus_element(NativeFuncInData) {
	auto res = clone(notifier, args, 1);
	if (!res)
		return nullptr;
	AObject *addArgs[2] = {res, args[1]};
	add(notifier, addArgs, 2);
	return res;
}

AObject *minus_element(NativeFuncInData) {
	auto res = clone(notifier, args, 1);
	if (!res)
		return nullptr;
	AObject *rmArgs[2] = {res, args[1]};
	remove(notifier, rmArgs, 2);
	return res;
}

AObject *subtract(NativeFuncInData) {
	return difference(notifier, args, argSize);
}

AObject *join_to_string(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		std::vector<AObject *> arrArgs(argSize);
		arrArgs[0] = arr;
		for (size_t i = 1; i < argSize; ++i) {
			arrArgs[i] = args[i];
		}
		return array::join_to_string(notifier, arrArgs.data(), argSize);
	});
}

AObject *contains_all(NativeFuncInData) {
	std::vector<AObject *> elems;
	getElementsFromCollection(notifier, args[1], elems);
	for (auto elem : elems) {
		AObject *cArgs[2] = {args[0], elem};
		auto res = contains(notifier, cArgs, 2);
		bool found = (res == notifier.getTrueObject());
		notifier.release(res);
		if (!found) {
			return notifier.createBool(false);
		}
	}
	return notifier.createBool(true);
}

AObject *add_all(NativeFuncInData) {
	std::vector<AObject *> elems;
	getElementsFromCollection(notifier, args[1], elems);
	auto oldSize = size(notifier, args, 1)->i;
	for (auto elem : elems) {
		AObject *aArgs[2] = {args[0], elem};
		add(notifier, aArgs, 2);
		if (notifier.hasException())
			return nullptr;
	}
	auto newSize = size(notifier, args, 1)->i;
	return notifier.createBool(newSize > oldSize);
}

AObject *remove_all(NativeFuncInData) {
	if (args[1]->type == DefaultClass::functionClassId) {
		return withSetAsArray(notifier, args[0], [&](AObject *arr) -> AObject * {
			auto array = arr->array;
			bool modified = false;
			for (size_t i = 0; i < array->size; ++i) {
				auto item = getArrayItem(notifier, array, i);
				item->retain();
				auto res = notifier.callFunctionObject(args[1], item);
				if (notifier.hasException()) {
					notifier.release(item);
					return nullptr;
				}
				if (res == notifier.getTrueObject()) {
					AObject *rArgs[2] = {args[0], item};
					remove(notifier, rArgs, 2);
					modified = true;
				}
				notifier.release(res);
				notifier.release(item);
			}
			return notifier.createBool(modified);
		});
	}

	std::vector<AObject *> elems;
	getElementsFromCollection(notifier, args[1], elems);
	auto oldSize = size(notifier, args, 1)->i;
	for (auto elem : elems) {
		AObject *rArgs[2] = {args[0], elem};
		remove(notifier, rArgs, 2);
	}
	auto newSize = size(notifier, args, 1)->i;
	return notifier.createBool(newSize < oldSize);
}

AObject *retain_all(NativeFuncInData) {
	std::vector<AObject *> otherElems;
	getElementsFromCollection(notifier, args[1], otherElems);
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		auto array = arr->array;
		auto oldSize = size(notifier, args, 1)->i;
		for (size_t i = 0; i < array->size; ++i) {
			auto item = getArrayItem(notifier, array, i);
			bool inOther = false;
			for (auto o : otherElems) {
				if (DefaultFunction::op_eqeq(item, o)) {
					inOther = true;
					break;
				}
			}
			if (!inOther) {
				AObject *rArgs[2] = {args[0], item};
				remove(notifier, rArgs, 2);
			}
		}
		auto newSize = size(notifier, args, 1)->i;
		return notifier.createBool(newSize < oldSize);
	});
}

AObject *count_fn(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::count_fn(notifier, cArgs, 2);
	});
}

AObject *sum_of(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::sum_of(notifier, cArgs, 2);
	});
}

AObject *max_or_null(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::max_or_null(notifier, &arr, 1);
	});
}

AObject *min_or_null(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::min_or_null(notifier, &arr, 1);
	});
}

AObject *group_by(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::group_by(notifier, cArgs, 2);
	});
}

AObject *associate_by(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::associate_by(notifier, cArgs, 2);
	});
}

AObject *sorted(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::sorted(notifier, &arr, 1);
	});
}

AObject *sorted_descending(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::sorted_descending(notifier, &arr, 1);
	});
}

AObject *sum(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::sum(notifier, &arr, 1);
	});
}

AObject *average(NativeFuncInData) {
	return withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::average(notifier, &arr, 1);
	});
}

AObject *filter_not(NativeFuncInData) {
	auto filteredArr = withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::filter_not(notifier, cArgs, 2);
	});
	if (!filteredArr)
		return nullptr;
	filteredArr->retain();
	auto res = array::to_set(notifier, &filteredArr, 1);
	notifier.release(filteredArr);
	return res;
}

AObject *filter_not_null(NativeFuncInData) {
	auto filteredArr = withSetAsArray(notifier, args[0], [&](AObject *arr) {
		return array::filter_not_null(notifier, &arr, 1);
	});
	if (!filteredArr)
		return nullptr;
	filteredArr->retain();
	auto res = array::to_set(notifier, &filteredArr, 1);
	notifier.release(filteredArr);
	return res;
}

AObject *max_of(NativeFuncInData) {
	auto mapped = withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::map(notifier, cArgs, 2);
	});
	if (!mapped)
		return nullptr;
	mapped->retain();
	auto res = array::max_or_null(notifier, &mapped, 1);
	notifier.release(mapped);
	return res;
}

AObject *min_of(NativeFuncInData) {
	auto mapped = withSetAsArray(notifier, args[0], [&](AObject *arr) {
		AObject *cArgs[2] = {arr, args[1]};
		return array::map(notifier, cArgs, 2);
	});
	if (!mapped)
		return nullptr;
	mapped->retain();
	auto res = array::min_or_null(notifier, &mapped, 1);
	notifier.release(mapped);
	return res;
}

} // namespace set
} // namespace Libs
} // namespace Autolang

#endif
