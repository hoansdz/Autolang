#ifndef OBJECTMANAGER_CPP
#define OBJECTMANAGER_CPP

#include "ObjectManager.hpp"
#include "backend/vm/ANotifier.hpp"
#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "third_party/ankerl/unordered_dense.h"
#include <chrono>
#include <vector>

namespace Autolang {

namespace {

template <typename Fn>
static void visitOwnedChildren(AObject *obj, Fn &&fn) {
	if (!obj) {
		return;
	}
	switch (obj->type) {
		case DefaultClass::intClassId:
		case DefaultClass::charClassId:
		case DefaultClass::floatClassId:
		case DefaultClass::boolClassId:
		case DefaultClass::nullClassId:
		case DefaultClass::stringClassId:
		case DefaultClass::bytesClassId:
#ifndef NO_INCLUDE_LIBS_JSON
		case DefaultClass::jsonClassId:
#endif
#ifdef __EMSCRIPTEN__
		case DefaultClass::jsObjectClassId:
#elif __PYBIND11__
		case DefaultClass::pyObjectClassId:
#endif
			return;
		case DefaultClass::functionClassId: {
			if (obj->function && obj->function->args) {
				for (uint32_t i = 0; i < obj->function->size; ++i) {
					if (obj->function->args[i]) {
						fn(obj->function->args[i]);
					}
				}
			}
			return;
		}
		default:
			break;
	}

	const uint32_t flags = obj->flags;
	if (flags & AObject::Flags::OBJ_IS_BOX) {
		if (obj->boxedValue) {
			fn(obj->boxedValue);
		}
		return;
	}
	if (flags & AObject::Flags::OBJ_IS_NO_DATA) {
		return;
	}
#ifdef __EMSCRIPTEN__
	if (flags & AObject::Flags::OBJ_IS_JS_OBJECT) {
		return;
	}
#elif __PYBIND11__
	if (flags & AObject::Flags::OBJ_IS_PY_OBJECT) {
		return;
	}
#endif
	if (flags & AObject::Flags::OBJ_IS_HOST_OBJECT) {
		return;
	}
	// OBJ_IS_MAP and OBJ_IS_SET also set OBJ_IS_NATIVE_DATA, so check them first.
	if (flags & AObject::Flags::OBJ_IS_MAP) {
		if (!obj->data || !obj->data->data) {
			return;
		}
		auto *hashMapData = static_cast<Libs::map::AHashMap *>(obj->data->data);
		switch (hashMapData->type) {
			case DefaultClass::intClassId: {
				auto *map = static_cast<Libs::map::IntHashMap *>(hashMapData->data);
				for (auto &[k, v] : *map) {
					if (v) fn(v);
				}
				break;
			}
			case DefaultClass::floatClassId: {
				auto *map = static_cast<Libs::map::FloatHashMap *>(hashMapData->data);
				for (auto &[k, v] : *map) {
					if (v) fn(v);
				}
				break;
			}
			case DefaultClass::stringClassId: {
				auto *map = static_cast<Libs::map::StringHashMap *>(hashMapData->data);
				for (auto &[k, v] : *map) {
					if (k) fn(k);
					if (v) fn(v);
				}
				break;
			}
			default: {
				auto *map = static_cast<Libs::map::ObjectHashMap *>(hashMapData->data);
				for (auto &[k, v] : *map) {
					if (k) fn(k);
					if (v) fn(v);
				}
				break;
			}
		}
		return;
	}
	if (flags & AObject::Flags::OBJ_IS_SET) {
		if (!obj->data || !obj->data->data) {
			return;
		}
		auto *setData = static_cast<Libs::set::AUnorderedSet *>(obj->data->data);
		switch (setData->type) {
			case DefaultClass::intClassId:
			case DefaultClass::floatClassId:
				break;
			case DefaultClass::stringClassId: {
				auto *set = static_cast<Libs::set::StringHashSet *>(setData->data);
				for (AObject *k : *set) {
					if (k) fn(k);
				}
				break;
			}
			default: {
				auto *set = static_cast<Libs::set::ObjectHashSet *>(setData->data);
				for (AObject *k : *set) {
					if (k) fn(k);
				}
				break;
			}
		}
		return;
	}
	if (flags & AObject::Flags::OBJ_IS_NATIVE_DATA) {
		return;
	}
	if (flags & AObject::Flags::OBJ_IS_ARRAY) {
		if (obj->array && obj->array->objData &&
		    obj->array->key != DefaultClass::intClassId &&
		    obj->array->key != DefaultClass::floatClassId) {
			for (uint32_t i = 0; i < obj->array->size; ++i) {
				if (obj->array->objData[i]) {
					fn(obj->array->objData[i]);
				}
			}
		}
		return;
	}
	if ((flags & AObject::Flags::OBJ_HAS_MEMBER_DATA) && obj->member) {
		for (uint32_t i = 0; i < obj->member->size; ++i) {
			AObject *mem = (*obj->member)[i];
			if (mem) {
				fn(mem);
			}
		}
	}
}

} // namespace

size_t ObjectManager::collectGarbage() {
	if (isCollectingGC) {
		return 0;
	}
	isCollectingGC = true;
	++gcCount;
	std::chrono::steady_clock::time_point gcStart;
	if (trackDetailedMetrics) {
		gcStart = std::chrono::steady_clock::now();
	}
	auto finishGC = [&]() {
		if (trackDetailedMetrics) {
			auto gcEnd = std::chrono::steady_clock::now();
			gcTimeMs += std::chrono::duration<double, std::milli>(gcEnd - gcStart).count();
		}
		isCollectingGC = false;
	};

	constexpr uint32_t skipMask =
	    AObject::Flags::OBJ_IS_FREE | AObject::Flags::OBJ_IS_CONST;

	// 1. Collect all active non-const objects with their current refCounts.
	ankerl::unordered_dense::map<AObject *, int64_t> gcRefs;
	std::vector<AObject *> active;
	if (areaAllocator.countObject > 0) {
		active.reserve(areaAllocator.countObject);
	}
	for (auto *chunk = areaAllocator.getHead(); chunk != nullptr;
	     chunk = chunk->next) {
		for (size_t i = 0; i < 128; ++i) {
			AObject *obj = &chunk->data[i].obj;
			if (obj->flags & skipMask) {
				continue;
			}
			active.push_back(obj);
			gcRefs.emplace(obj, static_cast<int64_t>(obj->refCount));
		}
	}

	if (active.empty()) {
		finishGC();
		return 0;
	}

	// 2. Trial deletion: subtract internal references owned by active objects.
	for (AObject *obj : active) {
		visitOwnedChildren(obj, [&](AObject *child) {
			auto it = gcRefs.find(child);
			if (it != gcRefs.end()) {
				--it->second;
			}
		});
	}

	// 3. Seed reachability from externally rooted objects (gcRefs > 0)
	//    and unretained C++ temporaries (refCount == 0).
	std::vector<AObject *> worklist;
	worklist.reserve(active.size());
	for (AObject *obj : active) {
		if (obj->refCount == 0 || gcRefs[obj] > 0) {
			obj->flags |= AObject::Flags::OBJ_GC_MARKED;
			worklist.push_back(obj);
		}
	}

	for (size_t idx = 0; idx < worklist.size(); ++idx) {
		AObject *curr = worklist[idx];
		visitOwnedChildren(curr, [&](AObject *child) {
			if (child->flags & skipMask) {
				return;
			}
			if (child->flags & AObject::Flags::OBJ_GC_MARKED) {
				return;
			}
			child->flags |= AObject::Flags::OBJ_GC_MARKED;
			worklist.push_back(child);
		});
	}

	// 4. Partition: clear mark on live objects; isolate garbage with OBJ_IS_CONST
	//    so destructors skip sibling garbage while still releasing live children.
	std::vector<AObject *> garbage;
	for (AObject *obj : active) {
		if (obj->flags & AObject::Flags::OBJ_GC_MARKED) {
			obj->flags &= ~AObject::Flags::OBJ_GC_MARKED;
		} else {
			obj->flags |= AObject::Flags::OBJ_IS_CONST;
			garbage.push_back(obj);
		}
	}

	// 5. Sweep garbage objects (freeObjectData resets flags to OBJ_IS_FREE).
	for (AObject *g : garbage) {
		freeObjectData(g);
		g->refCount = 0;
		add(g);
	}

	finishGC();
	return garbage.size();
}

bool ObjectManager::checkAndCollectIfNeeded(size_t extraBytes) {
	const size_t limit = getMaxManagedMemory();
	const size_t current = getCurrentManagedMemory();
	if (current <= limit && extraBytes <= limit - current) {
		return true;
	}
	if (!enableGC || isCollectingGC) {
		return false;
	}

	const size_t before = current;
	collectGarbage();
	const size_t after = getCurrentManagedMemory();
	if (after > limit || extraBytes > limit - after) {
		return false;
	}

	const size_t projected = after + extraBytes;
	const size_t freed = (before > after) ? (before - after) : 0;
	const size_t safeCeiling = limit - (limit / 20);
	const size_t minYield = limit / 20;
	if (projected <= safeCeiling || freed >= minYield) {
		consecutiveLowYieldGC = 0;
		return true;
	}

	++consecutiveLowYieldGC;
	if (consecutiveLowYieldGC >= 3) {
		return false;
	}
	return true;
}

void releaseHostObjectHandle(ANotifier &notifier, uintptr_t handle) {
	if (notifier.vm && notifier.vm->data.manager.hostObjectRelease && handle != 0) {
		notifier.vm->data.manager.hostObjectRelease(handle);
	}
}

void ObjectManager::destroy() {
    for (size_t i = 0; i < intObjects.index; ++i) {
        intObjects.objects[i]->flags = AObject::Flags::OBJ_IS_FREE;
    }
    for (size_t i = 0; i < floatObjects.index; ++i) {
        floatObjects.objects[i]->flags = AObject::Flags::OBJ_IS_FREE;
    }
    areaAllocator.destroy(*notifier);
}

}

#endif
