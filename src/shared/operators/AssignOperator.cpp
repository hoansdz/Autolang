#include "shared/DefaultOperator.hpp"
#include "backend/libs/array.hpp"
#include "backend/vm/ANotifier.hpp"
#include "backend/vm/AVM.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/default_functions/ConversionFunctions.hpp"
#include "shared/IntDivision.hpp"
#include <cmath>

namespace Autolang {
namespace DefaultFunction {

static inline void assignIntSlot(ANotifier &notifier, AObject *obj1, void *ptr,
                                 int64_t newVal) {
	AObject **slotPtr = static_cast<AObject **>(ptr);
	if (obj1 && !(obj1->flags & AObject::Flags::OBJ_IS_CONST) &&
	    obj1->refCount <= 2 && *slotPtr == obj1) {
		obj1->i = newVal;
		return;
	}
	auto newObj = notifier.createInt(newVal);
	newObj->retain();
	AObject *oldSlot = *slotPtr;
	*slotPtr = newObj;
	if (oldSlot) {
		notifier.release(oldSlot);
	}
}

static inline void assignFloatSlot(ANotifier &notifier, AObject *obj1,
                                   void *ptr, double newVal) {
	AObject **slotPtr = static_cast<AObject **>(ptr);
	if (obj1 && !(obj1->flags & AObject::Flags::OBJ_IS_CONST) &&
	    obj1->refCount <= 2 && *slotPtr == obj1) {
		obj1->f = newVal;
		return;
	}
	auto newObj = notifier.createFloat(newVal);
	newObj->retain();
	AObject *oldSlot = *slotPtr;
	*slotPtr = newObj;
	if (oldSlot) {
		notifier.release(oldSlot);
	}
}

static inline void assignCharSlot(ANotifier &notifier, AObject *obj1, void *ptr,
                                  AChar newVal) {
	AObject **slotPtr = static_cast<AObject **>(ptr);
	if (obj1 && !(obj1->flags & AObject::Flags::OBJ_IS_CONST) &&
	    obj1->refCount <= 2 && *slotPtr == obj1) {
		obj1->chr = newVal;
		return;
	}
	auto newObj = notifier.createChar(newVal);
	newObj->retain();
	AObject *oldSlot = *slotPtr;
	*slotPtr = newObj;
	if (oldSlot) {
		notifier.release(oldSlot);
	}
}

AObject *plus_eq(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	void *ptr = notifier.vm->pointerVariable;
	ClassId ptrClassId = notifier.vm->pointerClassId;
	notifier.vm->pointerVariable = nullptr;
	notifier.vm->pointerClassId = 0;

	if (ptr != nullptr) {
		switch (ptrClassId) {
			case Autolang::DefaultClass::intClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i + obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignIntSlot(notifier, obj1, ptr,
						              obj1->i + static_cast<int64_t>(obj2->f));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i + obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::charClassId: {
				if (obj2->type == Autolang::DefaultClass::intClassId) {
					assignCharSlot(notifier, obj1, ptr,
					               static_cast<AChar>(obj1->chr + obj2->i));
					return nullptr;
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f + obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f + obj2->f);
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f + obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::stringClassId: {
				AString *resStr = nullptr;
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						resStr = (*obj1->str) + obj2->i;
						break;
					case Autolang::DefaultClass::charClassId: {
						std::string s = to_string(notifier, obj2);
						resStr = (*obj1->str) + s.c_str();
						break;
					}
					case Autolang::DefaultClass::floatClassId:
						resStr = (*obj1->str) + obj2->f;
						break;
					case Autolang::DefaultClass::boolClassId:
						resStr = (*obj1->str) + (obj2->b ? "true" : "false");
						break;
					case Autolang::DefaultClass::stringClassId:
						resStr = (*obj1->str) + obj2->str;
						break;
					case Autolang::DefaultClass::nullClassId:
						resStr = (*obj1->str) + "null";
						break;
					default: {
						std::string s = to_string(notifier, obj2);
						if (notifier.hasException())
							return nullptr;
						resStr = (*obj1->str) + s.c_str();
						break;
					}
				}
				if (resStr) {
					auto oldObj = obj1;
					auto newStrObj = notifier.createString(resStr);
					newStrObj->retain();
					(*static_cast<AObject **>(ptr)) = newStrObj;
					notifier.release(oldObj);
					return nullptr;
				}
				break;
			}
			default: {
				if (ptrClassId == Autolang::DefaultClass::arrayClassId ||
				    (obj1 && (obj1->flags & AObject::Flags::OBJ_IS_ARRAY))) {
					AObject *newArrObj = Libs::array::plus(notifier, args, argSize);
					if (newArrObj) {
						auto oldObj = obj1;
						newArrObj->retain();
						(*static_cast<AObject **>(ptr)) = newArrObj;
						notifier.release(oldObj);
						return nullptr;
					}
				}
				break;
			}
		}
	}

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->i += obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->i += obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->i += obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::charClassId: {
			if (obj2->type == Autolang::DefaultClass::intClassId) {
				obj1->chr = static_cast<AChar>(obj1->chr + obj2->i);
				return nullptr;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->f += obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->f += obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->f += obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::stringClassId: {
			AString *resStr = nullptr;
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					resStr = (*obj1->str) + obj2->i;
					break;
				case Autolang::DefaultClass::charClassId: {
					std::string s = to_string(notifier, obj2);
					resStr = (*obj1->str) + s.c_str();
					break;
				}
				case Autolang::DefaultClass::floatClassId:
					resStr = (*obj1->str) + obj2->f;
					break;
				case Autolang::DefaultClass::boolClassId:
					resStr = (*obj1->str) + (obj2->b ? "true" : "false");
					break;
				case Autolang::DefaultClass::stringClassId:
					resStr = (*obj1->str) + obj2->str;
					break;
				case Autolang::DefaultClass::nullClassId:
					resStr = (*obj1->str) + "null";
					break;
				default: {
					std::string s = to_string(notifier, obj2);
					if (notifier.hasException())
						return nullptr;
					resStr = (*obj1->str) + s.c_str();
					break;
				}
			}
			if (resStr) {
				auto oldObj = obj1;
				auto newStrObj = notifier.createString(resStr);
				newStrObj->retain();
				if (ptr) {
					(*static_cast<AObject **>(ptr)) = newStrObj;
				}
				notifier.release(oldObj);
				return nullptr;
			}
			break;
		}
		default: {
			if (obj1->flags & AObject::Flags::OBJ_IS_ARRAY) {
				AObject *newArrObj = Libs::array::plus(notifier, args, argSize);
				if (newArrObj) {
					auto oldObj = obj1;
					newArrObj->retain();
					if (ptr) {
						(*static_cast<AObject **>(ptr)) = newArrObj;
					}
					notifier.release(oldObj);
					return nullptr;
				}
			}
			break;
		}
	}
	notifier.throwException(
	    "Cannot use += between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *minus_eq(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	void *ptr = notifier.vm->pointerVariable;
	ClassId ptrClassId = notifier.vm->pointerClassId;
	notifier.vm->pointerVariable = nullptr;
	notifier.vm->pointerClassId = 0;

	if (ptr != nullptr) {
		switch (ptrClassId) {
			case Autolang::DefaultClass::intClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i - obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignIntSlot(notifier, obj1, ptr,
						              obj1->i - static_cast<int64_t>(obj2->f));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i - obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::charClassId: {
				if (obj2->type == Autolang::DefaultClass::intClassId) {
					assignCharSlot(notifier, obj1, ptr,
					               static_cast<AChar>(obj1->chr - obj2->i));
					return nullptr;
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f - obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f - obj2->f);
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f - obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			default: {
				if (ptrClassId == Autolang::DefaultClass::arrayClassId ||
				    (obj1 && (obj1->flags & AObject::Flags::OBJ_IS_ARRAY))) {
					AObject *newArrObj = Libs::array::minus(notifier, args, argSize);
					if (newArrObj) {
						auto oldObj = obj1;
						newArrObj->retain();
						(*static_cast<AObject **>(ptr)) = newArrObj;
						notifier.release(oldObj);
						return nullptr;
					}
				}
				break;
			}
		}
	}

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->i -= obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->i -= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->i -= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::charClassId: {
			if (obj2->type == Autolang::DefaultClass::intClassId) {
				obj1->chr = static_cast<AChar>(obj1->chr - obj2->i);
				return nullptr;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->f -= obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->f -= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->f -= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		default: {
			if (obj1->flags & AObject::Flags::OBJ_IS_ARRAY) {
				AObject *newArrObj = Libs::array::minus(notifier, args, argSize);
				if (newArrObj) {
					auto oldObj = obj1;
					newArrObj->retain();
					if (ptr) {
						(*static_cast<AObject **>(ptr)) = newArrObj;
					}
					notifier.release(oldObj);
					return nullptr;
				}
			}
			break;
		}
	}
	notifier.throwException(
	    "Cannot use -= between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *mul_eq(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	void *ptr = notifier.vm->pointerVariable;
	ClassId ptrClassId = notifier.vm->pointerClassId;
	notifier.vm->pointerVariable = nullptr;
	notifier.vm->pointerClassId = 0;

	if (ptr != nullptr) {
		switch (ptrClassId) {
			case Autolang::DefaultClass::intClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i * obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignIntSlot(notifier, obj1, ptr,
						              static_cast<int64_t>(obj1->i * obj2->f));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignIntSlot(notifier, obj1, ptr, obj1->i * obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f * obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f * obj2->f);
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						assignFloatSlot(notifier, obj1, ptr, obj1->f * obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::stringClassId: {
				if (obj2->type == Autolang::DefaultClass::intClassId) {
					AString *resStr = obj1->str->repeat(obj2->i);
					auto oldObj = obj1;
					auto newStrObj = notifier.createString(resStr);
					newStrObj->retain();
					(*static_cast<AObject **>(ptr)) = newStrObj;
					notifier.release(oldObj);
					return nullptr;
				}
				break;
			}
			default:
				break;
		}
	}

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->i *= obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->i *= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->i *= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					obj1->f *= obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					obj1->f *= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					obj1->f *= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::stringClassId: {
			if (obj2->type == Autolang::DefaultClass::intClassId) {
				AString *resStr = obj1->str->repeat(obj2->i);
				auto oldObj = obj1;
				auto newStrObj = notifier.createString(resStr);
				newStrObj->retain();
				if (ptr) {
					(*static_cast<AObject **>(ptr)) = newStrObj;
				}
				notifier.release(oldObj);
				return nullptr;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot use *= between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *divide_eq(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	void *ptr = notifier.vm->pointerVariable;
	ClassId ptrClassId = notifier.vm->pointerClassId;
	notifier.vm->pointerVariable = nullptr;
	notifier.vm->pointerClassId = 0;

	if (ptr != nullptr) {
		switch (ptrClassId) {
			case Autolang::DefaultClass::intClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						if (obj2->i == 0)
							goto divideByZero;
						assignIntSlot(notifier, obj1, ptr, divideInt(obj1->i, obj2->i));
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						if (obj2->f == 0)
							goto divideByZero;
						assignIntSlot(notifier, obj1, ptr,
						              static_cast<int64_t>(obj1->i / obj2->f));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						if (obj2->b == false)
							goto divideByZero;
						assignIntSlot(notifier, obj1, ptr, obj1->i / obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						if (obj2->i == 0)
							goto divideByZero;
						assignFloatSlot(notifier, obj1, ptr, obj1->f / obj2->i);
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						if (obj2->f == 0)
							goto divideByZero;
						assignFloatSlot(notifier, obj1, ptr, obj1->f / obj2->f);
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						if (obj2->b == false)
							goto divideByZero;
						assignFloatSlot(notifier, obj1, ptr, obj1->f / obj2->b);
						return nullptr;
					default:
						break;
				}
				break;
			}
			default:
				break;
		}
	}

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					if (obj2->i == 0)
						goto divideByZero;
					obj1->i = divideInt(obj1->i, obj2->i);
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					if (obj2->f == 0)
						goto divideByZero;
					obj1->i /= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					if (obj2->b == false)
						goto divideByZero;
					obj1->i /= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					if (obj2->i == 0)
						goto divideByZero;
					obj1->f /= obj2->i;
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					if (obj2->f == 0)
						goto divideByZero;
					obj1->f /= obj2->f;
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					if (obj2->b == false)
						goto divideByZero;
					obj1->f /= obj2->b;
					return nullptr;
				default:
					break;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot use /= between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;

divideByZero:;
	notifier.throwException(
	    ErrorCode::RuntimeDivisionByZero,
	    "Cannot divide by zero in /= operation between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *mod_eq(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];
	void *ptr = notifier.vm->pointerVariable;
	ClassId ptrClassId = notifier.vm->pointerClassId;
	notifier.vm->pointerVariable = nullptr;
	notifier.vm->pointerClassId = 0;

	if (ptr != nullptr) {
		switch (ptrClassId) {
			case Autolang::DefaultClass::intClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						if (obj2->i == 0)
							goto divideByZero;
						assignIntSlot(notifier, obj1, ptr, remainderInt(obj1->i, obj2->i));
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						if (obj2->f == 0)
							goto divideByZero;
						assignIntSlot(
						    notifier, obj1, ptr,
						    static_cast<int64_t>(std::fmod(obj1->i, obj2->f)));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						if (obj2->b == false)
							goto divideByZero;
						return nullptr;
					default:
						break;
				}
				break;
			}
			case Autolang::DefaultClass::floatClassId: {
				switch (obj2->type) {
					case Autolang::DefaultClass::intClassId:
						if (obj2->i == 0)
							goto divideByZero;
						assignFloatSlot(notifier, obj1, ptr,
						                std::fmod(obj1->f, obj2->i));
						return nullptr;
					case Autolang::DefaultClass::floatClassId:
						if (obj2->f == 0)
							goto divideByZero;
						assignFloatSlot(notifier, obj1, ptr,
						                std::fmod(obj1->f, obj2->f));
						return nullptr;
					case Autolang::DefaultClass::boolClassId:
						if (obj2->b == false)
							goto divideByZero;
						return nullptr;
					default:
						break;
				}
				break;
			}
			default:
				break;
		}
	}

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					if (obj2->i == 0)
						goto divideByZero;
					obj1->i = remainderInt(obj1->i, obj2->i);
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					if (obj2->f == 0)
						goto divideByZero;
					obj1->i = static_cast<int64_t>(std::fmod(obj1->i, obj2->f));
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					if (obj2->b == false)
						goto divideByZero;
					return nullptr;
				default:
					break;
			}
			break;
		}
		case Autolang::DefaultClass::floatClassId: {
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					if (obj2->i == 0)
						goto divideByZero;
					obj1->f = std::fmod(obj1->f, obj2->i);
					return nullptr;
				case Autolang::DefaultClass::floatClassId:
					if (obj2->f == 0)
						goto divideByZero;
					obj1->f = std::fmod(obj1->f, obj2->f);
					return nullptr;
				case Autolang::DefaultClass::boolClassId:
					if (obj2->b == false)
						goto divideByZero;
					return nullptr;
				default:
					break;
			}
			break;
		}
		default:
			break;
	}
	notifier.throwException(
	    "Cannot use %= between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;

divideByZero:;
	notifier.throwException(
	    ErrorCode::RuntimeDivisionByZero,
	    "Cannot divide by zero in %= operation between " +
	    notifier.vm->data.classes[obj1->type]->getName(notifier.vm->data) + " and " +
	    notifier.vm->data.classes[obj2->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *plus_plus(NativeFuncInData) {
	auto obj = args[0];
	switch (obj->type) {
		case Autolang::DefaultClass::charClassId:
			++obj->chr;
			return obj;
		case Autolang::DefaultClass::intClassId:
			++obj->i;
			return obj;
		case Autolang::DefaultClass::floatClassId:
			++obj->f;
			return obj;
		default:
			break;
	}
	notifier.throwException(
	    "Cannot use ++ operator on " +
	    notifier.vm->data.classes[obj->type]->getName(notifier.vm->data));
	return nullptr;
}

AObject *minus_minus(NativeFuncInData) {
	auto obj = args[0];
	switch (obj->type) {
		case Autolang::DefaultClass::charClassId:
			--obj->chr;
			return obj;
		case Autolang::DefaultClass::intClassId:
			--obj->i;
			return obj;
		case Autolang::DefaultClass::floatClassId:
			--obj->f;
			return obj;
		default:
			break;
	}
	notifier.throwException(
	    "Cannot use -- operator on " +
	    notifier.vm->data.classes[obj->type]->getName(notifier.vm->data));
	return nullptr;
}

} // namespace DefaultFunction
} // namespace Autolang
