#include "backend/libs/collection_cursor.hpp"

namespace Autolang {
namespace Libs {

namespace {

template <typename Container> class TypedLoopCursor : public LoopCursor {
  public:
	TypedLoopCursor(ANotifier &notifier, AObject *source, void *container)
	    : notifier(notifier),
	      cursor(notifier, source, *static_cast<Container *>(container)) {}

	bool next(AObject **key, AObject **value) override {
		auto entry = cursor.next();
		if (!entry)
			return false;
		if constexpr (std::is_same_v<typename Container::value_type,
		                             typename Container::key_type>) {
			*key = toObject(*entry);
		} else {
			*key = toObject(entry->first);
			if (value) {
				*value = copyValue(entry->second);
				(*value)->retain();
			}
		}
		(*key)->retain();
		return true;
	}

  private:
	ANotifier &notifier;
	CollectionCursor<Container> cursor;

	inline AObject *toObject(int64_t key) { return notifier.createInt(key); }
	inline AObject *toObject(double key) { return notifier.createFloat(key); }
	inline AObject *toObject(AObject *key) { return key; }
	// Int and Float objects are changed in place by operators such as `+=`, so
	// the loop variable gets its own object
	inline AObject *copyValue(AObject *value) {
		if (!value)
			return DefaultClass::nullObject;
		switch (value->type) {
			case DefaultClass::intClassId:
				return notifier.createInt(value->i);
			case DefaultClass::floatClassId:
				return notifier.createFloat(value->f);
			default:
				return value;
		}
	}
};

inline void releaseVariable(ANotifier &notifier, AObject **variable) {
	if (variable && *variable) {
		AObject *old = *variable;
		*variable = nullptr;
		notifier.release(old);
	}
}

} // namespace

LoopCursor *LoopCursor::fromSet(ANotifier &notifier, AObject *source) {
	auto setData = static_cast<set::AUnorderedSet *>(source->data->data);
	switch (setData->type) {
		case DefaultClass::intClassId:
			return new TypedLoopCursor<set::IntHashSet>(notifier, source,
			                                            setData->data);
		case DefaultClass::floatClassId:
			return new TypedLoopCursor<set::FloatHashSet>(notifier, source,
			                                              setData->data);
		case DefaultClass::stringClassId:
			return new TypedLoopCursor<set::StringHashSet>(notifier, source,
			                                               setData->data);
		default:
			return new TypedLoopCursor<set::ObjectHashSet>(notifier, source,
			                                               setData->data);
	}
}

LoopCursor *LoopCursor::fromMap(ANotifier &notifier, AObject *source) {
	auto mapData = static_cast<map::AHashMap *>(source->data->data);
	switch (mapData->type) {
		case DefaultClass::intClassId:
			return new TypedLoopCursor<map::IntHashMap>(notifier, source,
			                                            mapData->data);
		case DefaultClass::floatClassId:
			return new TypedLoopCursor<map::FloatHashMap>(notifier, source,
			                                              mapData->data);
		case DefaultClass::stringClassId:
			return new TypedLoopCursor<map::StringHashMap>(notifier, source,
			                                               mapData->data);
		default:
			return new TypedLoopCursor<map::ObjectHashMap>(notifier, source,
			                                               mapData->data);
	}
}

bool stepCollectionLoop(ANotifier &notifier, AObject *source, bool isMap,
                        AObject **iterator, AObject **key, AObject **value) {
	releaseVariable(notifier, key);
	releaseVariable(notifier, value);
	if (*iterator == DefaultClass::nullObject) {
		auto cursor = isMap ? LoopCursor::fromMap(notifier, source)
		                    : LoopCursor::fromSet(notifier, source);
		*iterator = notifier.createNativeData(source->type, cursor,
		                                      LoopCursor::destroy);
		(*iterator)->retain();
	}
	auto cursor = static_cast<LoopCursor *>((*iterator)->data->data);
	if (cursor->next(key, value))
		return true;
	releaseVariable(notifier, iterator);
	return false;
}

} // namespace Libs
} // namespace Autolang
