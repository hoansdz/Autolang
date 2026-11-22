#ifndef FUNCTION_FLAGS_HPP
#define FUNCTION_FLAGS_HPP

#include <iostream>

namespace Autolang {

enum FunctionFlags : uint32_t {
	FUNC_IS_CONSTRUCTOR = 1u << 0,
	FUNC_IS_VIRTUAL = 1u << 1,
	FUNC_RETURN_NULLABLE = 1u << 2,
	FUNC_PUBLIC = 1u << 3,
	FUNC_PRIVATE = 1u << 4,
	FUNC_PROTECTED = 1u << 5,
	FUNC_IS_NATIVE = 1u << 6,
	FUNC_IS_STATIC = 1u << 7,
	FUNC_OVERRIDE = 1u << 8,
	FUNC_NO_OVERRIDE = 1u << 9,
	FUNC_IS_DATA_CONSTRUCTOR = 1u << 10,
	FUNC_WAIT_INPUT = 1u << 11,
	FUNC_HAS_BODY = 1u << 12,
	FUNC_SKIP_LOAD = 1u << 13,
	FUNC_UNUSABLE = 1u << 14,
	FUNC_IS_OPERATOR = 1u << 15,
	FUNC_IS_IMPLICIT = 1u << 16,
	FUNC_NULLABLE_RECEIVER = 1u << 17,
	FUNC_IS_BUILTIN = 1u << 18
};

}

#endif