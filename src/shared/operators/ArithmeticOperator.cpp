#include "shared/DefaultOperator.hpp"
#include "backend/vm/ANotifier.hpp"
#include "backend/vm/AVM.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/default_functions/ConversionFunctions.hpp"
#include "shared/IntDivision.hpp"
#include <cmath>

namespace Autolang {
namespace DefaultFunction {

AObject *plus(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	if (!obj1 || !obj2) return nullptr;
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->i) + (obj2->i));
				case Autolang::DefaultClass::charClassId:
					return notifier.createChar(static_cast<AChar>((obj1->i) + (obj2->chr)));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->i) + (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->i) + (obj2->b));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString(AString::plus(obj1->i, obj2->str));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::charClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::charClassId: {
					std::string s1 = to_string(notifier, obj1);
					std::string s2 = to_string(notifier, obj2);
					return notifier.createString(s1 + s2);
				}
				case Autolang::DefaultClass::intClassId:
					return notifier.createChar(static_cast<AChar>((obj1->chr) + (obj2->i)));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString(
					    AString::plus(to_string(notifier, obj1).c_str(), obj2->str));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat((obj1->f) + (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->f) + (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createFloat((obj1->f) + (obj2->b));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString(AString::plus(obj1->f, obj2->str));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->b) + (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->b) + (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->b) + (obj2->b));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString(AString::plus(obj1->b ? "true" : "false", obj2->str));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::stringClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createString((*obj1->str) + (obj2->i));
				case Autolang::DefaultClass::charClassId:
					return notifier.createString((*obj1->str) + to_string(notifier, obj2).c_str());
				case Autolang::DefaultClass::floatClassId:
					return notifier.createString((*obj1->str) + (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createString((*obj1->str) +
					                             (obj2->b ? "true" : "false"));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString((*obj1->str) + (obj2->str));
				case Autolang::DefaultClass::nullClassId:
					return notifier.createString((*obj1->str) + "null");
				default: {
					std::string s = to_string(notifier, obj2);
					if (notifier.hasException())
						return nullptr;
					return notifier.createString((*obj1->str) + s.c_str());
				}
			}
		}
		case Autolang::DefaultClass::nullClassId: {
			if (obj2->type == Autolang::DefaultClass::stringClassId) {
				return notifier.createString(AString::plus("null", obj2->str));
			}
			break;
		}
		default: {
			if (obj2->type == Autolang::DefaultClass::stringClassId) {
				std::string s = to_string(notifier, obj1);
				if (notifier.hasException())
					return nullptr;
				return notifier.createString(AString::plus(s.c_str(), obj2->str));
			}
			break;
		}
	}
	notifier.throwException(
	    "Cannot plus " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *minus(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->i) - (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->i) - (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->i) - (obj2->b));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::charClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::charClassId:
					return notifier.createInt(static_cast<int64_t>(obj1->chr) - static_cast<int64_t>(obj2->chr));
				case Autolang::DefaultClass::intClassId:
					return notifier.createChar(static_cast<AChar>((obj1->chr) - (obj2->i)));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat((obj1->f) - (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->f) - (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createFloat((obj1->f) - (obj2->b));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->b) - (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->b) - (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->b) - (obj2->b));
				default:
					break;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot minus " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *mul(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->i) * (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->i) * (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->i) * (obj2->b));
				case Autolang::DefaultClass::stringClassId:
					return notifier.createString(obj2->str->repeat(obj1->i));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat((obj1->f) * (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->f) * (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createFloat((obj1->f) * (obj2->b));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createInt((obj1->b) * (obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat((obj1->b) * (obj2->f));
				case Autolang::DefaultClass::boolClassId:
					return notifier.createInt((obj1->b) * (obj2->b));
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::stringClassId: {
			if (obj2->type == Autolang::DefaultClass::intClassId) {
				return notifier.createString(obj1->str->repeat(obj2->i));
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot multiply " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *divide(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createInt(divideInt(obj1->i, obj2->i));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat((obj1->i) / (obj2->f));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createInt((obj1->i) / (obj2->b));
				}
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createFloat((obj1->f) / (obj2->i));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat((obj1->f) / (obj2->f));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createFloat((obj1->f) / (obj2->b));
				}
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createInt((obj1->b) / (obj2->i));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat((obj1->b) / (obj2->f));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createInt((obj1->b) / (obj2->b));
				}
				default:
					break;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot divide " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
divideByZero:;
	notifier.throwException(
	    ErrorCode::RuntimeDivisionByZero,
	    "Cannot divide by zero in / operation between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *mod(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createInt(remainderInt(obj1->i, obj2->i));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat(fmod((obj1->i), (obj2->f)));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createInt(obj1->i);
				}
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createFloat(fmod((obj1->f), (obj2->i)));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat(fmod((obj1->f), (obj2->f)));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createFloat(obj1->f);
				}
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::boolClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId: {
					if (obj2->i == 0)
						goto divideByZero;
					return notifier.createInt((obj1->b) % (obj2->i));
				}
				case Autolang::DefaultClass::floatClassId: {
					if (obj2->f == 0)
						goto divideByZero;
					return notifier.createFloat(fmod((obj1->b), (obj2->f)));
				}
				case Autolang::DefaultClass::boolClassId: {
					if (obj2->b == false)
						goto divideByZero;
					return notifier.createInt((obj1->b) % (obj2->b));
				}
				default:
					break;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot mod " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
divideByZero:;
	notifier.throwException(
	    ErrorCode::RuntimeDivisionByZero,
	    "Cannot divide by zero in % operation between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

} // namespace DefaultFunction
} // namespace Autolang
