#ifndef AREA_ALLOCATOR_HPP
#define AREA_ALLOCATOR_HPP

#include "shared/AObject.hpp"

namespace Autolang {

template <size_t size> class AreaAllocator {
  public:
	struct AreaChunkSlot {
		AObject obj;
		AreaChunkSlot *nextFree;
		AreaChunkSlot() : obj(), nextFree(nullptr) {
			obj.flags = AObject::Flags::OBJ_IS_FREE;
		}
	};

	struct AreaChunk {
		AreaChunkSlot data[size];
		AreaChunk *next;
		AreaChunk() : next(nullptr) {}
	};

  private:
	AreaChunk *head;
	AreaChunkSlot *freeSlot;

  public:
	size_t countObject;
	size_t maxManagedMemory;
	size_t currentManagedMemory;
	size_t peakManagedMemory;
	uint64_t allocatedBytes;
	uint64_t freedBytes;
	bool changedMemory;
	AreaAllocator()
	    : head(nullptr), freeSlot(nullptr), countObject(0),
	      maxManagedMemory(32 * 1024 * 1024), currentManagedMemory(0),
	      peakManagedMemory(0), allocatedBytes(0), freedBytes(0),
	      changedMemory(false) {}

	inline void resetMemoryStats() {
		peakManagedMemory = currentManagedMemory;
		allocatedBytes = 0;
		freedBytes = 0;
	}

	inline AObject *getObject() {
		currentManagedMemory += sizeof(AObject);
		allocatedBytes += sizeof(AObject);
		if (currentManagedMemory > peakManagedMemory) {
			peakManagedMemory = currentManagedMemory;
		}
		changedMemory = true;
		if (freeSlot != nullptr) {
			auto *slot = freeSlot;
			auto *obj = &slot->obj;
			obj->flags = 0;
			freeSlot = slot->nextFree;
			slot->nextFree = nullptr;
			return obj;
		}
		countObject += size;
		auto *newChunk = new AreaChunk();
		newChunk->data[0].obj.flags = 0;
		newChunk->next = head;
		head = newChunk;

		constexpr size_t s = size - 1;
		for (size_t i = 1; i < s; ++i) {
			newChunk->data[i].nextFree = &newChunk->data[i + 1];
		}
		freeSlot = &newChunk->data[1];
		return &newChunk->data[0].obj;
	}
	inline void release(AObject *obj) {
		AreaChunkSlot *slot = reinterpret_cast<AreaChunkSlot *>(obj);
		if (slot == freeSlot || slot->nextFree != nullptr) {
			return;
		}
		if (currentManagedMemory >= sizeof(AObject)) {
			currentManagedMemory -= sizeof(AObject);
		} else {
			currentManagedMemory = 0;
		}
		freedBytes += sizeof(AObject);
		changedMemory = true;
		obj->flags = AObject::Flags::OBJ_IS_FREE;
		slot->nextFree = freeSlot;
		freeSlot = slot;
	}

	inline void addManagedMemory(int64_t delta) {
		if (delta >= 0) {
			size_t add = static_cast<size_t>(delta);
			currentManagedMemory += add;
			allocatedBytes += add;
			if (currentManagedMemory > peakManagedMemory) {
				peakManagedMemory = currentManagedMemory;
			}
		} else {
			size_t neg = static_cast<size_t>(-delta);
			freedBytes += neg;
			if (currentManagedMemory >= neg) {
				currentManagedMemory -= neg;
			} else {
				currentManagedMemory = 0;
			}
		}
		changedMemory = true;
	}

	inline AreaChunk *getHead() const { return head; }

	void destroy(ANotifier &notifier);
};

} // namespace Autolang

#endif