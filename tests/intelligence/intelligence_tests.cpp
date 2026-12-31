#include "test_support.hpp"

namespace AutolangTests {

void runIntelligenceTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		Autolang::ACompiler reflCompiler;
		bool ok = true;
		reflCompiler.compileSource(
		    "@import(\"std/time\")\n"
		    "class User {\n"
		    "    var age: Int = 20;\n"
		    "    static var tag: String = \"admin\";\n"
		    "    fun getAge(): Int { return age; }\n"
		    "    static fun create(): User { return User(); }\n"
		    "}\n"
		    "val g_const_val: Int = 100;\n"
		    "var g_mut_var: String = \"hello\";\n"
		    "fun doAction(cb: (Int) -> Void): Void {}\n"
		);

		#define CHECK(cond, msg) if (!(cond)) { std::cerr << "FAIL: " << msg << "\n"; ok = false; }
		// 1. Members
		uint32_t ageId = reflCompiler.getMemberId("User", "age");
		CHECK(ageId != UINT32_MAX, "ageId != UINT32_MAX");
		CHECK(reflCompiler.isAvailableMember("User", "age"), "isAvailableMember User.age");
		CHECK(!reflCompiler.isMemberMethod(ageId), "!isMemberMethod ageId");
		CHECK(!reflCompiler.isMemberStatic(ageId), "!isMemberStatic ageId");
		CHECK(reflCompiler.getMemberParamCount(ageId) == -1, "getMemberParamCount ageId == -1");
		CHECK(std::string_view(reflCompiler.getMemberReturnType(ageId)) == "Int", "getMemberReturnType ageId == Int");

		uint32_t tagId = reflCompiler.getMemberId("User", "tag");
		CHECK(tagId != UINT32_MAX, "tagId != UINT32_MAX");
		CHECK(reflCompiler.isMemberStatic(tagId), "isMemberStatic tagId");

		uint32_t getAgeId = reflCompiler.getMemberId("User", "getAge");
		CHECK(getAgeId != UINT32_MAX, "getAgeId != UINT32_MAX");
		CHECK(reflCompiler.isMemberMethod(getAgeId), "isMemberMethod getAgeId");
		CHECK(!reflCompiler.isMemberStatic(getAgeId), "!isMemberStatic getAgeId");
		CHECK(reflCompiler.getMemberParamCount(getAgeId) == 0, "getMemberParamCount getAgeId == 0");
		CHECK(std::string_view(reflCompiler.getMemberReturnType(getAgeId)) == "Int", "getMemberReturnType getAgeId == Int");

		CHECK(reflCompiler.getMemberId("User", "nonExistentMember") == UINT32_MAX, "nonExistentMember getMemberId");
		CHECK(!reflCompiler.isAvailableMember("User", "nonExistentMember"), "nonExistentMember isAvailableMember");

		auto members = reflCompiler.getMembersForType("User");
		CHECK(!members.empty(), "User members not empty");

		// 2. Global variables
		uint32_t constValId = reflCompiler.getGlobalVariableId("g_const_val");
		CHECK(constValId != UINT32_MAX, "constValId != UINT32_MAX");
		CHECK(reflCompiler.isGlobalVariableConst(constValId), "isGlobalVariableConst constValId");
		CHECK(std::string_view(reflCompiler.getGlobalVariableType(constValId)) == "Int", "getGlobalVariableType constValId == Int");

		uint32_t mutVarId = reflCompiler.getGlobalVariableId("g_mut_var");
		CHECK(mutVarId != UINT32_MAX, "mutVarId != UINT32_MAX");
		CHECK(!reflCompiler.isGlobalVariableConst(mutVarId), "!isGlobalVariableConst mutVarId");
		CHECK(std::string_view(reflCompiler.getGlobalVariableType(mutVarId)) == "String", "getGlobalVariableType mutVarId == String");

		CHECK(reflCompiler.getGlobalVariableId("nonExistentVar") == UINT32_MAX, "nonExistentVar");

		// 3. Functions
		uint32_t funcId = reflCompiler.getFunctionId("doAction");
		CHECK(funcId != UINT32_MAX, "funcId != UINT32_MAX");
		CHECK(reflCompiler.getFunctionParamCount("doAction") == 1, "getFunctionParamCount doAction == 1");
		CHECK(reflCompiler.getFunctionReturnType("doAction") == "Void", "getFunctionReturnType doAction == Void");
		CHECK(reflCompiler.hasTrailingClosure("doAction"), "hasTrailingClosure doAction");

		CHECK(reflCompiler.getFunctionId("nonExistentFunc") == UINT32_MAX, "nonExistentFunc getFunctionId");
		CHECK(reflCompiler.getFunctionParamCount("nonExistentFunc") == -1, "nonExistentFunc getFunctionParamCount");

		// 4. New P0, P1, P2, P3 API checks
		uint32_t userTypeId = reflCompiler.getTypeId("User");
		CHECK(userTypeId != UINT32_MAX, "userTypeId != UINT32_MAX");
		CHECK(reflCompiler.getTypeId("Array") != UINT32_MAX, "Array getTypeId != UINT32_MAX");
		CHECK(reflCompiler.getTypeId("NonExistentType") == UINT32_MAX, "NonExistentType getTypeId == UINT32_MAX");

		uint32_t userAgeIdByType = reflCompiler.getMemberIdByType(userTypeId, "age");
		CHECK(userAgeIdByType == ageId, "userAgeIdByType == ageId");
		CHECK(reflCompiler.getMemberIdByType(UINT32_MAX, "age") == UINT32_MAX, "getMemberIdByType UINT32_MAX == UINT32_MAX");

		CHECK(std::string_view(reflCompiler.getMemberNameById(ageId)) == "age", "getMemberNameById ageId == age");
		CHECK(std::string_view(reflCompiler.getMemberNameById(UINT32_MAX)) == "", "getMemberNameById UINT32_MAX == empty");

		CHECK(reflCompiler.getMemberCountByType(userTypeId) > 0, "getMemberCountByType userTypeId > 0");
		CHECK(reflCompiler.getMemberCountByType(UINT32_MAX) == 0, "getMemberCountByType UINT32_MAX == 0");

		uint32_t arrayTypeId = reflCompiler.getTypeId("Array");
		uint32_t forEachId = reflCompiler.getMemberIdByType(arrayTypeId, "forEach");
		CHECK(forEachId != UINT32_MAX, "forEachId != UINT32_MAX");
		CHECK(reflCompiler.isMemberTrailingClosure(forEachId), "isMemberTrailingClosure forEachId");

		uint32_t mathTypeId = reflCompiler.getTypeId("Math");
		if (mathTypeId != UINT32_MAX) {
			uint32_t sqrtId = reflCompiler.getMemberIdByType(mathTypeId, "sqrt");
			if (sqrtId != UINT32_MAX) {
				CHECK(!reflCompiler.isMemberTrailingClosure(sqrtId), "!isMemberTrailingClosure sqrtId");
			}
		}

		CHECK(!reflCompiler.isMemberTrailingClosure(ageId), "!isMemberTrailingClosure ageId");
		CHECK(!reflCompiler.isMemberTrailingClosure(UINT32_MAX), "!isMemberTrailingClosure UINT32_MAX");

		CHECK(reflCompiler.isFunctionTrailingClosure(funcId), "isFunctionTrailingClosure funcId");
		CHECK(!reflCompiler.isFunctionTrailingClosure(UINT32_MAX), "!isFunctionTrailingClosure UINT32_MAX");
		CHECK(reflCompiler.getFunctionParamCountById(funcId) == 1, "getFunctionParamCountById funcId == 1");
		CHECK(reflCompiler.getFunctionParamCountById(UINT32_MAX) == -1, "getFunctionParamCountById UINT32_MAX == -1");
		CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(funcId)) == "Void", "getFunctionReturnTypeById funcId == Void");
		CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(UINT32_MAX)) == "", "getFunctionReturnTypeById UINT32_MAX == empty");

		uint32_t repeatId = reflCompiler.getFunctionId("repeat");
		if (repeatId != UINT32_MAX) {
			CHECK(reflCompiler.isFunctionTrailingClosure(repeatId), "isFunctionTrailingClosure repeatId");
			CHECK(reflCompiler.isFunctionTrailingClosure(repeatId) == reflCompiler.hasTrailingClosure("repeat"), "repeat isFunctionTrailingClosure == hasTrailingClosure");
			CHECK(reflCompiler.getFunctionParamCountById(repeatId) == reflCompiler.getFunctionParamCount("repeat"), "repeat getFunctionParamCountById == getFunctionParamCount");
			CHECK(std::string_view(reflCompiler.getFunctionReturnTypeById(repeatId)) == reflCompiler.getFunctionReturnType("repeat"), "repeat getFunctionReturnTypeById == getFunctionReturnType");
		}

		// 5. P5 global function and type enumeration
		Autolang::ACompiler catalogCompiler;
		CHECK(catalogCompiler.compile("init_preload.al", ""),
		      "compile built-in preload catalog");
		std::vector<std::string> functionNames;
		for (uint32_t i = 0; i < catalogCompiler.getFunctionCount(); ++i) {
			uint32_t id = catalogCompiler.getFunctionIdAt(i);
			const char *name = catalogCompiler.getFunctionNameById(id);
			CHECK(id != UINT32_MAX, "getFunctionIdAt valid index");
			CHECK(name[0] != '\0', "getFunctionNameById valid id");
			CHECK(catalogCompiler.getFunctionId(name) == id, "function id/name round trip");
			functionNames.emplace_back(name);
		}
		for (const char *name : {"print", "println", "repeat"}) {
			CHECK(std::find(functionNames.begin(), functionNames.end(), name) != functionNames.end(),
			      std::string("global function list contains ") + name);
		}
		CHECK(catalogCompiler.getFunctionId("println") != UINT32_MAX,
		      "println getFunctionId != UINT32_MAX");
		CHECK(!catalogCompiler.isFunctionTrailingClosure(
		          catalogCompiler.getFunctionId("println")),
		      "println is not a trailing closure");
		CHECK(catalogCompiler.isFunctionTrailingClosure(
		          catalogCompiler.getFunctionId("repeat")),
		      "repeat is a trailing closure");
		CHECK(catalogCompiler.getFunctionIdAt(catalogCompiler.getFunctionCount()) ==
		          UINT32_MAX,
		      "getFunctionIdAt out of range");
		CHECK(std::string_view(
		          catalogCompiler.getFunctionNameById(UINT32_MAX)).empty(),
		      "getFunctionNameById invalid id is empty");

		std::vector<std::string> typeNames;
		for (uint32_t i = 0; i < catalogCompiler.getTypeCount(); ++i) {
			uint32_t id = catalogCompiler.getTypeIdAt(i);
			const char *name = catalogCompiler.getTypeNameById(id);
			CHECK(id != UINT32_MAX, "getTypeIdAt valid index");
			CHECK(name[0] != '\0', "getTypeNameById valid id");
			CHECK(catalogCompiler.getTypeId(name) == id,
			      std::string("type id/name round trip for ") + name +
			          " (id=" + std::to_string(id) + ", got=" +
			          std::to_string(catalogCompiler.getTypeId(name)) + ")");
			typeNames.emplace_back(name);
		}
		for (const char *name : {"Math", "Array", "String", "Int"}) {
			CHECK(std::find(typeNames.begin(), typeNames.end(), name) != typeNames.end(),
			      std::string("type list contains ") + name);
		}
		CHECK(catalogCompiler.getTypeIdAt(catalogCompiler.getTypeCount()) ==
		          UINT32_MAX,
		      "getTypeIdAt out of range");
		CHECK(std::string_view(catalogCompiler.getTypeNameById(UINT32_MAX)).empty(),
		      "getTypeNameById invalid id is empty");

		// 6. P4 member enumeration
		for (const char *typeName : {"Array", "String", "Map", "Set", "Math",
		                             "Json", "Time", "File"}) {
			uint32_t typeId = reflCompiler.getTypeId(typeName);
			CHECK(typeId != UINT32_MAX,
			      std::string("P4 type exists: ") + typeName);
			auto expectedMembers = reflCompiler.getMembersForType(typeName);
			uint32_t memberCount = reflCompiler.getMemberCountByType(typeId);
			CHECK(memberCount == expectedMembers.size(),
			      std::string("P4 member count matches legacy API: ") + typeName);
			for (uint32_t i = 0; i < memberCount; ++i) {
				uint32_t memberId = reflCompiler.getMemberIdAt(typeId, i);
				CHECK(memberId != UINT32_MAX,
				      std::string("P4 member id exists: ") + typeName);
				const char *memberName = reflCompiler.getMemberNameById(memberId);
				bool found = false;
				for (const auto &expected : expectedMembers) {
					if (expected == memberName) {
						found = true;
						break;
					}
				}
				CHECK(found, std::string("P4 member set matches legacy API: ") +
				                typeName);
				CHECK(reflCompiler.getMemberIdByType(typeId, memberName) ==
				          memberId,
				      std::string("P4 member id/name round trip: ") + typeName);
			}
			CHECK(reflCompiler.getMemberIdAt(typeId, memberCount) == UINT32_MAX,
			      std::string("P4 member index out of range: ") + typeName);
		}
		CHECK(reflCompiler.getMemberIdAt(UINT32_MAX, 0) == UINT32_MAX,
		      "P4 invalid type id");

		if (ok) {
			passedCount++;
			std::cout << "Passed testReflectionApis\n";
		} else {
			std::cerr << "Failed testReflectionApis\n";
		}
		#undef CHECK
	}

	{
		totalCount++;
		bool ok = true;
		#define CHECK(cond, msg) \
			if (!(cond)) { \
				std::cerr << "FAIL [testReflectionMetadataApisP7]: " << (msg) << "\n"; \
				ok = false; \
			}

		Autolang::ACompiler p7Compiler;
		// 1. getLibraries trước khi nạp
		auto libsBefore = p7Compiler.getLibraries();
		CHECK(!libsBefore.empty(), "getLibraries is not empty before compile");
		bool foundStdlib = false;
		bool foundStdMath = false;
		for (const auto &lib : libsBefore) {
			if (lib.name == "stdlib") {
				foundStdlib = true;
				CHECK(lib.autoImport == true, "stdlib autoImport is true");
				CHECK(lib.loaded == false, "stdlib loaded is false before compile");
			} else if (lib.name == "std/math") {
				foundStdMath = true;
				CHECK(lib.autoImport == false, "std/math autoImport is false");
				CHECK(lib.loaded == false, "std/math loaded is false before compile");
			}
		}
		CHECK(foundStdlib, "stdlib registered in getLibraries");
		CHECK(foundStdMath, "std/math registered in getLibraries");

		// 2. Biên dịch script kiểm thử P7
		const char *p7Script = R"###(
@import("std/math")
@import("std/time")
class Box<T extends Math, R> {
    val x: Int = 10
    var y: String? = null
    lateinit var z: Array<Int>
    var m: Map<String, Array<Int>>? = null
    fun getX(): Int = x
}

enum Color {
    RED, GREEN, BLUE;
}

var m: Map<String, Array<Int>>? = null
fun customGlobalFunc(a: Int, b: String = "default", mapParam: Map<String, Array<Int>>? = null): Void {}
)###";

		bool compOk = p7Compiler.compile("p7_main.al", p7Script);
		CHECK(compOk, "p7Script compiled successfully");
		CHECK(!p7Compiler.hasError(), "p7Script no compiler errors");

		// Kiểm tra getLibraries sau khi nạp
		auto libsAfter = p7Compiler.getLibraries();
		for (const auto &lib : libsAfter) {
			if (lib.name == "stdlib") {
				CHECK(lib.loaded == true, "stdlib loaded is true after compile");
			} else if (lib.name == "std/math") {
				CHECK(lib.loaded == true, "std/math loaded is true after import");
			} else if (lib.name == "std/time") {
				CHECK(lib.loaded == true, "std/time loaded is true after import");
			}
		}

		// 3. Kiểm tra Math và các hàm nạp chồng
		uint32_t mathId = p7Compiler.getTypeId("Math");
		CHECK(mathId != UINT32_MAX, "Math class id resolved");
		auto mathMetaOpt = p7Compiler.getClass(mathId);
		CHECK(mathMetaOpt.has_value(), "getClass(mathId) found Math");
		if (mathMetaOpt.has_value()) {
			const auto &mathMeta = *mathMetaOpt;
			CHECK(mathMeta.name == "Math", "Math name matches");
			CHECK(mathMeta.library == "stdlib", "Math class library is stdlib");

			auto itSin = mathMeta.functions.find("sin");
			CHECK(itSin != mathMeta.functions.end(), "Math has sin function");
			if (itSin != mathMeta.functions.end()) {
				CHECK(itSin->second.size() >= 2, "Math.sin has at least 2 overloads");
				for (const auto &sinFn : itSin->second) {
					CHECK(sinFn.library == "std/math", "Math.sin library is std/math");
					CHECK(sinFn.ownerClassId.has_value() && *sinFn.ownerClassId == mathId,
					      "Math.sin ownerClassId is Math");
					CHECK(sinFn.isInfix == false, "Math.sin isInfix == false");
					CHECK(sinFn.infixPrecedence == -1, "Math.sin infixPrecedence == -1");
				}
			}

			// Kiểm tra mọi hàm khai báo trong math.cpp có mặt trong ClassMeta của Math
			const std::vector<std::string> mathCppFunctions = {
			    "roundToInt", "roundToLong", "trunc", "truncate", "exp", "log", "ln", "log2", "log10",
			    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh",
			    "asinh", "acosh", "atanh", "hypot", "IEEErem", "cbrt", "expm1", "ln1p",
			    "withSign", "nextUp", "nextDown", "nextAfter", "ulp", "fmod", "random"
			};
			for (const auto &fnName : mathCppFunctions) {
				auto itFn = mathMeta.functions.find(fnName);
				CHECK(itFn != mathMeta.functions.end(), std::string("Math has function from math.cpp: ") + fnName);
				if (itFn != mathMeta.functions.end()) {
					bool hasStdMathLib = false;
					for (const auto &fn : itFn->second) {
						if (fn.library == "std/math") {
							hasStdMathLib = true;
							break;
						}
					}
					CHECK(hasStdMathLib, std::string("Math function ") + fnName + " has overload with library std/math");
				}
			}

			// Kiểm tra hàm cơ bản của Math mang library = "stdlib"
			for (const char *basicMathFn : {"abs", "min", "max"}) {
				auto itBasic = mathMeta.functions.find(basicMathFn);
				if (itBasic != mathMeta.functions.end()) {
					for (const auto &fn : itBasic->second) {
						CHECK(fn.library == "stdlib", std::string("Basic Math.") + basicMathFn + " has library stdlib");
					}
				}
			}
		}

		// 4. Kiểm tra hasDefault, isVal, isLateinit
		auto globalFuncs = p7Compiler.getFunctions();
		CHECK(!globalFuncs.empty(), "getFunctions is not empty");
		bool foundPrintln = false;
		bool foundCustomGlobal = false;
		for (const auto &fn : globalFuncs) {
			if (fn.name == "println") {
				foundPrintln = true;
				CHECK(!fn.params.empty(), "println has params");
				if (!fn.params.empty()) {
					CHECK(fn.params[0].hasDefault == true, "println param 0 hasDefault == true");
				}
				CHECK(!fn.ownerClassId.has_value(), "println ownerClassId is nullopt");
				CHECK(fn.isInfix == false, "println isInfix == false");
				CHECK(fn.infixPrecedence == -1, "println infixPrecedence == -1");
			} else if (fn.name == "customGlobalFunc") {
				foundCustomGlobal = true;
				CHECK(fn.params.size() == 3, "customGlobalFunc has 3 params");
				if (fn.params.size() == 3) {
					const auto &pMap = fn.params[2];
					CHECK(pMap.name == "mapParam", "customGlobalFunc param 2 is mapParam");
					CHECK(pMap.hasDefault == true, "customGlobalFunc param 2 hasDefault == true");
					CHECK(pMap.type.name == "Map", "param mapParam type is Map");
					CHECK(pMap.type.nullable == true, "param mapParam is nullable");
					CHECK(pMap.type.inputs.size() == 2, "param mapParam inputs size 2");
					if (pMap.type.inputs.size() == 2) {
						CHECK(pMap.type.inputs[0].name == "String", "param mapParam inputs[0] is String");
						CHECK(pMap.type.inputs[1].name == "Array", "param mapParam inputs[1] is Array");
					}
				}
			}
		}
		CHECK(foundPrintln, "found println in globalFuncs");
		CHECK(foundCustomGlobal, "found customGlobalFunc in globalFuncs");

		// joinToString: 5 tham số đều có mặc định
		uint32_t arrId = p7Compiler.getTypeId("Array");
		auto arrMetaOpt = p7Compiler.getClass(arrId);
		CHECK(arrMetaOpt.has_value(), "getClass(Array) found");
		if (arrMetaOpt.has_value()) {
			auto itJoin = arrMetaOpt->functions.find("joinToString");
			CHECK(itJoin != arrMetaOpt->functions.end(), "Array has joinToString");
			if (itJoin != arrMetaOpt->functions.end() && !itJoin->second.empty()) {
				const auto &joinFn = itJoin->second[0];
				CHECK(joinFn.params.size() == 5, "joinToString has 5 parameters");
				for (size_t i = 0; i < joinFn.params.size(); ++i) {
					CHECK(joinFn.params[i].hasDefault == true,
					      "joinToString param hasDefault == true");
				}
			}

			// withIndex
			auto itWithIndex = arrMetaOpt->functions.find("withIndex");
			CHECK(itWithIndex != arrMetaOpt->functions.end(), "Array has withIndex");
			if (itWithIndex != arrMetaOpt->functions.end() && !itWithIndex->second.empty()) {
				const auto &wiFn = itWithIndex->second[0];
				CHECK(!wiFn.params.empty(), "withIndex has params");
				if (!wiFn.params.empty()) {
					CHECK(wiFn.params[0].hasDefault == true, "withIndex param 0 hasDefault == true");
				}
			}
		}

		// indexOf(str, startIndex = 0): chỉ tham số 2
		uint32_t sbId = p7Compiler.getTypeId("StringBuilder");
		auto sbMetaOpt = p7Compiler.getClass(sbId);
		CHECK(sbMetaOpt.has_value(), "getClass(StringBuilder) found");
		if (sbMetaOpt.has_value()) {
			auto itIdx = sbMetaOpt->functions.find("indexOf");
			CHECK(itIdx != sbMetaOpt->functions.end(), "StringBuilder has indexOf");
			if (itIdx != sbMetaOpt->functions.end()) {
				bool foundStrIndexOf = false;
				for (const auto &fn : itIdx->second) {
					if (fn.params.size() == 2 && fn.params[0].name == "str") {
						foundStrIndexOf = true;
						CHECK(fn.params[0].hasDefault == false, "indexOf param 0 hasDefault == false");
						CHECK(fn.params[1].hasDefault == true, "indexOf param 1 hasDefault == true");
					}
				}
				CHECK(foundStrIndexOf, "found StringBuilder.indexOf(str, startIndex)");
			}
		}

		// Kiểm tra cờ isInfix và infixPrecedence cho Int.downTo và Array.step
		uint32_t intId = p7Compiler.getTypeId("Int");
		auto intMetaOpt = p7Compiler.getClass(intId);
		CHECK(intMetaOpt.has_value(), "getClass(Int) found");
		if (intMetaOpt.has_value()) {
			auto itDownTo = intMetaOpt->functions.find("downTo");
			CHECK(itDownTo != intMetaOpt->functions.end(), "Int has downTo");
			if (itDownTo != intMetaOpt->functions.end() && !itDownTo->second.empty()) {
				for (const auto &fn : itDownTo->second) {
					CHECK(fn.isInfix == true, "Int.downTo isInfix == true");
					CHECK(fn.infixPrecedence == 9, "Int.downTo infixPrecedence == 9");
				}
			}
		}

		if (arrMetaOpt.has_value()) {
			auto itStep = arrMetaOpt->functions.find("step");
			CHECK(itStep != arrMetaOpt->functions.end(), "Array has step");
			if (itStep != arrMetaOpt->functions.end() && !itStep->second.empty()) {
				for (const auto &fn : itStep->second) {
					CHECK(fn.isInfix == true, "Array.step isInfix == true");
					CHECK(fn.infixPrecedence == 8, "Array.step infixPrecedence == 8");
				}
			}
		}

		// 5. Kiểm tra Box: generics <T extends Math, R> và properties
		uint32_t boxId = p7Compiler.getTypeId("Box");
		CHECK(boxId != UINT32_MAX, "Box class id resolved");
		auto boxMetaOpt = p7Compiler.getClass(boxId);
		CHECK(boxMetaOpt.has_value(), "getClass(Box) found");
		if (boxMetaOpt.has_value()) {
			const auto &boxMeta = *boxMetaOpt;
			CHECK(boxMeta.name == "Box", "Box name matches");
			CHECK(boxMeta.library.empty(), "Box library is empty (user code)");

			// generics
			CHECK(boxMeta.generics.size() == 2, "Box has 2 generic params");
			if (boxMeta.generics.size() == 2) {
				CHECK(boxMeta.generics[0].name == "T", "generic 0 is T");
				CHECK(boxMeta.generics[0].mustBeExtends == true, "generic T mustBeExtends is true");
				CHECK(boxMeta.generics[0].extendClassId.has_value() && *boxMeta.generics[0].extendClassId == mathId,
				      "generic T extendClassId is Math");

				CHECK(boxMeta.generics[1].name == "R", "generic 1 is R");
				CHECK(boxMeta.generics[1].mustBeExtends == false, "generic R mustBeExtends is false");
				CHECK(!boxMeta.generics[1].extendClassId.has_value(), "generic R extendClassId is nullopt");
			}

			// properties
			bool foundX = false, foundY = false, foundZ = false, foundM = false;
			for (const auto &p : boxMeta.properties) {
				if (p.name == "x") {
					foundX = true;
					CHECK(p.isVal == true, "Box.x isVal == true");
					CHECK(p.isLateinit == false, "Box.x isLateinit == false");
					CHECK(p.isStatic == false, "Box.x isStatic == false");
					CHECK(p.type.name == "Int", "Box.x type is Int");
					CHECK(p.type.nullable == false, "Box.x is not nullable");
				} else if (p.name == "y") {
					foundY = true;
					CHECK(p.isVal == false, "Box.y isVal == false");
					CHECK(p.isLateinit == false, "Box.y isLateinit == false");
					CHECK(p.type.name == "String", "Box.y type is String");
					CHECK(p.type.nullable == true, "Box.y is nullable");
				} else if (p.name == "z") {
					foundZ = true;
					CHECK(p.isVal == false, "Box.z isVal == false");
					CHECK(p.isLateinit == true, "Box.z isLateinit == true");
					CHECK(p.type.name == "Array", "Box.z type is Array");
					CHECK(p.type.inputs.size() == 1, "Box.z inputs has size 1");
					if (!p.type.inputs.empty()) {
						CHECK(p.type.inputs[0].name == "Int", "Box.z inner type is Int");
					}
				} else if (p.name == "m") {
					foundM = true;
					CHECK(p.isVal == false, "Box.m isVal == false");
					CHECK(p.isLateinit == false, "Box.m isLateinit == false");
					CHECK(p.isStatic == false, "Box.m isStatic == false");
					CHECK(p.type.name == "Map", "Box.m type is Map");
					CHECK(p.type.nullable == true, "Box.m is nullable");
					CHECK(p.type.isGeneric == false, "Box.m is not generic");
					CHECK(p.type.inputs.size() == 2, "Box.m inputs size == 2");
					if (p.type.inputs.size() == 2) {
						CHECK(p.type.inputs[0].name == "String", "Box.m inputs[0] is String");
						CHECK(p.type.inputs[0].nullable == false, "Box.m inputs[0] not nullable");
						CHECK(p.type.inputs[0].inputs.empty(), "Box.m inputs[0] inputs empty");
						CHECK(p.type.inputs[1].name == "Array", "Box.m inputs[1] is Array");
						CHECK(p.type.inputs[1].nullable == false, "Box.m inputs[1] not nullable");
						CHECK(p.type.inputs[1].inputs.size() == 1, "Box.m inputs[1] inputs size 1");
						if (!p.type.inputs[1].inputs.empty()) {
							CHECK(p.type.inputs[1].inputs[0].name == "Int", "Box.m inputs[1][0] is Int");
							CHECK(p.type.inputs[1].inputs[0].nullable == false, "Box.m inputs[1][0] not nullable");
							CHECK(p.type.inputs[1].inputs[0].inputs.empty(), "Box.m inputs[1][0] inputs empty");
						}
					}
				}
			}
			CHECK(foundX, "Box.x property found");
			CHECK(foundY, "Box.y property found");
			CHECK(foundZ, "Box.z property found");
			CHECK(foundM, "Box.m property found");
		}

		// 6. Kiểm tra enumEntries
		uint32_t colorId = p7Compiler.getTypeId("Color");
		CHECK(colorId != UINT32_MAX, "Color enum id resolved");
		auto colorMetaOpt = p7Compiler.getClass(colorId);
		CHECK(colorMetaOpt.has_value(), "getClass(Color) found");
		if (colorMetaOpt.has_value()) {
			const auto &colorMeta = *colorMetaOpt;
			CHECK(colorMeta.enumEntries.size() == 3, "Color enumEntries size == 3");
			std::vector<std::string> expectedColors = {"RED", "GREEN", "BLUE"};
			for (const auto &exp : expectedColors) {
				CHECK(std::find(colorMeta.enumEntries.begin(), colorMeta.enumEntries.end(), exp) !=
				          colorMeta.enumEntries.end(),
				      std::string("Color contains ") + exp);
			}
		}

		// 7. Kiểm tra getAliases()
		auto aliases = p7Compiler.getAliases();
		CHECK(!aliases.empty(), "getAliases is not empty");
		bool foundKotlinMath = false;
		for (const auto &alias : aliases) {
			if (alias.name == "kotlin.math") {
				foundKotlinMath = true;
				CHECK(alias.target == "Math", "kotlin.math target is Math");
			}
		}
		CHECK(foundKotlinMath, "found kotlin.math in getAliases()");

		// 8. Kiểm tra tương thích dữ liệu API cũ
		for (const char *typeName : {"Array", "String", "Map", "Set", "Math", "Json", "Time", "File"}) {
			uint32_t tid = p7Compiler.getTypeId(typeName);
			CHECK(tid != UINT32_MAX, std::string("Type exists: ") + typeName);
			auto cMetaOpt = p7Compiler.getClass(tid);
			CHECK(cMetaOpt.has_value(), std::string("ClassMeta exists: ") + typeName);
			if (cMetaOpt.has_value()) {
				auto expectedMembers = p7Compiler.getMembersForType(typeName);
				for (const auto &expected : expectedMembers) {
					bool hasMember = false;
					for (const auto &p : cMetaOpt->properties) {
						if (p.name == expected) {
							hasMember = true;
							break;
						}
					}
					if (!hasMember) {
						if (cMetaOpt->functions.find(expected) != cMetaOpt->functions.end()) {
							hasMember = true;
						}
					}
					CHECK(hasMember, std::string("P7 ClassMeta contains member: ") + expected + " in " + typeName);
				}
			}
		}

		// 9. Không thấy id -> None/nullopt, không ném lỗi
		auto nonExistentClass = p7Compiler.getClass(999999);
		CHECK(!nonExistentClass.has_value(), "getClass invalid id returns nullopt");
		auto nonExistentFunc = p7Compiler.getFunction(999999);
		CHECK(!nonExistentFunc.has_value(), "getFunction invalid id returns nullopt");

		if (ok) {
			passedCount++;
			std::cout << "Passed testReflectionMetadataApisP7\n";
		} else {
			std::cerr << "Failed testReflectionMetadataApisP7\n";
		}
		#undef CHECK
	}

	totalCount++;
	{
		bool ok = true;
		#define CHECK_INT(cond, msg) \
			if (!(cond)) { \
				std::cerr << "FAIL [testIntrinsicFunctionsReflection]: " << (msg) << "\n"; \
				ok = false; \
			}

		Autolang::ACompiler compiler;
		auto intrinsics = compiler.getIntrinsicFunctions();
		CHECK_INT(!intrinsics.empty(), "getIntrinsicFunctions is not empty");
		CHECK_INT(intrinsics.size() == 39, "getIntrinsicFunctions contains 39 intrinsics");

		ankerl::unordered_dense::map<std::string, Autolang::IntrinsicMeta> map;
		for (const auto &item : intrinsics) {
			map[item.name] = item;
		}

		// 1. listOf
		CHECK_INT(map.find("listOf") != map.end(), "listOf exists");
		if (map.find("listOf") != map.end()) {
			CHECK_INT(map["listOf"].returnClass == "Array", "listOf returnClass is Array");
			CHECK_INT(map["listOf"].elementFromArguments == true, "listOf elementFromArguments is true");
			CHECK_INT(map["listOf"].minArgs == 0, "listOf minArgs is 0");
			CHECK_INT(map["listOf"].maxArgs == -1, "listOf maxArgs is -1");
		}

		// 2. emptyList
		CHECK_INT(map.find("emptyList") != map.end(), "emptyList exists");
		if (map.find("emptyList") != map.end()) {
			CHECK_INT(map["emptyList"].returnClass == "Array", "emptyList returnClass is Array");
			CHECK_INT(map["emptyList"].elementFromArguments == false, "emptyList elementFromArguments is false");
			CHECK_INT(map["emptyList"].minArgs == 0, "emptyList minArgs is 0");
			CHECK_INT(map["emptyList"].maxArgs == 0, "emptyList maxArgs is 0");
		}

		// 3. mapOf
		CHECK_INT(map.find("mapOf") != map.end(), "mapOf exists");
		if (map.find("mapOf") != map.end()) {
			CHECK_INT(map["mapOf"].returnClass == "Map", "mapOf returnClass is Map");
			CHECK_INT(map["mapOf"].elementFromArguments == true, "mapOf elementFromArguments is true");
			CHECK_INT(map["mapOf"].minArgs == 0, "mapOf minArgs is 0");
			CHECK_INT(map["mapOf"].maxArgs == -1, "mapOf maxArgs is -1");
		}

		// 4. setOf
		CHECK_INT(map.find("setOf") != map.end(), "setOf exists");
		if (map.find("setOf") != map.end()) {
			CHECK_INT(map["setOf"].returnClass == "Set", "setOf returnClass is Set");
			CHECK_INT(map["setOf"].elementFromArguments == true, "setOf elementFromArguments is true");
			CHECK_INT(map["setOf"].minArgs == 0, "setOf minArgs is 0");
			CHECK_INT(map["setOf"].maxArgs == -1, "setOf maxArgs is -1");
		}

		// 5. intArrayOf
		CHECK_INT(map.find("intArrayOf") != map.end(), "intArrayOf exists");
		if (map.find("intArrayOf") != map.end()) {
			CHECK_INT(map["intArrayOf"].returnClass == "Array", "intArrayOf returnClass is Array");
			CHECK_INT(map["intArrayOf"].elementFromArguments == true, "intArrayOf elementFromArguments is true");
			CHECK_INT(map["intArrayOf"].minArgs == 0, "intArrayOf minArgs is 0");
			CHECK_INT(map["intArrayOf"].maxArgs == -1, "intArrayOf maxArgs is -1");
		}

		// 6. Đối chiếu với kết quả compile thực tế của compiler
		const char *testScript = R"###(
val resListOf = listOf(1, 2)
val resEmptyList = emptyList<Int>()
val resMapOf = mapOf(1 to 2)
val resSetOf = setOf(1, 2)
val resIntArrayOf = intArrayOf(1, 2)
val resPairOf = pairOf(1, 2)
val resSetOfNotNull = setOfNotNull(1, null)
)###";
		bool compOk = compiler.compile("test_intrinsics.al", testScript);
		CHECK_INT(compOk, "compiler compiled testScript successfully");

		auto checkVarClass = [&](const std::string &varName, const std::string &expectedClass) {
			uint32_t vid = compiler.getGlobalVariableId(varName);
			CHECK_INT(vid != UINT32_MAX, varName + " variable found");
			std::string typeStr = compiler.getGlobalVariableType(vid);
			CHECK_INT(typeStr.rfind(expectedClass, 0) == 0, varName + " resolved type begins with " + expectedClass + ", got: " + typeStr);
		};

		checkVarClass("resListOf", map["listOf"].returnClass);
		checkVarClass("resEmptyList", map["emptyList"].returnClass);
		checkVarClass("resMapOf", map["mapOf"].returnClass);
		checkVarClass("resSetOf", map["setOf"].returnClass);
		checkVarClass("resIntArrayOf", map["intArrayOf"].returnClass);
		checkVarClass("resPairOf", map["pairOf"].returnClass);
		checkVarClass("resSetOfNotNull", map["setOfNotNull"].returnClass);

		if (ok) {
			passedCount++;
			std::cout << "Passed testIntrinsicFunctionsReflection\n";
		} else {
			std::cerr << "Failed testIntrinsicFunctionsReflection\n";
		}
		#undef CHECK_INT
	}

	{
		totalCount++;
		Autolang::ACompiler compiler;
		auto scopeFuncs = compiler.getScopeFunctions();
		bool ok = (scopeFuncs.size() == 6);
		std::unordered_set<std::string> names;
		for (const auto &sf : scopeFuncs) {
			names.insert(sf.name);
		}
		ok = ok && names.count("let") && names.count("also") && names.count("apply") &&
		     names.count("run") && names.count("takeIf") && names.count("takeUnless");
		if (ok) {
			passedCount++;
			std::cout << "Passed testScopeFunctionsReflection\n";
		} else {
			std::cerr << "Failed testScopeFunctionsReflection\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// 1. checkScript
		{
			auto res = comp.checkScript("val a: Int = 1\nval b: String = a\n");
			if (res.ok) {
				ok = false;
				std::cerr << "P13: checkScript expected ok=false\n";
			}
			if (res.diagnostics.empty()) {
				ok = false;
				std::cerr << "P13: checkScript expected at least 1 diagnostic\n";
			} else {
				const auto &d = res.diagnostics[0];
				if (d.line != 2 || d.col != 17 || d.code != "TYPE_MISMATCH") {
					ok = false;
					std::cerr << "P13: Expected line=2, col=17, code=TYPE_MISMATCH, got line="
					          << d.line << ", col=" << d.col << ", code=" << d.code << "\n";
				}
			}
		}

		// 2. getScriptSymbols
		{
			auto syms = comp.getScriptSymbols("class A { fun <T> m(x: T): T = x }\nfun g(): Int = 1\nfun h() = \"a\"\n");
			if (!syms) {
				ok = false;
				std::cerr << "P13: getScriptSymbols returned null\n";
			} else {
				bool foundA = false, foundG = false, foundH = false;
				for (const auto &c : syms->classes) {
					if (c.name == "A") {
						foundA = true;
						auto itM = c.functions.find("m");
						if (itM == c.functions.end() || itM->second.empty()) {
							ok = false;
							std::cerr << "P13: class A missing method m\n";
						} else {
							if (itM->second[0].generics.empty()) {
								ok = false;
								std::cerr << "P13: method m missing generic T\n";
							}
						}
					}
				}
				if (!foundA) {
					ok = false;
					std::cerr << "P13: class A not found in script symbols\n";
				}
				for (const auto &f : syms->functions) {
					if (f.name == "g") {
						foundG = true;
						if (f.returnType.name != "Int") {
							ok = false;
							std::cerr << "P13: function g returnType not Int, got: " << f.returnType.name << "\n";
						}
					}
					if (f.name == "h") {
						foundH = true;
						if (f.returnType.name != "String") {
							ok = false;
							std::cerr << "P13: function h returnType not String, got: " << f.returnType.name << "\n";
						}
					}
				}
				if (!foundG || !foundH) {
					ok = false;
					std::cerr << "P13: function g or h not found in script symbols\n";
				}
			}
		}

		// 3. typeOf & diagnostics checks
		{
			auto t1 = comp.typeOf("listOf(1).map { it }", 1, 10);
			if (!t1.has_value()) {
				ok = false;
				std::cerr << "P13: typeOf listOf(1).map { it } returned null\n";
			} else if (t1->name != "List" && t1->name != "Array") {
				ok = false;
				std::cerr << "P13: typeOf listOf(1).map { it } expected List<Int>, got " << t1->name << "\n";
			}

			auto t2 = comp.typeOf("val n = 1 as Int?\nn\n", 2, 2);
			if (!t2.has_value()) {
				ok = false;
				std::cerr << "P13: typeOf n returned null\n";
			} else if (t2->name != "Int" || !t2->nullable) {
				ok = false;
				std::cerr << "P13: typeOf n expected Int?, got " << t2->name << ", nullable=" << t2->nullable << "\n";
			}

			// Diagnostic error codes
			auto rUnres = comp.checkScript("val x = undefinedVar\n");
			if (rUnres.diagnostics.empty() || rUnres.diagnostics[0].code != "UNRESOLVED_NAME") {
				ok = false;
				std::cerr << "P13: checkScript expected UNRESOLVED_NAME error\n";
			} else if (rUnres.diagnostics[0].col != 9) {
				ok = false;
				std::cerr << "P13: UNRESOLVED_NAME expected col=9, got " << rUnres.diagnostics[0].col << "\n";
			}

			auto rNull = comp.checkScript("var s: String? = null\nval l = s.length\n");
			if (rNull.diagnostics.empty() || rNull.diagnostics[0].code != "NULLABLE_NOT_CHECKED") {
				ok = false;
				std::cerr << "P13: checkScript expected NULLABLE_NOT_CHECKED error\n";
			} else if (rNull.diagnostics[0].col != 9) {
				ok = false;
				std::cerr << "P13: NULLABLE_NOT_CHECKED expected col=9, got " << rNull.diagnostics[0].col << "\n";
			}

			auto rInfer = comp.checkScript("val f = { x -> x }\n");
			if (rInfer.diagnostics.empty() || rInfer.diagnostics[0].code != "CANNOT_INFER_TYPE_PARAM") {
				ok = false;
				std::cerr << "P13: checkScript expected CANNOT_INFER_TYPE_PARAM error\n";
			} else if (rInfer.diagnostics[0].col != 11) {
				ok = false;
				std::cerr << "P13: CANNOT_INFER_TYPE_PARAM expected col=11, got " << rInfer.diagnostics[0].col << "\n";
			}

			auto rMismatch = comp.checkScript("val f: (Int) -> Int = { a, b -> a + b }\n");
			if (rMismatch.diagnostics.empty() || rMismatch.diagnostics[0].code != "TYPE_MISMATCH") {
				ok = false;
				std::cerr << "P13: checkScript expected lambda param count error\n";
			}

			// Position queries
			auto tMap21 = comp.typeOf("listOf(1).map { it }", 1, 21);
			if (!tMap21.has_value() || (tMap21->name != "Array" && tMap21->name != "List")) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 21) expected Array/List, got "
				          << (tMap21.has_value() ? tMap21->name : "null") << "\n";
			}
			auto tMap20 = comp.typeOf("listOf(1).map { it }", 1, 20);
			if (!tMap20.has_value() || (tMap20->name != "Array" && tMap20->name != "List")) {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 20) expected Array/List, got "
				          << (tMap20.has_value() ? tMap20->name : "null") << "\n";
			}
			auto tMap19 = comp.typeOf("listOf(1).map { it }", 1, 19);
			if (!tMap19.has_value() || tMap19->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: listOf(1).map { it } at (1, 19) expected Int, got "
				          << (tMap19.has_value() ? tMap19->name : "null") << "\n";
			}

			const char *codeA = "val a = 1\nprintln(a)\n";
			auto tA1 = comp.typeOf(codeA, 1, 5);
			if (!tA1.has_value() || tA1->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: val a at (1, 5) expected Int\n";
			}
			auto tA2 = comp.typeOf(codeA, 1, 10);
			if (!tA2.has_value() || tA2->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: 1 at (1, 10) expected Int\n";
			}
			auto tA3 = comp.typeOf(codeA, 2, 10);
			if (!tA3.has_value() || tA3->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: a at (2, 10) expected Int\n";
			}

			const char *codeS = "val s = \"ab\"\ns.length\n";
			auto tSlen = comp.typeOf(codeS, 2, 9);
			if (!tSlen.has_value() || tSlen->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: s.length at (2, 9) expected Int\n";
			}
			auto tS = comp.typeOf(codeS, 2, 2);
			if (!tS.has_value() || tS->name != "String") {
				ok = false;
				std::cerr << "P13 typeOf: s at (2, 2) expected String\n";
			}

			auto tGenericId = comp.typeOf("fun <T> id(x: T): T = x\nid(\"q\")\n", 2, 8);
			if (!tGenericId.has_value() || tGenericId->name != "String") {
				ok = false;
				std::cerr << "P13 typeOf: id(\"q\") at (2, 8) expected String, got "
				          << (tGenericId.has_value() ? tGenericId->name : "null") << "\n";
			}

			auto tWhitespace = comp.typeOf("val a = 1\n", 1, 8);
			if (tWhitespace.has_value()) {
				ok = false;
				std::cerr << "P13 typeOf: whitespace (1, 8) expected null, got " << tWhitespace->name << "\n";
			}

			const char *codeOtherErr = "val a = 1\nval bad: Int = \"str\"\nprintln(a)\n";
			auto tOther = comp.typeOf(codeOtherErr, 3, 10);
			if (!tOther.has_value() || tOther->name != "Int") {
				ok = false;
				std::cerr << "P13 typeOf: error on other line returned wrong type\n";
			}

			// P13b ca nghiem thu:
			const char *codeForG = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) { val y = x }\n";
			auto tForX = comp.typeOf(codeForG, 2, 32);
			if (!tForX.has_value() || tForX->name != "Int" || !tForX->nullable) {
				ok = false;
				std::cerr << "P13b: typeOf for (x in g()) at (2, 32) expected Int?, got "
				          << (tForX.has_value() ? tForX->name : "null") << "\n";
			}

			const char *codeSmartInside = "fun f(n: Int?) {\n if (n != null) { val y = n }\n}\n";
			auto tSmartIn = comp.typeOf(codeSmartInside, 2, 30);
			if (!tSmartIn.has_value() || tSmartIn->name != "Int" || tSmartIn->nullable) {
				ok = false;
				std::cerr << "P13b: smart cast in if expected Int (nullable=false), got nullable="
				          << (tSmartIn.has_value() ? (tSmartIn->nullable ? "true" : "false") : "null") << "\n";
			}

			const char *codeSmartOutside = "fun f(n: Int?) {\n if (n != null) {\n  val y = n\n }\n val z = n\n}\n";
			auto tSmartOut = comp.typeOf(codeSmartOutside, 5, 11);
			if (!tSmartOut.has_value() || tSmartOut->name != "Int" || !tSmartOut->nullable) {
				ok = false;
				std::cerr << "P13b: outside if expected Int? (nullable=true)\n";
			}

			const char *codeUnclosed = "fun f() {\n  val a = 1\n";
			auto tUnclosed = comp.typeOf(codeUnclosed, 2, 8);
			if (!tUnclosed.has_value() || tUnclosed->name != "Int") {
				ok = false;
				std::cerr << "P13b: unclosed code expected Int\n";
			}

			// ScopeAt co ban
			const char *codeScFe = "fun f(p: Int) { val a = \"s\"\n  listOf(1).forEach { \n";
			auto scFe = comp.scopeAt(codeScFe, 2, 23);
			bool hasP = false, hasA = false, hasIt = false;
			for (const auto &v : scFe) {
				if (v.name == "p" && v.type.name == "Int") hasP = true;
				if (v.name == "a" && v.type.name == "String") hasA = true;
				if (v.name == "it" && v.type.name == "Int") hasIt = true;
			}
			if (!hasP || !hasA || !hasIt) {
				ok = false;
				std::cerr << "P13c: scopeAt forEach expected p: Int, a: String, it: Int; got hasP="
				          << hasP << ", hasA=" << hasA << ", hasIt=" << hasIt << "\n";
			}

			const char *codeScMap = "val mp: Map<String, Int?> = mapOf(\"k\" to 1)\nfor ((k, v) in mp) { \n";
			auto scMap = comp.scopeAt(codeScMap, 2, 22);
			bool hasK = false, hasV = false;
			for (const auto &v : scMap) {
				if (v.name == "k" && v.type.name == "String" && !v.type.nullable) hasK = true;
				if (v.name == "v" && v.type.name == "Int" && v.type.nullable) hasV = true;
			}
			if (!hasK || !hasV) {
				ok = false;
				std::cerr << "P13c: scopeAt Map destructure expected k: String, v: Int?; got hasK="
				          << hasK << ", hasV=" << hasV << "; varsMap.size=" << scMap.size() << "\n";
				for (const auto &v : scMap) {
					std::cerr << "  var: " << v.name << ", type: " << v.type.name << "\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP13SemanticAPI\n";
		} else {
			std::cerr << "Failed testP13SemanticAPI\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});

		// Ca 1: fun f(p: Int) { val a = "s"\n  
		{
			const char *code1 = "fun f(p: Int) { val a = \"s\"\n  ";
			auto vars1 = comp.scopeAt(code1, 2, 3);
			bool c1P = false, c1A = false;
			for (const auto &v : vars1) {
				if (v.name == "p" && v.type.name == "Int") c1P = true;
				if (v.name == "a" && v.type.name == "String") c1A = true;
			}
			if (!c1P || !c1A) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 1 expected p: Int, a: String; got c1P=" << c1P << ", c1A=" << c1A << "\n";
			}
		}

		// Ca 2: fun f(x: String) {\n  val q = 1\n  \n}\n
		{
			const char *code2 = "fun f(x: String) {\n  val q = 1\n  \n}\n";
			auto vars2 = comp.scopeAt(code2, 3, 3);
			bool c2X = false, c2Q = false;
			for (const auto &v : vars2) {
				if (v.name == "x" && v.type.name == "String") c2X = true;
				if (v.name == "q" && v.type.name == "Int") c2Q = true;
			}
			if (!c2X || !c2Q) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 2 expected x: String, q: Int; got c2X=" << c2X << ", c2Q=" << c2Q << "\n";
			}
		}

		// Ca 3: val x = 1\nfun f(x: String) { 
		{
			const char *code3 = "val x = 1\nfun f(x: String) { ";
			auto vars3 = comp.scopeAt(code3, 2, 20);
			bool c3XStr = false, c3XInt = false;
			for (const auto &v : vars3) {
				if (v.name == "x" && v.type.name == "String") c3XStr = true;
				if (v.name == "x" && v.type.name == "Int") c3XInt = true;
			}
			if (!c3XStr || c3XInt) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 3 expected x: String (shadowing x: Int); got c3XStr=" << c3XStr << ", c3XInt=" << c3XInt << "\n";
			}
		}

		// Ca 4: val x = 1\nfun f() {\n val x = "s"\n \n}\n
		{
			const char *code4 = "val x = 1\nfun f() {\n val x = \"s\"\n \n}\n";
			auto vars4 = comp.scopeAt(code4, 4, 2);
			bool c4XStr = false, c4XInt = false;
			for (const auto &v : vars4) {
				if (v.name == "x" && v.type.name == "String") c4XStr = true;
				if (v.name == "x" && v.type.name == "Int") c4XInt = true;
			}
			if (!c4XStr || c4XInt) {
				ok = false;
				std::cerr << "P13c: scopeAt Ca 4 expected x: String (shadowing x: Int); got c4XStr=" << c4XStr << ", c4XInt=" << c4XInt << "\n";
			}
		}

		// Smart cast tại dòng trống trong if
		{
			const char *codeIf = "fun f(n: Int?) {\n  if (n != null) {\n    \n  }\n}\n";
			auto varsIf = comp.scopeAt(codeIf, 3, 5);
			bool ifN = false;
			for (const auto &v : varsIf) {
				if (v.name == "n" && v.type.name == "Int" && !v.type.nullable) ifN = true;
			}
			if (!ifN) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in if expected n: Int (nullable=false)\n";
			}
		}

		// Biến lặp tại dòng trống trong for
		{
			const char *codeFor = "fun f() {\n  for (item in listOf(1, 2)) {\n    \n  }\n}\n";
			auto varsFor = comp.scopeAt(codeFor, 3, 5);
			bool forItem = false;
			for (const auto &v : varsFor) {
				if (v.name == "item" && v.type.name == "Int") forItem = true;
			}
			if (!forItem) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in for expected item: Int\n";
			}
		}

		// Biến lambda nhiều dòng tại dòng trống
		{
			const char *codeLam = "fun f() {\n  listOf(\"hello\").forEach {\n    \n  }\n}\n";
			auto varsLam = comp.scopeAt(codeLam, 3, 5);
			bool lamIt = false;
			for (const auto &v : varsLam) {
				if (v.name == "it" && v.type.name == "String") lamIt = true;
			}
			if (!lamIt) {
				ok = false;
				std::cerr << "P13c: scopeAt empty line in multiline lambda expected it: String\n";
			}
		}

		// Vị trí sau '}' đóng hàm không thấy tham số hoặc biến hàm
		{
			const char *codeAfter = "fun f(p: Int) {\n  val a = 1\n}\n\n";
			auto varsAfter = comp.scopeAt(codeAfter, 4, 1);
			bool hasAfterP = false, hasAfterA = false;
			for (const auto &v : varsAfter) {
				if (v.name == "p") hasAfterP = true;
				if (v.name == "a") hasAfterA = true;
			}
			if (hasAfterP || hasAfterA) {
				ok = false;
				std::cerr << "P13c: scopeAt after closing brace of function should not contain parameter p or local a\n";
			}
		}

		// Ca nghiệm thu: Smart cast không rò ra ngoài if
		{
			const char *codeNoLeak = "fun f(n: Int?) {\n if (n != null) { }\n val z = n\n}\n";
			auto tNoLeak = comp.typeOf(codeNoLeak, 3, 11);
			if (!tNoLeak.has_value() || tNoLeak->name != "Int" || !tNoLeak->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast leaked outside if, expected Int?, nullable=true\n";
			}
		}

		// Ca nghiệm thu: Smart cast sau ?: return
		{
			const char *codeElvis = "fun f(n: Int?) {\n val x = n ?: return\n val z = n\n}\n";
			auto tElvis = comp.typeOf(codeElvis, 3, 11);
			if (!tElvis.has_value() || tElvis->name != "Int" || tElvis->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast after ?: return expected Int, nullable=false\n";
			}
		}

		// Ca nghiệm thu: Smart cast sau if (n == null) return
		{
			const char *codeGuard = "fun f(n: Int?) {\n if (n == null) return\n val z = n\n}\n";
			auto tGuard = comp.typeOf(codeGuard, 3, 11);
			if (!tGuard.has_value() || tGuard->name != "Int" || tGuard->nullable) {
				ok = false;
				std::cerr << "P13c: smart cast after if == null return expected Int, nullable=false\n";
			}
		}

		// Ca nghiệm thu: x?.f == giá trị khác null thì x khác null; vế kia có thể null thì không
		{
			struct SafeAccessCase {
				const char *cond;
				bool nullable;
			};
			const SafeAccessCase cases[] = {
			    {"p?.n == 3", false},   {"3 == p?.n", false},
			    {"p?.n != null", false}, {"p?.n == k", false},
			    {"p?.n == m", true},     {"p?.n != 3", true},
			    {"p?.n == null", true},  {"p?.n == 3 || k == 1", true},
			};
			for (const auto &item : cases) {
				std::string code =
				    std::string("class P(val n: Int)\nfun f(p: P?, k: Int, m: Int?) {\n if (") +
				    item.cond + ") {\n  val z = p\n }\n}\n";
				auto t = comp.typeOf(code.c_str(), 4, 11);
				if (!t.has_value() || t->name != "P" || t->nullable != item.nullable) {
					ok = false;
					std::cerr << "P13c: wrong smart cast after '" << item.cond << "'\n";
				}
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf trong for ở cấp file
		{
			const char *codeFileXs = "val xs = listOf<Int?>(1)\nfor (x in xs) {\n  \n}\n";
			auto vars = comp.scopeAt(codeFileXs, 3, 3);
			bool hasXs = false, hasX = false;
			for (const auto &v : vars) {
				if (v.name == "xs") hasXs = true;
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasX = true;
			}
			if (!hasXs || !hasX) {
				ok = false;
				std::cerr << "P13c: scopeAt in file scope for expected xs, x: Int? (nullable=true)\n";
			}
			auto tX = comp.typeOf(codeFileXs, 2, 6);
			if (!tX.has_value() || tX->name != "Int" || !tX->nullable) {
				ok = false;
				std::cerr << "P13c: typeOf x in file scope for expected Int? (nullable=true)\n";
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf trong for trong hàm
		{
			const char *codeFnXs = "fun f() {\n  val xs = listOf<Int?>(1)\n  for (x in xs) {\n    \n  }\n}\n";
			auto vars = comp.scopeAt(codeFnXs, 4, 5);
			bool hasXs = false, hasX = false;
			for (const auto &v : vars) {
				if (v.name == "xs") hasXs = true;
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasX = true;
			}
			if (!hasXs || !hasX) {
				ok = false;
				std::cerr << "P13c: scopeAt in function scope for expected xs, x: Int? (nullable=true)\n";
			}
			auto tX = comp.typeOf(codeFnXs, 3, 8);
			if (!tX.has_value() || tX->name != "Int" || !tX->nullable) {
				ok = false;
				std::cerr << "P13c: typeOf x in function scope for expected Int? (nullable=true)\n";
			}
		}

		// Ca nghiệm thu: scopeAt và typeOf với g() và mp
		{
			const char *codeFileG = "fun g(): List<Int?> = listOf(1, null)\nfor (x in g()) {\n  \n}\n";
			auto varsG = comp.scopeAt(codeFileG, 3, 3);
			bool hasXG = false;
			for (const auto &v : varsG) {
				if (v.name == "x" && v.type.name == "Int" && v.type.nullable) hasXG = true;
			}
			if (!hasXG) {
				ok = false;
				std::cerr << "P13c: scopeAt in for (x in g()) expected x: Int? (nullable=true)\n";
			}

			const char *codeFileMp = "val mp: Map<String, Int?> = mapOf(\"k\" to 1)\nfor ((k, v) in mp) {\n  \n}\n";
			auto varsMp = comp.scopeAt(codeFileMp, 3, 3);
			bool hasKMp = false, hasVMp = false;
			for (const auto &v : varsMp) {
				if (v.name == "k" && v.type.name == "String" && !v.type.nullable) hasKMp = true;
				if (v.name == "v" && v.type.name == "Int" && v.type.nullable) hasVMp = true;
			}
			if (!hasKMp || !hasVMp) {
				ok = false;
				std::cerr << "P13c: scopeAt in file scope for Map destructure expected k: String, v: Int?\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testP13cScopeAt\n";
		} else {
			std::cerr << "Failed testP13cScopeAt\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Source ranges, Symbol Identity, Type Resolution at usage site, Definition
		{
			std::string code =
				"fun calculateTotal(price: Int, quantity: Int): Int {\n"
				"    return price * quantity\n"
				"}\n"
				"val msg = \"Hello\"\n"
				"println(msg)\n"
				"val total = calculateTotal(100, 2)\n";
			auto snap = comp.analyze("main.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 1 failed: analyze() failed\n";
			} else {
				// Symbol metadata & range
				if (snap->symbols.functions.empty() || snap->symbols.globals.empty()) {
					ok = false;
					std::cerr << "LI test 1 failed: missing symbols\n";
				} else {
					const auto &fn = snap->symbols.functions[0];
					if (fn.symbolId.empty() || fn.symbolId.find("0x") != std::string::npos) {
						ok = false;
						std::cerr << "LI test 1 failed: invalid symbolId=" << fn.symbolId << "\n";
					}
					if (!fn.selectionRange.has_value() || fn.selectionRange->line != 1 || fn.selectionRange->col != 5) {
						ok = false;
						std::cerr << "LI test 1 failed: wrong function selectionRange\n";
					}
				}

				// typeAt inside usage identifier `msg` on line 5 (`println(msg)` -> cols 9..11)
				auto tMsg = comp.getTypeAtPosition("main.atl", 5, 10);
				if (!tMsg.has_value() || tMsg->name != "String") {
					ok = false;
					std::cerr << "LI test 1 failed: getTypeAtPosition(msg) expected String, got "
					          << (tMsg.has_value() ? tMsg->name : "null") << "\n";
				}

				// Legacy typeOf inside usage identifier `msg`
				auto tLegacy = comp.typeOf(code, 5, 10);
				if (!tLegacy.has_value() || tLegacy->name != "String") {
					ok = false;
					std::cerr << "LI test 1 failed: typeOf(msg) expected String, got "
					          << (tLegacy.has_value() ? tLegacy->name : "null") << "\n";
				}

				// Re-analyze for definition & references queries
				snap = comp.analyze("main.atl", code);

				// Go to Definition on `calculateTotal` call (line 6, col 15)
				auto defFn = comp.getDefinitionAtPosition("main.atl", 6, 15);
				if (!defFn.has_value() || defFn->name != "calculateTotal" || defFn->isBuiltin ||
				    !defFn->selectionRange.has_value() || defFn->selectionRange->line != 1) {
					ok = false;
					std::cerr << "LI test 1 failed: getDefinitionAtPosition(calculateTotal) wrong\n";
				}

				// Go to Definition on built-in `println` (line 5, col 3)
				auto defBuiltin = comp.getDefinitionAtPosition("main.atl", 5, 3);
				if (!defBuiltin.has_value() || !defBuiltin->isBuiltin) {
					ok = false;
					std::cerr << "LI test 1 failed: getDefinitionAtPosition(println) expected builtin\n";
				}

				// PrepareRename & Rename rejection for builtin and reserved keyword
				auto prepBuiltin = comp.prepareRename("main.atl", 5, 3);
				if (prepBuiltin.canRename) {
					ok = false;
					std::cerr << "LI test 1 failed: should not allow renaming builtin\n";
				}
				auto renKw = comp.getRenameEdits("main.atl", 6, 15, "fun");
				if (renKw.ok) {
					ok = false;
					std::cerr << "LI test 1 failed: should reject reserved keyword rename\n";
				}
				auto renOk = comp.getRenameEdits("main.atl", 6, 15, "computeTotal");
				if (!renOk.ok || renOk.edits.size() < 2) {
					ok = false;
					std::cerr << "LI test 1 failed: expected valid rename edits (>=2), got ok="
					          << renOk.ok << " count=" << renOk.edits.size() << "\n";
				}

				// Signature Help on `calculateTotal(100, )`
				auto sigHelp = comp.getSignatureHelp("main.atl", 6, 33);
				if (sigHelp.signatures.empty() || sigHelp.activeParameter != 1) {
					ok = false;
					std::cerr << "LI test 1 failed: signatureHelp expected activeParameter=1, got sigs="
					          << sigHelp.signatures.size() << " activeParam=" << sigHelp.activeParameter << "\n";
				}
			}
		}

		// 2. Find All References must distinguish User.name from Product.name & ignore comments/strings
		{
			std::string code =
				"class User {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"class Product {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"// user.name in comment\n"
				"val u = User()\n"
				"u.name = \"Alice\"\n"
				"val p = Product()\n"
				"p.name = \"Book\"\n"
				"val s = \"u.name\"\n"
				"println(u.name)\n";
			auto snap = comp.analyze("refs.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 2 failed: analyze(refs.atl) failed\n";
			} else {
				auto refsAll = comp.findReferences("refs.atl", 9, 4, true);
				auto refsNoDecl = comp.findReferences("refs.atl", 9, 4, false);
				if (refsAll.size() != 3 || refsNoDecl.size() != 2) {
					ok = false;
					std::cerr << "LI test 2 failed: User.name refs expected 3/2, got "
					          << refsAll.size() << "/" << refsNoDecl.size() << "\n";
					for (const auto &r : refsAll) {
						std::cerr << "  ref line=" << r.range.line << " col=" << r.range.col
						          << "-" << r.range.endCol << " kind=" << r.kind << "\n";
					}
				}
				// Ensure none of the refs point to Product.name (lines 5 or 11) or comment (line 7) or string (line 12)
				for (const auto &r : refsAll) {
					if (r.range.line == 5 || r.range.line == 7 || r.range.line == 11 || r.range.line == 12) {
						ok = false;
						std::cerr << "LI test 2 failed: unexpected ref on line " << r.range.line << "\n";
					}
				}

				// Member completion after `u.`
				auto compItems = comp.getCompletions("refs.atl", 13, 11);
				bool foundName = false;
				for (const auto &ci : compItems) {
					if (ci.label == "name" && ci.kind == "property") foundName = true;
				}
				if (!foundName) {
					ok = false;
					std::cerr << "LI test 2 failed: expected 'name' property completion for User\n";
				}
			}
		}

		// 3. Multi-file analyzeProject & DisposeAnalysis lifecycle
		{
			std::map<std::string, std::string> files;
			files["math_utils.atl"] =
				"fun addPair(a: Int, b: Int): Int {\n"
				"    return a + b\n"
				"}\n";
			files["main.atl"] =
				"@import(\"math_utils.atl\")\n"
				"val r = addPair(2, 3)\n";
			auto snap = comp.analyzeProject("main.atl", files);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI test 3 failed: analyzeProject failed\n";
			} else {
				auto def = comp.getDefinitionAtPosition("main.atl", 2, 10);
				if (!def.has_value() || def->name != "addPair" || def->module != "math_utils.atl") {
					ok = false;
					std::cerr << "LI test 3 failed: cross-module definition failed, module="
					          << (def.has_value() ? def->module : "null") << "\n";
				}
			}
			// Dispose snapshot and verify safe behavior
			if (comp.lastAnalysis) {
				comp.lastAnalysis->dispose();
				comp.lastAnalysis.reset();
			}
			if (comp.getDefinitionAtPosition("main.atl", 2, 10).has_value() ||
			    !comp.findReferences("main.atl", 2, 10, true).empty()) {
				ok = false;
				std::cerr << "LI test 3 failed: stale data returned after dispose\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligence\n";
		} else {
			std::cerr << "Failed testLanguageIntelligence\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		struct DetailCase {
			const char *code;
			const char *suggestion;
			const char *expectedType;
			const char *actualType;
		};
		const DetailCase cases[] = {
			// Unknown variable, function, member, method, class
			{"val total = 1\nprintln(totl)\n", "total", "", ""},
			{"fun f(count: Int): Int {\n    return cout\n}\n", "count", "", ""},
			{"fun compute(a: Int): Int {\n    return a\n}\nval r = compte(1)\n", "compute", "", ""},
			{"class User(val name: String) {}\nval u = User(\"a\")\nprintln(u.nme)\n", "name", "", ""},
			{"class User(val name: String) {\n    fun greet(): Int { return 1 }\n}\nval u = User(\"a\")\nu.gret()\n", "greet", "", ""},
			{"class Person(val name: String) {}\nval p: Persn? = null\n", "Person", "", ""},
			// Type mismatch
			{"val a: Int = \"x\"\n", "", "Int", "String"},
			{"fun f(): Int {\n    return \"x\"\n}\n", "", "Int", "String"},
			{"val b: Bool = 1\n", "", "Bool", "Int"},
			// The name is right, only the arguments are wrong
			{"fun f(a: Int): Int {\n    return a\n}\nf(\"x\", 1)\n", "", "", ""},
			// Variables declared later cannot be used yet
			{"println(totl)\nval total = 1\n", "", "", ""},
		};
		for (const auto &c : cases) {
			auto result = comp.checkScript(c.code);
			if (result.ok || result.diagnostics.empty()) {
				ok = false;
				std::cerr << "Diagnostic details: expected an error in\n" << c.code;
				continue;
			}
			const auto &d = result.diagnostics.front();
			std::string first = d.suggestions.empty() ? "" : d.suggestions.front();
			bool laterDeclared = std::string(c.code).find("println(totl)") == 0;
			bool nameOk = laterDeclared
			                  ? std::find(d.suggestions.begin(), d.suggestions.end(), "total") == d.suggestions.end()
			                  : first == c.suggestion;
			if (!nameOk || d.expectedType != c.expectedType || d.actualType != c.actualType) {
				ok = false;
				std::cerr << "Diagnostic details failed: '" << first << "' '" << d.expectedType << "' '"
				          << d.actualType << "' message=" << d.message << " in\n" << c.code;
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testDiagnosticDetails\n";
		} else {
			std::cerr << "Failed testDiagnosticDetails\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		struct NameCase {
			const char *code;
			uint32_t line;
			uint32_t col;
			const char *name;
			bool visible;
		};
		const NameCase cases[] = {
			// Variables of a block at the top level
			{"for (kk in 1..3) {\n    println(kk)\n}\n", 2, 13, "kk", true},
			{"for (kk in 1..3) {\n    println(kkz)\n}\n", 2, 13, "kk", true},
			{"var i = 0\nwhile (i < 3) {\n    val inner = i\n    println(inner)\n    i = i + 1\n}\n", 4, 13, "inner", true},
			{"if (true) {\n    val inner = 1\n    println(inner)\n}\nprintln(1)\n", 3, 13, "inner", true},
			{"if (true) {\n    val inner = 1\n    println(inner)\n}\nprintln(1)\n", 5, 9, "inner", false},
			// Parameters of a function written with '='
			{"fun f(kk: Int): Int = kk\nprintln(1)\n", 1, 23, "kk", true},
			{"fun f(kk: Int): Int = kk\nprintln(1)\n", 2, 9, "kk", false},
			{"class A {\n    fun f(kk: Int): Int = kk + 1\n}\n", 2, 27, "kk", true},
			// Compiler functions and typealiases
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "mapOf", true},
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "arrayListOf", true},
			{"typealias Num = Int\nprintln(1)\n", 2, 9, "Num", true},
		};
		for (const auto &c : cases) {
			auto snap = comp.analyze("names.atl", c.code);
			auto items = snap ? snap->getCompletions("names.atl", c.line, c.col) : std::vector<Autolang::CompletionItem>{};
			auto count = std::count_if(items.begin(), items.end(), [&](const auto &item) { return item.label == c.name; });
			if (count != (c.visible ? 1 : 0)) {
				ok = false;
				std::cerr << "Visible names failed: '" << c.name << "' listed " << count << " times at "
				          << c.line << ":" << c.col << " in\n" << c.code;
			}
		}
		// A wrong member function name is reported at the name, not at its receiver
		auto wrong = comp.checkScript("val s = \"a\"\nprintln(s.lengthzq())\n");
		if (wrong.diagnostics.empty() || wrong.diagnostics.front().line != 2 || wrong.diagnostics.front().col != 11) {
			ok = false;
			std::cerr << "Visible names failed: wrong position of an unknown member function\n";
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testVisibleNames\n";
		} else {
			std::cerr << "Failed testVisibleNames\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const std::vector<std::string> cutOff = {
			"fun f(): Int {\n    return 1\n",
			"val x = 3\nif (x > 1) {\n    println(x)\n",
			"class A {\n    val x = 1\n",
			"println([1, 2, 3]",
		};
		for (bool strict : {false, true}) {
			Autolang::ACompiler comp;
			comp.setStrictMode(strict);
			for (const auto &code : cutOff) {
				bool codeOk = true;
				Autolang::ReflectionEngine::collectDiagnostics(comp, code, "input.al", codeOk);
				if (codeOk) {
					ok = false;
					std::cerr << "Missing closing bracket was accepted (strictMode=" << strict << "):\n" << code << "\n";
				}
			}
		}
		// The exact syntax error comes first, a lone missing bracket points at the open one
		struct Position { const char *code; uint32_t line; uint32_t col; };
		for (const Position &c : {Position{"fun f( {}\n", 1, 8}, Position{"val x = 3\nprintln((x + 2)", 2, 8}}) {
			Autolang::ACompiler comp;
			bool codeOk = true;
			auto result = Autolang::ReflectionEngine::collectDiagnostics(comp, c.code, "input.al", codeOk);
			if (codeOk || result.empty() || result.front().line != c.line ||
			    result.front().col != c.col) {
				ok = false;
				std::cerr << "Missing closing bracket has a wrong position:\n" << c.code << "\n";
				for (const auto &d : result)
					std::cerr << "  " << d.line << ":" << d.col << " " << d.message << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testMissingClosingBracket\n";
		} else {
			std::cerr << "Failed testMissingClosingBracket\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Scope shadowing: global `x` vs local `x` in two functions must have distinct symbolIds & references
		{
			std::string code =
				"val x: Int = 1\n"
				"fun foo(x: Int): Int {\n"
				"    return x + 1\n"
				"}\n"
				"fun bar(): Int {\n"
				"    val x: Int = 2\n"
				"    return x * 3\n"
				"}\n"
				"println(x)\n";
			auto snap = comp.analyze("shadow.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 1 failed: analyze(shadow.atl) failed\n";
			} else {
				auto refsGlobalX = comp.findReferences("shadow.atl", 9, 9, true);
				auto refsFooParamX = comp.findReferences("shadow.atl", 3, 12, true);
				auto refsBarLocalX = comp.findReferences("shadow.atl", 7, 12, true);
				if (refsGlobalX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: global x refs expected 2, got " << refsGlobalX.size() << "\n";
				}
				if (refsFooParamX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: foo param x refs expected 2, got " << refsFooParamX.size() << "\n";
				}
				if (refsBarLocalX.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 1 failed: bar local x refs expected 2, got " << refsBarLocalX.size() << "\n";
				}
				if (!refsGlobalX.empty() && !refsFooParamX.empty() && !refsBarLocalX.empty()) {
					if (refsGlobalX[0].symbolId == refsFooParamX[0].symbolId ||
					    refsGlobalX[0].symbolId == refsBarLocalX[0].symbolId ||
					    refsFooParamX[0].symbolId == refsBarLocalX[0].symbolId) {
						ok = false;
						std::cerr << "LI-Ext test 1 failed: shadowed variables share the same symbolId\n";
					}
				}
			}
		}

		// 2. Function overloads: definition & references distinguish 1-arg vs 2-arg overloads
		{
			std::string code =
				"fun compute(a: Int): Int {\n"
				"    return a * 2\n"
				"}\n"
				"fun compute(a: Int, b: Int): Int {\n"
				"    return a + b\n"
				"}\n"
				"val r1 = compute(5)\n"
				"val r2 = compute(5, 6)\n";
			auto snap = comp.analyze("overload.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 2 failed: analyze(overload.atl) failed\n";
			} else {
				auto def1 = comp.getDefinitionAtPosition("overload.atl", 7, 12);
				auto def2 = comp.getDefinitionAtPosition("overload.atl", 8, 12);
				if (!def1.has_value() || !def2.has_value() || def1->symbolId == def2->symbolId) {
					ok = false;
					std::cerr << "LI-Ext test 2 failed: overloads did not resolve to distinct symbols\n";
				} else {
					if (!def1->selectionRange.has_value() || def1->selectionRange->line != 1 ||
					    !def2->selectionRange.has_value() || def2->selectionRange->line != 4) {
						ok = false;
						std::cerr << "LI-Ext test 2 failed: overload definitions pointed to wrong lines\n";
					}
				}
				auto refs1 = comp.findReferences("overload.atl", 7, 12, true);
				auto refs2 = comp.findReferences("overload.atl", 8, 12, true);
				if (refs1.size() != 2 || refs2.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 2 failed: overload refs expected 2/2, got "
					          << refs1.size() << "/" << refs2.size() << "\n";
				}
			}
		}

		// 3. Array element type, property access type, method call definition, inheritance
		{
			std::string code =
				"class Animal {\n"
				"    var species: String = \"unknown\"\n"
				"    constructor() {}\n"
				"    fun describe(): String {\n"
				"        return species\n"
				"    }\n"
				"}\n"
				"class Dog extends Animal {\n"
				"    var name: String = \"Rex\"\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n"
				"val items = [10, 20, 30]\n"
				"val first = items[0]\n"
				"val d = Dog()\n"
				"println(d.name)\n"
				"val desc = d.describe()\n";
			auto snap = comp.analyze("oop.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 3 failed: analyze(oop.atl) failed\n";
				if (snap) {
					for (const auto &d : snap->diagnostics) {
						std::cerr << "  diag " << d.line << ":" << d.col << " " << d.message << "\n";
					}
				}
			} else {
				auto tItems = comp.getTypeAtPosition("oop.atl", 15, 16);
				if (!tItems.has_value() || tItems->name != "Array") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: items expected Array, got "
					          << (tItems.has_value() ? tItems->name : "null") << "\n";
				}
				auto tElem = comp.getTypeAtPosition("oop.atl", 15, 20);
				if (!tElem.has_value() || tElem->name != "Int") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: items[0] expected Int, got "
					          << (tElem.has_value() ? tElem->name : "null") << "\n";
				}
				auto tDog = comp.getTypeAtPosition("oop.atl", 17, 9);
				if (!tDog.has_value() || tDog->name != "Dog") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: d expected Dog, got "
					          << (tDog.has_value() ? tDog->name : "null") << "\n";
				}
				auto tName = comp.getTypeAtPosition("oop.atl", 17, 12);
				if (!tName.has_value() || tName->name != "String") {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: d.name expected String, got "
					          << (tName.has_value() ? tName->name : "null") << "\n";
				}
				auto defMethod = comp.getDefinitionAtPosition("oop.atl", 18, 15);
				if (!defMethod.has_value() || defMethod->name != "describe" || defMethod->isBuiltin) {
					ok = false;
					std::cerr << "LI-Ext test 3 failed: inherited method definition wrong\n";
				}
			}
		}

		// 4. Rename validation: invalid identifier, empty name, top-level duplicate collision
		{
			std::string code =
				"val alpha = 1\n"
				"val beta = 2\n"
				"class Box {\n"
				"    var value: Int = 0\n"
				"}\n"
				"println(alpha + beta)\n";
			auto snap = comp.analyze("rename.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 4 failed: analyze(rename.atl) failed\n";
			} else {
				auto rInvalid = comp.getRenameEdits("rename.atl", 6, 10, "123bad");
				auto rEmpty = comp.getRenameEdits("rename.atl", 6, 10, "");
				auto rCollision = comp.getRenameEdits("rename.atl", 6, 10, "beta");
				if (rInvalid.ok || rEmpty.ok || rCollision.ok) {
					ok = false;
					std::cerr << "LI-Ext test 4 failed: expected rename rejections (invalid="
					          << rInvalid.ok << ", empty=" << rEmpty.ok
					          << ", collision=" << rCollision.ok << ")\n";
				}
				auto rValid = comp.getRenameEdits("rename.atl", 6, 10, "gamma");
				if (!rValid.ok || rValid.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Ext test 4 failed: valid rename expected 2 edits, got ok="
					          << rValid.ok << " count=" << rValid.edits.size() << "\n";
				}
			}
		}

		// 5. Scope completion filtering & Signature Help activeParameter=0/1/2 + outside call
		{
			std::string code =
				"fun formatUser(name: String, age: Int, active: Bool): String {\n"
				"    return name\n"
				"}\n"
				"val userCount = 10\n"
				"val userLabel = \"ok\"\n"
				"val s = formatUser(\"A\", 20, true)\n";
			auto snap = comp.analyze("complete.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Ext test 5 failed: analyze(complete.atl) failed\n";
			} else {
				auto items = comp.getCompletions("complete.atl", 6, 9);
				bool hasUserCount = false, hasUserLabel = false;
				for (const auto &ci : items) {
					if (ci.label == "userCount") hasUserCount = true;
					if (ci.label == "userLabel") hasUserLabel = true;
				}
				if (!hasUserCount || !hasUserLabel) {
					ok = false;
					std::cerr << "LI-Ext test 5 failed: scope completions missing globals\n";
				}
				auto sig0 = comp.getSignatureHelp("complete.atl", 6, 20);
				auto sig1 = comp.getSignatureHelp("complete.atl", 6, 25);
				auto sig2 = comp.getSignatureHelp("complete.atl", 6, 29);
				auto sigOut = comp.getSignatureHelp("complete.atl", 6, 5);
				if (sig0.signatures.empty() || sig0.activeParameter != 0 ||
				    sig1.activeParameter != 1 || sig2.activeParameter != 2 ||
				    !sigOut.signatures.empty()) {
					ok = false;
					std::cerr << "LI-Ext test 5 failed: signatureHelp activeParam mismatch ("
					          << sig0.activeParameter << "," << sig1.activeParameter << ","
					          << sig2.activeParameter << ", out=" << sigOut.signatures.size() << ")\n";
				}
			}
		}

		// 6. Incomplete source must not crash, and re-analyze clears stale symbols
		{
			auto snapBad = comp.analyze("broken.atl", "fun incomplete(a: Int {\n    val y = a +\n");
			if (!snapBad || snapBad->ok) {
				ok = false;
				std::cerr << "LI-Ext test 6 failed: incomplete source should report ok=false\n";
			}

			// Re-analyze same path with completely different symbols
			auto snapNew = comp.analyze("broken.atl", "val freshSymbol = 42\nprintln(freshSymbol)\n");
			if (!snapNew || !snapNew->ok) {
				ok = false;
				std::cerr << "LI-Ext test 6 failed: re-analyze valid source failed\n";
			} else {
				bool foundOld = false, foundNew = false;
				for (const auto &g : snapNew->symbols.globals) {
					if (g.name == "y") foundOld = true;
					if (g.name == "freshSymbol") foundNew = true;
				}
				if (foundOld || !foundNew) {
					ok = false;
					std::cerr << "LI-Ext test 6 failed: stale symbol or missing fresh symbol\n";
				}
			}
		}

		// 7. Multiple independent compiler instances must not cross-contaminate snapshots
		{
			Autolang::ACompiler compA;
			Autolang::ACompiler compB;
			compA.analyze("a.atl", "val onlyInA = 1\n");
			compB.analyze("b.atl", "val onlyInB = 2\n");
			auto defA = compA.getDefinitionAtPosition("a.atl", 1, 6);
			auto defB = compB.getDefinitionAtPosition("b.atl", 1, 6);
			if (!defA.has_value() || defA->name != "onlyInA" ||
			    !defB.has_value() || defB->name != "onlyInB") {
				ok = false;
				std::cerr << "LI-Ext test 7 failed: independent compiler instances mixed state\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceExtended\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceExtended\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;

		// 1. Signature help: comma inside string literal must NOT bump activeParameter
		{
			std::string code =
				"fun greet(msg: String, count: Int): String {\n"
				"    return msg\n"
				"}\n"
				"val r = greet(\"a, b, c\", 2)\n";
			auto snap = comp.analyze("sig_edge.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 1 failed: analyze(sig_edge.atl) failed\n";
			} else {
				// Cursor at `2` (col 26): after comma outside string -> activeParameter must be 1
				auto sig = comp.getSignatureHelp("sig_edge.atl", 4, 26);
				if (sig.signatures.empty() || sig.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Edge test 1 failed: expected activeParameter=1 with commas in string, got "
					          << sig.activeParameter << "\n";
				}
			}
		}

		// 2. Signature help: nested call `outer(inner(1, 2), )` must resolve `outer` with activeParameter=1
		{
			std::string code =
				"fun inner(a: Int, b: Int): Int { return a + b }\n"
				"fun outer(x: Int, y: Int): Int { return x * y }\n"
				"val z = outer(inner(1, 2), 3)\n";
			auto snap = comp.analyze("sig_nested.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 2 failed: analyze(sig_nested.atl) failed\n";
			} else {
				auto sig = comp.getSignatureHelp("sig_nested.atl", 3, 28);
				if (sig.signatures.empty() || sig.signatures[0].label.find("outer(") != 0 || sig.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Edge test 2 failed: expected outer activeParameter=1, got label="
					          << (sig.signatures.empty() ? "none" : sig.signatures[0].label)
					          << " activeParam=" << sig.activeParameter << "\n";
				}
			}
		}

		// 3. Unicode string BEFORE identifier on same line (code-point column alignment)
		{
			std::string code =
				"val label = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"\n"
				"val target = 42\n"
				"val s = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; println(target)\n";
			auto snap = comp.analyze("uni_col.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 3 failed: analyze(uni_col.atl) failed\n";
			} else {
				// Line 3 in code points:
				// `val s = "Xin chào 🚀"; println(target)`
				// 1..8=`val s = `, 9..20=`"Xin chào 🚀"`, 21..22=`; `, 23..30=`println(`, 31..36=`target`
				auto defTarget = comp.getDefinitionAtPosition("uni_col.atl", 3, 33);
				if (!defTarget.has_value() || defTarget->name != "target") {
					ok = false;
					std::cerr << "LI-Edge test 3 failed: definitionAt after unicode string failed, got "
					          << (defTarget.has_value() ? defTarget->name : "null") << "\n";
				}
				auto tTarget = comp.getTypeAtPosition("uni_col.atl", 3, 33);
				if (!tTarget.has_value() || tTarget->name != "Int") {
					ok = false;
					std::cerr << "LI-Edge test 3 failed: typeAt after unicode string expected Int, got "
					          << (tTarget.has_value() ? tTarget->name : "null") << "\n";
				}
			}
		}

		// 4. Rename class property must NOT touch same-named property in another class, and class collision rejected
		{
			std::string code =
				"class User {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"class Product {\n"
				"    var name: String = \"\"\n"
				"}\n"
				"val u = User()\n"
				"val p = Product()\n"
				"u.name = \"A\"\n"
				"p.name = \"B\"\n";
			auto snap = comp.analyze("ren_prop.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 4 failed: analyze(ren_prop.atl) failed\n";
			} else {
				auto renProp = comp.getRenameEdits("ren_prop.atl", 9, 4, "fullName");
				if (!renProp.ok || renProp.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Edge test 4 failed: User.name rename expected 2 edits, got ok="
					          << renProp.ok << " count=" << renProp.edits.size() << "\n";
				} else {
					for (const auto &e : renProp.edits) {
						if (e.range.line == 5 || e.range.line == 10) {
							ok = false;
							std::cerr << "LI-Edge test 4 failed: rename leaked into Product.name on line "
							          << e.range.line << "\n";
						}
					}
				}
			}
		}

		// 5. Nullable type resolution
		{
			std::string code =
				"val maybeName: String? = null\n"
				"println(maybeName)\n";
			auto snap = comp.analyze("nullable.atl", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Edge test 5 failed: analyze(nullable.atl) failed\n";
			} else {
				auto tNullable = comp.getTypeAtPosition("nullable.atl", 2, 12);
				if (!tNullable.has_value() || tNullable->name != "String" || !tNullable->nullable) {
					ok = false;
					std::cerr << "LI-Edge test 5 failed: expected String?, got "
					          << (tNullable.has_value() ? (tNullable->name + (tNullable->nullable ? "?" : "")) : "null")
					          << "\n";
				}
			}
		}

		// 6. Dispose then re-analyze on the same compiler instance must work cleanly
		{
			if (comp.lastAnalysis) {
				comp.lastAnalysis->dispose();
				comp.lastAnalysis.reset();
			}
			auto snapAgain = comp.analyze("after_dispose.atl", "val reborn = 99\nprintln(reborn)\n");
			if (!snapAgain || !snapAgain->ok) {
				ok = false;
				std::cerr << "LI-Edge test 6 failed: re-analyze after dispose failed\n";
			} else {
				auto defReborn = comp.getDefinitionAtPosition("after_dispose.atl", 2, 10);
				if (!defReborn.has_value() || defReborn->name != "reborn") {
					ok = false;
					std::cerr << "LI-Edge test 6 failed: definitionAt after dispose+analyze failed\n";
				}
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceEdgeCases\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceEdgeCases\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		auto fail = [&](const std::string &what, const std::string &code) {
			ok = false;
			std::cerr << "FAIL [testCheckPartialScript] " << what << ": " << code << "\n";
		};

		struct Structure {
			const char *code;
			const char *state;
			const char *reason;
			std::vector<std::pair<uint32_t, uint32_t>> open;   // {line, col}
			std::vector<std::pair<uint32_t, uint32_t>> closed; // {line, endLine}
		};
		const std::vector<Structure> structures = {
		    {"", "checked", "", {}, {}},
		    {"val a = 1", "checked", "", {}, {}},
		    {"println(1", "incomplete", "paren", {}, {}},
		    {"println(1\n", "incomplete", "paren", {}, {}},
		    {"val a = [1,\n", "incomplete", "bracket", {}, {}},
		    {"val a = [(1,\n", "incomplete", "paren", {}, {}},
		    {"val s = \"ab", "incomplete", "string", {}, {}},
		    {"val s = \"ab\\", "incomplete", "string", {}, {}},
		    {"val s = \"ab$", "incomplete", "string", {}, {}},
		    {"val s = \"${1}", "incomplete", "string", {}, {}},
		    {"val s = \"ab\n", "checked", "", {}, {}},
		    {"val c = 'a", "incomplete", "string", {}, {}},
		    {"val s = \"\"\"ab\n", "incomplete", "string", {}, {}},
		    {"val s = \"\"\"ab\n{ ( [\n", "incomplete", "string", {}, {}},
		    {"val s = \"a ${1 + ", "incomplete", "template", {}, {}},
		    {"val s = \"a ${foo(1", "incomplete", "paren", {}, {}},
		    {"val s = \"a ${\"b", "incomplete", "string", {}, {}},
		    {"val a = 1 /* x {\n", "incomplete", "comment", {}, {}},
		    {"foo(\"abc", "incomplete", "string", {}, {}},
		    {"foo(xs.map {\n", "incomplete", "paren", {{1, 12}}, {}},
		    {"val m = {\"k\": 1}\nval s = \"a{b}(${m[\"k\"]})\"\n", "checked", "", {}, {{1, 1}}},
		    {"val s = \"\"\"{ (\"\"\" // } ) {\n/* { ( */\n", "checked", "", {}, {}},
		    {"val s = \"${[1].map { it }}\"\n", "checked", "", {}, {}},
		    {"fun f(): Int {\n", "checked", "", {{1, 14}}, {}},
		    {"class A {\nfun f() {\nif (true) {\n}\n", "checked", "", {{1, 9}, {2, 9}}, {{3, 4}}},
		    {"val \xC4\x91\xE1\xBA\xA7y = \"\xF0\x9F\x98\x80\"; if (true) {\r\n", "checked", "", {{1, 26}}, {}},
		    {"if (true) {\n}}\n", "checked", "", {}, {{1, 2}}},
		    {"if (true) {\n)\n", "checked", "", {{1, 11}}, {}},
		    {"foo(1]\n", "incomplete", "paren", {}, {}},
		    {"if (true) { foo(1 }\n", "checked", "", {}, {{1, 1}}},
		};
		for (const auto &s : structures) {
			auto r = comp.checkPartialScript(s.code);
			if (r.state != s.state || r.reason != s.reason) {
				fail("state " + r.state + "/" + r.reason, s.code);
			}
			std::vector<std::pair<uint32_t, uint32_t>> open, closed;
			for (const auto &b : r.openBlocks) open.push_back({b.line, b.col});
			for (const auto &b : r.closedBlocks) closed.push_back({b.line, b.endLine});
			if (open != s.open) fail("openBlocks (first col " + std::to_string(open.empty() ? 0 : open[0].second) + ")", s.code);
			if (closed != s.closed) fail("closedBlocks", s.code);
			if (r.state == "incomplete" && (!r.ok || !r.diagnostics.empty())) fail("incomplete must have no diagnostics", s.code);
		}

		struct Verdict {
			const char *code;
			bool ok;
			uint32_t errorLine; // dòng lỗi không provisional đầu tiên, 0 nếu không có
		};
		const std::vector<Verdict> verdicts = {
		    {"fun f(): Int {\n", true, 0},
		    {"fun f(): Int {\nval a = 1\n", true, 0},
		    {"fun f(): Int {\nval a: Int = \"x\"\n", false, 2},
		    {"val xs = [1]\nxs.forEach {\n", true, 0},
		    {"val x = 1\nwhen (x) {\n", true, 0},
		    {"val x = 1\nif (x == 1) {\nprintln(x)\n}\nelse {\n", true, 0},
		    {"class A {\nfun f(): Int {\n", true, 0},
		    {"val s = \"\xC4\x91\xE1\xBA\xA7y \xF0\x9F\x98\x80\"\r\nval a: Int = \"x\"\r\n", false, 2},
		    {"val s = \"ab\n", false, 1},
		    {"}\n", false, 1},
		};
		for (const auto &v : verdicts) {
			auto r = comp.checkPartialScript(v.code);
			uint32_t line = 0;
			for (const auto &d : r.diagnostics) {
				if (d.severity == "error" && !d.provisional) {
					line = d.line;
					break;
				}
			}
			if (r.ok != v.ok || line != v.errorLine) {
				fail("verdict line " + std::to_string(line), v.code);
			}
		}

		// Câu cuối còn viết tiếp được ở dòng sau: chưa kết luận
		for (const char *code : {
		         "val x =\n", "val x = 1 +\n", "val b = true &&\n",
		         "fun f(a: Int): Int =\n", "fun f(): Int\n",
		         "val a = 3\nval s = if (a > 5) {\n1\n}\n",
		         "try {\nprintln(1)\n}\n", "val a = 3\nif (a > 1)\n"}) {
			auto r = comp.checkPartialScript(code);
			if (!r.ok || r.state != "incomplete" || r.reason != "statement" || !r.diagnostics.empty()) {
				fail("unfinished statement " + r.state, code);
			}
		}

		// Mọi tiền tố theo dòng: chẩn đoán giống checkScript của mã đã đóng khối
		const std::string program =
		    "class Order(val id: Int, val total: Float) {\n"
		    "\tfun label(): String {\n"
		    "\t\tif (total > 10.0) {\n"
		    "\t\t\treturn \"#${id} (${total})\"\n"
		    "\t\t} else {\n"
		    "\t\t\tval small = \"nh\xE1\xBB\x8F {\"\n"
		    "\t\t}\n"
		    "\t\treturn \"#${id}\"\n"
		    "\t}\n"
		    "}\n"
		    "val orders = [Order(1, 5.0), Order(2, 20.0)]\n"
		    "var n = 0\n"
		    "orders.forEach {\n"
		    "\twhen (it.id) {\n"
		    "\t\t1 -> n = n + 1\n"
		    "\t\telse -> n = n + 2\n"
		    "\t}\n"
		    "}\n"
		    "assert(n == 3)\n";
		Autolang::ACompiler plain;
		plain.setOnError([](std::string_view) {});
		if (!plain.checkScript(program).ok) fail("sample program must be valid", program);
		for (size_t end = program.find('\n'); end != std::string::npos; end = program.find('\n', end + 1)) {
			std::string prefix = program.substr(0, end + 1);
			auto r = comp.checkPartialScript(prefix);
			if (!r.ok) fail("valid prefix rejected", prefix);
			if (r.state != "checked") continue;
			std::string closedText = prefix;
			for (size_t k = 0; k < r.openBlocks.size(); ++k) closedText += "}\n";
			auto expected = plain.checkScript(closedText);
			bool same = expected.diagnostics.size() == r.diagnostics.size();
			for (size_t k = 0; same && k < r.diagnostics.size(); ++k) {
				same = expected.diagnostics[k].line == r.diagnostics[k].line &&
				       expected.diagnostics[k].col == r.diagnostics[k].col &&
				       expected.diagnostics[k].message == r.diagnostics[k].message;
			}
			if (!same) fail("diagnostics differ from checkScript", prefix);
		}

		// Gọi xen kẽ nhiều lần không ảnh hưởng nhau, sau đó vẫn chạy bình thường
		for (int k = 0; k < 50; ++k) {
			if (comp.checkPartialScript("val a: Int = \"x\"\n").ok) fail("repeated bad", std::to_string(k));
			if (!comp.checkPartialScript("fun f(): Int {\n").ok) fail("repeated good", std::to_string(k));
			comp.checkPartialScript("println(\"a ${");
		}
		if (!comp.checkScript(program).ok) fail("checkScript after partial", program);
		comp.checkPartialScript("foo(");
		if (!comp.compileAndRun("after_partial.atl", program.c_str()) || comp.hasException()) fail("run after partial", program);

		Autolang::ACompiler tools;
		tools.setOnError([](std::string_view) {});
		tools.registerBuiltInLibrary("shop_partial", "class Shop {\nstatic fun price(id: Int): Int {\nreturn id * 2\n}\n}\n",
		                             Autolang::LibraryConfig(true, false, false), ANativeMap());
		if (!tools.checkPartialScript("if (Shop.price(1) == 2) {\n").ok) fail("registered library", "Shop.price(1)");
		if (tools.checkPartialScript("if (true) {\nShop.price(\"x\")\n").ok) fail("registered library error", "Shop.price(\"x\")");

		if (ok) {
			passedCount++;
			std::cout << "Passed testCheckPartialScript\n";
		} else {
			std::cerr << "Failed testCheckPartialScript\n";
		}
	}

	{
		totalCount++;
		const std::vector<std::string> programs = {
		    "class A(var n: Int) {\nfun f(): Int {\nreturn n\n}\n}\nval xs = [A(1), A(2)]\nxs[0].n += 2\nprintln(xs[1].f())\n",
		    "val m = {\"a\": [1, 2]}\nval s = \"x ${m[\"a\"]}\"\nprintln(s.missing)\n",
		    "fun g(x: Int?): Int {\nif (x == null) {\nreturn 0\n}\nreturn x + 1\n}\nval b: String = g(1)\n",
		    "val xs = [3, 1, 2]\nvar t = 0\nxs.forEach { t += it }\nval ys = xs.map { it * 2 }\nif (true && ys.size() > 1) {\n",
		    "val a = [[1, 2], [3]]\nfun k(): Int {\nreturn 0\n}\na[k()][0]++\na[k()][k()] += 5\nundefinedCall(a)\n",
		    "import \"std/json\"\nval f = { x: Int -> when (x) {\n1 -> \"a\"\nelse -> \"b\"\n} }\nprintln(f(1))\nval z = \"open",
		};
		auto describe = [](Autolang::ACompiler &comp, const std::string &code) {
			std::ostringstream out;
			auto res = comp.checkScript(code);
			out << res.ok;
			for (const auto &d : res.diagnostics) out << "|" << d.line << ":" << d.col << "-" << d.endLine << ":" << d.endCol << d.severity << d.message;
			auto partial = comp.checkPartialScript(code);
			out << "#" << partial.state << partial.reason << partial.ok << partial.openBlocks.size() << "," << partial.closedBlocks.size();
			for (const auto &d : partial.diagnostics) out << "|" << d.line << ":" << d.col << d.message << d.provisional;
			return out.str();
		};
		std::vector<std::string> expected;
		for (const auto &code : programs) {
			Autolang::ACompiler comp;
			comp.setOnError([](std::string_view) {});
			expected.push_back(describe(comp, code));
		}
		std::vector<std::string> failures(4);
		std::vector<std::thread> threads;
		for (size_t t = 0; t < failures.size(); ++t) {
			threads.emplace_back([&, t] {
				// Vừa dùng lại một trình biên dịch vừa tạo mới trong lúc luồng khác đang kiểm
				Autolang::ACompiler shared;
				shared.setOnError([](std::string_view) {});
				for (size_t round = 0; round < 25; ++round) {
					size_t k = (t + round) % programs.size();
					std::string actual;
					if (round % 5 == 4) {
						Autolang::ACompiler fresh;
						fresh.setOnError([](std::string_view) {});
						actual = describe(fresh, programs[k]);
					} else {
						actual = describe(shared, programs[k]);
					}
					if (actual != expected[k]) failures[t] = programs[k] + "\n=> " + actual + "\nexpected " + expected[k];
				}
			});
		}
		for (auto &thread : threads) thread.join();
		bool ok = true;
		for (const auto &failure : failures) {
			if (!failure.empty()) {
				ok = false;
				std::cerr << "FAIL [testParallelChecks] " << failure << "\n";
			}
		}
		if (ok) {
			passedCount++;
			std::cout << "Passed testParallelChecks\n";
		} else {
			std::cerr << "Failed testParallelChecks\n";
		}
	}

	{
		totalCount++;
		bool ok = true;

		auto applyEdits = [](const std::string &src, const std::vector<Autolang::TextEdit> &edits) -> std::string {
			auto lineColToByte = [](const std::string &s, uint32_t line, uint32_t col) -> size_t {
				uint32_t curLine = 1;
				size_t i = 0;
				while (i < s.size() && curLine < line) {
					if (s[i] == '\n') ++curLine;
					++i;
				}
				uint32_t curCol = 1;
				while (i < s.size() && s[i] != '\n' && curCol < col) {
					unsigned char u = static_cast<unsigned char>(s[i]);
					if ((u & 0xC0) != 0x80) ++curCol;
					++i;
					while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
				}
				return i;
			};
			struct ByteEdit {
				size_t start;
				size_t end;
				std::string text;
			};
			std::vector<ByteEdit> bEdits;
			bEdits.reserve(edits.size());
			for (const auto &e : edits) {
				bEdits.push_back({
					lineColToByte(src, e.range.line, e.range.col),
					lineColToByte(src, e.range.endLine, e.range.endCol),
					e.newText
				});
			}
			std::sort(bEdits.begin(), bEdits.end(), [](const ByteEdit &a, const ByteEdit &b) {
				return (a.start != b.start) ? (a.start > b.start) : (a.end > b.end);
			});
			std::string out = src;
			for (const auto &be : bEdits) {
				if (be.start <= be.end && be.end <= out.size()) {
					out.replace(be.start, be.end - be.start, be.text);
				}
			}
			return out;
		};

		auto runCaptured = [](Autolang::ACompiler &c, const std::string &code, std::string &out) -> bool {
			c.refresh();
			std::ostringstream oss;
			auto *oldCerr = std::cerr.rdbuf(oss.rdbuf());
			bool ran = c.compileAndRun("li_run.al", code.c_str());
			std::cerr.rdbuf(oldCerr);
			out = oss.str();
			out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
			return ran && !c.hasError() && !c.hasException();
		};

		auto hasLabel = [](const std::vector<Autolang::CompletionItem> &items, const std::string &label) -> bool {
			for (const auto &it : items) {
				if (it.label == label) return true;
			}
			return false;
		};

		auto findLabel = [](const std::vector<Autolang::CompletionItem> &items, const std::string &label) -> const Autolang::CompletionItem * {
			for (const auto &it : items) {
				if (it.label == label) return &it;
			}
			return nullptr;
		};

		// A1: Class & data class rename from constructor call and from declaration
		{
			Autolang::ACompiler comp;
			std::string code =
				"class K {\n"
				" fun f(): Int { return 1 }\n"
				"}\n"
				"val k = K()\n"
				"println(k.f())\n";
			std::string beforeOut;
			if (!runCaptured(comp, code, beforeOut)) {
				ok = false;
				std::cerr << "LI-Fix A1: baseline run failed\n";
			}
			auto snap = comp.analyze("a1.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A1: analyze failed\n";
			} else {
				auto rFromCtor = snap->getRenameEdits("a1.al", 4, 9, "K2");
				auto rFromDecl = snap->getRenameEdits("a1.al", 1, 7, "K2");
				if (!rFromCtor.ok || rFromCtor.edits.size() != 2 ||
				    !rFromDecl.ok || rFromDecl.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A1: rename failed ctor(ok=" << rFromCtor.ok << ",n=" << rFromCtor.edits.size()
					          << ",r=" << rFromCtor.reason << ") decl(ok=" << rFromDecl.ok << ",n=" << rFromDecl.edits.size()
					          << ",r=" << rFromDecl.reason << ")\n";
				} else {
					std::string edited = applyEdits(code, rFromCtor.edits);
					if (edited.find("class K2") == std::string::npos || edited.find("K2()") == std::string::npos ||
					    edited.find("K2lass") != std::string::npos) {
						ok = false;
						std::cerr << "LI-Fix A1: wrong edited text:\n" << edited << "\n";
					}
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A1: edited code check/run mismatch: chk=" << chk.ok
						          << " out=[" << afterOut << "] expected=[" << beforeOut << "]\n";
					}
				}
			}

			// Data class + Vietnamese & emoji before symbol on same line
			std::string codeData =
				"class P(val x: Int, val y: Int)\n"
				"val msg = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val p = P(1, 2)\n"
				"println(p.x + p.y)\n";
			std::string dataBefore;
			runCaptured(comp, codeData, dataBefore);
			auto snapData = comp.analyze("a1_data.al", codeData);
			// Line 2 in code points:
			// `val msg = "Xin chào 🚀"; val p = P(1, 2)`
			// 1..10=`val msg = `, 11..22=`"Xin chào 🚀"`, 23..32=`; val p = `, 33=`P`
			if (!snapData || !snapData->ok) {
				ok = false;
				std::cerr << "LI-Fix A1 data: analyze failed\n";
			} else {
				auto r1 = snapData->getRenameEdits("a1_data.al", 1, 7, "Point");
				auto r2 = snapData->getRenameEdits("a1_data.al", 2, 33, "Point");
				if (!r1.ok || !r2.ok || r1.edits.size() != 2 || r2.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A1 data: rename failed r1=(" << r1.ok << "," << r1.edits.size()
					          << "," << r1.reason << ") r2=(" << r2.ok << "," << r2.edits.size()
					          << "," << r2.reason << ")\n";
				} else {
					std::string edited = applyEdits(codeData, r2.edits);
					auto chk = comp.checkScript(edited);
					std::string dataAfter;
					if (!chk.ok || !runCaptured(comp, edited, dataAfter) || dataAfter != dataBefore) {
						ok = false;
						std::cerr << "LI-Fix A1 data: check/run mismatch\n";
					}
				}
			}
		}

		// A2: Class rename covers TypeReferences (param, return, val x: T, Array<T>, T?, extends, is, as, static receiver)
		{
			Autolang::ACompiler comp;
			std::string code =
				"class Base {\n"
				"    static fun tag(): String { return \"ok\" }\n"
				"    constructor() {}\n"
				"}\n"
				"class Sub extends Base {\n"
				"    constructor() {\n"
				"        super()\n"
				"    }\n"
				"}\n"
				"fun useBase(a: Base, arr: Array<Base>, opt: Base?): Base {\n"
				"    val local: Base = a\n"
				"    val check = local is Base\n"
				"    val cast = (local as Any) as Base\n"
				"    println(Base.tag())\n"
				"    if (check) return cast\n"
				"    return local\n"
				"}\n"
				"val b: Base = Base()\n"
				"val res = useBase(b, [b], b)\n"
				"println(res is Base)\n";
			std::string beforeOut;
			if (!runCaptured(comp, code, beforeOut)) {
				ok = false;
				std::cerr << "LI-Fix A2: baseline run failed\n";
			}
			auto snap = comp.analyze("a2.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A2: analyze failed\n";
			} else {
				auto refs = snap->findReferences("a2.al", 1, 7, true);
				bool hasTypeRef = false;
				for (const auto &r : refs) {
					if (r.kind == "type_reference") hasTypeRef = true;
				}
				if (!hasTypeRef) {
					ok = false;
					std::cerr << "LI-Fix A2: expected RefKind::TypeReference entries\n";
				}
				auto ren = snap->getRenameEdits("a2.al", 1, 7, "Base2");
				if (!ren.ok) {
					ok = false;
					std::cerr << "LI-Fix A2: rename refused: " << ren.reason << "\n";
				} else {
					std::string edited = applyEdits(code, ren.edits);
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A2: edited code failed chk=" << chk.ok
						          << " out=[" << afterOut << "] expected=[" << beforeOut << "]\n"
						          << "Edited:\n" << edited << "\n";
						for (const auto &d : chk.diagnostics) {
							std::cerr << "  diag " << d.line << ":" << d.col << " " << d.message << "\n";
						}
					}
				}
			}
		}

		// A3: String interpolation "${x}abc" rename (plus Vietnamese & emoji on same line)
		{
			Autolang::ACompiler comp;
			std::string code =
				"val x = 7\n"
				"println(\"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80 ${x}abc\")\n";
			std::string beforeOut;
			runCaptured(comp, code, beforeOut);
			auto snap = comp.analyze("a3.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix A3: analyze failed\n";
			} else {
				auto ren = snap->getRenameEdits("a3.al", 1, 5, "n");
				if (!ren.ok || ren.edits.size() != 2) {
					ok = false;
					std::cerr << "LI-Fix A3: rename failed ok=" << ren.ok << " n=" << ren.edits.size()
					          << " r=" << ren.reason << "\n";
				} else {
					std::string edited = applyEdits(code, ren.edits);
					if (edited.find("${n}abc") == std::string::npos || edited.find("$nabc") != std::string::npos) {
						ok = false;
						std::cerr << "LI-Fix A3: wrong edited text: " << edited << "\n";
					}
					auto chk = comp.checkScript(edited);
					std::string afterOut;
					if (!chk.ok || !runCaptured(comp, edited, afterOut) || afterOut != beforeOut) {
						ok = false;
						std::cerr << "LI-Fix A3: edited code failed\n";
					}
				}
			}
		}

		// A4: Scope-aware rename conflict detection
		{
			Autolang::ACompiler comp;
			// Local colliding with parameter
			std::string code1 =
				"fun f(a: Int): Int {\n"
				"  val t = a + 1\n"
				"  return t * a\n"
				"}\n"
				"println(f(3))\n";
			auto snap1 = comp.analyze("a4_1.al", code1);
			auto r1 = snap1 ? snap1->getRenameEdits("a4_1.al", 2, 7, "a") : Autolang::RenameResult{};
			if (r1.ok) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming local t to parameter a should be refused\n";
			}

			// Global captured by local y
			std::string code2 =
				"val x = 1\n"
				"fun g(): Int {\n"
				"  val y = 2\n"
				"  return x + y\n"
				"}\n"
				"println(g())\n";
			auto snap2 = comp.analyze("a4_2.al", code2);
			auto r2 = snap2 ? snap2->getRenameEdits("a4_2.al", 1, 5, "y") : Autolang::RenameResult{};
			if (r2.ok) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming global x to captured local y should be refused\n";
			}

			// Unrelated functions using same local name MUST stay renameable
			std::string code3 =
				"fun f1(): Int {\n"
				"  val t = 1\n"
				"  return t\n"
				"}\n"
				"fun f2(): Int {\n"
				"  val z = 2\n"
				"  return z\n"
				"}\n"
				"println(f1() + f2())\n";
			auto snap3 = comp.analyze("a4_3.al", code3);
			std::string out3Before;
			runCaptured(comp, code3, out3Before);
			auto r3 = snap3 ? snap3->getRenameEdits("a4_3.al", 2, 7, "z") : Autolang::RenameResult{};
			if (!r3.ok || r3.edits.size() != 2) {
				ok = false;
				std::cerr << "LI-Fix A4: renaming unrelated local t to z should succeed: " << r3.reason << "\n";
			} else {
				std::string edited = applyEdits(code3, r3.edits);
				auto chk = comp.checkScript(edited);
				std::string out3After;
				if (!chk.ok || !runCaptured(comp, edited, out3After) || out3After != out3Before) {
					ok = false;
					std::cerr << "LI-Fix A4: unrelated rename edited run mismatch\n";
				}
			}
		}

		// B: Completion while typing (incomplete code recovery) + registered library + no diagnostics mutation
		{
			Autolang::ACompiler comp;
			ANativeMap shopNatives;
			shopNatives["shop_get_order"] = +[](Autolang::ANotifier &n, Autolang::AObject **, size_t) -> Autolang::AObject * {
				return n.createString("order");
			};
			comp.registerBuiltInLibrary(
				"shop_lib",
				"class Shop {\n"
				"  @description(\"Fetch order by code\")\n"
				"  @native(\"shop_get_order\")\n"
				"  static fun getOrder(code: String, includeItems: Bool): String\n"
				"}\n",
				Autolang::LibraryConfig(true),
				shopNatives);

			struct CompCase {
				const char *name;
				std::string code;
				uint32_t line;
				uint32_t col;
				const char *expectedMember;
			};
			std::vector<CompCase> cases = {
				{"s_dot", "val s = \"abc\"\ns.\n", 2, 3, "length"},
				{"println_s_dot", "val s = \"abc\"\nprintln(s.\n", 2, 11, "length"},
				{"println_s_dot_paren", "val s = \"abc\"\nprintln(s.)\n", 2, 11, "length"},
				{"s_le", "val s = \"abc\"\nval n = s.le\n", 2, 13, "length"},
				{"s_dot_nextline", "val s = \"abc\"\nval n = s.\nprintln(n)\n", 2, 11, "length"},
				{"return_s_dot", "fun f(s: String): Int {\n  return s.\n}\nprintln(f(\"a\"))\n", 2, 12, "length"},
				{"opt_access", "val obj: String? = \"abc\"\nobj?.\n", 2, 6, "length"},
				{"chained", "val a = \"  hi  \"\na.trim().\n", 2, 10, "length"},
				{"lambda_it", "val arr = [\"a\", \"b\"]\narr.map { it. }\n", 2, 14, "length"},
				{"unicode_before_dot", "val u = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val s = \"abc\"; s.\n", 1, 41, "length"},
				{"registered_lib_unfinished", "Shop.\n", 1, 6, "getOrder"},
			};
			for (const auto &tc : cases) {
				auto snap = comp.analyze("b.al", tc.code);
				if (!snap) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: snap null\n";
					continue;
				}
				size_t diagCountBefore = snap->diagnostics.size();
				auto items = snap->getCompletions("b.al", tc.line, tc.col);
				if (snap->diagnostics.size() != diagCountBefore) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: getCompletions mutated diagnostics\n";
				}
				if (!hasLabel(items, tc.expectedMember)) {
					ok = false;
					std::cerr << "LI-Fix B [" << tc.name << "]: missing '" << tc.expectedMember
					          << "' (got " << items.size() << " items)\n";
				}
			}

			// Unknown receiver must return 0 items (never guess)
			auto snapUnk = comp.analyze("b_unk.al", "unknownVar.\n");
			auto unkItems = snapUnk ? snapUnk->getCompletions("b_unk.al", 1, 12) : std::vector<Autolang::CompletionItem>{};
			if (!unkItems.empty()) {
				ok = false;
				std::cerr << "LI-Fix B: unknown receiver should return 0 items, got " << unkItems.size() << "\n";
			}

			// Compiler must still compile & run cleanly afterwards
			std::string postOut;
			if (!runCaptured(comp, "println(Shop.getOrder(\"A\", true))\n", postOut) || postOut != "order\n") {
				ok = false;
				std::cerr << "LI-Fix B: post-recovery compileAndRun failed: out=[" << postOut << "]\n";
			}
		}

		// C: Static receiver vs instance receiver
		{
			Autolang::ACompiler comp;
			std::string code =
				"class K {\n"
				" static fun dem(a: Int): Int { return a }\n"
				" static fun ten(): String { return \"x\" }\n"
				" fun inst(): Int { return 2 }\n"
				"}\n"
				"println(K.dem(1))\n"
				"val u = K()\n"
				"u.inst()\n";
			auto snap = comp.analyze("c.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix C: analyze failed\n";
			} else {
				// Cursor at `K.¦dem(1)` (line 6, col 11)
				auto staticItems = snap->getCompletions("c.al", 6, 11);
				if (!hasLabel(staticItems, "dem") || !hasLabel(staticItems, "ten") || hasLabel(staticItems, "inst")) {
					ok = false;
					std::cerr << "LI-Fix C: static receiver wrong (dem=" << hasLabel(staticItems, "dem")
					          << " ten=" << hasLabel(staticItems, "ten")
					          << " inst=" << hasLabel(staticItems, "inst") << ")\n";
				}
				// Cursor at `u.¦inst()` (line 8, col 3): no constructor `K`, no static `dem`
				auto instItems = snap->getCompletions("c.al", 8, 3);
				if (!hasLabel(instItems, "inst") || hasLabel(instItems, "K") || hasLabel(instItems, "dem")) {
					ok = false;
					std::cerr << "LI-Fix C: instance receiver wrong (inst=" << hasLabel(instItems, "inst")
					          << " K=" << hasLabel(instItems, "K")
					          << " dem=" << hasLabel(instItems, "dem") << ")\n";
				}
			}
		}

		// D: Scope completion
		{
			Autolang::ACompiler comp;
			std::string code =
				"val a = 1\n"
				"println(a)\n"
				"val sauNay = 2\n"
				"class Box {\n"
				"  var myProp: Int = 10\n"
				"  fun work(mParam: String) {\n"
				"    val localInMethod = 5\n"
				"    for (loopItem in [1, 2]) {\n"
				"      try {\n"
				"        println(localInMethod)\n"
				"      } catch (err: Exception) {\n"
				"        println(err.message)\n"
				"      }\n"
				"    }\n"
				"  }\n"
				"}\n"
				"fun other() {\n"
				"  val secretOther = 99\n"
				"  println(secretOther)\n"
				"}\n";
			auto snap = comp.analyze("d.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix D: analyze failed\n";
			} else {
				// Before `sauNay`: must NOT offer `sauNay`
				auto topItems = snap->getCompletions("d.al", 2, 9);
				if (!hasLabel(topItems, "a") || hasLabel(topItems, "sauNay") || hasLabel(topItems, "secretOther")) {
					ok = false;
					std::cerr << "LI-Fix D: top scope wrong (a=" << hasLabel(topItems, "a")
					          << " sauNay=" << hasLabel(topItems, "sauNay")
					          << " secretOther=" << hasLabel(topItems, "secretOther") << ")\n";
				}
				// Inside catch inside for inside method
				auto innerItems = snap->getCompletions("d.al", 12, 17);
				if (!hasLabel(innerItems, "myProp") || !hasLabel(innerItems, "mParam") ||
				    !hasLabel(innerItems, "localInMethod") || !hasLabel(innerItems, "loopItem") ||
				    !hasLabel(innerItems, "err") || hasLabel(innerItems, "secretOther")) {
					ok = false;
					std::cerr << "LI-Fix D: inner scope missing expected symbols (myProp=" << hasLabel(innerItems, "myProp")
					          << " mParam=" << hasLabel(innerItems, "mParam")
					          << " local=" << hasLabel(innerItems, "localInMethod")
					          << " loop=" << hasLabel(innerItems, "loopItem")
					          << " err=" << hasLabel(innerItems, "err")
					          << " secretOther=" << hasLabel(innerItems, "secretOther") << ")\n";
				}
			}
		}

		// E: Signature help (instance, static, constructor, multi-line, unfinished, brackets, dedup, generics, unicode)
		// F: Definition for static method of registered library
		{
			Autolang::ACompiler comp;
			ANativeMap shopNatives;
			shopNatives["shop_get_order"] = +[](Autolang::ANotifier &n, Autolang::AObject **, size_t) -> Autolang::AObject * {
				return n.createString("order");
			};
			comp.registerBuiltInLibrary(
				"shop_lib",
				"class Shop {\n"
				"  @description(\"Fetch order by code\")\n"
				"  @native(\"shop_get_order\")\n"
				"  static fun getOrder(code: String, includeItems: Bool): String\n"
				"}\n",
				Autolang::LibraryConfig(true),
				shopNatives);

			std::string code =
				"class P(val x: Int, val y: Int)\n"
				"class K {\n"
				"  fun dem(a: Int, b: String): Int { return a }\n"
				"}\n"
				"fun h(a: Array<Int>, n: Int): Int { return n }\n"
				"val k = K()\n"
				"val s = \"hello\"\n"
				"val r1 = k.dem(1, \"x\")\n"
				"val r2 = s.contains(\"a\")\n"
				"val r3 = Shop.getOrder(\"A\", true)\n"
				"val r4 = P(1, 2)\n"
				"val r5 = h([1,2,3], 2)\n"
				"val r6 = h(\n"
				"  [1, 2, 3],\n"
				"  2\n"
				")\n"
				"val u = \"Xin ch\xC3\xA0o \xF0\x9F\x9A\x80\"; val r7 = Shop.getOrder(\"A\", true)\n";
			auto snap = comp.analyze("ef.al", code);
			if (!snap || !snap->ok) {
				ok = false;
				std::cerr << "LI-Fix E/F: analyze failed\n";
			} else {
				auto shInst = snap->getSignatureHelp("ef.al", 8, 16);
				auto shStr = snap->getSignatureHelp("ef.al", 9, 21);
				auto shStatic = snap->getSignatureHelp("ef.al", 10, 29);
				auto shCtor = snap->getSignatureHelp("ef.al", 11, 15);
				auto shBracket = snap->getSignatureHelp("ef.al", 12, 21);
				auto shMulti = snap->getSignatureHelp("ef.al", 15, 3);
				// Line 17 code points: `val u = "Xin chào 🚀"; val r7 = Shop.getOrder("A", true)`
				// 1..8=`val u = `, 9..20=`"Xin chào 🚀"`, 21..31=`; val r7 = `, 32..44=`Shop.getOrder`, 45=`(`, 46..48=`"A"`, 49..50=`, `, 51=`t`
				auto shUni = snap->getSignatureHelp("ef.al", 17, 51);

				if (shInst.signatures.empty() || shInst.activeParameter != 0) {
					ok = false;
					std::cerr << "LI-Fix E: instance method k.dem failed\n";
				}
				if (shStr.signatures.empty()) {
					ok = false;
					std::cerr << "LI-Fix E: string method s.contains failed\n";
				}
				if (shStatic.signatures.empty() || shStatic.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: static method Shop.getOrder failed (sigs=" << shStatic.signatures.size()
					          << " active=" << shStatic.activeParameter << ")\n";
				}
				if (shCtor.signatures.empty() || shCtor.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: ctor P(1, 2) failed\n";
				}
				if (shBracket.signatures.size() != 1 || shBracket.activeParameter != 1 ||
				    shBracket.signatures[0].label.find("Array<Int>") == std::string::npos) {
					ok = false;
					std::cerr << "LI-Fix E: h([1,2,3], 2) failed (sigs=" << shBracket.signatures.size()
					          << " active=" << shBracket.activeParameter
					          << " label=" << (shBracket.signatures.empty() ? "" : shBracket.signatures[0].label) << ")\n";
				}
				if (shMulti.signatures.size() != 1 || shMulti.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: multiline h failed\n";
				}
				if (shUni.signatures.empty() || shUni.activeParameter != 1) {
					ok = false;
					std::cerr << "LI-Fix E: unicode before call failed\n";
				}

				// Completion detail keeps generics for `h` / array var
				auto arrCode = "val nums: Array<Int> = [1, 2]\nnums.\n";
				auto arrSnap = comp.analyze("e_gen.al", arrCode);
				auto arrItems = arrSnap ? arrSnap->getCompletions("e_gen.al", 1, 2) : std::vector<Autolang::CompletionItem>{};
				const auto *numsItem = findLabel(arrItems, "nums");
				if (numsItem && numsItem->detail.find("Array<Int>") == std::string::npos) {
					ok = false;
					std::cerr << "LI-Fix E: completion detail dropped generic: " << numsItem->detail << "\n";
				}

				// F: Definition for Shop.getOrder
				auto defShop = snap->definitionAt("ef.al", 10, 16);
				if (!defShop.has_value() || !defShop->isBuiltin || defShop->name != "getOrder" ||
				    defShop->signature.empty() || defShop->description != "Fetch order by code") {
					ok = false;
					std::cerr << "LI-Fix F: Shop.getOrder definition wrong\n";
				}
			}

			// Unfinished call signature help: `Shop.getOrder(`
			auto snapUnf = comp.analyze("e_unf.al", "Shop.getOrder(\n");
			auto shUnf = snapUnf ? snapUnf->getSignatureHelp("e_unf.al", 1, 15) : Autolang::SignatureHelpResult{};
			if (shUnf.signatures.empty() || shUnf.activeParameter != 0) {
				ok = false;
				std::cerr << "LI-Fix E: unfinished Shop.getOrder( failed\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testLanguageIntelligenceFixesA1toF\n";
		} else {
			std::cerr << "Failed testLanguageIntelligenceFixesA1toF\n";
		}
	}

}

} // namespace AutolangTests
