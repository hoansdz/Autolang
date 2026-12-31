#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif
#include "Autolang.hpp"
#include "frontend/ProgramHandle.hpp"
#include <iostream>

int main() {
	using namespace Autolang;
	ACompiler compiler;

	// 1. Dynamic Formula Engine
	auto formula = compiler.compileProgram(R"(
		fun discountedPrice(price: Float, discountPercent: Float): Float {
			return price * (1.0 - discountPercent / 100.0)
		}
	)");
	auto fRes = formula->call("discountedPrice", {
	    RuntimeValue::makeFloat(200.0),
	    RuntimeValue::makeFloat(15.0),
	});
	std::cout << "Formula: " << fRes.value.floatVal << "\n";

	// 2. Business Rule Engine (Compile Once, Run Many)
	auto ruleProg = compiler.compileProgram(R"(
		fun approve(amount: Float, level: Int, remainingQuota: Float): Bool {
			return (amount <= remainingQuota) && (amount < 10000.0 || level >= 5)
		}
	)");
	auto approve = ruleProg->getFunction("approve");
	auto r1 = approve->call({
	    RuntimeValue::makeFloat(15000.0),
	    RuntimeValue::makeInt(6),
	    RuntimeValue::makeFloat(20000.0),
	});
	std::cout << "Rule approved: " << (r1.value.boolVal ? "true" : "false") << "\n";

	// 3. Data Transformation
	auto transform = compiler.compileProgram(R"(
		fun doubleAll(xs: Array<Int>): Array<Int> {
			val out = Array<Int>()
			for (x in xs) {
				out.add(x * 2)
			}
			return out
		}
	)");
	auto tRes = transform->call("doubleAll", {
	    RuntimeValue::makeArray({RuntimeValue::makeInt(1), RuntimeValue::makeInt(2), RuntimeValue::makeInt(3)}),
	});
	std::cout << "Transformed count: " << tRes.value.arrayVal.size() << "\n";

	// 4. Multiple programs interleaved on the same compiler
	auto pA = compiler.compileProgram("fun score(x: Int): Int { return x + 10 }");
	auto pB = compiler.compileProgram("fun score(x: Int): Int { return x * 5 }");
	std::cout << "Program A: " << pA->call("score", {RuntimeValue::makeInt(4)}).value.intVal << "\n";
	std::cout << "Program B: " << pB->call("score", {RuntimeValue::makeInt(4)}).value.intVal << "\n";
	std::cout << "Program A again: " << pA->call("score", {RuntimeValue::makeInt(6)}).value.intVal << "\n";

	formula->dispose();
	ruleProg->dispose();
	transform->dispose();
	pA->dispose();
	pB->dispose();
	return 0;
}
