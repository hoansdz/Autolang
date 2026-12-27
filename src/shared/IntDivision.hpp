#pragma once

#include <cstdint>
#include <limits>

namespace Autolang {
// Callers diagnose zero separately. C++ division and remainder are both
// undefined when the signed quotient cannot be represented.
inline int64_t divideInt(int64_t a, int64_t b) {
	return a == std::numeric_limits<int64_t>::min() && b == -1 ? a : a / b;
}

inline int64_t remainderInt(int64_t a, int64_t b) {
	return b == -1 ? 0 : a % b;
}
} // namespace Autolang
