#ifndef FUNCTION_EVENT_HPP
#define FUNCTION_EVENT_HPP

#ifdef __EMSCRIPTEN__
#include <emscripten/val.h>
using namespace emscripten;
#elif __PYBIND11__
#include "shared/PYFunction.hpp"
using namespace pybind11;
#endif

namespace Autolang {

enum FunctionEventType : uint8_t {
	FE_LAMBDA,
#ifdef __EMSCRIPTEN__
	FE_JS_FUNCTION,
#elif __PYBIND11__
	FE_PY_FUNCTION,
#endif
};

struct FunctionEvent {
	FunctionEventType type;
	union {
		std::function<void(std::string_view message)> nativeLambda;
#ifdef __EMSCRIPTEN__
		val jsFunction;
#elif __PYBIND11__
		py::object pyFunction;
#endif
	};
	FunctionEvent(std::function<void(std::string_view)> func) {
		type = FE_LAMBDA;
		new (&nativeLambda)
		    std::function<void(std::string_view)>(std::move(func));
	}
#ifdef __EMSCRIPTEN__
	FunctionEvent(val jsFunc) {
		type = FE_JS_FUNCTION;
		new (&jsFunction) val(std::move(jsFunc));
	}
#elif __PYBIND11__
	FunctionEvent(py::object pyFunc) {
		type = FE_PY_FUNCTION;
		new (&pyFunction) py::object(std::move(pyFunc));
	}
#endif
	FunctionEvent(const FunctionEvent &) = delete;
	FunctionEvent &operator=(const FunctionEvent &) = delete;
	inline void operator()(std::string_view message) {
		switch (type) {
			case FE_LAMBDA: {
				nativeLambda(message);
				break;
			}
#ifdef __EMSCRIPTEN__
			case FE_JS_FUNCTION: {
				jsFunction(val(std::string(message)));
				break;
			}
#elif __PYBIND11__
			case FE_PY_FUNCTION: {
				py::gil_scoped_acquire gil;
				pyFunction(std::string(message));
				break;
			}
#endif
		}
	}

	~FunctionEvent() {
		switch (type) {
			case FE_LAMBDA:
				nativeLambda.~function();
				break;
#ifdef __EMSCRIPTEN__
			case FE_JS_FUNCTION:
				jsFunction.~val();
				break;
#elif __PYBIND11__
			case FE_PY_FUNCTION: {
				py::gil_scoped_acquire gil;
				pyFunction.~object();
				break;
			}
#endif
			default:
				break;
		}
	}
};

} // namespace Autolang

#endif