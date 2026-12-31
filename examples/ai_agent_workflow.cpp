#include "frontend/ACompiler.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <iostream>

int main() {
	Autolang::ACompiler compiler;

	int realGetCalls = 0;
	int realUpdateCalls = 0;
	int realEmailCalls = 0;

	ANativeMap funcs;
	funcs["order_get"] = Autolang::ANativeFunctionData(
	    ANativeLambdaFunction([&](Autolang::ANotifier &n, Autolang::AObject **args, uint32_t) -> Autolang::AObject * {
		    ++realGetCalls;
		    auto cls = n.vm->data.classes[n.callFrame->func->returnId];
		    auto obj = n.createMemberObject(cls->id, cls->memberMap.size());
		    auto idObj = n.createInt(args[0]->i);
		    idObj->retain();
		    obj->member->data[cls->memberMap["id"]] = idObj;
		    auto statusObj = n.createString("pending");
		    statusObj->retain();
		    obj->member->data[cls->memberMap["status"]] = statusObj;
		    return obj;
	    }));
	funcs["order_update"] = Autolang::ANativeFunctionData(
	    ANativeLambdaFunction([&](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
		    ++realUpdateCalls;
		    return n.createBool(true);
	    }));
	funcs["email_send"] = Autolang::ANativeFunctionData(
	    ANativeLambdaFunction([&](Autolang::ANotifier &n, Autolang::AObject **, uint32_t) -> Autolang::AObject * {
		    ++realEmailCalls;
		    return n.createBool(true);
	    }));

	// 1. Register business library & unified metadata
	compiler.registerBuiltInLibrary(
	    "business/order",
	    R"(
class OrderInfo(val id: Int, val status: String)
class Order {
	@native("order_get")
	static fun get(id: Int): OrderInfo
	@native("order_update")
	static fun updateStatus(id: Int, status: String): Bool
}
class Email {
	@native("email_send")
	static fun send(to: String, token: String): Bool
}
)",
	    Autolang::LibraryConfig(true),
	    funcs);

	compiler.registerNativeMetadataJson(R"({
		"Order.get": { "capabilities": ["order.read"], "effects": ["read_data"] },
		"Order.updateStatus": { "capabilities": ["order.write"], "effects": ["write_data"] },
		"Email.send": { "capabilities": ["email.send"], "effects": ["send_message", "external_call"], "sensitiveArgs": [1] }
	})");

	// 2. Export compact schema for LLM prompt
	Autolang::ApiSchemaOptions schemaOpts;
	schemaOpts.includeBuiltins = false;
	schemaOpts.includeStandardLibrary = false;
	std::cout << "=== Compact Schema ===\n" << compiler.exportCompactSchema(schemaOpts) << "\n";

	// 3. Analyze AI-generated script
	const char *script = R"(
val order = Order.get(123)
val updated = Order.updateStatus(order.id, "approved")
val sent = Email.send("ops@example.com", "secret-api-token")
)";
	auto analysis = compiler.analyze("workflow.atl", script);
	std::cout << "=== Dependencies ===\n" << compiler.getDependenciesJson(analysis->id) << "\n";
	std::cout << "=== Capabilities ===\n" << compiler.getRequiredCapabilitiesJson(analysis->id) << "\n";
	std::cout << "=== Side Effects ===\n" << compiler.getSideEffectsJson(analysis->id) << "\n";

	// 4. Dry run with mocks (zero real external calls)
	auto dryRunJson = compiler.dryRunJson("workflow.atl", script, R"({
		"strict": true,
		"includeTrace": true,
		"mocks": {
			"Order.get": { "id": 123, "status": "pending" },
			"Order.updateStatus": true,
			"Email.send": true
		}
	})");
	std::cout << "=== Dry Run ===\n" << dryRunJson << "\n";
	std::cout << "Real calls after dry run: " << realGetCalls << "," << realUpdateCalls << "," << realEmailCalls << "\n";

	// 5. Real execution with capability allowlist & trace redaction
	compiler.allowCapability("order.read");
	compiler.allowCapability("order.write");
	compiler.allowCapability("email.send");
	compiler.setTraceConfigJson(R"({ "enabled": true, "includeArguments": true, "includeReturnValues": true })");
	compiler.compileAndRun("workflow.atl", script);
	std::cout << "=== Execution Trace ===\n" << compiler.getExecutionTraceJson() << "\n";
	std::cout << "=== Execution Report ===\n" << compiler.getExecutionReportJson() << "\n";
	return 0;
}
