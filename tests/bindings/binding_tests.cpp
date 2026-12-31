#include "test_support.hpp"
#include "host_call.hpp"

namespace AutolangTests {

void runBindingTests(size_t &totalCount, size_t &passedCount) {
	{
		totalCount++;
		bool ok = true;
		static int s_hostReleased = 0;
		s_hostReleased = 0;

		// 1. Contextual keyword: go_object and host_object allowed as identifiers
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compileAndRun(
			    "ctx_kw.atl",
			    "val go_object = 10\nval host_object = 20\nassert(go_object + host_object == 30)\n");
			if (!res || c->hasError() || c->hasException()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: contextual keyword failed\n";
			}
		}

		// 2. Reject member variables in @go_object and @host_object classes
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compile("go_member_err.atl", "@go_object\nclass BadGo { var x: Int = 1 }\n");
			if (res || !c->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for @go_object member\n";
			}
			auto c2 = std::make_unique<Autolang::ACompiler>();
			bool res2 = c2->compile("host_member_err.atl", "@host_object\nclass BadHost { val y: String = \"\" }\n");
			if (res2 || !c2->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for @host_object member\n";
			}
		}

		// 3. Reject direct construction (CLASS_NO_CONSTRUCTOR)
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			bool res = c->compile("go_ctor_err.atl", "@go_object\nclass NoCtor {}\nval x = NoCtor()\n");
			if (res || !c->hasError()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected error for direct @go_object constructor\n";
			}
		}

		// 4. Lifecycle: hostObjectRelease called exactly once on release/refresh
		{
			auto c = std::make_unique<Autolang::ACompiler>();
			c->vm.data.manager.hostObjectRelease = [](uintptr_t h) {
				if (h == 1001 || h == 1002) {
					s_hostReleased++;
				}
			};
			ANativeMap nativeMap;
			nativeMap["make_h"] = Autolang::ANativeFunctionData(
			    static_cast<ANativeFunction>([](NativeFuncInData) -> Autolang::AObject * {
				    uintptr_t h = static_cast<uintptr_t>(args[0]->i);
				    return notifier.getHostObject(notifier.callFrame->func->returnId, h);
			    }));
			nativeMap["get_h"] = Autolang::ANativeFunctionData(
			    static_cast<ANativeFunction>([](NativeFuncInData) -> Autolang::AObject * {
				    return notifier.createInt(static_cast<int64_t>(args[0]->hostHandle));
			    }));
			c->registerBuiltInLibrary(
			    "host_test",
			    "@go_object\nclass Handle {\n@native(\"make_h\")\nstatic fun make(id: Int): Handle\n@native(\"get_h\")\nfun getId(): Int\n}\n",
			    Autolang::LibraryConfig(true, false, false),
			    nativeMap);
			bool res = c->compileAndRun(
			    "host_life.atl",
			    "val a = Handle.make(1001)\n"
			    "val b = Handle.make(1002)\n"
			    "assert(a.getId() == 1001)\n"
			    "assert(b.getId() == 1002)\n");
			if (!res || c->hasError() || c->hasException()) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: runtime handle test failed\n";
			}
			c->refresh();
			if (s_hostReleased != 2) {
				ok = false;
				std::cerr << "FAIL [testGoObjectAndHostObjectAnnotation]: expected 2 releases, got " << s_hostReleased << "\n";
			}
		}

		if (ok) {
			passedCount++;
			std::cout << "Passed testGoObjectAndHostObjectAnnotation\n";
		} else {
			std::cerr << "Failed testGoObjectAndHostObjectAnnotation\n";
		}
	}

	{
		totalCount++;
		bool ok = true;
		const char *source = "@native(\"shop_price\")\nfun shopPrice(id: Int): Int\n"
		                     "class Cart {\n@native(\"cart_add\")\nstatic fun add(name: String, count: Int = 1): Bool\n@native(\"cart_total\")\nfun total(): Int\n}\n";
		auto fail = [&](const char *what) {
			ok = false;
			std::cerr << "FAIL [testCheckOnlyLibrary] " << what << "\n";
		};
		Autolang::ACompiler comp;
		comp.setOnError([](std::string_view) {});
		comp.registerBuiltInLibrary("shop_check", source, Autolang::LibraryConfig(true, false, false, true), ANativeMap());
		if (!comp.checkScript("val p: Int = shopPrice(1)\nCart.add(\"a\", p)\nCart.add(\"b\")\n").ok) fail("valid calls");
		auto wrong = comp.checkScript("val a = 1\nshopPrice(\"x\")\n");
		if (wrong.ok || wrong.diagnostics.empty() || wrong.diagnostics[0].line != 2) fail("wrong argument");
		if (comp.compileAndRun("check_only.atl", "shopPrice(1)\n") || !comp.hasException()) fail("calling must throw");
		if (!comp.compileAndRun("check_only.atl", "try {\nshopPrice(1)\nassert(false)\n} catch (e) {\n}\n") || comp.hasException()) fail("exception can be caught");
		if (!comp.checkScript("shopPrice(1)\n").ok) fail("check after run");
		// Gợi ý trong mã viết dở cũng phải thấy thư viện chỉ để kiểm
		comp.analyze("li_only.atl", "val c = Cart()\nc.");
		bool hasTotal = false;
		for (const auto &item : comp.getCompletions("li_only.atl", 2, 3)) hasTotal = hasTotal || item.label == "total";
		if (!hasTotal) fail("completion in unfinished code");
		// Lần phân tích sau trên cùng compiler vẫn phải thấy thư viện đó
		Autolang::ACompiler again;
		again.setOnError([](std::string_view) {});
		again.registerBuiltInLibrary("shop_check", source, Autolang::LibraryConfig(true, false, false, true), ANativeMap());
		again.autoImportMap["std/date"] = again.builtInLibraries[again.builtInLibrariesMap["std/date"]].get();
		auto completes = [&](const char *code, const char *label) {
			again.analyze("li_again.atl", code);
			for (const auto &item : again.getCompletions("li_again.atl", 2, 3))
				if (item.label == label) return true;
			return false;
		};
		for (int round = 0; round < 3; ++round) {
			if (!completes("val c = Cart()\nc.\n", "total")) fail("completion after an earlier analysis");
			if (!completes("val d = Date.now()\nd.\n", "getYear")) fail("completion with an auto imported standard library");
		}
		comp.analyze("li_only.atl", "Cart.add(\n\"a\",\n");
		auto help = comp.getSignatureHelp("li_only.atl", 2, 5);
		if (help.signatures.size() != 1 || help.activeParameter != 1) fail("signature help over several lines");

		// Không bật cờ thì vẫn báo thiếu hàm chủ như cũ
		Autolang::ACompiler strict;
		strict.setOnError([](std::string_view) {});
		strict.registerBuiltInLibrary("shop_strict", source, Autolang::LibraryConfig(true, false, false), ANativeMap());
		auto missing = strict.checkScript("val a = 1\n");
		if (missing.ok || missing.diagnostics.empty() ||
		    missing.diagnostics[0].message.find("shop_price") == std::string::npos) fail("missing native is reported");

		// Có hàm chủ thật thì dùng hàm đó
		ANativeMap natives;
		natives["shop_price"] = Autolang::ANativeFunctionData(ANativeLambdaFunction(
		    [](NativeFuncInData) -> Autolang::AObject * { return notifier.createInt(7); }));
		Autolang::ACompiler mixed;
		mixed.setOnError([](std::string_view) {});
		mixed.registerBuiltInLibrary("shop_mixed", source, Autolang::LibraryConfig(true, false, false, true), natives);
		if (!mixed.compileAndRun("mixed.atl", "assert(shopPrice(1) == 7)\n") || mixed.hasException()) fail("real native is used");

		if (ok) {
			passedCount++;
			std::cout << "Passed testCheckOnlyLibrary\n";
		} else {
			std::cerr << "Failed testCheckOnlyLibrary\n";
		}
	}

	AutolangHostCallTests::run(totalCount, passedCount);

}

} // namespace AutolangTests
