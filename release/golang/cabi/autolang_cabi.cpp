#ifndef AUTOLANG_LIMIT_OPCODE
#define AUTOLANG_LIMIT_OPCODE
#endif

#include "autolang_cabi.h"

#include "backend/libs/map.hpp"
#include "backend/libs/set.hpp"
#include "backend/vm/ANotifier.hpp"
#include "shared/ANativeFunctionData.hpp"
#include "shared/AObject.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/FunctionFlags.hpp"
#include <Autolang.hpp>
#include "frontend/reflection/LanguageIntelligenceJson.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

using Autolang::ACompiler;
using Autolang::ACompilerConfig;
using Autolang::ANotifier;
using Autolang::AObject;
using Autolang::ClassFlags;
using Autolang::FunctionFlags;
namespace DefaultClass = Autolang::DefaultClass;
using Autolang::Libs::map::AHashMap;
using Autolang::Libs::map::FloatHashMap;
using Autolang::Libs::map::IntHashMap;
using Autolang::Libs::map::ObjectHashMap;
using Autolang::Libs::map::StringHashMap;
using Autolang::Libs::set::AUnorderedSet;
using Autolang::Libs::set::FloatHashSet;
using Autolang::Libs::set::IntHashSet;
using Autolang::Libs::set::ObjectHashSet;
using Autolang::Libs::set::StringHashSet;

namespace {

static thread_local std::stringstream *g_activeCerrTarget = nullptr;
static std::recursive_mutex g_autolangMutex;

class ThreadLocalCerrBuf : public std::streambuf {
  public:
	explicit ThreadLocalCerrBuf(std::streambuf *fallback)
	    : fallback_(fallback) {}

  protected:
	int_type overflow(int_type ch) override {
		if (ch == traits_type::eof()) {
			return traits_type::not_eof(ch);
		}
		char c = traits_type::to_char_type(ch);
		if (g_activeCerrTarget) {
			g_activeCerrTarget->rdbuf()->sputc(c);
			return ch;
		}
		return fallback_ ? fallback_->sputc(c) : ch;
	}

	std::streamsize xsputn(const char *s, std::streamsize count) override {
		if (g_activeCerrTarget) {
			return g_activeCerrTarget->rdbuf()->sputn(s, count);
		}
		return fallback_ ? fallback_->sputn(s, count) : count;
	}

	int sync() override {
		if (g_activeCerrTarget) {
			return g_activeCerrTarget->rdbuf()->pubsync();
		}
		return fallback_ ? fallback_->pubsync() : 0;
	}

  private:
	std::streambuf *fallback_;
};

static void ensureThreadLocalCerrInstalled() {
	static std::once_flag flag;
	std::call_once(flag, []() {
		static ThreadLocalCerrBuf buf(std::cerr.rdbuf());
		std::cerr.rdbuf(&buf);
	});
}

struct ScopedCerrCapture {
	std::stringstream *prev;
	explicit ScopedCerrCapture(std::stringstream *target)
	    : prev(g_activeCerrTarget) {
		ensureThreadLocalCerrInstalled();
		g_activeCerrTarget = target;
	}
	~ScopedCerrCapture() { g_activeCerrTarget = prev; }
};

static char *dupString(const std::string &s) {
	char *out = static_cast<char *>(std::malloc(s.size() + 1));
	if (!out) {
		return nullptr;
	}
	if (!s.empty()) {
		std::memcpy(out, s.data(), s.size());
	}
	out[s.size()] = '\0';
	return out;
}

static ACompilerConfig parseCompilerConfig(const nlohmann::json &j) {
	ACompilerConfig cfg;
	if (!j.is_object()) {
		return cfg;
	}
	if (j.contains("strictMode") && j["strictMode"].is_boolean()) {
		cfg.strictMode = j["strictMode"].get<bool>();
	}
	if (j.contains("showWarnings") && j["showWarnings"].is_boolean()) {
		cfg.showWarnings = j["showWarnings"].get<bool>();
	} else if (j.contains("enableWarnings") && j["enableWarnings"].is_boolean()) {
		cfg.showWarnings = j["enableWarnings"].get<bool>();
	}
	if (j.contains("compatibility") && j["compatibility"].is_object()) {
		const auto &compat = j["compatibility"];
		if (compat.contains("strictMode") && compat["strictMode"].is_boolean()) {
			cfg.strictMode = compat["strictMode"].get<bool>();
		}
		if (compat.contains("allowValReassign") &&
		    compat["allowValReassign"].is_boolean()) {
			if (compat["allowValReassign"].get<bool>()) {
				cfg.strictMode = false;
			}
		}
		if (compat.contains("enableKotlinCompat") &&
		    compat["enableKotlinCompat"].is_boolean()) {
			cfg.enableKotlinCompat = compat["enableKotlinCompat"].get<bool>();
		}
	}
	cfg.allowImplicitVarDeclaration = !cfg.strictMode;
	if (j.contains("compatibility") && j["compatibility"].is_object()) {
		const auto &compat = j["compatibility"];
		if (compat.contains("allowImplicitVarDeclaration") &&
		    compat["allowImplicitVarDeclaration"].is_boolean()) {
			cfg.allowImplicitVarDeclaration =
			    compat["allowImplicitVarDeclaration"].get<bool>();
		}
	}
	if (j.contains("allowImplicitVarDeclaration") &&
	    j["allowImplicitVarDeclaration"].is_boolean()) {
		cfg.allowImplicitVarDeclaration =
		    j["allowImplicitVarDeclaration"].get<bool>();
	}
	if (j.contains("enableGC") && j["enableGC"].is_boolean()) {
		cfg.enableGC = j["enableGC"].get<bool>();
	}
	if (j.contains("keepAliveAfterRun") && j["keepAliveAfterRun"].is_boolean()) {
		cfg.keepAliveAfterRun = j["keepAliveAfterRun"].get<bool>();
	}
	if (j.contains("limits") && j["limits"].is_object()) {
		const auto &limits = j["limits"];
		if (limits.contains("enableGC") && limits["enableGC"].is_boolean()) {
			cfg.enableGC = limits["enableGC"].get<bool>();
		}
	}
	if (j.contains("libraries") && j["libraries"].is_object()) {
		const auto &libs = j["libraries"];
#ifndef NO_INCLUDE_LIBS_FILE
		if (libs.contains("file") && libs["file"].is_object()) {
			cfg.addStdFile = libs["file"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_REGEX
		if (libs.contains("regex") && libs["regex"].is_object()) {
			cfg.addStdRegex = libs["regex"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_JSON
		if (libs.contains("json") && libs["json"].is_object()) {
			cfg.addStdJson = libs["json"].value("enabled", true);
		}
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
		if (libs.contains("http") && libs["http"].is_object()) {
			cfg.addStdHttp = libs["http"].value("enabled", true);
		}
#endif
		if (libs.contains("math") && libs["math"].is_object()) {
			cfg.addStdMath = libs["math"].value("enabled", true);
		}
		if (libs.contains("bytes") && libs["bytes"].is_object()) {
			cfg.addStdBytes = libs["bytes"].value("enabled", true);
		}
#ifndef NO_INCLUDE_LIBS_DATE
		if (libs.contains("date") && libs["date"].is_object()) {
			cfg.addStdDate = libs["date"].value("enabled", true);
		}
#endif
	}
	return cfg;
}

static AlValueKind classIdToKind(ANotifier *notifier, ClassId classId) {
	switch (classId) {
		case DefaultClass::nullClassId:
			return AL_KIND_NULL;
		case DefaultClass::intClassId:
			return AL_KIND_INT;
		case DefaultClass::floatClassId:
			return AL_KIND_FLOAT;
		case DefaultClass::boolClassId:
			return AL_KIND_BOOL;
		case DefaultClass::charClassId:
			return AL_KIND_CHAR;
		case DefaultClass::stringClassId:
			return AL_KIND_STRING;
		case DefaultClass::bytesClassId:
			return AL_KIND_BYTES;
		case DefaultClass::jsonClassId:
			return AL_KIND_JSON;
		case DefaultClass::functionClassId:
			return AL_KIND_FUNCTION;
		case DefaultClass::voidClassId:
			return AL_KIND_VOID;
		case DefaultClass::anyClassId:
			return AL_KIND_UNKNOWN;
		default:
			break;
	}
	if (!notifier || !notifier->vm ||
	    classId >= notifier->vm->data.classes.size()) {
		return AL_KIND_UNKNOWN;
	}
	auto *clazz = notifier->vm->data.classes[classId];
	if (!clazz) {
		return AL_KIND_UNKNOWN;
	}
	if (clazz->classFlags & ClassFlags::CLASS_HOST_OBJECT) {
		return AL_KIND_HOST_OBJECT;
	}
	if (clazz->genericBaseClassId == DefaultClass::arrayClassId ||
	    classId == DefaultClass::arrayClassId) {
		return AL_KIND_ARRAY;
	}
	if (clazz->genericBaseClassId == DefaultClass::setClassId ||
	    classId == DefaultClass::setClassId) {
		return AL_KIND_SET;
	}
	if (clazz->genericBaseClassId == DefaultClass::mapClassId ||
	    classId == DefaultClass::mapClassId) {
		return AL_KIND_MAP;
	}
	return AL_KIND_CLASS_OBJECT;
}

static nlohmann::json exceptionToJson(const Autolang::ExceptionInfo &ex) {
	nlohmann::json j;
	j["message"] = ex.message;
	if (!ex.type.empty()) j["type"] = ex.type;
	if (!ex.file.empty()) j["file"] = ex.file;
	if (ex.line > 0) j["line"] = ex.line;
	if (ex.col > 0) j["col"] = ex.col;
	nlohmann::json frames = nlohmann::json::array();
	for (const auto &sf : ex.stackTrace) {
		nlohmann::json f;
		f["functionName"] = sf.functionName;
		if (!sf.file.empty()) f["file"] = sf.file;
		if (sf.line > 0) f["line"] = sf.line;
		if (sf.col > 0) f["col"] = sf.col;
		f["native"] = sf.isNative;
		frames.push_back(f);
	}
	j["stackTrace"] = frames;
	return j;
}

static nlohmann::json typeMetaToJson(const Autolang::TypeMeta &t) {
	nlohmann::json j;
	j["name"] = t.name;
	j["nullable"] = t.nullable;
	j["isGeneric"] = t.isGeneric;
	if (t.classId.has_value()) {
		j["classId"] = *t.classId;
	} else {
		j["classId"] = nullptr;
	}
	nlohmann::json inputs = nlohmann::json::array();
	for (const auto &in : t.inputs) {
		inputs.push_back(typeMetaToJson(in));
	}
	j["inputs"] = inputs;
	return j;
}

static nlohmann::json varMetaToJson(const Autolang::VarMeta &v) {
	nlohmann::json j;
	j["name"] = v.name;
	j["type"] = typeMetaToJson(v.type);
	j["isStatic"] = v.isStatic;
	j["isVal"] = v.isVal;
	j["isLateinit"] = v.isLateinit;
	j["hasDefault"] = v.hasDefault;
	return j;
}

static nlohmann::json genericMetaToJson(const Autolang::GenericMeta &g) {
	nlohmann::json j;
	j["name"] = g.name;
	j["mustBeExtends"] = g.mustBeExtends;
	if (g.extendClassId.has_value()) {
		j["extendClassId"] = *g.extendClassId;
	} else {
		j["extendClassId"] = nullptr;
	}
	return j;
}

static nlohmann::json functionMetaToJson(const Autolang::FunctionMeta &f) {
	nlohmann::json j;
	j["id"] = f.id;
	j["name"] = f.name;
	j["library"] = f.library;
	if (f.ownerClassId.has_value()) {
		j["ownerClassId"] = *f.ownerClassId;
	} else {
		j["ownerClassId"] = nullptr;
	}
	j["isStatic"] = f.isStatic;
	j["hasTrailingClosure"] = f.hasTrailingClosure;
	j["isInfix"] = f.isInfix;
	j["infixPrecedence"] = f.infixPrecedence;
	j["description"] = f.description;
	j["returnType"] = typeMetaToJson(f.returnType);
	nlohmann::json params = nlohmann::json::array();
	for (const auto &p : f.params) {
		params.push_back(varMetaToJson(p));
	}
	j["params"] = params;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : f.generics) {
		generics.push_back(genericMetaToJson(g));
	}
	j["generics"] = generics;
	return j;
}

static nlohmann::json classMetaToJson(const Autolang::ClassMeta &c) {
	nlohmann::json j;
	j["classId"] = c.classId;
	j["name"] = c.name;
	j["library"] = c.library;
	j["description"] = c.description;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : c.generics) {
		generics.push_back(genericMetaToJson(g));
	}
	j["generics"] = generics;
	nlohmann::json props = nlohmann::json::array();
	for (const auto &p : c.properties) {
		props.push_back(varMetaToJson(p));
	}
	j["properties"] = props;
	nlohmann::json funcs = nlohmann::json::object();
	for (const auto &[name, overloads] : c.functions) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &f : overloads) {
			arr.push_back(functionMetaToJson(f));
		}
		funcs[name] = arr;
	}
	j["functions"] = funcs;
	j["enumEntries"] = c.enumEntries;
	return j;
}

static nlohmann::json diagnosticToJson(const Autolang::Diagnostic &d) {
	nlohmann::json j;
	j["file"] = d.file;
	j["line"] = d.line;
	j["col"] = d.col;
	j["endLine"] = d.endLine;
	j["endCol"] = d.endCol;
	j["code"] = d.code;
	j["message"] = d.message;
	j["severity"] = d.severity;
	j["suggestions"] = d.suggestions;
	j["expectedType"] = d.expectedType;
	j["actualType"] = d.actualType;
	return j;
}

} // namespace

struct AutolangCompiler {
	ACompiler compiler;
	Autolang::LibraryConfig mainSourceConfig;
	std::stringstream buffer;
#ifndef NO_INCLUDE_LIBS_HTTP
	std::vector<Autolang::AllowRule> pendingDomainRules;
#endif
#ifndef NO_INCLUDE_LIBS_FILE
	std::vector<Autolang::AllowRule> pendingPathRules;
#endif

	explicit AutolangCompiler(const nlohmann::json &j)
	    : compiler(parseCompilerConfig(j)) {
		ensureThreadLocalCerrInstalled();
		compiler.vm.hostContext = this;
		applyJsonSettings(j);
		compiler.registerBuiltInLibrary(
		    "go/builtin",
		    "@no_extends\n@no_constructor\n@go_object\nclass GoObject {}\n",
		    Autolang::LibraryConfig(true, false, false));
	}

	void applyJsonSettings(const nlohmann::json &j) {
		if (!j.is_object()) {
			return;
		}
		if (j.contains("limits") && j["limits"].is_object()) {
			const auto &limits = j["limits"];
			if (limits.contains("maxOpcodeCount") &&
			    limits["maxOpcodeCount"].is_number_unsigned()) {
				compiler.setLimitOpcodeCount(
				    limits["maxOpcodeCount"].get<uint32_t>());
			}
			if (limits.contains("executionTimeoutMs") &&
			    limits["executionTimeoutMs"].is_number_unsigned()) {
				compiler.setExecutionTimeoutMs(
				    limits["executionTimeoutMs"].get<uint32_t>());
			}
			if (limits.contains("maxMemoryBytes") &&
			    limits["maxMemoryBytes"].is_number_unsigned()) {
				compiler.setMaxManagedMemory(
				    limits["maxMemoryBytes"].get<size_t>());
			}
			if (limits.contains("enableGC") && limits["enableGC"].is_boolean()) {
				compiler.setEnableGC(limits["enableGC"].get<bool>());
			}
		}
		if (j.contains("enableGC") && j["enableGC"].is_boolean()) {
			compiler.setEnableGC(j["enableGC"].get<bool>());
		}
		bool strictMode = compiler.getStrictMode();
		bool ignoreForeignImports = false;
		bool allowLateinit = true;
		bool allowNonNullAssertion = true;
		bool enableKotlinCompat = true;
		if (j.contains("compatibility") && j["compatibility"].is_object()) {
			const auto &compat = j["compatibility"];
			if (compat.contains("strictMode") &&
			    compat["strictMode"].is_boolean()) {
				strictMode = compat["strictMode"].get<bool>();
			}
			if (compat.contains("allowValReassign") &&
			    compat["allowValReassign"].is_boolean() &&
			    compat["allowValReassign"].get<bool>()) {
				strictMode = false;
			}
			if (compat.contains("ignoreForeignImports") &&
			    compat["ignoreForeignImports"].is_boolean()) {
				ignoreForeignImports =
				    compat["ignoreForeignImports"].get<bool>();
			}
			if (compat.contains("allowLateinit") &&
			    compat["allowLateinit"].is_boolean()) {
				allowLateinit = compat["allowLateinit"].get<bool>();
			}
			if (compat.contains("allowNonNullAssertion") &&
			    compat["allowNonNullAssertion"].is_boolean()) {
				allowNonNullAssertion =
				    compat["allowNonNullAssertion"].get<bool>();
			}
			if (compat.contains("enableKotlinCompat") &&
			    compat["enableKotlinCompat"].is_boolean()) {
				enableKotlinCompat = compat["enableKotlinCompat"].get<bool>();
			}
		}
		compiler.setStrictMode(strictMode);
		if (j.contains("compatibility") && j["compatibility"].is_object()) {
			const auto &compat = j["compatibility"];
			if (compat.contains("allowImplicitVarDeclaration") &&
			    compat["allowImplicitVarDeclaration"].is_boolean()) {
				compiler.setAllowImplicitVarDeclaration(
				    compat["allowImplicitVarDeclaration"].get<bool>());
			}
		}
		if (j.contains("allowImplicitVarDeclaration") &&
		    j["allowImplicitVarDeclaration"].is_boolean()) {
			compiler.setAllowImplicitVarDeclaration(
			    j["allowImplicitVarDeclaration"].get<bool>());
		}
		compiler.setIgnoreForeignImports(ignoreForeignImports);
		compiler.setKotlinCompat(enableKotlinCompat);
		if (j.contains("showWarnings") && j["showWarnings"].is_boolean()) {
			compiler.setShowWarnings(j["showWarnings"].get<bool>());
		} else if (j.contains("enableWarnings") &&
		           j["enableWarnings"].is_boolean()) {
			compiler.setShowWarnings(j["enableWarnings"].get<bool>());
		}
		mainSourceConfig.allowLateinitKeyword = allowLateinit;
		mainSourceConfig.allowNonNullAssertion = allowNonNullAssertion;

		if (j.contains("libraries") && j["libraries"].is_object()) {
			const auto &libs = j["libraries"];
			auto handleAutoImport = [&](const std::string &libKey,
			                            const std::string &stdPath) {
				if (libs.contains(libKey) && libs[libKey].is_object()) {
					const auto &item = libs[libKey];
					if (item.contains("autoImport") &&
					    item["autoImport"].is_boolean()) {
						bool autoImport = item["autoImport"].get<bool>();
						if (!autoImport) {
							compiler.autoImportMap.erase(stdPath);
						} else {
							auto it = compiler.builtInLibrariesMap.find(stdPath);
							if (it != compiler.builtInLibrariesMap.end() &&
							    it->second < compiler.builtInLibraries.size()) {
								compiler.autoImportMap[stdPath] =
								    compiler.builtInLibraries[it->second].get();
							}
						}
					}
				}
			};
			handleAutoImport("file", "std/file");
			handleAutoImport("http", "std/http");
			handleAutoImport("json", "std/json");
			handleAutoImport("math", "std/math");
			handleAutoImport("regex", "std/regex");
			handleAutoImport("bytes", "std/bytes");
			handleAutoImport("date", "std/date");

#ifndef NO_INCLUDE_LIBS_FILE
			if (libs.contains("file") && libs["file"].is_object()) {
				const auto &f = libs["file"];
				if (f.contains("allowRead") && f["allowRead"].is_boolean()) {
					compiler.setAllowFileRead(f["allowRead"].get<bool>());
				}
				if (f.contains("allowWrite") && f["allowWrite"].is_boolean()) {
					compiler.setAllowFileWrite(f["allowWrite"].get<bool>());
				}
				if (f.contains("allowDelete") && f["allowDelete"].is_boolean()) {
					compiler.setAllowFileDelete(f["allowDelete"].get<bool>());
				}
				if (f.contains("allowedPaths") && f["allowedPaths"].is_array()) {
					std::vector<Autolang::AllowRule> fileRules;
					for (const auto &item : f["allowedPaths"]) {
						if (item.is_string()) {
							fileRules.push_back(
							    {Autolang::AllowRuleType::PLAIN_PREFIX,
							     item.get<std::string>()});
						}
					}
					compiler.setAllowedFilePathsRules(fileRules);
				}
			}
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
			if (libs.contains("http") && libs["http"].is_object()) {
				const auto &h = libs["http"];
				if (h.contains("allowedDomains") &&
				    h["allowedDomains"].is_array()) {
					std::vector<Autolang::AllowRule> domainRules;
					for (const auto &item : h["allowedDomains"]) {
						if (item.is_string()) {
							domainRules.push_back(
							    {Autolang::AllowRuleType::PLAIN_PREFIX,
							     item.get<std::string>()});
						}
					}
					compiler.setAllowedDomainsRules(domainRules);
				}
			}
#endif
		}
	}
};

namespace {

template <typename Invoke>
AlCallStatus hostCall(AutolangCompiler *compiler, uintptr_t call,
                      AlHostArgumentCallback arg_cb, AlHostReturnCallback ret_cb,
                      char **error, char **exception_json, Invoke invoke) {
	if (error) *error = nullptr;
	if (exception_json) *exception_json = nullptr;
	if (!compiler) {
		if (error) *error = dupString("The compiler is closed");
		return AL_CALL_INVALID;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	Autolang::HostCallResult result;
	try {
		result = invoke(
		    Autolang::HostArgument([&](ANotifier &notifier, uint32_t index,
		                               ClassId expected) -> AObject * {
			    return reinterpret_cast<AObject *>(
			        arg_cb(call, reinterpret_cast<AutolangNotifier *>(&notifier),
			               index, expected));
		    }),
		    Autolang::HostReturn([&](ANotifier &notifier, AObject *value) {
			    ret_cb(call, reinterpret_cast<AutolangNotifier *>(&notifier),
			           reinterpret_cast<AutolangObject *>(value));
		    }));
	} catch (const std::exception &e) {
		if (error) *error = dupString(e.what());
		return AL_CALL_INVALID;
	}
	if (result) return AL_CALL_OK;
	if (error) *error = dupString(result.error);
	if (exception_json && result.info) {
		*exception_json = dupString(exceptionToJson(*result.info).dump());
	}
	return result.status == Autolang::HostCallResult::Status::EXCEPTION
	           ? AL_CALL_EXCEPTION
	           : AL_CALL_INVALID;
}

// Analysis replaces the current program, so it is refused while one is running.
// No C++ exception may cross into Go
char *analysisRefused(AutolangCompiler *compiler, const std::exception &e,
                      const char *fallback) {
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	compiler->buffer << e.what() << "\n";
	return dupString(fallback);
}

} // namespace

extern "C" {

AutolangCompiler *al_compiler_create(const char *config_json) {
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	nlohmann::json j = nlohmann::json::object();
	if (config_json && config_json[0] != '\0') {
		try {
			j = nlohmann::json::parse(config_json);
		} catch (...) {
			return nullptr;
		}
	}
	try {
		return new AutolangCompiler(j);
	} catch (...) {
		return nullptr;
	}
}

void al_compiler_destroy(AutolangCompiler *compiler) {
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	delete compiler;
}

void al_compiler_set_host_object_destructor(AutolangCompiler *compiler,
                                            AlHandleReleaseCallback cb) {
	if (!compiler) {
		return;
	}
	compiler->compiler.vm.data.manager.hostObjectRelease = cb;
}

void al_string_free(char *str) {
	std::free(str);
}

int al_compiler_compile(AutolangCompiler *compiler, const char *path,
                        const char *data) {
	if (!compiler || !path || !data) {
		return 0;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	try {
		return compiler->compiler.compile(path, data,
		                                  compiler->mainSourceConfig)
		           ? 1
		           : 0;
	} catch (const Autolang::HostCallError &e) {
		compiler->buffer << e.what() << "\n";
		return 0;
	} catch (...) {
		return 0;
	}
}

int al_compiler_run(AutolangCompiler *compiler) {
	if (!compiler) {
		return 0;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	try {
		compiler->compiler.run();
		return compiler->compiler.hasException() ? 0 : 1;
	} catch (const Autolang::HostCallError &e) {
		compiler->buffer << e.what() << "\n";
		return 0;
	} catch (...) {
		return 0;
	}
}

int al_compiler_compile_and_run(AutolangCompiler *compiler, const char *path,
                                const char *data) {
	if (!compiler || !path || !data) {
		return 0;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	try {
		bool ok = compiler->compiler.compileAndRun(
		    path, data, compiler->mainSourceConfig);
		return (ok && !compiler->compiler.hasException()) ? 1 : 0;
	} catch (const Autolang::HostCallError &e) {
		compiler->buffer << e.what() << "\n";
		return 0;
	} catch (...) {
		return 0;
	}
}

void al_compiler_refresh(AutolangCompiler *compiler) {
	if (!compiler) {
		return;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	try {
		compiler->compiler.refresh();
	} catch (const Autolang::HostCallError &e) {
		compiler->buffer << e.what() << "\n";
	}
}

void al_compiler_load_builtin_libraries(AutolangCompiler *compiler) {
	if (!compiler) {
		return;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	if (!compiler->compiler.loadedBuiltIn) {
		compiler->compiler.loadBuiltInFunctions();
	}
}

char *al_compiler_get_output(AutolangCompiler *compiler) {
	if (!compiler) {
		return dupString("");
	}
	return dupString(compiler->buffer.str());
}

void al_compiler_set_output(AutolangCompiler *compiler, const char *output) {
	if (!compiler) {
		return;
	}
	compiler->buffer.str(output ? output : "");
	compiler->buffer.clear();
}

void al_compiler_clear_output(AutolangCompiler *compiler) {
	if (!compiler) {
		return;
	}
	compiler->buffer.str("");
	compiler->buffer.clear();
}

int al_compiler_has_error(AutolangCompiler *compiler) {
	if (!compiler) {
		return 0;
	}
	return compiler->compiler.hasError() ? 1 : 0;
}

int al_compiler_has_exception(AutolangCompiler *compiler) {
	if (!compiler) {
		return 0;
	}
	if (compiler->compiler.hasException()) {
		return 1;
	}
	if (compiler->compiler.vm.callFrames.objects &&
	    compiler->compiler.vm.callFrames.objects[0].exception) {
		return 1;
	}
	return 0;
}

char *al_compiler_get_exception_message(AutolangCompiler *compiler) {
	if (!compiler || !al_compiler_has_exception(compiler)) {
		return nullptr;
	}
	const char *msg = compiler->compiler.exceptionMessage;
	return dupString(msg ? msg : "");
}

void al_compiler_throw_exception(AutolangCompiler *compiler,
                                 const char *message) {
	if (!compiler || compiler->compiler.vm.callFrames.getSize() == 0) {
		return;
	}
	compiler->compiler.vm.notifier->throwException(
	    std::string(message ? message : ""));
}

void al_compiler_set_on_error(AutolangCompiler *compiler,
                              uintptr_t func_handle,
                              AlLogCallback cb,
                              AlHandleReleaseCallback release_cb) {
	if (!compiler) {
		return;
	}
	if (!cb) {
		compiler->compiler.setOnError(nullptr);
		return;
	}
	auto guard = std::shared_ptr<void>(
	    reinterpret_cast<void *>(func_handle),
	    [release_cb, func_handle](void *) {
		    if (release_cb && func_handle != 0) {
			    release_cb(func_handle);
		    }
	    });
	compiler->compiler.setOnError(
	    new Autolang::FunctionEvent([cb, func_handle, guard](std::string_view msg) {
		    cb(func_handle, const_cast<char *>(msg.data()), msg.size());
	    }));
}

void al_compiler_set_on_warning(AutolangCompiler *compiler,
                                uintptr_t func_handle,
                                AlLogCallback cb,
                                AlHandleReleaseCallback release_cb) {
	if (!compiler) {
		return;
	}
	if (!cb) {
		compiler->compiler.setOnWarning(nullptr);
		return;
	}
	auto guard = std::shared_ptr<void>(
	    reinterpret_cast<void *>(func_handle),
	    [release_cb, func_handle](void *) {
		    if (release_cb && func_handle != 0) {
			    release_cb(func_handle);
		    }
	    });
	compiler->compiler.setOnWarning(
	    new Autolang::FunctionEvent([cb, func_handle, guard](std::string_view msg) {
		    cb(func_handle, const_cast<char *>(msg.data()), msg.size());
	    }));
}

void al_compiler_set_strict_mode(AutolangCompiler *compiler, int enable) {
	if (compiler) compiler->compiler.setStrictMode(enable != 0);
}
int al_compiler_get_strict_mode(AutolangCompiler *compiler) {
	return (compiler && compiler->compiler.getStrictMode()) ? 1 : 0;
}
void al_compiler_set_kotlin_compat(AutolangCompiler *compiler, int enable) {
	if (compiler) compiler->compiler.setKotlinCompat(enable != 0);
}
void al_compiler_set_show_warnings(AutolangCompiler *compiler, int enable) {
	if (compiler) compiler->compiler.setShowWarnings(enable != 0);
}
int al_compiler_get_show_warnings(AutolangCompiler *compiler) {
	return (compiler && compiler->compiler.getShowWarnings()) ? 1 : 0;
}
void al_compiler_set_allow_implicit_var_declaration(AutolangCompiler *compiler,
                                                    int enable) {
	if (compiler)
		compiler->compiler.setAllowImplicitVarDeclaration(enable != 0);
}
int al_compiler_get_allow_implicit_var_declaration(AutolangCompiler *compiler) {
	return (compiler && compiler->compiler.getAllowImplicitVarDeclaration()) ? 1
	                                                                         : 0;
}
void al_compiler_set_main_source_config(AutolangCompiler *compiler,
                                        int allow_lateinit,
                                        int allow_non_null_assertion) {
	if (!compiler) return;
	compiler->mainSourceConfig.allowLateinitKeyword = allow_lateinit != 0;
	compiler->mainSourceConfig.allowNonNullAssertion =
	    allow_non_null_assertion != 0;
}

void al_compiler_set_limit_opcode_count(AutolangCompiler *compiler,
                                        uint32_t count) {
	if (compiler) compiler->compiler.setLimitOpcodeCount(count);
}
uint32_t al_compiler_get_limit_opcode_count(AutolangCompiler *compiler) {
	return compiler ? compiler->compiler.getLimitOpcodeCount() : 0;
}
void al_compiler_set_max_managed_memory(AutolangCompiler *compiler,
                                        size_t limit) {
	if (compiler) compiler->compiler.setMaxManagedMemory(limit);
}
size_t al_compiler_get_max_managed_memory(AutolangCompiler *compiler) {
	return compiler ? compiler->compiler.getMaxManagedMemory() : 0;
}
size_t al_compiler_get_current_managed_memory(AutolangCompiler *compiler) {
	return compiler ? compiler->compiler.getCurrentManagedMemory() : 0;
}
void al_compiler_set_enable_gc(AutolangCompiler *compiler, int enable) {
	if (compiler) compiler->compiler.setEnableGC(enable != 0);
}
int al_compiler_get_enable_gc(AutolangCompiler *compiler) {
	return (compiler && compiler->compiler.getEnableGC()) ? 1 : 0;
}
size_t al_compiler_collect_garbage(AutolangCompiler *compiler) {
	if (!compiler) return 0;
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	try {
		return compiler->compiler.collectGarbage();
	} catch (const Autolang::HostCallError &e) {
		compiler->buffer << e.what() << "\n";
		return 0;
	}
}

/* ---- Calling into a program that already ran ---- */

void al_compiler_set_keep_alive_after_run(AutolangCompiler *compiler,
                                          int enable) {
	if (compiler) compiler->compiler.setKeepAliveAfterRun(enable != 0);
}
int al_compiler_get_keep_alive_after_run(AutolangCompiler *compiler) {
	return (compiler && compiler->compiler.getKeepAliveAfterRun()) ? 1 : 0;
}
int al_compiler_is_program_alive(AutolangCompiler *compiler) {
	if (!compiler) return 0;
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return compiler->compiler.isProgramAlive() ? 1 : 0;
}
char *al_compiler_release_program(AutolangCompiler *compiler) {
	if (!compiler) return dupString("The compiler is closed");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	try {
		compiler->compiler.releaseProgram();
		return nullptr;
	} catch (const std::exception &e) {
		return dupString(e.what());
	}
}

AlCallStatus al_compiler_call_function(AutolangCompiler *compiler,
                                       const char *name, uint32_t arg_count,
                                       uintptr_t call,
                                       AlHostArgumentCallback arg_cb,
                                       AlHostReturnCallback ret_cb,
                                       char **error, char **exception_json) {
	return hostCall(compiler, call, arg_cb, ret_cb, error, exception_json,
	                [&](const auto &argument, const auto &onReturn) {
		                return compiler->compiler.callFunction(
		                    name ? name : "", arg_count, argument, onReturn);
	                });
}
AlCallStatus al_compiler_call_function_by_id(AutolangCompiler *compiler,
                                             uint32_t function_id,
                                             uint32_t arg_count, uintptr_t call,
                                             AlHostArgumentCallback arg_cb,
                                             AlHostReturnCallback ret_cb,
                                             char **error,
                                             char **exception_json) {
	return hostCall(compiler, call, arg_cb, ret_cb, error, exception_json,
	                [&](const auto &argument, const auto &onReturn) {
		                return compiler->compiler.callFunctionById(
		                    function_id, arg_count, argument, onReturn);
	                });
}
AlCallStatus al_compiler_call_held_function(AutolangCompiler *compiler,
                                            uint64_t function,
                                            uint32_t arg_count, uintptr_t call,
                                            AlHostArgumentCallback arg_cb,
                                            AlHostReturnCallback ret_cb,
                                            char **error,
                                            char **exception_json) {
	return hostCall(compiler, call, arg_cb, ret_cb, error, exception_json,
	                [&](const auto &argument, const auto &onReturn) {
		                return compiler->compiler.callHeldFunction(
		                    function, arg_count, argument, onReturn);
	                });
}

uint64_t al_notifier_hold_function(AutolangNotifier *notifier,
                                   AutolangObject *obj) {
	AutolangCompiler *compiler = al_notifier_get_compiler(notifier);
	if (!compiler || !obj) return 0;
	return compiler->compiler.holdFunction(reinterpret_cast<AObject *>(obj));
}
void al_compiler_drop_function(AutolangCompiler *compiler, uint64_t function) {
	if (compiler) compiler->compiler.dropFunction(function);
}
int al_compiler_is_function_held(AutolangCompiler *compiler,
                                 uint64_t function) {
	if (!compiler) return 0;
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return compiler->compiler.isFunctionHeld(function) ? 1 : 0;
}
int al_compiler_get_held_function_param_count(AutolangCompiler *compiler,
                                              uint64_t function) {
	if (!compiler) return -1;
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return compiler->compiler.getHeldFunctionParamCount(function);
}
AutolangCompiler *al_notifier_get_compiler(AutolangNotifier *notifier) {
	if (!notifier) return nullptr;
	return static_cast<AutolangCompiler *>(
	    reinterpret_cast<ANotifier *>(notifier)->vm->hostContext);
}

void al_compiler_set_execution_timeout_ms(AutolangCompiler *compiler,
                                          uint32_t ms) {
	if (compiler) compiler->compiler.setExecutionTimeoutMs(ms);
}
uint32_t al_compiler_get_execution_timeout_ms(AutolangCompiler *compiler) {
	return compiler ? compiler->compiler.getExecutionTimeoutMs() : 0;
}

void al_compiler_clear_domain_rules(AutolangCompiler *compiler) {
#ifndef NO_INCLUDE_LIBS_HTTP
	if (compiler) compiler->pendingDomainRules.clear();
#else
	(void)compiler;
#endif
}
void al_compiler_add_domain_rule(AutolangCompiler *compiler, int type,
                                 const char *value) {
#ifndef NO_INCLUDE_LIBS_HTTP
	if (!compiler || !value) return;
	compiler->pendingDomainRules.push_back(
	    {type == 0 ? Autolang::AllowRuleType::PLAIN_PREFIX
	               : Autolang::AllowRuleType::REGEX,
	     value});
#else
	(void)compiler;
	(void)type;
	(void)value;
#endif
}
void al_compiler_apply_domain_rules(AutolangCompiler *compiler) {
#ifndef NO_INCLUDE_LIBS_HTTP
	if (!compiler) return;
	compiler->compiler.setAllowedDomainsRules(compiler->pendingDomainRules);
	compiler->pendingDomainRules.clear();
#else
	(void)compiler;
#endif
}
void al_compiler_set_allow_file_read(AutolangCompiler *compiler, int allow) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (compiler) compiler->compiler.setAllowFileRead(allow != 0);
#else
	(void)compiler;
	(void)allow;
#endif
}
void al_compiler_set_allow_file_write(AutolangCompiler *compiler, int allow) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (compiler) compiler->compiler.setAllowFileWrite(allow != 0);
#else
	(void)compiler;
	(void)allow;
#endif
}
void al_compiler_set_allow_file_delete(AutolangCompiler *compiler, int allow) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (compiler) compiler->compiler.setAllowFileDelete(allow != 0);
#else
	(void)compiler;
	(void)allow;
#endif
}
void al_compiler_clear_path_rules(AutolangCompiler *compiler) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (compiler) compiler->pendingPathRules.clear();
#else
	(void)compiler;
#endif
}
void al_compiler_add_path_rule(AutolangCompiler *compiler, int type,
                               const char *value) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (!compiler || !value) return;
	compiler->pendingPathRules.push_back(
	    {type == 0 ? Autolang::AllowRuleType::PLAIN_PREFIX
	               : Autolang::AllowRuleType::REGEX,
	     value});
#else
	(void)compiler;
	(void)type;
	(void)value;
#endif
}
void al_compiler_apply_path_rules(AutolangCompiler *compiler) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (!compiler) return;
	compiler->compiler.setAllowedFilePathsRules(compiler->pendingPathRules);
	compiler->pendingPathRules.clear();
#else
	(void)compiler;
#endif
}
void al_compiler_set_file_base_path(AutolangCompiler *compiler,
                                    const char *path) {
#ifndef NO_INCLUDE_LIBS_FILE
	if (compiler && path) compiler->compiler.setFileBasePath(path);
#else
	(void)compiler;
	(void)path;
#endif
}

int al_compiler_register_builtin_library(
    AutolangCompiler *compiler,
    const char *name,
    const char *header_source,
    int auto_import,
    int allow_lateinit,
    int allow_non_null_assertion,
    const AlNativeFuncEntry *entries,
    size_t entry_count,
    AlNativeInvokeCallback invoke_cb,
    AlHandleReleaseCallback release_cb) {
	if (!compiler || !name || !header_source) {
		return 0;
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ANativeMap nativeMap;
	nativeMap.reserve(entry_count);
	for (size_t i = 0; i < entry_count; ++i) {
		if (!entries[i].name) {
			continue;
		}
		uintptr_t handle = entries[i].func_handle;
		auto guard = std::shared_ptr<void>(
		    reinterpret_cast<void *>(handle),
		    [release_cb, handle](void *) {
			    if (release_cb && handle != 0) {
				    release_cb(handle);
			    }
		    });
		nativeMap[entries[i].name] = Autolang::ANativeFunctionData(
		    [invoke_cb, handle, guard](NativeFuncInData) -> AObject * {
			    if (!invoke_cb) {
				    return nullptr;
			    }
			    int isStatic = 0;
			    uint32_t returnClassId = DefaultClass::voidClassId;
			    int returnNullable = 0;
			    if (notifier.callFrame && notifier.callFrame->func) {
				    auto flags = notifier.callFrame->func->functionFlags;
				    isStatic = (flags & FunctionFlags::FUNC_IS_STATIC) ? 1 : 0;
				    returnClassId = notifier.callFrame->func->returnId;
				    returnNullable =
				        (flags & FunctionFlags::FUNC_RETURN_NULLABLE) ? 1 : 0;
			    }
			    return reinterpret_cast<AObject *>(invoke_cb(
			        handle,
			        reinterpret_cast<AutolangNotifier *>(&notifier),
			        reinterpret_cast<AutolangObject **>(args),
			        static_cast<uint32_t>(argSize),
			        isStatic,
			        returnClassId,
			        returnNullable));
		    });
	}
	try {
		compiler->compiler.registerBuiltInLibrary(
		    name, header_source,
		    Autolang::LibraryConfig(auto_import != 0, allow_lateinit != 0,
		                            allow_non_null_assertion != 0),
		    nativeMap);
		return 1;
	} catch (...) {
		return 0;
	}
}

/* ---- Object inspection ---- */

AlValueKind al_obj_get_kind(AutolangNotifier *notifier, AutolangObject *obj) {
	if (!obj) {
		return AL_KIND_NULL;
	}
	auto *o = reinterpret_cast<AObject *>(obj);
	switch (o->type) {
		case DefaultClass::nullClassId:
			return AL_KIND_NULL;
		case DefaultClass::intClassId:
			return AL_KIND_INT;
		case DefaultClass::floatClassId:
			return AL_KIND_FLOAT;
		case DefaultClass::boolClassId:
			return AL_KIND_BOOL;
		case DefaultClass::charClassId:
			return AL_KIND_CHAR;
		case DefaultClass::stringClassId:
			return AL_KIND_STRING;
		case DefaultClass::bytesClassId:
			return AL_KIND_BYTES;
		case DefaultClass::jsonClassId:
			return AL_KIND_JSON;
		case DefaultClass::functionClassId:
			return AL_KIND_FUNCTION;
		case DefaultClass::voidClassId:
			return AL_KIND_VOID;
		default:
			break;
	}
	if (o->flags & AObject::Flags::OBJ_IS_HOST_OBJECT) {
		return AL_KIND_HOST_OBJECT;
	}
	if (o->flags & AObject::Flags::OBJ_IS_ARRAY) {
		return AL_KIND_ARRAY;
	}
	if (o->flags & AObject::Flags::OBJ_IS_SET) {
		return AL_KIND_SET;
	}
	if (o->flags & AObject::Flags::OBJ_IS_MAP) {
		return AL_KIND_MAP;
	}
	if (o->flags & AObject::Flags::OBJ_HAS_MEMBER_DATA) {
		return AL_KIND_CLASS_OBJECT;
	}
	return classIdToKind(reinterpret_cast<ANotifier *>(notifier), o->type);
}

uint32_t al_obj_get_class_id(AutolangObject *obj) {
	if (!obj) return DefaultClass::nullClassId;
	return reinterpret_cast<AObject *>(obj)->type;
}

char *al_obj_get_class_name(AutolangNotifier *notifier,
                            AutolangObject *obj) {
	if (!notifier || !obj) return dupString("");
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!n->vm || o->type >= n->vm->data.classes.size() ||
	    !n->vm->data.classes[o->type]) {
		return dupString("");
	}
	return dupString(n->vm->data.classes[o->type]->getName(n->vm->data));
}

int64_t al_obj_as_int(AutolangObject *obj) {
	return obj ? reinterpret_cast<AObject *>(obj)->i : 0;
}

double al_obj_as_float(AutolangObject *obj) {
	return obj ? reinterpret_cast<AObject *>(obj)->f : 0.0;
}

int al_obj_as_bool(AutolangObject *obj) {
	return (obj && reinterpret_cast<AObject *>(obj)->b) ? 1 : 0;
}

uint32_t al_obj_as_char(AutolangObject *obj) {
	return obj ? static_cast<uint32_t>(reinterpret_cast<AObject *>(obj)->chr) : 0;
}

const char *al_obj_as_string(AutolangObject *obj, size_t *out_len) {
	if (!obj) {
		if (out_len) *out_len = 0;
		return "";
	}
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->str) {
		if (out_len) *out_len = 0;
		return "";
	}
	if (out_len) *out_len = o->str->size;
	return o->str->data;
}

const uint8_t *al_obj_as_bytes(AutolangObject *obj, size_t *out_len) {
	if (!obj) {
		if (out_len) *out_len = 0;
		return nullptr;
	}
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->bytes || o->bytes->size == 0) {
		if (out_len) *out_len = 0;
		return nullptr;
	}
	if (out_len) *out_len = static_cast<size_t>(o->bytes->size);
	return o->bytes->data;
}

char *al_obj_as_json_string(AutolangObject *obj, size_t *out_len) {
	if (!obj) {
		if (out_len) *out_len = 0;
		return nullptr;
	}
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->json) {
		if (out_len) *out_len = 4;
		return dupString("null");
	}
	std::string dumped = o->json->dump(-1);
	if (out_len) *out_len = dumped.size();
	return dupString(dumped);
}

uintptr_t al_obj_as_host_handle(AutolangObject *obj) {
	if (!obj) return 0;
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!(o->flags & AObject::Flags::OBJ_IS_HOST_OBJECT)) {
		return 0;
	}
	return o->hostHandle;
}

size_t al_obj_array_len(AutolangObject *obj) {
	if (!obj) return 0;
	auto *o = reinterpret_cast<AObject *>(obj);
	return (o->array) ? o->array->size : 0;
}

AlValueKind al_obj_array_storage_kind(AutolangObject *obj) {
	if (!obj) return AL_KIND_UNKNOWN;
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->array) return AL_KIND_UNKNOWN;
	if (o->array->key == DefaultClass::intClassId) return AL_KIND_INT;
	if (o->array->key == DefaultClass::floatClassId) return AL_KIND_FLOAT;
	return AL_KIND_UNKNOWN;
}

int64_t al_obj_array_get_int(AutolangObject *obj, size_t index) {
	return reinterpret_cast<AObject *>(obj)->array->intData[index];
}

double al_obj_array_get_float(AutolangObject *obj, size_t index) {
	return reinterpret_cast<AObject *>(obj)->array->floatData[index];
}

AutolangObject *al_obj_array_get_obj(AutolangObject *obj, size_t index) {
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<AObject *>(obj)->array->objData[index]);
}

int al_obj_set_copy_items(AutolangNotifier *notifier, AutolangObject *obj,
                          AutolangObject ***out_items, size_t *out_count,
                          int *out_needs_release) {
	if (!notifier || !obj || !out_items || !out_count || !out_needs_release) {
		return 0;
	}
	*out_items = nullptr;
	*out_count = 0;
	*out_needs_release = 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->data || !o->data->data) {
		return 1;
	}
	auto *setData = static_cast<AUnorderedSet *>(o->data->data);
	std::vector<AObject *> tmp;
	switch (setData->type) {
		case DefaultClass::intClassId: {
			auto *s = static_cast<IntHashSet *>(setData->data);
			tmp.reserve(s->size());
			for (int64_t v : *s) {
				tmp.push_back(n->createInt(v));
			}
			*out_needs_release = 1;
			break;
		}
		case DefaultClass::floatClassId: {
			auto *s = static_cast<FloatHashSet *>(setData->data);
			tmp.reserve(s->size());
			for (double v : *s) {
				tmp.push_back(n->createFloat(v));
			}
			*out_needs_release = 1;
			break;
		}
		case DefaultClass::stringClassId: {
			auto *s = static_cast<StringHashSet *>(setData->data);
			tmp.reserve(s->size());
			for (AObject *v : *s) {
				tmp.push_back(v);
			}
			break;
		}
		default: {
			auto *s = static_cast<ObjectHashSet *>(setData->data);
			tmp.reserve(s->size());
			for (AObject *v : *s) {
				tmp.push_back(v);
			}
			break;
		}
	}
	if (!tmp.empty()) {
		auto *arr = static_cast<AutolangObject **>(
		    std::malloc(tmp.size() * sizeof(AutolangObject *)));
		if (!arr) return 0;
		for (size_t i = 0; i < tmp.size(); ++i) {
			arr[i] = reinterpret_cast<AutolangObject *>(tmp[i]);
		}
		*out_items = arr;
		*out_count = tmp.size();
	}
	return 1;
}

int al_obj_map_copy_entries(AutolangNotifier *notifier, AutolangObject *obj,
                            AutolangObject ***out_keys,
                            AutolangObject ***out_vals,
                            size_t *out_count,
                            int *out_keys_need_release) {
	if (!notifier || !obj || !out_keys || !out_vals || !out_count ||
	    !out_keys_need_release) {
		return 0;
	}
	*out_keys = nullptr;
	*out_vals = nullptr;
	*out_count = 0;
	*out_keys_need_release = 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!o->data || !o->data->data) {
		return 1;
	}
	auto *mapData = static_cast<AHashMap *>(o->data->data);
	std::vector<AObject *> keys;
	std::vector<AObject *> vals;
	switch (mapData->type) {
		case DefaultClass::intClassId: {
			auto *m = static_cast<IntHashMap *>(mapData->data);
			keys.reserve(m->size());
			vals.reserve(m->size());
			for (auto &[k, v] : *m) {
				keys.push_back(n->createInt(k));
				vals.push_back(v);
			}
			*out_keys_need_release = 1;
			break;
		}
		case DefaultClass::floatClassId: {
			auto *m = static_cast<FloatHashMap *>(mapData->data);
			keys.reserve(m->size());
			vals.reserve(m->size());
			for (auto &[k, v] : *m) {
				keys.push_back(n->createFloat(k));
				vals.push_back(v);
			}
			*out_keys_need_release = 1;
			break;
		}
		case DefaultClass::stringClassId: {
			auto *m = static_cast<StringHashMap *>(mapData->data);
			keys.reserve(m->size());
			vals.reserve(m->size());
			for (auto &[k, v] : *m) {
				keys.push_back(k);
				vals.push_back(v);
			}
			break;
		}
		default: {
			auto *m = static_cast<ObjectHashMap *>(mapData->data);
			keys.reserve(m->size());
			vals.reserve(m->size());
			for (auto &[k, v] : *m) {
				keys.push_back(k);
				vals.push_back(v);
			}
			break;
		}
	}
	if (!keys.empty()) {
		auto *kArr = static_cast<AutolangObject **>(
		    std::malloc(keys.size() * sizeof(AutolangObject *)));
		auto *vArr = static_cast<AutolangObject **>(
		    std::malloc(vals.size() * sizeof(AutolangObject *)));
		if (!kArr || !vArr) {
			std::free(kArr);
			std::free(vArr);
			return 0;
		}
		for (size_t i = 0; i < keys.size(); ++i) {
			kArr[i] = reinterpret_cast<AutolangObject *>(keys[i]);
			vArr[i] = reinterpret_cast<AutolangObject *>(vals[i]);
		}
		*out_keys = kArr;
		*out_vals = vArr;
		*out_count = keys.size();
	}
	return 1;
}

void al_obj_free_temp_list(AutolangNotifier *notifier,
                           AutolangObject **items, size_t count,
                           int release_items) {
	if (!items) return;
	if (release_items && notifier) {
		auto *n = reinterpret_cast<ANotifier *>(notifier);
		for (size_t i = 0; i < count; ++i) {
			if (items[i]) {
				n->release(reinterpret_cast<AObject *>(items[i]));
			}
		}
	}
	std::free(items);
}

size_t al_obj_member_count(AutolangNotifier *notifier, AutolangObject *obj) {
	if (!notifier || !obj) return 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!n->vm || o->type >= n->vm->data.classes.size()) return 0;
	auto *clazz = n->vm->data.classes[o->type];
	return clazz ? clazz->memberMap.size() : 0;
}

int al_obj_member_get_at(AutolangNotifier *notifier, AutolangObject *obj,
                         size_t index, const char **out_name,
                         size_t *out_name_len,
                         AutolangObject **out_value) {
	if (!notifier || !obj || !out_name || !out_value) return 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *o = reinterpret_cast<AObject *>(obj);
	if (!n->vm || o->type >= n->vm->data.classes.size()) return 0;
	auto *clazz = n->vm->data.classes[o->type];
	if (!clazz || index >= clazz->memberMap.size() || !o->member) return 0;
	auto it = clazz->memberMap.begin();
	std::advance(it, static_cast<std::ptrdiff_t>(index));
	*out_name = it->first.data();
	if (out_name_len) *out_name_len = it->first.size();
	*out_value = reinterpret_cast<AutolangObject *>(o->member->data[it->second]);
	return 1;
}

/* ---- Object construction ---- */

AutolangObject *al_notifier_create_null(AutolangNotifier *notifier) {
	(void)notifier;
	return reinterpret_cast<AutolangObject *>(DefaultClass::nullObject);
}
AutolangObject *al_notifier_create_int(AutolangNotifier *notifier, int64_t v) {
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<ANotifier *>(notifier)->createInt(v));
}
AutolangObject *al_notifier_create_float(AutolangNotifier *notifier, double v) {
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<ANotifier *>(notifier)->createFloat(v));
}
AutolangObject *al_notifier_create_bool(AutolangNotifier *notifier, int v) {
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<ANotifier *>(notifier)->createBool(v != 0));
}
AutolangObject *al_notifier_create_char(AutolangNotifier *notifier, uint32_t v) {
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<ANotifier *>(notifier)->createChar(
	        static_cast<Autolang::AChar>(v)));
}
AutolangObject *al_notifier_create_string(AutolangNotifier *notifier,
                                          const char *str, size_t len) {
	std::string s(str ? str : "", len);
	return reinterpret_cast<AutolangObject *>(
	    reinterpret_cast<ANotifier *>(notifier)->createString(s));
}
AutolangObject *al_notifier_create_bytes(AutolangNotifier *notifier,
                                         const uint8_t *data, size_t len) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	AObject *b = n->createBytes(static_cast<uint32_t>(len));
	if (data && len > 0) {
		std::memcpy(b->bytes->data, data, len);
		b->bytes->size = static_cast<int32_t>(len);
	}
	return reinterpret_cast<AutolangObject *>(b);
}
AutolangObject *al_notifier_create_json_from_string(AutolangNotifier *notifier,
                                                    const char *json_str,
                                                    size_t len) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	try {
		std::string s(json_str ? json_str : "null", json_str ? len : 4);
		auto *parsed = new nlohmann::json(nlohmann::json::parse(s));
		AObject *obj = n->createObject(DefaultClass::jsonClassId);
		obj->json = parsed;
		return reinterpret_cast<AutolangObject *>(obj);
	} catch (const nlohmann::json::exception &e) {
		n->throwException(std::string("JSON Parse Error from Go object: ") +
		                  e.what());
		return nullptr;
	}
}
AutolangObject *al_notifier_create_host_object(AutolangNotifier *notifier,
                                               uint32_t class_id,
                                               uintptr_t handle) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	return reinterpret_cast<AutolangObject *>(n->getHostObject(class_id, handle));
}

AutolangObject *al_notifier_create_array(AutolangNotifier *notifier,
                                         uint32_t array_class_id,
                                         uint32_t elem_class_id,
                                         int elem_nullable) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	ClassId storageKey = elem_nullable ? DefaultClass::anyClassId : elem_class_id;
	return reinterpret_cast<AutolangObject *>(
	    n->createArray(array_class_id, storageKey));
}
void al_notifier_array_add(AutolangNotifier *notifier, AutolangObject *arr,
                           AutolangObject *elem) {
	reinterpret_cast<ANotifier *>(notifier)->arrayAdd(
	    reinterpret_cast<AObject *>(arr), reinterpret_cast<AObject *>(elem));
}

AutolangObject *al_notifier_create_set(AutolangNotifier *notifier,
                                       uint32_t set_class_id,
                                       uint32_t elem_class_id,
                                       int elem_nullable) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	ClassId storageKeyId =
	    elem_nullable ? DefaultClass::anyClassId : elem_class_id;
	return reinterpret_cast<AutolangObject *>(
	    Autolang::Libs::set::constructor(*n, set_class_id, storageKeyId));
}
void al_notifier_set_add(AutolangNotifier *notifier, AutolangObject *set_obj,
                         AutolangObject *elem, uint32_t elem_class_id,
                         int elem_nullable) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *sObj = reinterpret_cast<AObject *>(set_obj);
	auto *eObj = reinterpret_cast<AObject *>(elem);
	ClassId storageKeyId =
	    elem_nullable ? DefaultClass::anyClassId : elem_class_id;
	auto *unorderedSetData = static_cast<AUnorderedSet *>(sObj->data->data);
	switch (storageKeyId) {
		case DefaultClass::intClassId: {
			static_cast<IntHashSet *>(unorderedSetData->data)->insert(eObj->i);
			n->release(eObj);
			break;
		}
		case DefaultClass::floatClassId: {
			static_cast<FloatHashSet *>(unorderedSetData->data)->insert(eObj->f);
			n->release(eObj);
			break;
		}
		case DefaultClass::stringClassId: {
			static_cast<StringHashSet *>(unorderedSetData->data)->insert(eObj);
			eObj->retain();
			break;
		}
		default: {
			static_cast<ObjectHashSet *>(unorderedSetData->data)->insert(eObj);
			eObj->retain();
			break;
		}
	}
}

AutolangObject *al_notifier_create_map(AutolangNotifier *notifier,
                                       uint32_t map_class_id,
                                       uint32_t key_class_id,
                                       int key_nullable) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	ClassId storageKeyId =
	    key_nullable ? DefaultClass::anyClassId : key_class_id;
	return reinterpret_cast<AutolangObject *>(
	    Autolang::Libs::map::constructor(*n, map_class_id, storageKeyId));
}
void al_notifier_map_put(AutolangNotifier *notifier, AutolangObject *map_obj,
                         AutolangObject *key, AutolangObject *val,
                         uint32_t key_class_id, int key_nullable) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *mObj = reinterpret_cast<AObject *>(map_obj);
	auto *kObj = reinterpret_cast<AObject *>(key);
	auto *vObj = reinterpret_cast<AObject *>(val);
	ClassId storageKeyId =
	    key_nullable ? DefaultClass::anyClassId : key_class_id;
	auto *hashMapData = static_cast<AHashMap *>(mObj->data->data);
	switch (storageKeyId) {
		case DefaultClass::intClassId: {
			(*static_cast<IntHashMap *>(hashMapData->data))[kObj->i] = vObj;
			vObj->retain();
			n->release(kObj);
			break;
		}
		case DefaultClass::floatClassId: {
			(*static_cast<FloatHashMap *>(hashMapData->data))[kObj->f] = vObj;
			vObj->retain();
			n->release(kObj);
			break;
		}
		case DefaultClass::stringClassId: {
			(*static_cast<StringHashMap *>(hashMapData->data))[kObj] = vObj;
			kObj->retain();
			vObj->retain();
			break;
		}
		default: {
			(*static_cast<ObjectHashMap *>(hashMapData->data))[kObj] = vObj;
			kObj->retain();
			vObj->retain();
			break;
		}
	}
}

AutolangObject *al_notifier_create_class_object(AutolangNotifier *notifier,
                                                uint32_t class_id) {
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	auto *clazz = n->vm->data.classes[class_id];
	return reinterpret_cast<AutolangObject *>(
	    n->createMemberObject(class_id, clazz->memberMap.size()));
}
void al_notifier_class_object_set_member(AutolangObject *obj, size_t pos,
                                         AutolangObject *val) {
	auto *o = reinterpret_cast<AObject *>(obj);
	auto *v = reinterpret_cast<AObject *>(val);
	if (v) v->retain();
	o->member->data[pos] = v;
}

void al_notifier_release(AutolangNotifier *notifier, AutolangObject *obj) {
	if (!notifier || !obj) return;
	reinterpret_cast<ANotifier *>(notifier)->release(
	    reinterpret_cast<AObject *>(obj));
}
void al_notifier_throw_exception(AutolangNotifier *notifier,
                                 const char *message) {
	if (!notifier) return;
	reinterpret_cast<ANotifier *>(notifier)->throwException(
	    std::string(message ? message : ""));
}
int al_notifier_has_exception(AutolangNotifier *notifier) {
	return (notifier && reinterpret_cast<ANotifier *>(notifier)->hasException())
	           ? 1
	           : 0;
}

AlValueKind al_notifier_get_class_kind(AutolangNotifier *notifier,
                                       uint32_t class_id) {
	return classIdToKind(reinterpret_cast<ANotifier *>(notifier), class_id);
}
char *al_notifier_get_class_name(AutolangNotifier *notifier,
                                 uint32_t class_id) {
	if (!notifier) return dupString("");
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	if (!n->vm || class_id >= n->vm->data.classes.size() ||
	    !n->vm->data.classes[class_id]) {
		return dupString("");
	}
	return dupString(n->vm->data.classes[class_id]->getName(n->vm->data));
}
int al_notifier_get_generic_info(AutolangNotifier *notifier,
                                 uint32_t class_id,
                                 uint32_t *out_type1, int *out_null1,
                                 uint32_t *out_type2, int *out_null2) {
	if (!notifier) return 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	if (!n->vm || class_id >= n->vm->data.classes.size()) return 0;
	auto *clazz = n->vm->data.classes[class_id];
	if (!clazz) return 0;
	size_t off = clazz->genericType.offset;
	size_t sz = clazz->genericType.size;
	if (sz >= 1) {
		if (out_type1) *out_type1 = n->vm->data.allGenericType[off];
		if (out_null1)
			*out_null1 = n->vm->data.allGenericTypeNullable[off] ? 1 : 0;
	}
	if (sz >= 2) {
		if (out_type2) *out_type2 = n->vm->data.allGenericType[off + 1];
		if (out_null2)
			*out_null2 = n->vm->data.allGenericTypeNullable[off + 1] ? 1 : 0;
	}
	return static_cast<int>(sz);
}
size_t al_notifier_get_class_member_count(AutolangNotifier *notifier,
                                          uint32_t class_id) {
	if (!notifier) return 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	if (!n->vm || class_id >= n->vm->data.classes.size() ||
	    !n->vm->data.classes[class_id]) {
		return 0;
	}
	return n->vm->data.classes[class_id]->memberMap.size();
}
int al_notifier_get_class_member_info(AutolangNotifier *notifier,
                                      uint32_t class_id, size_t index,
                                      const char **out_name,
                                      size_t *out_name_len,
                                      size_t *out_pos,
                                      uint32_t *out_type_id,
                                      int *out_nullable) {
	if (!notifier) return 0;
	auto *n = reinterpret_cast<ANotifier *>(notifier);
	if (!n->vm || class_id >= n->vm->data.classes.size()) return 0;
	auto *clazz = n->vm->data.classes[class_id];
	if (!clazz || index >= clazz->memberMap.size()) return 0;
	auto it = clazz->memberMap.begin();
	std::advance(it, static_cast<std::ptrdiff_t>(index));
	size_t pos = it->second;
	ClassId *memberIds = n->vm->data.getMemberRef(clazz->memberIdOffset);
	if (out_name) *out_name = it->first.data();
	if (out_name_len) *out_name_len = it->first.size();
	if (out_pos) *out_pos = pos;
	if (out_type_id) *out_type_id = memberIds[pos];
	if (out_nullable) {
		*out_nullable =
		    n->vm->data.allMemberNullable[clazz->memberIdOffset + pos] ? 1 : 0;
	}
	return 1;
}

/* ---- Availability, Reflection & Semantic APIs ---- */

int al_compiler_is_available_type(AutolangCompiler *compiler, const char *name) {
	return (compiler && name && compiler->compiler.isAvailableType(name)) ? 1 : 0;
}
int al_compiler_is_available_function(AutolangCompiler *compiler,
                                      const char *name) {
	return (compiler && name && compiler->compiler.isAvailableFunction(name))
	           ? 1
	           : 0;
}
int al_compiler_is_available_class(AutolangCompiler *compiler,
                                   const char *name) {
	return (compiler && name && compiler->compiler.isAvailableClass(name)) ? 1
	                                                                       : 0;
}
int al_compiler_is_available_global_variable(AutolangCompiler *compiler,
                                             const char *name) {
	return (compiler && name &&
	        compiler->compiler.isAvailableGlobalVariable(name))
	           ? 1
	           : 0;
}

char *al_compiler_get_libraries_json(AutolangCompiler *compiler) {
	if (!compiler) return dupString("[]");
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &lib : compiler->compiler.getLibraries()) {
		nlohmann::json j;
		j["name"] = lib.name;
		j["autoImport"] = lib.autoImport;
		j["loaded"] = lib.loaded;
		arr.push_back(j);
	}
	return dupString(arr.dump());
}

char *al_compiler_get_classes_json(AutolangCompiler *compiler) {
	if (!compiler) return dupString("[]");
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &c : compiler->compiler.getClasses()) {
		arr.push_back(classMetaToJson(c));
	}
	return dupString(arr.dump());
}

char *al_compiler_get_functions_json(AutolangCompiler *compiler) {
	if (!compiler) return dupString("[]");
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &f : compiler->compiler.getFunctions()) {
		arr.push_back(functionMetaToJson(f));
	}
	return dupString(arr.dump());
}

char *al_compiler_get_diagnostics_json(AutolangCompiler *compiler) {
	if (!compiler) return dupString("[]");
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &d : compiler->compiler.parserContext.diagnostics) {
		arr.push_back(diagnosticToJson(d));
	}
	return dupString(arr.dump());
}

void al_compiler_clear_diagnostics(AutolangCompiler *compiler) {
	if (!compiler) return;
	compiler->compiler.parserContext.diagnostics.clear();
}

char *al_compiler_get_exception_json(AutolangCompiler *compiler) {
	if (!compiler) return dupString("null");
	const auto &ex = compiler->compiler.getExceptionInfo();
	if (!ex.has_value()) {
		if (!compiler->compiler.hasException()) {
			return dupString("null");
		}
		nlohmann::json j;
		j["message"] = compiler->compiler.getException();
		j["stackTrace"] = nlohmann::json::array();
		return dupString(j.dump());
	}
	return dupString(exceptionToJson(*ex).dump());
}

char *al_compiler_check_script_json(AutolangCompiler *compiler,
                                    const char *code) {
	return al_compiler_check_script_with_path_json(compiler, "input.al", code);
}

char *al_compiler_check_script_with_path_json(AutolangCompiler *compiler,
                                              const char *path,
                                              const char *code) try {
	if (!compiler || !code) {
		return dupString("{\"ok\":false,\"diagnostics\":[]}");
	}
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	std::string virtualPath = (path && path[0] != '\0') ? path : "input.al";
	auto res = compiler->compiler.checkScript(code, virtualPath);
	nlohmann::json j;
	j["ok"] = res.ok;
	nlohmann::json diags = nlohmann::json::array();
	for (const auto &d : res.diagnostics) {
		diags.push_back(diagnosticToJson(d));
	}
	j["diagnostics"] = diags;
	return dupString(j.dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "{\"ok\":false,\"diagnostics\":[]}");
}

char *al_compiler_get_script_symbols_json(AutolangCompiler *compiler,
                                          const char *code) {
	return al_compiler_get_script_symbols_with_path_json(compiler, "input.al",
	                                                     code);
}

char *al_compiler_get_script_symbols_with_path_json(AutolangCompiler *compiler,
                                                    const char *path,
                                                    const char *code) try {
	if (!compiler || !code) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	std::string virtualPath = (path && path[0] != '\0') ? path : "input.al";
	auto syms = compiler->compiler.getScriptSymbols(code, virtualPath);
	if (!syms.has_value()) {
		return dupString("null");
	}
	nlohmann::json j;
	nlohmann::json classes = nlohmann::json::array();
	for (const auto &c : syms->classes) {
		classes.push_back(classMetaToJson(c));
	}
	nlohmann::json funcs = nlohmann::json::array();
	for (const auto &f : syms->functions) {
		funcs.push_back(functionMetaToJson(f));
	}
	nlohmann::json globals = nlohmann::json::array();
	for (const auto &g : syms->globals) {
		globals.push_back(varMetaToJson(g));
	}
	j["classes"] = classes;
	j["functions"] = funcs;
	j["globals"] = globals;
	return dupString(j.dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "null");
}

char *al_compiler_type_of_json(AutolangCompiler *compiler, const char *code,
                               uint32_t line, uint32_t col) try {
	if (!compiler || !code) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	auto t = compiler->compiler.typeOf(code, line, col);
	if (!t.has_value()) {
		return dupString("null");
	}
	return dupString(typeMetaToJson(*t).dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "null");
}

char *al_compiler_scope_at_json(AutolangCompiler *compiler, const char *code,
                                uint32_t line, uint32_t col) try {
	if (!compiler || !code) return dupString("[]");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &v : compiler->compiler.scopeAt(code, line, col)) {
		arr.push_back(varMetaToJson(v));
	}
	return dupString(arr.dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "[]");
}

char *al_compiler_analyze_json(AutolangCompiler *compiler, const char *path,
                               const char *code) try {
	if (!compiler || !code) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	std::string virtualPath = (path && path[0] != '\0') ? path : "input.al";
	auto snap = compiler->compiler.analyze(virtualPath, code);
	if (!snap) return dupString("null");
	return dupString(Autolang::LIJson::analysisSummaryToJson(*snap).dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "null");
}

char *al_compiler_analyze_project_json(AutolangCompiler *compiler,
                                       const char *entry_path,
                                       const char *files_json) try {
	if (!compiler || !entry_path || !files_json) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	ScopedCerrCapture cap(&compiler->buffer);
	std::map<std::string, std::string> files;
	try {
		auto j = nlohmann::json::parse(files_json);
		if (j.is_object()) {
			for (auto it = j.begin(); it != j.end(); ++it) {
				if (it.value().is_string()) {
					files[it.key()] = it.value().get<std::string>();
				}
			}
		}
	} catch (...) {
		return dupString("null");
	}
	auto snap = compiler->compiler.analyzeProject(entry_path, files);
	if (!snap) return dupString("null");
	return dupString(Autolang::LIJson::analysisSummaryToJson(*snap).dump());
} catch (const std::exception &e) {
	return analysisRefused(compiler, e, "null");
}

void al_compiler_dispose_analysis(AutolangCompiler *compiler) {
	if (!compiler) return;
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	if (compiler->compiler.lastAnalysis) {
		compiler->compiler.lastAnalysis->dispose();
		compiler->compiler.lastAnalysis.reset();
	}
}

char *al_compiler_get_type_at_position_json(AutolangCompiler *compiler,
                                            const char *file, uint32_t line,
                                            uint32_t col) {
	if (!compiler) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	auto t = compiler->compiler.getTypeAtPosition(file ? file : "", line, col);
	if (!t.has_value()) return dupString("null");
	return dupString(Autolang::LIJson::typeMetaToJson(*t).dump());
}

char *al_compiler_get_definition_at_position_json(AutolangCompiler *compiler,
                                                  const char *file,
                                                  uint32_t line, uint32_t col) {
	if (!compiler) return dupString("null");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	auto d = compiler->compiler.getDefinitionAtPosition(file ? file : "", line, col);
	if (!d.has_value()) return dupString("null");
	return dupString(Autolang::LIJson::symbolLocationToJson(*d).dump());
}

char *al_compiler_find_references_json(AutolangCompiler *compiler,
                                       const char *file, uint32_t line,
                                       uint32_t col, int include_declaration) {
	if (!compiler) return dupString("[]");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &ref : compiler->compiler.findReferences(file ? file : "", line, col, include_declaration != 0)) {
		arr.push_back(Autolang::LIJson::referenceToJson(ref));
	}
	return dupString(arr.dump());
}

char *al_compiler_prepare_rename_json(AutolangCompiler *compiler,
                                      const char *file, uint32_t line,
                                      uint32_t col) {
	if (!compiler) return dupString("{\"canRename\":false,\"reason\":\"null compiler\"}");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return dupString(Autolang::LIJson::prepareRenameToJson(compiler->compiler.prepareRename(file ? file : "", line, col)).dump());
}

char *al_compiler_get_rename_edits_json(AutolangCompiler *compiler,
                                        const char *file, uint32_t line,
                                        uint32_t col, const char *new_name) {
	if (!compiler || !new_name) return dupString("{\"ok\":false,\"edits\":[],\"reason\":\"invalid arguments\"}");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return dupString(Autolang::LIJson::renameResultToJson(compiler->compiler.getRenameEdits(file ? file : "", line, col, new_name)).dump());
}

char *al_compiler_get_completions_json(AutolangCompiler *compiler,
                                       const char *file, uint32_t line,
                                       uint32_t col) {
	if (!compiler) return dupString("[]");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &ci : compiler->compiler.getCompletions(file ? file : "", line, col)) {
		arr.push_back(Autolang::LIJson::completionItemToJson(ci));
	}
	return dupString(arr.dump());
}

char *al_compiler_get_signature_help_json(AutolangCompiler *compiler,
                                          const char *file, uint32_t line,
                                          uint32_t col) {
	if (!compiler) return dupString("{\"signatures\":[],\"activeSignature\":0,\"activeParameter\":0}");
	std::lock_guard<std::recursive_mutex> lock(g_autolangMutex);
	return dupString(Autolang::LIJson::signatureHelpToJson(compiler->compiler.getSignatureHelp(file ? file : "", line, col)).dump());
}

} // extern "C"
