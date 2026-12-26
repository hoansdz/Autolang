#ifndef LIBS_COLLECTION_CURSOR_HPP
#define LIBS_COLLECTION_CURSOR_HPP

#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/DefaultClass.hpp"
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

namespace Autolang {
namespace Libs {

// Walks a Set or a Map while script code may change that same collection.
//
// An iterator of the hash container is not usable here: adding can move the
// entries, removing moves the last entry into the free place, clearing leaves
// it pointing at nothing. The cursor therefore remembers the keys present when
// the walk starts, and looks each one up again when its turn comes:
//   - keys removed before their turn are skipped;
//   - keys added during the walk are not visited;
//   - values of a Map are the current ones.
// The cursor keeps the collection and the remembered keys alive.
template <typename Container> class CollectionCursor {
  public:
	using Key = typename Container::key_type;
	using Entry = typename Container::value_type;

	CollectionCursor(ANotifier &notifier, AObject *source, Container &container)
	    : notifier(notifier), source(source), container(container) {
		source->retain();
		keys.reserve(container.size());
		for (const auto &entry : container.values()) {
			Key key = keyOf(entry);
			if constexpr (keyIsObject)
				key->retain();
			keys.push_back(key);
		}
		notifier.addManagedMemory(managedBytes());
	}
	CollectionCursor(const CollectionCursor &) = delete;
	CollectionCursor &operator=(const CollectionCursor &) = delete;
	~CollectionCursor() {
		notifier.addManagedMemory(-managedBytes());
		if constexpr (keyIsObject) {
			for (Key key : keys)
				notifier.release(key);
		}
		notifier.release(source);
	}

	// Returns the next entry, or nullptr at the end. The pointer is valid only
	// until script code runs again.
	const Entry *next() {
		while (position < keys.size()) {
			const size_t index = position++;
			const auto &entries = container.values();
			// Nothing was removed before this place: no lookup needed
			if (index < entries.size() &&
			    isSameKey(keyOf(entries[index]), keys[index])) {
				return &entries[index];
			}
			auto found = container.find(keys[index]);
			if (found == container.end())
				continue;
			if constexpr (keyIsObject) {
				// Removed then added again with another equal object
				Key current = keyOf(*found);
				if (current != keys[index]) {
					current->retain();
					Key old = keys[index];
					keys[index] = current;
					notifier.release(old);
				}
			}
			return &*found;
		}
		return nullptr;
	}

  private:
	static constexpr bool keyIsObject = std::is_same_v<Key, AObject *>;

	ANotifier &notifier;
	AObject *source;
	Container &container;
	std::vector<Key> keys;
	size_t position = 0;

	inline int64_t managedBytes() const {
		return static_cast<int64_t>(keys.size() * sizeof(Key));
	}
	static inline Key keyOf(const Entry &entry) {
		if constexpr (std::is_same_v<Entry, Key>) {
			return entry;
		} else {
			return entry.first;
		}
	}
	// Compares bits, so a NaN key is equal to itself
	static inline bool isSameKey(const Key &a, const Key &b) {
		return std::memcmp(&a, &b, sizeof(Key)) == 0;
	}
};

// Range form for native functions that run a lambda for each entry. Key and
// value stay alive until the next step.
template <typename Container> class SafeEntries {
	using Cursor = CollectionCursor<Container>;
	using Key = typename Cursor::Key;
	static constexpr bool isMap =
	    !std::is_same_v<typename Cursor::Entry, Key>;

  public:
	using Item = std::conditional_t<isMap, std::pair<Key, AObject *>, Key>;

	SafeEntries(ANotifier &notifier, AObject *source, Container &container)
	    : notifier(notifier), cursor(notifier, source, container) {}
	~SafeEntries() { releaseValue(); }

	struct End {};
	struct Iterator {
		SafeEntries *owner;
		inline Item &operator*() const { return owner->item; }
		inline Iterator &operator++() {
			owner->step();
			return *this;
		}
		inline bool operator!=(End) const { return owner->hasItem; }
	};
	inline Iterator begin() {
		step();
		return Iterator{this};
	}
	inline End end() const { return End{}; }

  private:
	ANotifier &notifier;
	Cursor cursor;
	Item item{};
	AObject *heldValue = nullptr;
	bool hasItem = false;

	inline void releaseValue() {
		if (heldValue) {
			AObject *value = heldValue;
			heldValue = nullptr;
			notifier.release(value);
		}
	}
	inline void step() {
		releaseValue();
		auto entry = cursor.next();
		hasItem = entry != nullptr;
		if (!hasItem)
			return;
		if constexpr (isMap) {
			item = Item(entry->first, entry->second);
			heldValue = entry->second;
			if (heldValue)
				heldValue->retain();
		} else {
			item = *entry;
		}
	}
};

template <typename Container>
inline SafeEntries<Container> safeEntries(ANotifier &notifier, AObject *source,
                                          Container &container) {
	return SafeEntries<Container>(notifier, source, container);
}

// Position of a `for` loop over a Set or a Map, kept in a hidden variable
class LoopCursor {
  public:
	virtual ~LoopCursor() = default;
	// `key` and `value` come back retained; `value` may be null for a Set or
	// when the loop does not read it.
	virtual bool next(AObject **key, AObject **value) = 0;

	static LoopCursor *fromSet(ANotifier &notifier, AObject *source);
	static LoopCursor *fromMap(ANotifier &notifier, AObject *source);
	static inline void destroy(ANotifier &, void *cursor) {
		delete static_cast<LoopCursor *>(cursor);
	}
};

// One step of a `for` loop over a Set (`value` == nullptr) or a Map. Fills the
// loop variables and returns true, or returns false at the end of the loop.
bool stepCollectionLoop(ANotifier &notifier, AObject *source, bool isMap,
                        AObject **iterator, AObject **key, AObject **value);

} // namespace Libs
} // namespace Autolang

#endif
