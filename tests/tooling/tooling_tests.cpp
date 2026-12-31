#include "test_support.hpp"
#include "shared/ClassFlags.hpp"
#include "tooling/CodeActions.hpp"
#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"
#include <third_party/nlohmann/json.hpp>

namespace AutolangTests {

static bool testEnumConstPoolFlagsAndMock() {
	Autolang::ACompiler compiler;
	const std::string header = R"(
enum OrderStatus {
    Pending,
    Completed,
    Cancelled
}
class OrderApi {
    @native("get_status")
    static fun getStatus(): OrderStatus
}
)";
	int realCalls = 0;
	ANativeMap nativeMap;
	nativeMap["get_status"] = Autolang::ANativeFunctionData(
	    [&](NativeFuncInData) -> Autolang::AObject * {
		    ++realCalls;
		    return nullptr;
	    });
	compiler.registerBuiltInLibrary("biz/enum_api", header, Autolang::LibraryConfig(true), nativeMap);

	// 1. Verify enum constPool flags have both OBJ_IS_CONST and OBJ_IS_NO_DATA
	const std::string script = R"(
val s = OrderApi.getStatus()
assert(s == OrderStatus.Completed)
)";
	if (!compiler.compile("enum_check.atl", script.c_str())) {
		std::cerr << "testEnumConstPoolFlagsAndMock: compile failed\n";
		return false;
	}
	bool foundEnumClass = false;
	for (auto *cls : compiler.vm.data.classes) {
		if (!cls || !(cls->classFlags & Autolang::ClassFlags::CLASS_IS_ENUM)) continue;
		if (cls->getName(compiler.vm.data) == "OrderStatus") {
			foundEnumClass = true;
			if (cls->enumEntries.size() != 3) {
				std::cerr << "testEnumConstPoolFlagsAndMock: expected 3 enum entries, got "
				          << cls->enumEntries.size() << "\n";
				return false;
			}
			for (const auto &[name, constId] : cls->enumEntries) {
				auto *obj = compiler.vm.data.constPool[constId];
				uint32_t expected = Autolang::AObject::Flags::OBJ_IS_CONST |
				                    Autolang::AObject::Flags::OBJ_IS_NO_DATA;
				if ((obj->flags & expected) != expected) {
					std::cerr << "testEnumConstPoolFlagsAndMock: bad const flags for "
					          << name << ": " << obj->flags << "\n";
					return false;
				}
			}
		}
	}
	if (!foundEnumClass) {
		std::cerr << "testEnumConstPoolFlagsAndMock: OrderStatus enum not found\n";
		return false;
	}

	// 2. Valid enum mock succeeds with zero real calls
	Autolang::DryRunOptions okOpts;
	okOpts.strict = true;
	Autolang::NativeMockEntry okMock;
	okMock.kind = Autolang::MockKind::JsonValue;
	okMock.jsonValue = "\"Completed\"";
	okOpts.mocks["OrderApi.getStatus"] = okMock;
	auto okRep = compiler.dryRun("enum_mock_ok.atl", script, okOpts);
	if (!okRep.success || realCalls != 0) {
		std::cerr << "testEnumConstPoolFlagsAndMock: valid enum mock failed (calls="
		          << realCalls << ")\n";
		return false;
	}

	// 3. Qualified enum mock ("OrderStatus.Cancelled") succeeds
	const std::string scriptQual = R"(
val s = OrderApi.getStatus()
assert(s == OrderStatus.Cancelled)
)";
	Autolang::DryRunOptions qualOpts;
	qualOpts.strict = true;
	Autolang::NativeMockEntry qualMock;
	qualMock.kind = Autolang::MockKind::JsonValue;
	qualMock.jsonValue = "\"OrderStatus.Cancelled\"";
	qualOpts.mocks["OrderApi.getStatus"] = qualMock;
	auto qualRep = compiler.dryRun("enum_mock_qual.atl", scriptQual, qualOpts);
	if (!qualRep.success || realCalls != 0) {
		std::cerr << "testEnumConstPoolFlagsAndMock: qualified enum mock failed\n";
		return false;
	}

	// 4. Arbitrary integer or unknown member MUST be rejected
	{
		ScopedCerrSilence silence;
		Autolang::DryRunOptions badIntOpts;
		badIntOpts.strict = true;
		Autolang::NativeMockEntry badMock;
		badMock.kind = Autolang::MockKind::JsonValue;
		badMock.jsonValue = "1";
		badIntOpts.mocks["OrderApi.getStatus"] = badMock;
		auto badIntRep = compiler.dryRun("enum_mock_int.atl", script, badIntOpts);
		if (badIntRep.success) {
			std::cerr << "testEnumConstPoolFlagsAndMock: arbitrary int mock must fail\n";
			return false;
		}
		if (badIntRep.diagnosticsJson.find("AL_DRY_RUN_INVALID_MOCK") == std::string::npos) {
			std::cerr << "testEnumConstPoolFlagsAndMock: expected AL_DRY_RUN_INVALID_MOCK\n";
			return false;
		}

		Autolang::DryRunOptions badNameOpts;
		badNameOpts.strict = true;
		Autolang::NativeMockEntry badNameMock;
		badNameMock.kind = Autolang::MockKind::JsonValue;
		badNameMock.jsonValue = "\"NonExistent\"";
		badNameOpts.mocks["OrderApi.getStatus"] = badNameMock;
		auto badNameRep = compiler.dryRun("enum_mock_name.atl", script, badNameOpts);
		if (badNameRep.success ||
		    badNameRep.diagnosticsJson.find("AL_DRY_RUN_INVALID_MOCK") == std::string::npos) {
			std::cerr << "testEnumConstPoolFlagsAndMock: unknown enum member mock must fail\n";
			return false;
		}
	}

	return realCalls == 0;
}

static bool testDestructureNullableRejected() {
	Autolang::ACompiler compiler;
	compiler.setOnError([](std::string_view) {});
	const std::string code = R"(
fun maybeList(): Array<Int>? { return null }
val (a, b) = maybeList()
)";
	bool ok = false;
	{
		ScopedCerrSilence silence;
		ok = compiler.compile("destruct_null.atl", code.c_str());
	}
	if (ok || !compiler.hasError()) {
		std::cerr << "testDestructureNullableRejected: expected compile error on nullable destructure\n";
		return false;
	}
	return true;
}

static bool testFormatterIdempotentAndPreservesLiterals() {
	const std::string messy = R"(
enum   Status{Pending,Completed}
typealias UserId=Int
// keep this comment intact
fun   greet(name:String,age:Int=18):String{
val msg="hello  ${name}!  raw=1+2"
if(age>=18){
return   msg
}else{
return "minor"
}
}
val arr=[1,2,3]
val x=1+2*3
val y=-5
)";
	auto first = Autolang::Tooling::formatSource(messy);
	auto second = Autolang::Tooling::formatSource(first.formatted);
	if (first.formatted != second.formatted) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: formatter is not idempotent!\n";
		std::cerr << "--- first ---\n" << first.formatted << "--- second ---\n" << second.formatted;
		return false;
	}
	if (first.formatted.find("// keep this comment intact") == std::string::npos) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: comment lost\n";
		return false;
	}
	if (first.formatted.find("\"hello  ${name}!  raw=1+2\"") == std::string::npos) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: string literal modified\n";
		return false;
	}
	if (first.formatted.find("val y = -5") == std::string::npos) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: unary minus spacing wrong\n";
		return false;
	}

	// Range format leaves outside lines untouched
	const std::string rangeSrc = "val   a=1\nval   b=2\nval   c=3\n";
	auto rangeRes = Autolang::Tooling::formatRange(rangeSrc, 2, 2);
	if (rangeRes.formatted.find("val   a=1") == std::string::npos ||
	    rangeRes.formatted.find("val b = 2") == std::string::npos ||
	    rangeRes.formatted.find("val   c=3") == std::string::npos) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: range formatting failed\n";
		return false;
	}

	// Semantic equivalence: formatted code executes cleanly
	Autolang::ACompiler compiler;
	const std::string runnable = first.formatted + "\nassert(greet(name = \"An\", age = 20) == \"hello  An!  raw=1+2\")\nassert(x == 7)\nassert(y == -5)\n";
	if (!compiler.compileAndRun("fmt_run.atl", runnable.c_str())) {
		std::cerr << "testFormatterIdempotentAndPreservesLiterals: formatted script failed to run\n";
		return false;
	}
	return true;
}

static bool testLinterRulesAndFalsePositives() {
	Autolang::ACompiler compiler;
	compiler.registerBuiltInLibrary("ext/unused_mod", "fun helper(): Int { return 1 }",
	                                Autolang::LibraryConfig(false));
	const std::string code = R"(
@import("ext/unused_mod")
fun compute(used: Int, unusedParam: Int, _: Int): Int {
    val deadLocal = 10
    val _ = 20
    if (true) {
        return used + 1
        val unreachableStmt = 99
    }
    return 0
}
)";
	auto issues = Autolang::Tooling::lintSource(compiler, "lint.atl", code);
	auto hasRule = [&](const std::string &rule, const std::string &substr = "") {
		for (const auto &d : issues) {
			if (d.ruleCode == rule && (substr.empty() || d.message.find(substr) != std::string::npos)) {
				return true;
			}
		}
		return false;
	};
	if (!hasRule("AL_LINT_UNUSED_IMPORT", "ext/unused_mod")) {
		std::cerr << "testLinterRulesAndFalsePositives: missing AL_LINT_UNUSED_IMPORT\n";
		return false;
	}
	if (!hasRule("AL_LINT_UNUSED_VARIABLE", "deadLocal")) {
		std::cerr << "testLinterRulesAndFalsePositives: missing AL_LINT_UNUSED_VARIABLE\n";
		return false;
	}
	if (!hasRule("AL_LINT_UNUSED_PARAMETER", "unusedParam")) {
		std::cerr << "testLinterRulesAndFalsePositives: missing AL_LINT_UNUSED_PARAMETER\n";
		return false;
	}
	if (hasRule("AL_LINT_UNUSED_VARIABLE", "'_'") || hasRule("AL_LINT_UNUSED_PARAMETER", "'_'")) {
		std::cerr << "testLinterRulesAndFalsePositives: placeholder '_' must not be flagged\n";
		return false;
	}
	if (!hasRule("AL_LINT_CONSTANT_CONDITION")) {
		std::cerr << "testLinterRulesAndFalsePositives: missing AL_LINT_CONSTANT_CONDITION\n";
		return false;
	}
	if (!hasRule("AL_LINT_UNREACHABLE_CODE")) {
		std::cerr << "testLinterRulesAndFalsePositives: missing AL_LINT_UNREACHABLE_CODE\n";
		return false;
	}
	return true;
}

static bool testCodeActionsNoOverlap() {
	Autolang::ACompiler compiler;
	compiler.registerBuiltInLibrary("ext/unused_fix", "fun h(): Int { return 1 }",
	                                Autolang::LibraryConfig(false));
	const std::string code = "@import(\"ext/unused_fix\")\nval total = 1\nval bad = totl\n";
	std::string raw;
	{
		ScopedCerrSilence silence;
		raw = Autolang::Tooling::getCodeActionsJson(compiler, "qa.atl", code);
	}
	auto j = nlohmann::json::parse(raw);
	if (!j.is_array() || j.empty()) {
		std::cerr << "testCodeActionsNoOverlap: expected non-empty code actions\n";
		return false;
	}
	bool sawRemoveImport = false;
	bool sawReplaceTypo = false;
	for (const auto &a : j) {
		if (a.value("ruleCode", "") == "AL_LINT_UNUSED_IMPORT" && a.value("safe", false)) {
			sawRemoveImport = true;
		}
		if (a.value("title", "").find("total") != std::string::npos) {
			sawReplaceTypo = true;
		}
	}
	if (!sawRemoveImport) {
		std::cerr << "testCodeActionsNoOverlap: missing safe remove unused import action\n";
		return false;
	}
	if (!sawReplaceTypo) {
		std::cerr << "testCodeActionsNoOverlap: missing typo suggestion action for 'total'\n";
		return false;
	}
	return true;
}

static bool testDryRunDoesNotConsumePerFunctionQuotaOnReject() {
	Autolang::ACompiler compiler;
	int realCalls = 0;
	ANativeMap nativeMap;
	nativeMap["ping"] = Autolang::ANativeFunctionData(
	    [&](NativeFuncInData) -> Autolang::AObject * {
		    ++realCalls;
		    return notifier.createInt(1);
	    });
	compiler.registerBuiltInLibrary(
	    "biz/quota",
	    "class Q { @native(\"ping\") static fun ping(): Int }",
	    Autolang::LibraryConfig(true), nativeMap);
	compiler.setNativeFunctionLimit("Q.ping", 1);

	{
		ScopedCerrSilence silence;
		Autolang::DryRunOptions strictOpts;
		strictOpts.strict = true;
		auto rep = compiler.dryRun("quota_dry.atl", "val x = Q.ping()", strictOpts);
		if (rep.success) {
			std::cerr << "testDryRunDoesNotConsumePerFunctionQuotaOnReject: dry run should reject missing mock\n";
			return false;
		}
	}
	// Real call afterwards must still have its full quota of 1.
	if (!compiler.compileAndRun("quota_real.atl", "val x = Q.ping()")) {
		std::cerr << "testDryRunDoesNotConsumePerFunctionQuotaOnReject: rejected dry run consumed real quota!\n";
		return false;
	}
	return realCalls == 1;
}

static bool testLinterShadowingNoFalsePositiveOnReassignment() {
	Autolang::ACompiler compiler;
	const std::string src =
	    "fun sanitize(url: String): String {\n"
	    "    var s: String = url\n"
	    "    val q = s.indexOf(\"?\")\n"
	    "    if (q >= 0) {\n"
	    "        s = s.substring(0, q)\n"
	    "    }\n"
	    "    val h = s.indexOf(\"#\")\n"
	    "    if (h >= 0) {\n"
	    "        s = s.substring(0, h)\n"
	    "    }\n"
	    "    return s\n"
	    "}\n"
	    "fun genuineShadow(x: Int): Int {\n"
	    "    var v: Int = x\n"
	    "    if (x > 0) {\n"
	    "        var v: Int = x + 1\n"
	    "        return v\n"
	    "    }\n"
	    "    return v\n"
	    "}\n";
	auto diags = Autolang::Tooling::lintSource(compiler, "shadow_test.atl", src);
	int shadowCount = 0;
	for (const auto &d : diags) {
		if (d.ruleCode == "AL_LINT_VARIABLE_SHADOWING") {
			++shadowCount;
			// Reassigning `s` in `sanitize` must not trigger shadowing warnings.
			if (d.message.find("'s'") != std::string::npos) {
				std::cerr << "testLinterShadowingNoFalsePositiveOnReassignment: false shadowing on 's' at L"
				          << d.range.line << ":" << d.range.col << "\n";
				return false;
			}
		}
	}
	if (shadowCount != 1) {
		std::cerr << "testLinterShadowingNoFalsePositiveOnReassignment: expected 1 genuine shadowing warning, got "
		          << shadowCount << "\n";
		return false;
	}
	return true;
}

void runToolingTests(size_t &totalCount, size_t &passedCount) {
	struct Case {
		const char *name;
		bool (*fn)();
	};
	const Case cases[] = {
		{"testEnumConstPoolFlagsAndMock", testEnumConstPoolFlagsAndMock},
		{"testDestructureNullableRejected", testDestructureNullableRejected},
		{"testFormatterIdempotentAndPreservesLiterals", testFormatterIdempotentAndPreservesLiterals},
		{"testLinterRulesAndFalsePositives", testLinterRulesAndFalsePositives},
		{"testLinterShadowingNoFalsePositiveOnReassignment", testLinterShadowingNoFalsePositiveOnReassignment},
		{"testCodeActionsNoOverlap", testCodeActionsNoOverlap},
		{"testDryRunDoesNotConsumePerFunctionQuotaOnReject", testDryRunDoesNotConsumePerFunctionQuotaOnReject},
	};
	for (const auto &c : cases) {
		++totalCount;
		bool ok = c.fn();
		if (ok) {
			++passedCount;
			std::cout << "Passed " << c.name << "\n";
		} else {
			std::cerr << "Failed " << c.name << "\n";
		}
	}
}

} // namespace AutolangTests
