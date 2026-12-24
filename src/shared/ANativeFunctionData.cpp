#include "shared/ANativeFunctionData.hpp"
#include "backend/vm/ANotifier.hpp"
#include "backend/vm/AVM.hpp"

#ifdef __EMSCRIPTEN__
#include "shared/JSFunction.hpp"
#elif __PYBIND11__
#include "shared/PYFunction.hpp"
#endif

#ifdef __EMSCRIPTEN__
namespace Autolang {

// {success, value} | {success, error} | {pending: promise}
EM_JS(emscripten::EM_VAL, call_js_function,
      (EM_VAL func_handle, EM_VAL this_handle, EM_VAL args_handle), {
	      let js_func = Emval.toValue(func_handle);
	      let js_this = Emval.toValue(this_handle);
	      let js_args = Emval.toValue(args_handle);

	      try {
		      let result = js_func.apply(js_this, js_args);
		      if (result && typeof result.then === "function") {
			      return Emval.toHandle({pending : result});
		      }
		      return Emval.toHandle({success : true, value : result});
	      } catch (error) {
		      let fullErrorLog = (error instanceof Error && error.stack)
		                             ? error.stack
		                             : String(error);

		      return Emval.toHandle({success : false, error : fullErrorLog});
	      }
      });

EM_ASYNC_JS(emscripten::EM_VAL, await_js_result, (EM_VAL call_handle), {
	let pending = Emval.toValue(call_handle).pending;

	try {
		return Emval.toHandle({success : true, value : await pending});
	} catch (error) {
		let fullErrorLog = (error instanceof Error && error.stack)
		                       ? error.stack
		                       : String(error);

		return Emval.toHandle({success : false, error : fullErrorLog});
	}
});

// Suspends the program only when the function returned a promise. A plain
// function returns at once, so it can also be called while another JS function
// is calling back into the program (suspending twice is impossible).
emscripten::val callAndAwaitJs(const val &func, const val &self, const val &args) {
	val response = val::take_ownership(call_js_function(
	    func.as_handle(), self.as_handle(), args.as_handle()));
	if (response["pending"].isUndefined()) {
		return response;
	}
	return val::take_ownership(await_js_result(response.as_handle()));
}

} // namespace Autolang
#endif

namespace Autolang {

AObject *ANativeFunctionData::operator()(NativeFuncInData) {
	switch (type) {
		case LAMBDA: {
			if (nativeLambda) {
				return nativeLambda(notifier, args, argSize);
			}
			return nullptr;
		}
#ifdef __EMSCRIPTEN__
		case JS_FUNCTION: {
			return callJSFunction(jsFunction, notifier, args, argSize);
		}
#endif
#ifdef __PYBIND11__
		case PY_FUNCTION: {
			return callPyFunction(pyFunction, notifier, args, argSize);
		}
#endif
		default: {
			return nullptr;
		}
	}
}

} // namespace Autolang
