#ifndef BITSET_HPP
#define BITSET_HPP

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#ifdef _MSC_VER
#include <intrin.h>
#endif


class InheritanceBitset {
  private:
	uint32_t size;
	uint64_t *bits;

  public:
	explicit InheritanceBitset(uint32_t maxSize = 0)
	    : size((maxSize + 63) / 64), bits(new uint64_t[size]{}) {}
	InheritanceBitset(const InheritanceBitset &) = delete;
	InheritanceBitset &operator=(const InheritanceBitset &) = delete;
	InheritanceBitset(InheritanceBitset &&other) noexcept
	    : size(other.size), bits(other.bits) {
		other.bits = nullptr;
	}
	void resize(uint32_t maxSize) {
		uint32_t newSize = (maxSize + 63) >> 6;

		if (newSize <= size)
			return;

		uint64_t *newBits = new uint64_t[newSize]{};
		std::memcpy(newBits, bits, sizeof(uint64_t) * size);

		delete[] bits;
		bits = newBits;
		size = newSize;
	}
	void from(InheritanceBitset &inheritance,
	          uint32_t maxSize) { // At compiler time
		if (this == &inheritance) {
			resize(maxSize);
			return;
		}
		delete[] bits;
		size = std::max((maxSize + 63) / 64, inheritance.size);
		bits = new uint64_t[size]{};
		std::memcpy(bits, inheritance.bits,
		            sizeof(uint64_t) * inheritance.size);
	}
	inline uint32_t getSize() { return size; }
	void set(uint32_t index) {
		uint32_t bitPosition = index >> 6;
		if (bitPosition >= size) {
			resize(index + 1);
		}
		bits[bitPosition] |= static_cast<uint64_t>(1) << (index & 63);
	}
	bool get(uint32_t index) {
		uint32_t bitPosition = index >> 6;
		if (bitPosition >= size)
			return false;
		return (bits[bitPosition]) & (static_cast<uint64_t>(1) << (index & 63));
	}
	bool empty() {
		if (size == 0)
			return true;
		for (uint32_t i = 0; i < size; ++i) {
			if (bits[i])
				return false;
		}
		return true;
	}
	template <typename Func> void forEachSetBit(Func &&fn) {
		// for (uint32_t block = 0; block < size; ++block) {
		// 	uint64_t v = bits[block];
		// 	while (v) {
		// 		uint32_t lsb = __builtin_ctzll(v); // lowest bit
		// 		uint32_t index = (block << 6) + lsb;
		// 		fn(index);
		// 		v &= v - 1; // clear lowest set bit
		// 	}
		// }
		for (uint32_t block = size; block-- > 0;) {
			uint64_t v = bits[block];
			while (v) {
#ifdef _MSC_VER
				unsigned long idx = 0;
				_BitScanReverse64(&idx, v);
				uint32_t lsb = static_cast<uint32_t>(idx); // highest bit
#else
				uint32_t lsb = 63 - __builtin_clzll(v); // highest bit
#endif
				uint32_t index = (block << 6) + lsb;
				fn(index);
				v ^= (static_cast<uint64_t>(1) << lsb); // clear highest set bit
			}
		}
	}
	~InheritanceBitset() {
		if (bits)
			delete[] bits;
	}
};

#endif