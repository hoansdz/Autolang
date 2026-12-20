#ifndef AREA_ALLOCATOR_CPP
#define AREA_ALLOCATOR_CPP

#include "AreaAllocator.hpp"

namespace Autolang {

template <size_t size> void AreaAllocator<size>::destroy(ANotifier& notifier) {
	// Mark active slots const first so native destructors (e.g. Map/Set) do not
	// recursively release self-referencing or sibling slots during arena teardown.
	auto *currentChunk = head;
	while (currentChunk != nullptr) {
		for (size_t i = 0; i < size; ++i) {
			auto &slot = currentChunk->data[i];
			if (slot.obj.flags & AObject::Flags::OBJ_IS_FREE)
				continue;
			slot.obj.flags |= AObject::Flags::OBJ_IS_CONST;
		}
		currentChunk = currentChunk->next;
	}
	currentChunk = head;
	// Free all slot
	while (currentChunk != nullptr) {
		for (size_t i = 0; i < size; ++i) {
			auto &slot = currentChunk->data[i];
			if (slot.obj.flags & AObject::Flags::OBJ_IS_FREE)
				continue;
			slot.obj.template free<true>(notifier);
		}
		currentChunk = currentChunk->next;
	}
	currentChunk = head;

	// Free chunk
	while (currentChunk != nullptr) {
		auto *nextChunk = currentChunk->next;
		delete currentChunk;
		currentChunk = nextChunk;
	}
	freeSlot = nullptr;
	head = nullptr;
	countObject = 0;
	currentManagedMemory = 0;
	changedMemory = false;
}

template void AreaAllocator<128>::destroy(ANotifier& notifier);

}

#endif