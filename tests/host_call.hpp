#ifndef AUTOLANG_TESTS_HOST_CALL_HPP
#define AUTOLANG_TESTS_HOST_CALL_HPP

#include <Autolang.hpp>
#include "backend/vm/ANotifier.hpp"
#include <atomic>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

// Gọi hàm và closure của chương trình từ host sau khi chạy xong
namespace AutolangHostCallTests {

using Autolang::ACompiler;
using Autolang::ANotifier;
using Autolang::AObject;
using Autolang::HostCallResult;
using Status = Autolang::HostCallResult::Status;

struct Arg {
	enum Kind { INT, STRING, NONE, OBJECT } kind;
	int64_t i = 0;
	std::string s;
	AObject *object = nullptr;
	Arg(int v) : kind(INT), i(v) {}
	Arg(const char *v) : kind(STRING), s(v) {}
	Arg(std::nullptr_t) : kind(NONE) {}
	Arg(AObject *v) : kind(OBJECT), object(v) {}
};

struct Answer {
	HostCallResult result;
	bool hasValue = false;
	std::string text;
	Autolang::HostFunctionHandle held = 0;

	bool is(const std::string &expected) const {
		return result && hasValue && text == expected;
	}
	bool isVoid() const { return result && !hasValue; }
	bool invalid(const std::string &part) const {
		return result.status == Status::INVALID &&
		       result.error.find(part) != std::string::npos;
	}
	bool threw(const std::string &part) const {
		return result.status == Status::EXCEPTION && result.info &&
		       result.error.find(part) != std::string::npos;
	}
};

inline Answer invoke(ACompiler &c, std::vector<Arg> args,
                     const std::function<HostCallResult(
                         uint32_t, const Autolang::HostArgument &,
                         const Autolang::HostReturn &)> &target) {
	Answer answer;
	answer.result = target(
	    static_cast<uint32_t>(args.size()),
	    [&](ANotifier &notifier, uint32_t i, ClassId expected) -> AObject * {
		    const auto &arg = args[i];
		    switch (arg.kind) {
			    case Arg::INT:
				    if (expected != Autolang::DefaultClass::intClassId) {
					    notifier.throwException("Expected another type, got Int");
					    return nullptr;
				    }
				    return notifier.createInt(arg.i);
			    case Arg::STRING:
				    return notifier.createString(arg.s);
			    case Arg::OBJECT:
				    return arg.object;
			    default:
				    return nullptr;
		    }
	    },
	    [&](ANotifier &notifier, AObject *value) {
		    if (!value) return;
		    answer.hasValue = true;
		    if (value->type == Autolang::DefaultClass::functionClassId)
			    answer.held = c.holdFunction(value);
		    else if (value == Autolang::DefaultClass::nullObject)
			    answer.text = "null";
		    else if (value->type == Autolang::DefaultClass::intClassId)
			    answer.text = std::to_string(value->i);
		    else if (value->type == Autolang::DefaultClass::stringClassId)
			    answer.text.assign(value->str->data, value->str->size);
		    else
			    answer.text = "<object>";
	    });
	return answer;
}

inline Answer call(ACompiler &c, const std::string &name, std::vector<Arg> args = {}) {
	return invoke(c, std::move(args), [&](uint32_t n, const Autolang::HostArgument &a, const Autolang::HostReturn &r) {
		return c.callFunction(name, n, a, r);
	});
}

inline Answer callHeld(ACompiler &c, Autolang::HostFunctionHandle id, std::vector<Arg> args = {}) {
	return invoke(c, std::move(args), [&](uint32_t n, const Autolang::HostArgument &a, const Autolang::HostReturn &r) {
		return c.callHeldFunction(id, n, a, r);
	});
}

template <typename F> bool refuses(F &&action, const std::string &part) {
	try {
		action();
	} catch (const Autolang::HostCallError &e) {
		return std::string(e.what()).find(part) != std::string::npos;
	}
	return false;
}

inline bool run(size_t &totalCount, size_t &passedCount) {
	bool allOk = true;
	bool ok = true;
	const char *current = "";
	auto begin = [&](const char *name) {
		current = name;
		ok = true;
		totalCount++;
	};
	auto check = [&](bool condition, const std::string &what, const Answer *answer = nullptr) {
		if (condition) return;
		ok = false;
		allOk = false;
		std::cerr << "FAIL [" << current << "] " << what;
		if (answer)
			std::cerr << " | status=" << static_cast<int>(answer->result.status) << " error='" << answer->result.error
			          << "' value='" << answer->text << "'";
		std::cerr << "\n";
	};
#define HOST_CHECK(expression, test)                                           \
	do {                                                                       \
		auto answer = (expression);                                            \
		check(answer.test, #expression " ." #test, &answer);                   \
	} while (0)
	auto end = [&]() {
		if (ok) {
			passedCount++;
			std::cout << "Passed " << current << "\n";
		} else {
			std::cerr << "Failed " << current << "\n";
		}
	};
	const std::string counter = "var n = 0\nfun inc(by: Int): Int {\nn += by\nreturn n\n}\n"
	                            "fun reset() {\nn = 0\n}\nn = 10\n";

	begin("testHostCallKeepsGlobals");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		check(!c.isProgramAlive(), "nothing alive before running");
		HOST_CHECK(call(c, "inc", {1}), invalid("No program is alive"));
		check(c.compileAndRun("a.atl", counter.c_str()), "runs");
		check(c.isProgramAlive(), "alive after running");
		HOST_CHECK(call(c, "inc", {1}), is("11"));
		HOST_CHECK(call(c, "inc", {5}), is("16"));
		HOST_CHECK(call(c, "reset"), isVoid());
		HOST_CHECK(call(c, "inc", {2}), is("2"));
		check(!c.hasException(), "no exception");
		for (int i = 0; i < 5000; ++i) call(c, "inc", {1});
		HOST_CHECK(call(c, "inc", {0}), is("5002"));
		c.releaseProgram();
		c.releaseProgram();
		check(!c.isProgramAlive(), "released");
		HOST_CHECK(call(c, "inc", {1}), invalid("No program is alive"));
		c.run();
		HOST_CHECK(call(c, "inc", {1}), is("11"));
		// Chạy lại khi chưa dọn: bắt đầu từ đầu
		c.run();
		HOST_CHECK(call(c, "inc", {1}), is("11"));
	}
	end();

	begin("testHostCallOffByDefault");
	{
		ACompiler c;
		check(!c.getKeepAliveAfterRun(), "off by default");
		check(c.compileAndRun("a.atl", counter.c_str()), "runs");
		check(!c.isProgramAlive(), "not alive");
		HOST_CHECK(call(c, "inc", {1}), invalid("keepAliveAfterRun"));
		Autolang::ACompilerConfig config;
		config.keepAliveAfterRun = true;
		ACompiler on(config);
		check(on.compileAndRun("a.atl", counter.c_str()) && on.isProgramAlive(), "config turns it on");
		// Tắt giữa chừng chỉ ảnh hưởng lần chạy sau
		on.setKeepAliveAfterRun(false);
		HOST_CHECK(call(on, "inc", {1}), is("11"));
		on.run();
		check(!on.isProgramAlive(), "next run is not kept");
	}
	end();

	begin("testHostCallArguments");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		check(c.compileAndRun("a.atl",
		                      "fun hi(name: String): String {\nreturn \"hi ${name}\"\n}\n"
		                      "fun opt(x: Int?): Int {\nif (x == null) {\nreturn -1\n}\nreturn x\n}\n"
		                      "fun none(): Int? {\nreturn null\n}\n"
		                      "fun same(a: Int): Int = a\nfun same(a: String): String = a\nfun same(a: Int, b: Int): Int = a + b\n"
		                      "fun <T> id(x: T): T = x\n"
		                      "fun dflt(a: Int, b: Int = 5): Int = a + b\n"
		                      "class Box(val v: Int) {\nfun get(): Int {\nreturn v\n}\n}\n"
		                      "val twice = { x: Int -> x * 2 }\nval word = \"w\"\n"),
		      "runs");
		HOST_CHECK(call(c, "hi", {"An"}), is("hi An"));
		HOST_CHECK(call(c, "opt", {nullptr}), is("-1"));
		HOST_CHECK(call(c, "opt", {4}), is("4"));
		HOST_CHECK(call(c, "none"), is("null"));
		HOST_CHECK(call(c, "hi", {nullptr}), invalid("must not be null"));
		HOST_CHECK(call(c, "hi", {3}), invalid("Argument 1 of 'hi': Expected another type"));
		HOST_CHECK(call(c, "hi"), invalid("expects 1 argument, got 0"));
		HOST_CHECK(call(c, "nope"), invalid("'nope' not found"));
		HOST_CHECK(call(c, ""), invalid("not found"));
		HOST_CHECK(call(c, ".main"), invalid("not found"));
		HOST_CHECK(call(c, "same", {1}), invalid("2 overloads"));
		HOST_CHECK(call(c, "same", {1, 2}), is("3"));
		HOST_CHECK(call(c, "same"), invalid("No overload"));
		HOST_CHECK(call(c, "id", {1}), invalid("generic"));
		HOST_CHECK(call(c, "dflt", {1}), invalid("expects 2 arguments"));
		HOST_CHECK(call(c, "dflt", {1, 2}), is("3"));
		HOST_CHECK(call(c, "twice", {21}), is("42"));
		HOST_CHECK(call(c, "word"), invalid("is not a function"));
		HOST_CHECK(call(c, "Box", {1}), result.status == Status::INVALID);
		HOST_CHECK(call(c, "get"), invalid("not found"));
		check(!c.hasException(), "usage errors are not exceptions");
		// Gọi theo mã hàm để chọn đúng overload
		int called = 0;
		for (uint32_t id = 0; id < c.vm.data.functions.size(); ++id) {
			auto *f = c.vm.data.functions[id];
			if (f->argSize != 1 || f->getName(c.vm.data).find("same") == std::string::npos) continue;
			bool isInt = f->args[0] == Autolang::DefaultClass::intClassId;
			auto answer = invoke(c, {isInt ? Arg(7) : Arg("s")}, [&](uint32_t n, const Autolang::HostArgument &a, const Autolang::HostReturn &r) {
				return c.callFunctionById(id, n, a, r);
			});
			check(answer.is(isInt ? "7" : "s"), "call by id", &answer);
			++called;
		}
		check(called == 2, "both overloads were called");
		auto bad = invoke(c, {}, [&](uint32_t n, const Autolang::HostArgument &a, const Autolang::HostReturn &r) {
			return c.callFunctionById(999999, n, a, r);
		});
		check(bad.invalid("not found"), "unknown id", &bad);
		auto mainCall = invoke(c, {}, [&](uint32_t n, const Autolang::HostArgument &a, const Autolang::HostReturn &r) {
			return c.callFunctionById(c.vm.data.mainFunctionId, n, a, r);
		});
		check(mainCall.invalid(""), "main cannot be called by id", &mainCall);
	}
	end();

	begin("testHostCallClosures");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		const char *source = "class Item(var name: String) {}\n"
		                     "fun counter(start: Int): (Int) -> Int {\nvar n = start\nreturn { by: Int ->\nn += by\nn\n}\n}\n"
		                     "fun naming(name: String): () -> String {\nval item = Item(name)\nreturn { -> item.name + \"!\" }\n}\n"
		                     "fun maybe(): (Int?) -> Int {\nval base = 100\nreturn { x: Int? -> if (x == null) base else base + x }\n}\n";
		check(c.compileAndRun("a.atl", source), "runs");
		auto a = call(c, "counter", {10});
		auto b = call(c, "counter", {100});
		auto name = call(c, "naming", {"abc"});
		check(a.held && b.held && name.held && a.held != b.held, "closures are held");
		check(c.getHeldFunctionParamCount(a.held) == 1 && c.getHeldFunctionParamCount(name.held) == 0, "parameter count skips captures");
		HOST_CHECK(callHeld(c, a.held, {1}), is("11"));
		HOST_CHECK(callHeld(c, b.held, {1}), is("101"));
		HOST_CHECK(callHeld(c, a.held, {1}), is("12"));
		HOST_CHECK(callHeld(c, a.held), invalid("expects 1 argument, got 0"));
		HOST_CHECK(callHeld(c, a.held, {nullptr}), invalid("must not be null"));
		HOST_CHECK(callHeld(c, name.held), is("abc!"));
		auto maybe = call(c, "maybe");
		HOST_CHECK(callHeld(c, maybe.held, {5}), is("105"));
		HOST_CHECK(callHeld(c, maybe.held, {nullptr}), is("100"));
		c.dropFunction(a.held);
		c.dropFunction(a.held);
		c.dropFunction(123456);
		HOST_CHECK(callHeld(c, b.held, {1}), is("102"));
		check(!c.isFunctionHeld(a.held), "dropped at the next call");
		HOST_CHECK(callHeld(c, a.held, {1}), invalid("has been released"));
		// Tay cầm cũ không trỏ nhầm sang chương trình mới
		c.run();
		auto fresh = call(c, "counter", {1});
		check(fresh.held && fresh.held != b.held, "handles are not reused");
		HOST_CHECK(callHeld(c, b.held, {1}), invalid("has been released"));
		c.refresh();
		HOST_CHECK(callHeld(c, fresh.held, {1}), invalid("has been released"));
		check(c.holdFunction(nullptr) == 0, "null is not held");
	}
	end();

	begin("testHostCallGarbageCollection");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		const char *source = "class Node {\nvar next: Node? = null\nvar v = 7\n}\n"
		                     "val root = Node()\nroot.next = root\n"
		                     "fun litter(count: Int) {\nvar i = 0\nwhile (i < count) {\nval a = Node()\nval b = Node()\na.next = b\nb.next = a\ni += 1\n}\n}\n"
		                     "fun read(): Int {\nreturn root.v\n}\n"
		                     "fun hold(): () -> Int {\nval a = Node()\na.next = a\na.v = 9\nreturn { -> a.v }\n}\n";
		check(c.compileAndRun("a.atl", source), "runs");
		check(c.collectGarbage() == 0, "nothing to collect yet");
		HOST_CHECK(call(c, "litter", {50}), isVoid());
		size_t before = c.getCurrentManagedMemory();
		size_t freed = c.collectGarbage();
		check(freed >= 100, "cycles made by a host call are collected, got " + std::to_string(freed));
		check(c.getCurrentManagedMemory() < before, "memory goes down");
		check(c.collectGarbage() == 0, "second collection finds nothing");
		HOST_CHECK(call(c, "read"), is("7"));
		auto held = call(c, "hold");
		check(c.collectGarbage() == 0, "a held closure and what it captured survive");
		HOST_CHECK(callHeld(c, held.held), is("9"));
		c.dropFunction(held.held);
		check(c.collectGarbage() >= 1, "after the drop its cycle is collected");
		HOST_CHECK(callHeld(c, held.held), invalid("has been released"));
		HOST_CHECK(call(c, "read"), is("7"));
		// Tự gom rác khi bật
		c.setEnableGC(true);
		c.setMaxManagedMemory(c.getCurrentManagedMemory() + 512 * 1024);
		bool fine = true;
		for (int i = 0; i < 60 && fine; ++i) fine = call(c, "litter", {200}).isVoid();
		check(fine, "automatic collection keeps repeated calls under the limit");
		HOST_CHECK(call(c, "read"), is("7"));
	}
	end();

	begin("testHostCallExceptions");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		const char *source = "var n = 1\nvar log = \"\"\n"
		                     "fun deep(x: Int): Int {\nif (x == 0) {\nthrow Exception(\"boom\")\n}\nreturn deep(x - 1)\n}\n"
		                     "fun start(): Int {\nn += 1\nreturn deep(2)\n}\n"
		                     "fun guarded(): Int {\ntry {\nreturn deep(1)\n} catch (e) {\nlog = e.message\n} finally {\nn += 10\n}\nreturn n\n}\n"
		                     "fun cleanup(): Int {\ntry {\nreturn deep(1)\n} finally {\nn += 100\n}\n}\n"
		                     "fun get(): Int {\nreturn n\n}\nfun text(): String {\nreturn log\n}\n"
		                     "fun forever(): Int {\nwhile (true) {\nn += 1\n}\nreturn 0\n}\n"
		                     "fun recurse(x: Int): Int {\nreturn recurse(x + 1) + 1\n}\n";
		check(c.compileAndRun("a.atl", source), "runs");
		auto thrown = call(c, "start");
		check(thrown.threw("boom"), "an exception is reported", &thrown);
		if (thrown.result.info) {
			const auto &info = *thrown.result.info;
			check(info.type == "Exception", "type");
			check(info.stackTrace.size() == 4, "trace has the called frames only, got " + std::to_string(info.stackTrace.size()));
			if (info.stackTrace.size() == 4) {
				check(info.stackTrace[0].functionName.find("deep") != std::string::npos && info.stackTrace[0].line == 5, "innermost frame and line");
				check(info.stackTrace[3].functionName.find("start") != std::string::npos && info.stackTrace[3].line == 11, "outermost frame and line");
			}
		}
		check(c.hasException() && std::string(c.exceptionMessage) == "boom", "compiler reports it too");
		check(c.isProgramAlive(), "still alive after an ordinary exception");
		HOST_CHECK(call(c, "get"), is("2"));
		check(!c.hasException(), "the next call clears it");
		HOST_CHECK(call(c, "guarded"), is("12"));
		HOST_CHECK(call(c, "text"), is("boom"));
		HOST_CHECK(call(c, "cleanup"), threw("boom"));
		HOST_CHECK(call(c, "get"), is("112"));
		for (int i = 0; i < 1000; ++i) call(c, "start");
		HOST_CHECK(call(c, "get"), is("1112"));

		auto again = [&]() { check(c.compileAndRun("a.atl", source) && c.isProgramAlive(), "runs again"); };
		c.setLimitOpcodeCount(20000);
		again();
		for (int i = 0; i < 100; ++i) HOST_CHECK(call(c, "guarded"), result.status == Status::OK);
		auto limited = call(c, "forever");
		check(limited.threw("Instruction limit exceeded"), "opcode limit", &limited);
		check(limited.result.info && limited.result.info->type == "VMException", "limit is a VMException");
		check(!c.isProgramAlive(), "a limit releases the program");
		HOST_CHECK(call(c, "get"), invalid("No program is alive"));
		c.setLimitOpcodeCount(UINT32_MAX);
		c.setExecutionTimeoutMs(40);
		again();
		std::this_thread::sleep_for(std::chrono::milliseconds(80));
		HOST_CHECK(call(c, "get"), is("1"));
		HOST_CHECK(call(c, "forever"), threw("Execution timed out"));
		check(!c.isProgramAlive(), "a timeout releases the program");
		c.setExecutionTimeoutMs(0);
		again();
		HOST_CHECK(call(c, "recurse", {0}), threw("Stack Overflow"));
		check(!c.isProgramAlive(), "a stack overflow releases the program");
		again();
		HOST_CHECK(call(c, "get"), is("1"));
		// Chương trình lỗi ngay khi chạy thì không giữ
		std::string failing = std::string(source) + "deep(0)\n";
		std::cerr << "(expected) ";
		check(!c.compileAndRun("b.atl", failing.c_str()) && !c.isProgramAlive(), "a failed run is not kept");
		again();
	}
	end();

	begin("testHostCallMemoryLimit");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		c.setMaxManagedMemory(256 * 1024);
		const char *source = "val kept: Array<String> = []\nfun add(count: Int): Int {\nvar i = 0\nwhile (i < count) {\nkept.add(\"text number ${i}\")\ni += 1\n}\nreturn kept.size()\n}\n";
		check(c.compileAndRun("a.atl", source), "runs");
		int calls = 0;
		Answer last;
		while (calls < 2000 && (last = call(c, "add", {50})).result) ++calls;
		check(calls > 1 && calls < 2000, "memory adds up over calls, stopped after " + std::to_string(calls));
		check(last.result.status == Status::EXCEPTION && !c.isProgramAlive(), "the memory limit releases the program", &last);
		check(c.compileAndRun("a.atl", source), "runs after the limit");
		HOST_CHECK(call(c, "add", {2}), is("2"));
	}
	end();

	begin("testHostCallNested");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		std::vector<std::string> seen;
		Autolang::HostFunctionHandle handler = 0;
		bool swallow = false;
		ANativeMap natives;
		natives["on_event"] = Autolang::ANativeFunctionData(ANativeLambdaFunction([&](NativeFuncInData) -> AObject * {
			handler = c.holdFunction(args[0]);
			return nullptr;
		}));
		natives["host"] = Autolang::ANativeFunctionData(ANativeLambdaFunction([&](NativeFuncInData) -> AObject * {
			std::string what(args[0]->str->data, args[0]->str->size);
			Answer answer;
			if (what == "handler") answer = callHeld(c, handler, {3});
			else if (what == "rerun") {
				bool refused = refuses([&] { c.run(); }, "while the program is running") &&
				               refuses([&] { c.refresh(); }, "while the program is running") &&
				               refuses([&] { c.releaseProgram(); }, "while the program is running") &&
				               refuses([&] { c.compileAndRun("x.atl", "val x = 1"); }, "while the program is running") &&
				               refuses([&] { c.checkScript("val x = 1"); }, "while the program is running");
				return notifier.createInt(refused ? 1 : 0);
			} else if (what == "thread") {
				std::thread([&] { answer = call(c, "add", {1}); }).join();
				return notifier.createInt(answer.invalid("another thread") ? 1 : 0);
			} else if (what == "gc") {
				return notifier.createInt(static_cast<int64_t>(c.collectGarbage()));
			} else answer = call(c, what);
			seen.push_back(answer.result ? answer.text : answer.result.error);
			if (!answer.result && !swallow) {
				notifier.throwException("host: " + answer.result.error);
				return nullptr;
			}
			return notifier.createInt(answer.result && answer.hasValue ? std::stoll(answer.text) : -1);
		}));
		const char *source = "@native(\"on_event\") fun onEvent(f: (Int) -> Int)\n"
		                     "@native(\"host\") fun host(what: String): Int\n"
		                     "var total = 0\n"
		                     "fun add(x: Int): Int {\ntotal += x\nreturn total\n}\n"
		                     "fun five(): Int = 5\n"
		                     "fun fail(): Int {\nif (total >= 0) {\nthrow Exception(\"inner\")\n}\nreturn 0\n}\n"
		                     "fun again(): Int {\nreturn host(\"again\") + 1\n}\n"
		                     "fun spin(): Int {\nwhile (true) {\ntotal += 1\n}\nreturn 0\n}\n"
		                     "fun outer(a: Int, what: String): Int {\nval b = a * 2\nval c = [a, b]\nval r = host(what)\nreturn r * 1000 + b + c[0]\n}\n"
		                     "fun safe(what: String): Int {\ntry {\nreturn host(what)\n} catch (e) {\nreturn -7\n}\n}\n"
		                     "onEvent({ x: Int -> add(x) })\n"
		                     "val first = host(\"five\") + host(\"handler\")\n";
		auto runAll = [&]() {
			seen.clear();
			return c.compileAndRun("a.atl", source, Autolang::LibraryConfig(), natives);
		};
		check(runAll(), "runs");
		check(handler != 0, "a closure handed to a native during the run is held");
		check(seen == std::vector<std::string>{"5", "3"}, "natives can call back during the run");
		HOST_CHECK(callHeld(c, handler, {4}), is("7"));
		HOST_CHECK(call(c, "outer", {1, "five"}), is("5003"));
		HOST_CHECK(call(c, "outer", {1, "handler"}), is("10003"));
		HOST_CHECK(call(c, "outer", {1, "rerun"}), is("1003"));
		HOST_CHECK(call(c, "outer", {1, "thread"}), is("1003"));
		HOST_CHECK(call(c, "outer", {1, "gc"}), is("3"));
		HOST_CHECK(call(c, "outer", {1, "nothing"}), threw("host: Function 'nothing' not found"));
		HOST_CHECK(call(c, "outer", {1, "fail"}), threw("host: inner"));
		HOST_CHECK(call(c, "safe", {"fail"}), is("-7"));
		HOST_CHECK(call(c, "again"), threw("Too many nested calls"));
		check(c.isProgramAlive(), "still alive");
		HOST_CHECK(call(c, "outer", {1, "five"}), is("5003"));
		// Giới hạn chạm ở lời gọi lồng dừng cả chương trình dù host bỏ qua lỗi
		c.setLimitOpcodeCount(20000);
		swallow = true;
		HOST_CHECK(call(c, "safe", {"spin"}), threw("Instruction limit exceeded"));
		check(!c.isProgramAlive(), "a nested limit releases the program");
		swallow = false;
		check(runAll(), "runs again");
		HOST_CHECK(call(c, "outer", {1, "five"}), is("5003"));
	}
	end();

	begin("testHostCallHostErrors");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		ANativeMap natives;
		natives["crash"] = Autolang::ANativeFunctionData(ANativeLambdaFunction([](NativeFuncInData) -> AObject * {
			throw std::runtime_error("native crashed");
		}));
		const char *source = "@native(\"crash\") fun crash(): Int\nfun one(): Int = 1\nfun viaTry(): Int {\ntry {\nreturn crash()\n} catch (e) {\nreturn 2\n}\n}\n"
		                     "fun hi(a: String, b: String): String = a + b\n";
		for (const char *name : {"crash", "viaTry"}) {
			check(c.compileAndRun("a.atl", source, Autolang::LibraryConfig(), natives), "runs");
			auto answer = call(c, name);
			check(answer.threw("native crashed"), name, &answer);
			check(!c.isProgramAlive(), "a crash in a native releases the program");
		}
		check(c.compileAndRun("a.atl", source, Autolang::LibraryConfig(), natives), "runs");
		// Lỗi của chính host khi đổi tham số hay kết quả: ném lại, chương trình vẫn dùng được
		bool caught = false;
		try {
			c.callFunction("hi", 2, [](ANotifier &n, uint32_t i, ClassId) -> AObject * {
				if (i == 1) throw std::out_of_range("bad argument");
				return n.createString("x");
			}, [](ANotifier &, AObject *) {});
		} catch (const std::out_of_range &) { caught = true; }
		check(caught, "a host error in an argument is passed on");
		caught = false;
		try {
			c.callFunction("one", 0, [](ANotifier &, uint32_t, ClassId) -> AObject * { return nullptr; },
			               [](ANotifier &, AObject *) { throw std::out_of_range("bad result"); });
		} catch (const std::out_of_range &) { caught = true; }
		check(caught, "a host error in the result is passed on");
		HOST_CHECK(call(c, "one"), is("1"));
		HOST_CHECK(call(c, "hi", {"a", "b"}), is("ab"));
	}
	end();

	begin("testHostCallLifecycle");
	{
		static int released;
		static ACompiler *active;
		static Answer inDestructor;
		released = 0;
		active = nullptr;
		inDestructor = Answer();
		{
			ACompiler c;
			c.setKeepAliveAfterRun(true);
			ANativeMap natives;
			natives["make_h"] = Autolang::ANativeFunctionData(ANativeLambdaFunction([](NativeFuncInData) -> AObject * {
				return notifier.getHostObject(notifier.callFrame->func->returnId, 1);
			}));
			active = &c;
			c.vm.data.manager.hostObjectRelease = [](uintptr_t) {
				released++;
				inDestructor = call(*active, "one");
			};
			c.registerBuiltInLibrary("host_test", "@go_object\nclass Handle {\n@native(\"make_h\")\nstatic fun make(): Handle\n}\n",
			                         Autolang::LibraryConfig(true, false, false), natives);
			const char *source = "val h = Handle.make()\nfun one(): Int = 1\n";
			check(c.compileAndRun("a.atl", source), "runs");
			check(released == 0, "objects stay after the run");
			c.run();
			check(released == 1, "run() cleans the previous program");
			check(inDestructor.invalid("No program is alive"), "a destructor cannot call in", &inDestructor);
			check(c.compileAndRun("a.atl", source) && released == 2, "compiling cleans it");
			c.refresh();
			check(released == 3 && !c.isProgramAlive(), "refresh() cleans it");
			check(c.compileAndRun("a.atl", source), "runs");
			c.checkScript("val x = 1");
			check(released == 4 && !c.isProgramAlive(), "checking another script ends it");
			check(c.compileAndRun("a.atl", source), "runs");
			check(!c.compileAndRun("a.atl", "val x: Int = \"a\"") || !c.isProgramAlive(), "a script that does not compile ends it");
			check(released == 5, "and cleans it");
			check(c.compileAndRun("a.atl", source), "runs");
			c.releaseProgram();
			check(released == 6, "releaseProgram() cleans it");
			c.run();
			check(released == 6 && c.isProgramAlive(), "runs");
		}
		check(released == 7, "destroying the compiler cleans it, got " + std::to_string(released));
	}
	end();

	begin("testFieldReassignReleasesOldValue");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		check(c.compileAndRun("a.atl", R"ATL(class In(var v: Int) {}
class Node(var v: Int) {
    var next: Node? = null
}
class H {
    var text: String = ""
    var o: In = In(0)
    var n: In? = null
    var arr: Array<Int> = [0]
    fun put(v: String) { this.text = v }
}
val hh = H()
var k = 0
fun setText() { hh.text = "abc" + k.toString() }
fun setByMethod() { hh.put("abc" + k.toString()) }
fun setObject() { hh.o = In(k) }
fun setNullable() {
    hh.n = In(k)
    hh.n = null
    hh.n = In(k)
}
fun setArray() { hh.arr = [k, k] }
fun setLocal() {
    val z = H()
    z.text = "a" + k.toString()
    z.text = "b" + k.toString()
    z.o = In(k)
}
fun setSelf() {
    hh.o = hh.o
    hh.text = hh.text
    hh.arr = hh.arr
}
fun setFromOld() { hh.text = hh.text.substring(0, 1) + k.toString() }
fun many(which: Int, times: Int) {
    for (i in 0..<times) {
        k += 1
        when (which) {
            0 -> setText()
            1 -> setByMethod()
            2 -> setObject()
            3 -> setNullable()
            4 -> setArray()
            5 -> setLocal()
            6 -> setSelf()
            else -> setFromOld()
        }
    }
}
fun state(): String {
    val n = hh.n
    var last = "null"
    if (n != null) { last = n.v.toString() }
    return hh.text + "|" + hh.o.v.toString() + "|" + last + "|" + hh.arr[0].toString()
}
fun oldValueSurvives(): String {
    hh.o = In(7)
    hh.text = "old" + k.toString()
    val o = hh.o
    val text = hh.text
    hh.o = In(8)
    hh.text = "new"
    for (i in 0..<50) { val junk = In(i) }
    return o.v.toString() + (text == "old" + k.toString()).toString() + hh.o.v.toString() + hh.text
}
fun unlink(): Int {
    val head = Node(1)
    head.next = Node(2)
    val second = head.next
    if (second != null) {
        second.next = Node(3)
        head.next = second.next
    }
    for (i in 0..<50) { val junk = Node(i) }
    val now = head.next
    if (now == null) { return -1 }
    return now.v
}
)ATL"), "runs");
		// Text, method, object, nullable, array, local object, itself, from the old value
		for (int way = 0; way < 8; ++way) {
			call(c, "many", {way, 10});
			c.collectGarbage();
			size_t before = c.getCurrentManagedMemory();
			HOST_CHECK(call(c, "many", {way, 10000}), isVoid());
			c.collectGarbage();
			check(c.getCurrentManagedMemory() <= before + 256, "memory grows, way " + std::to_string(way));
		}
		// Giá trị cũ còn nơi khác giữ thì không được giải phóng nhầm
		for (int i = 0; i < 100; ++i) {
			HOST_CHECK(call(c, "oldValueSurvives"), is("7true8new"));
			HOST_CHECK(call(c, "unlink"), is("3"));
		}
	}
	end();

	begin("testCaughtExceptionIsReleased");
	{
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		check(c.compileAndRun("a.atl", R"ATL(var keep: Exception? = null
fun bad(n: Int): Int {
    if (n > 0) { throw Exception("m" + n.toString()) }
    return n
}
fun plain() {
    try { bad(1) } catch (e) { keep = null }
}
fun again() {
    try {
        try { bad(1) } catch (e) { throw e }
    } catch (e2) { keep = null }
}
fun last() {
    try {
        try { bad(1) } finally { keep = null }
    } catch (e) { keep = null }
}
fun hold() {
    try { bad(3) } catch (e) { keep = e }
}
fun many(which: Int, times: Int) {
    for (i in 0..<times) {
        when (which) {
            0 -> plain()
            1 -> again()
            2 -> last()
            else -> hold()
        }
    }
}
fun kept(): String {
    val e = keep
    if (e == null) { return "null" }
    return e.message
}
)ATL"), "runs");
		for (int way = 0; way < 4; ++way) {
			call(c, "many", {way, 10});
			c.collectGarbage();
			size_t before = c.getCurrentManagedMemory();
			HOST_CHECK(call(c, "many", {way, 10000}), isVoid());
			c.collectGarbage();
			check(c.getCurrentManagedMemory() <= before + 256, "memory grows, way " + std::to_string(way));
		}
		// Ngoại lệ còn nơi giữ thì vẫn đọc được
		HOST_CHECK(call(c, "kept"), is("m3"));
	}
	end();

	begin("testFunctionFieldAndObjectArguments");
	{
		const std::string head = R"ATL(class In(var v: Int) {}
class H {
    var f: (Int) -> Int = { x: Int -> x }
}
val hh = H()
val g: (In) -> Int = { x: In -> x.v }
fun viaField(n: Int): Int { return hh.f(n) }
)ATL";
		ACompiler c;
		c.setKeepAliveAfterRun(true);
		check(c.compileAndRun("a.atl", head.c_str()), "runs");
		HOST_CHECK(call(c, "viaField", {2}), is("2"));
		// Sai kiểu đối số phải bị từ chối lúc biên dịch, không được chạy
		for (const char *line : {"println(hh.f(\"a\"))\n", "println(g(5))\n", "println(hh.f(1, 2))\n"}) {
			ACompiler wrong;
			check(!wrong.compileAndRun("b.atl", (head + line).c_str()), std::string("accepted: ") + line);
		}
	}
	end();

#undef HOST_CHECK
	return allOk;
}

} // namespace AutolangHostCallTests

#endif
