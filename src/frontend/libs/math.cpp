#ifndef LIB_MATH_CPP
#define LIB_MATH_CPP

#include "math.hpp"
#include "frontend/ACompiler.hpp"
#include "shared/DefaultOperator.hpp"
#include "shared/Type.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <random>

namespace Autolang {
namespace Libs {
namespace Math {

static std::mt19937_64 &getRng() {
	static std::mt19937_64 rng(static_cast<uint64_t>(
	    std::chrono::high_resolution_clock::now().time_since_epoch().count()));
	return rng;
}

int64_t integer_pow(int64_t base, int64_t exp) {
	if (exp < 0)
		throw std::runtime_error("Exponent must be non-negative: got " +
		                         std::to_string(exp) + " (expected >= 0)");
	int64_t result = 1;
	while (exp > 0) {
		if (exp & 1)
			result *= base;
		base *= base;
		exp >>= 1;
	}
	return result;
}

AObject *random(NativeFuncInData) {
	auto &rng = getRng();

	if (argSize == 0) {
		std::uniform_real_distribution<double> dist(0.0, 1.0);
		return notifier.createFloat(dist(rng));
	}

	if (argSize == 2) {
		auto obj1 = args[0];
		auto obj2 = args[1];

		if (obj1->type == Autolang::DefaultClass::intClassId &&
		    obj2->type == Autolang::DefaultClass::intClassId) {

			int64_t min = obj1->i;
			int64_t max = obj2->i;

			if (min > max) {
				notifier.throwException("min > max: min=" +
				                        std::to_string(min) +
				                        ", max=" + std::to_string(max));
				return nullptr;
			}

			std::uniform_int_distribution<int64_t> dist(min, max);
			return notifier.createInt(dist(rng));
		}

		if ((obj1->type == Autolang::DefaultClass::floatClassId ||
		     obj1->type == Autolang::DefaultClass::intClassId) &&
		    (obj2->type == Autolang::DefaultClass::floatClassId ||
		     obj2->type == Autolang::DefaultClass::intClassId)) {

			double min = (obj1->type == Autolang::DefaultClass::intClassId)
			                 ? obj1->i
			                 : obj1->f;

			double max = (obj2->type == Autolang::DefaultClass::intClassId)
			                 ? obj2->i
			                 : obj2->f;

			if (min > max) {
				notifier.throwException("min > max: min=" +
				                        std::to_string(min) +
				                        ", max=" + std::to_string(max));
				return nullptr;
			}

			std::uniform_real_distribution<double> dist(min, max);
			return notifier.createFloat(dist(rng));
		}

		notifier.throwException(
		    "Wrong type: expected (Int, Int) or (Float, Float), got (" +
		    notifier.getClassName(obj1->type) + ", " +
		    notifier.getClassName(obj2->type) + ")");
		return nullptr;
	}

	notifier.throwException("Wrong number of arguments: expected 0 or 2, got " +
	                        std::to_string(argSize));
	return nullptr;
}

AObject *abs(NativeFuncInData) {
	auto obj = args[0];
	switch (obj->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createInt(static_cast<int64_t>(std::abs(obj->i)));
		case Autolang::DefaultClass::floatClassId:
			return notifier.createFloat(std::abs(obj->f));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj->type));
			return nullptr;
		}
	}
}

AObject *round(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createFloat(static_cast<double>(obj1->i));
		case Autolang::DefaultClass::floatClassId:
			return notifier.createFloat(std::round(obj1->f));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *round_to_int(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createInt(obj1->i);
		case Autolang::DefaultClass::floatClassId:
			return notifier.createInt(
			    static_cast<int64_t>(std::round(obj1->f)));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *floor(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createInt(obj1->i);
		case Autolang::DefaultClass::floatClassId:
			return notifier.createInt(
			    static_cast<int64_t>(std::floor(obj1->f)));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *ceil(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createInt(obj1->i);
		case Autolang::DefaultClass::floatClassId:
			return notifier.createInt(static_cast<int64_t>(std::ceil(obj1->f)));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *trunc(NativeFuncInData) {
	auto obj = args[0];
	switch (obj->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createInt(obj->i);
		case Autolang::DefaultClass::floatClassId:
			return notifier.createInt(static_cast<int64_t>(std::trunc(obj->f)));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj->type));
			return nullptr;
		}
	}
}

AObject *sin(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createFloat(std::sin(obj1->i));
		case Autolang::DefaultClass::floatClassId:
			return notifier.createFloat(std::sin(obj1->f));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *cos(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createFloat(std::cos(obj1->i));
		case Autolang::DefaultClass::floatClassId:
			return notifier.createFloat(std::cos(obj1->f));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *tan(NativeFuncInData) {
	auto obj1 = args[0];
	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			return notifier.createFloat(std::tan(obj1->i));
		case Autolang::DefaultClass::floatClassId:
			return notifier.createFloat(std::tan(obj1->f));
		default: {
			notifier.throwException("Wrong type: expected Int or Float, got " +
			                        notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *pow(NativeFuncInData) {
	if (argSize != 2)
		return nullptr;
	auto obj1 = args[0];
	auto obj2 = args[1];

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					try {
						return notifier.createInt(
						    integer_pow(obj1->i, obj2->i));
					} catch (const std::exception &e) {
						notifier.throwException(e.what());
						return nullptr;
					}
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat(std::pow(obj1->i, obj2->f));
				default: {
					notifier.throwException(
					    "Wrong type: expected Int or Float for exponent, got " +
					    notifier.getClassName(obj2->type));
					return nullptr;
				}
			}
		case Autolang::DefaultClass::floatClassId:
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat(std::pow(obj1->f, obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat(std::pow(obj1->f, obj2->f));
				default: {
					notifier.throwException(
					    "Wrong type: expected Int or Float for exponent, got " +
					    notifier.getClassName(obj2->type));
					return nullptr;
				}
			}
		default: {
			notifier.throwException(
			    "Wrong type: expected Int or Float for base, got " +
			    notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *fmod(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];

	switch (obj1->type) {
		case Autolang::DefaultClass::intClassId:
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat(std::fmod(obj1->i, obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat(std::fmod(obj1->i, obj2->f));
				default: {
					notifier.throwException(
					    "Wrong type: expected Int or Float for second argument, got " +
					    notifier.getClassName(obj2->type));
					return nullptr;
				}
			}
		case Autolang::DefaultClass::floatClassId:
			switch (obj2->type) {
				case Autolang::DefaultClass::intClassId:
					return notifier.createFloat(std::fmod(obj1->f, obj2->i));
				case Autolang::DefaultClass::floatClassId:
					return notifier.createFloat(std::fmod(obj1->f, obj2->f));
				default: {
					notifier.throwException(
					    "Wrong type: expected Int or Float for second argument, got " +
					    notifier.getClassName(obj2->type));
					return nullptr;
				}
			}
		default: {
			notifier.throwException(
			    "Wrong type: expected Int or Float for first argument, got " +
			    notifier.getClassName(obj1->type));
			return nullptr;
		}
	}
}

AObject *sqrt(NativeFuncInData) {
	auto obj = args[0];
	double val =
	    (obj->type == Autolang::DefaultClass::intClassId) ? obj->i : obj->f;
	if (val < 0) {
		notifier.throwException("Square root of negative number: got " +
		                        std::to_string(val) + " (expected >= 0)");
		return nullptr;
	}
	return notifier.createFloat(std::sqrt(val));
}

AObject *exp(NativeFuncInData) {
	auto obj = args[0];
	double val =
	    (obj->type == Autolang::DefaultClass::intClassId) ? obj->i : obj->f;
	return notifier.createFloat(std::exp(val));
}

AObject *log(NativeFuncInData) {
	auto obj = args[0];
	double val =
	    (obj->type == Autolang::DefaultClass::intClassId) ? obj->i : obj->f;
	if (val <= 0) {
		notifier.throwException("Logarithm of non-positive number: got " +
		                        std::to_string(val) + " (expected > 0)");
		return nullptr;
	}
	return notifier.createFloat(std::log(val));
}

AObject *m_min(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];

	if (obj1->type == Autolang::DefaultClass::intClassId &&
	    obj2->type == Autolang::DefaultClass::intClassId) {
		return notifier.createInt(std::min(obj1->i, obj2->i));
	}

	double v1 =
	    (obj1->type == Autolang::DefaultClass::intClassId) ? obj1->i : obj1->f;
	double v2 =
	    (obj2->type == Autolang::DefaultClass::intClassId) ? obj2->i : obj2->f;
	return notifier.createFloat(std::min(v1, v2));
}

AObject *m_max(NativeFuncInData) {
	auto obj1 = args[0];
	auto obj2 = args[1];

	if (obj1->type == Autolang::DefaultClass::intClassId &&
	    obj2->type == Autolang::DefaultClass::intClassId) {
		return notifier.createInt(std::max(obj1->i, obj2->i));
	}

	double v1 =
	    (obj1->type == Autolang::DefaultClass::intClassId) ? obj1->i : obj1->f;
	double v2 =
	    (obj2->type == Autolang::DefaultClass::intClassId) ? obj2->i : obj2->f;
	return notifier.createFloat(std::max(v1, v2));
}

AObject *sign(NativeFuncInData) {
	auto obj = args[0];
	if (obj->type == Autolang::DefaultClass::intClassId) {
		int64_t val = obj->i;
		return notifier.createInt(val > 0 ? 1 : (val < 0 ? -1 : 0));
	}
	double val = obj->f;
	if (std::isnan(val) || val == 0.0) return notifier.createFloat(val);
	return notifier.createFloat(val > 0.0 ? 1.0 : -1.0);
}

AObject *ln(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::log(val));
}

AObject *log2(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::log2(val));
}

AObject *log10(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::log10(val));
}

AObject *asin(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::asin(val));
}

AObject *acos(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::acos(val));
}

AObject *atan(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::atan(val));
}

AObject *atan2(NativeFuncInData) {
	double y = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double x = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	return notifier.createFloat(std::atan2(y, x));
}

AObject *sinh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::sinh(val));
}

AObject *cosh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::cosh(val));
}

AObject *tanh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::tanh(val));
}

AObject *asinh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::asinh(val));
}

AObject *acosh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::acosh(val));
}

AObject *atanh(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::atanh(val));
}

AObject *hypot(NativeFuncInData) {
	double x = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double y = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	return notifier.createFloat(std::hypot(x, y));
}

AObject *ieee_rem(NativeFuncInData) {
	double x = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double y = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	return notifier.createFloat(std::remainder(x, y));
}

AObject *cbrt(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::cbrt(val));
}

AObject *expm1(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::expm1(val));
}

AObject *ln1p(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::log1p(val));
}

AObject *log_base(NativeFuncInData) {
	double x = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double base = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	if (x <= 0.0 || base <= 0.0 || base == 1.0) {
		notifier.throwException(
		    "Invalid arguments for log with base: value=" + std::to_string(x) +
		    ", base=" + std::to_string(base) +
		    " (expected value > 0, base > 0, and base != 1)");
		return nullptr;
	}
	return notifier.createFloat(std::log(x) / std::log(base));
}

AObject *with_sign(NativeFuncInData) {
	double mag = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double s = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	return notifier.createFloat(std::copysign(mag, s));
}

AObject *next_up(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::nextafter(val, std::numeric_limits<double>::infinity()));
}

AObject *next_down(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	return notifier.createFloat(std::nextafter(val, -std::numeric_limits<double>::infinity()));
}

AObject *next_after(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	double dir = (args[1]->type == Autolang::DefaultClass::intClassId) ? args[1]->i : args[1]->f;
	return notifier.createFloat(std::nextafter(val, dir));
}

AObject *ulp(NativeFuncInData) {
	double val = (args[0]->type == Autolang::DefaultClass::intClassId) ? args[0]->i : args[0]->f;
	if (std::isnan(val)) return notifier.createFloat(std::numeric_limits<double>::quiet_NaN());
	if (std::isinf(val)) return notifier.createFloat(std::numeric_limits<double>::infinity());
	if (val == 0.0) return notifier.createFloat(std::numeric_limits<double>::denorm_min());
	double next = std::nextafter(std::abs(val), std::numeric_limits<double>::infinity());
	return notifier.createFloat(next - std::abs(val));
}

void init(Autolang::ACompiler &compiler) {
	auto nativeMap = ANativeMap();
	nativeMap.reserve(40);

	nativeMap.emplace("round", &Math::round);
	nativeMap.emplace("floor", &Math::floor);
	nativeMap.emplace("ceil", &Math::ceil);
	nativeMap.emplace("trunc", &Math::trunc);
	nativeMap.emplace("pow", &Math::pow);
	nativeMap.emplace("abs", &Math::abs);
	nativeMap.emplace("sin", &Math::sin);
	nativeMap.emplace("cos", &Math::cos);
	nativeMap.emplace("tan", &Math::tan);
	nativeMap.emplace("fmod", &Math::fmod);
	nativeMap.emplace("random", &Math::random);

	nativeMap.emplace("sqrt", &Math::sqrt);
	nativeMap.emplace("min", &Math::m_min);
	nativeMap.emplace("max", &Math::m_max);
	nativeMap.emplace("log", &Math::log);
	nativeMap.emplace("exp", &Math::exp);

	nativeMap.emplace("sign", &Math::sign);
	nativeMap.emplace("ln", &Math::ln);
	nativeMap.emplace("log2", &Math::log2);
	nativeMap.emplace("log10", &Math::log10);
	nativeMap.emplace("asin", &Math::asin);
	nativeMap.emplace("acos", &Math::acos);
	nativeMap.emplace("atan", &Math::atan);
	nativeMap.emplace("atan2", &Math::atan2);
	nativeMap.emplace("sinh", &Math::sinh);
	nativeMap.emplace("cosh", &Math::cosh);
	nativeMap.emplace("tanh", &Math::tanh);
	nativeMap.emplace("asinh", &Math::asinh);
	nativeMap.emplace("acosh", &Math::acosh);
	nativeMap.emplace("atanh", &Math::atanh);
	nativeMap.emplace("hypot", &Math::hypot);
	nativeMap.emplace("ieee_rem", &Math::ieee_rem);
	nativeMap.emplace("cbrt", &Math::cbrt);
	nativeMap.emplace("expm1", &Math::expm1);
	nativeMap.emplace("ln1p", &Math::ln1p);
	nativeMap.emplace("log_base", &Math::log_base);
	nativeMap.emplace("with_sign", &Math::with_sign);
	nativeMap.emplace("next_up", &Math::next_up);
	nativeMap.emplace("next_down", &Math::next_down);
	nativeMap.emplace("next_after", &Math::next_after);
	nativeMap.emplace("ulp", &Math::ulp);
	nativeMap.emplace("round", &Math::round);
	nativeMap.emplace("roundToInt", &Math::round_to_int);
	nativeMap.emplace("roundToLong", &Math::round_to_int);
	nativeMap.emplace("truncate", &Math::trunc);

	std::string mathSource = R"###(
@native("roundToInt") static fun Math.roundToInt(value: Float): Int
@native("roundToLong") static fun Math.roundToLong(value: Float): Int
@native("trunc") static fun Math.trunc(value: Float): Int
@native("truncate") static fun Math.truncate(value: Float): Int
@native("exp") static fun Math.exp(value: Float): Float
@native("log") static fun Math.log(value: Float): Float
@native("ln") static fun Math.ln(value: Float): Float
@native("log2") static fun Math.log2(value: Float): Float
@native("log10") static fun Math.log10(value: Float): Float

@native("sin") static fun Math.sin(value: Float): Float
@native("sin") static fun Math.sin(value: Int): Float
@native("cos") static fun Math.cos(value: Float): Float
@native("cos") static fun Math.cos(value: Int): Float
@native("tan") static fun Math.tan(value: Float): Float
@native("tan") static fun Math.tan(value: Int): Float

@native("asin") static fun Math.asin(value: Float): Float
@native("acos") static fun Math.acos(value: Float): Float
@native("atan") static fun Math.atan(value: Float): Float
@native("atan2") static fun Math.atan2(y: Float, x: Float): Float

@native("sinh") static fun Math.sinh(value: Float): Float
@native("cosh") static fun Math.cosh(value: Float): Float
@native("tanh") static fun Math.tanh(value: Float): Float
@native("asinh") static fun Math.asinh(value: Float): Float
@native("acosh") static fun Math.acosh(value: Float): Float
@native("atanh") static fun Math.atanh(value: Float): Float

@native("hypot") static fun Math.hypot(x: Float, y: Float): Float
@native("ieee_rem") static fun Math.IEEErem(x: Float, y: Float): Float
@native("cbrt") static fun Math.cbrt(value: Float): Float
@native("cbrt") static fun Math.cbrt(value: Int): Float
@native("expm1") static fun Math.expm1(value: Float): Float
@native("ln1p") static fun Math.ln1p(value: Float): Float
@native("log_base") static fun Math.log(value: Float, base: Float): Float
@native("with_sign") static fun Math.withSign(value: Float, sign: Float): Float
@native("next_up") static fun Math.nextUp(value: Float): Float
@native("next_down") static fun Math.nextDown(value: Float): Float
@native("next_after") static fun Math.nextAfter(value: Float, direction: Float): Float
@native("ulp") static fun Math.ulp(value: Float): Float

@native("fmod") static fun Math.fmod(num1: Float, num2: Float): Float
@native("random") static fun Math.random(): Float
@native("random") static fun Math.random(minValue: Int, maxValue: Int): Int
@native("random") static fun Math.random(minValue: Float, maxValue: Float): Float

@native("roundToInt") fun roundToInt(value: Float): Int
@native("roundToLong") fun roundToLong(value: Float): Int
@native("trunc") fun trunc(value: Float): Int
@native("truncate") fun truncate(value: Float): Int
@native("cbrt") fun cbrt(value: Float): Float
@native("cbrt") fun cbrt(value: Int): Float
@native("exp") fun exp(value: Float): Float
@native("expm1") fun expm1(value: Float): Float
@native("ln") fun ln(value: Float): Float
@native("ln1p") fun ln1p(value: Float): Float
@native("log2") fun log2(value: Float): Float
@native("log10") fun log10(value: Float): Float
@native("sin") fun sin(value: Float): Float
@native("sin") fun sin(value: Int): Float
@native("cos") fun cos(value: Float): Float
@native("cos") fun cos(value: Int): Float
@native("tan") fun tan(value: Float): Float
@native("tan") fun tan(value: Int): Float
@native("asin") fun asin(value: Float): Float
@native("acos") fun acos(value: Float): Float
@native("atan") fun atan(value: Float): Float
@native("atan2") fun atan2(y: Float, x: Float): Float
@native("sinh") fun sinh(value: Float): Float
@native("cosh") fun cosh(value: Float): Float
@native("tanh") fun tanh(value: Float): Float
@native("asinh") fun asinh(value: Float): Float
@native("acosh") fun acosh(value: Float): Float
@native("atanh") fun atanh(value: Float): Float
@native("hypot") fun hypot(x: Float, y: Float): Float
@native("ieee_rem") fun IEEErem(x: Float, y: Float): Float
@native("with_sign") fun withSign(value: Float, sign: Float): Float
@native("next_up") fun nextUp(value: Float): Float
@native("next_down") fun nextDown(value: Float): Float
@native("next_after") fun nextAfter(value: Float, direction: Float): Float
@native("ulp") fun ulp(value: Float): Float
    )###";
	if (compiler.parserContext.kotlinCompatEnabled) {
		mathSource += "\ntypealias kotlin.math = Math\n";
	}
	compiler.registerBuiltInLibrary("std/math", mathSource.c_str(),
	                                LibraryConfig(false), std::move(nativeMap));
}

} // namespace Math
} // namespace Libs
} // namespace Autolang
#endif
