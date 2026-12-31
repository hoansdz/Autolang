#ifndef REFLECTION_ENGINE_HPP
#define REFLECTION_ENGINE_HPP

#include "ReflectionMeta.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/ClassInfo.hpp"
#include "frontend/parser/FunctionInfo.hpp"
#include "frontend/parser/GenericData.hpp"
#include "frontend/parser/IntrinsicFunctions.hpp"
#include "frontend/parser/Parameter.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/FunctionFlags.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__PYBIND11__)
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
namespace py = pybind11;
#endif

namespace Autolang {

struct StreamSilencer {
	std::ostringstream dummy; // phải khai báo trước: hai trường dưới dùng nó khi khởi tạo
	std::streambuf *origCout;
	std::streambuf *origCerr;
	StreamSilencer()
	    : origCout(std::cout.rdbuf(dummy.rdbuf())),
	      origCerr(std::cerr.rdbuf(dummy.rdbuf())) {}
	~StreamSilencer() {
		std::cout.rdbuf(origCout);
		std::cerr.rdbuf(origCerr);
	}
};

// Tắt in lỗi trong phạm vi sống của đối tượng rồi trả lại lựa chọn cũ
struct SuppressErrorOutput {
	bool &flag;
	bool previous;
	explicit SuppressErrorOutput(ParserContext &context)
	    : flag(context.suppressErrorOutput), previous(flag) {
		flag = true;
	}
	~SuppressErrorOutput() { flag = previous; }
	SuppressErrorOutput(const SuppressErrorOutput &) = delete;
	SuppressErrorOutput &operator=(const SuppressErrorOutput &) = delete;
};

struct ScopeFunctionEntry {
	const char *name;
	const char *description;
	bool passAsArgument;
	bool returnsSelf;
};

static constexpr ScopeFunctionEntry SCOPE_FUNCTION_TABLE[] = {
	{"let", "Calls the specified function block with this value as its argument and returns its result.", true, false},
	{"also", "Calls the specified function block with this value as its argument and returns this value.", true, true},
	{"apply", "Calls the specified function block with this value as its receiver and returns this value.", false, true},
	{"run", "Calls the specified function block with this value as its receiver and returns its result.", false, false},
	{"takeIf", "Returns this value if it satisfies the given predicate or null if it doesn't.", true, true},
	{"takeUnless", "Returns this value if it does not satisfy the given predicate or null if it doesn't.", true, true},
};

struct NativeReflectionAdapter {
	using TypeResult = TypeMeta;
	using VarResult = VarMeta;
	using FunctionResult = FunctionMeta;
	using GenericResult = GenericMeta;
	using ClassResult = ClassMeta;
	using LibraryResult = LibraryMeta;
	using AliasResult = AliasMeta;
	using IntrinsicResult = IntrinsicMeta;
	using ScopeFunctionResult = ScopeFunctionMeta;
	using DiagnosticResult = Diagnostic;
	using CheckResultResult = CheckResult;
	using ScriptSymbolsResult = ScriptSymbols;
	using OptionalScriptSymbols = std::optional<ScriptSymbols>;
	using OptionalType = std::optional<TypeMeta>;
	using ListDiagnostic = std::vector<Diagnostic>;
	using ListType = std::vector<TypeResult>;
	using ListVar = std::vector<VarResult>;
	using ListFunction = std::vector<FunctionResult>;
	using ListGeneric = std::vector<GenericResult>;
	using ListClass = std::vector<ClassResult>;
	using ListLibrary = std::vector<LibraryResult>;
	using ListAlias = std::vector<AliasResult>;
	using ListIntrinsic = std::vector<IntrinsicResult>;
	using ListScopeFunction = std::vector<ScopeFunctionResult>;
	using ListString = std::vector<std::string>;
	using MapFunction = ankerl::unordered_dense::map<std::string, std::vector<FunctionMeta>>;
	using OptionalClass = std::optional<ClassMeta>;
	using OptionalFunction = std::optional<FunctionMeta>;

	template <typename ListT, typename ItemT>
	static void appendList(ListT &list, ItemT &&item) {
		list.push_back(std::forward<ItemT>(item));
	}

	template <typename ItemT>
	static void appendMap(MapFunction &map, const std::string &key, ItemT &&item) {
		map[key].push_back(std::forward<ItemT>(item));
	}

	static TypeMeta makeType(std::optional<uint32_t> classId, const std::string &name,
	                         bool nullable, bool isGeneric, ListType &&inputs) {
		TypeMeta tm;
		tm.classId = classId;
		tm.name = name;
		tm.nullable = nullable;
		tm.isGeneric = isGeneric;
		tm.inputs = std::move(inputs);
		return tm;
	}

	static VarMeta makeVar(const std::string &name, TypeMeta &&type,
	                       bool isStatic, bool isVal, bool isLateinit, bool hasDefault) {
		VarMeta vm;
		vm.name = name;
		vm.type = std::move(type);
		vm.isStatic = isStatic;
		vm.isVal = isVal;
		vm.isLateinit = isLateinit;
		vm.hasDefault = hasDefault;
		return vm;
	}

	static FunctionMeta makeFunction(uint32_t id, const std::string &name,
	                                 const std::string &library,
	                                 std::optional<uint32_t> ownerClassId,
	                                 bool isStatic, bool hasTrailingClosure,
	                                 bool isInfix, int infixPrecedence,
	                                 ListVar &&params,
	                                 TypeMeta &&returnType,
	                                 const std::string &description = std::string(),
	                                 ListGeneric &&generics = {}) {
		FunctionMeta fm;
		fm.id = id;
		fm.name = name;
		fm.library = library;
		fm.ownerClassId = ownerClassId;
		fm.isStatic = isStatic;
		fm.hasTrailingClosure = hasTrailingClosure;
		fm.isInfix = isInfix;
		fm.infixPrecedence = infixPrecedence;
		fm.params = std::move(params);
		fm.returnType = std::move(returnType);
		fm.description = description;
		fm.generics = std::move(generics);
		return fm;
	}

	static FunctionMeta makeFunction(uint32_t id, const std::string &name,
	                                 const std::string &library,
	                                 std::optional<uint32_t> ownerClassId,
	                                 bool isStatic, bool hasTrailingClosure,
	                                 ListVar &&params,
	                                 TypeMeta &&returnType) {
		return makeFunction(id, name, library, ownerClassId, isStatic, hasTrailingClosure,
		                    false, -1, std::move(params), std::move(returnType));
	}

	static GenericMeta makeGeneric(const std::string &name, bool mustBeExtends,
	                               std::optional<uint32_t> extendClassId) {
		GenericMeta gm;
		gm.name = name;
		gm.mustBeExtends = mustBeExtends;
		gm.extendClassId = extendClassId;
		return gm;
	}

	static ClassMeta makeClass(uint32_t classId, const std::string &name,
	                           const std::string &library,
	                           ListGeneric &&generics,
	                           ListVar &&properties,
	                           MapFunction &&functions,
	                           ListString &&enumEntries,
	                           const std::string &description = std::string()) {
		ClassMeta cm;
		cm.classId = classId;
		cm.name = name;
		cm.library = library;
		cm.generics = std::move(generics);
		cm.properties = std::move(properties);
		cm.functions = std::move(functions);
		cm.enumEntries = std::move(enumEntries);
		cm.description = description;
		return cm;
	}

	static LibraryMeta makeLibrary(const std::string &name, bool autoImport, bool loaded) {
		LibraryMeta lm;
		lm.name = name;
		lm.autoImport = autoImport;
		lm.loaded = loaded;
		return lm;
	}

	static AliasMeta makeAlias(const std::string &name, const std::string &target) {
		AliasMeta am;
		am.name = name;
		am.target = target;
		return am;
	}

	static IntrinsicMeta makeIntrinsic(const std::string &name,
	                                   const std::string &returnClass,
	                                   bool nullable,
	                                   bool elementFromArguments,
	                                   int minArgs,
	                                   int maxArgs) {
		IntrinsicMeta im;
		im.name = name;
		im.returnClass = returnClass;
		im.nullable = nullable;
		im.elementFromArguments = elementFromArguments;
		im.minArgs = minArgs;
		im.maxArgs = maxArgs;
		return im;
	}

	static ScopeFunctionMeta makeScopeFunction(const std::string &name,
	                                           const std::string &description,
	                                           bool passAsArgument,
	                                           bool returnsSelf) {
		return ScopeFunctionMeta{name, description, passAsArgument, returnsSelf};
	}

	static OptionalClass makeNullClass() {
		return std::nullopt;
	}

	static OptionalFunction makeNullFunction() {
		return std::nullopt;
	}

	static Diagnostic makeDiagnostic(const std::string &file, uint32_t line, uint32_t col,
	                                 uint32_t endLine, uint32_t endCol,
	                                 const std::string &severity,
	                                 const std::string &code,
	                                 const std::string &message,
	                                 const DiagnosticDetails &details = {}) {
		Diagnostic d;
		d.file = file;
		d.line = line;
		d.col = col;
		d.endLine = endLine;
		d.endCol = endCol;
		d.severity = severity;
		d.code = code;
		d.message = message;
		static_cast<DiagnosticDetails &>(d) = details;
		return d;
	}

	static CheckResult makeCheckResult(bool ok, ListDiagnostic &&diagnostics) {
		CheckResult cr;
		cr.ok = ok;
		cr.diagnostics = std::move(diagnostics);
		return cr;
	}

	static ScriptSymbols makeScriptSymbols(ListClass &&classes, ListFunction &&functions, ListVar &&globals) {
		ScriptSymbols ss;
		ss.classes = std::move(classes);
		ss.functions = std::move(functions);
		ss.globals = std::move(globals);
		return ss;
	}

	static OptionalScriptSymbols makeNullScriptSymbols() {
		return std::nullopt;
	}

	static OptionalType makeNullType() {
		return std::nullopt;
	}
};

#if defined(__PYBIND11__)
struct PyReflectionAdapter {
	using TypeResult = py::dict;
	using VarResult = py::dict;
	using FunctionResult = py::dict;
	using GenericResult = py::dict;
	using ClassResult = py::dict;
	using LibraryResult = py::dict;
	using AliasResult = py::dict;
	using IntrinsicResult = py::dict;
	using ScopeFunctionResult = py::dict;
	using DiagnosticResult = py::dict;
	using CheckResultResult = py::dict;
	using ScriptSymbolsResult = py::dict;
	using OptionalScriptSymbols = py::object;
	using OptionalType = py::object;
	using ListDiagnostic = py::list;
	using ListType = py::list;
	using ListVar = py::list;
	using ListFunction = py::list;
	using ListGeneric = py::list;
	using ListClass = py::list;
	using ListLibrary = py::list;
	using ListAlias = py::list;
	using ListIntrinsic = py::list;
	using ListScopeFunction = py::list;
	using ListString = py::list;
	using MapFunction = py::dict;
	using OptionalClass = py::object;
	using OptionalFunction = py::object;

	template <typename ItemT>
	static void appendList(py::list &list, ItemT &&item) {
		list.append(std::forward<ItemT>(item));
	}

	template <typename ItemT>
	static void appendMap(py::dict &dict, const std::string &key, ItemT &&item) {
		if (!dict.contains(key.c_str())) {
			dict[key.c_str()] = py::list();
		}
		dict[key.c_str()].cast<py::list>().append(std::forward<ItemT>(item));
	}

	static py::dict makeType(std::optional<uint32_t> classId, const std::string &name,
	                         bool nullable, bool isGeneric, ListType &&inputs) {
		py::dict d;
		if (classId.has_value()) {
			d["classId"] = *classId;
		} else {
			d["classId"] = py::none();
		}
		d["name"] = name;
		d["nullable"] = nullable;
		d["isGeneric"] = isGeneric;
		d["inputs"] = std::move(inputs);
		return d;
	}

	static py::dict makeVar(const std::string &name, TypeResult &&type,
	                        bool isStatic, bool isVal, bool isLateinit, bool hasDefault) {
		py::dict d;
		d["name"] = name;
		d["type"] = std::move(type);
		d["isStatic"] = isStatic;
		d["isVal"] = isVal;
		d["isLateinit"] = isLateinit;
		d["hasDefault"] = hasDefault;
		return d;
	}

	static py::dict makeFunction(uint32_t id, const std::string &name,
	                             const std::string &library,
	                             std::optional<uint32_t> ownerClassId,
	                             bool isStatic, bool hasTrailingClosure,
	                             bool isInfix, int infixPrecedence,
	                             ListVar &&params,
	                             TypeResult &&returnType,
	                             const std::string &description = std::string(),
	                             ListGeneric &&generics = py::list()) {
		py::dict d;
		d["id"] = id;
		d["name"] = name;
		d["library"] = library;
		if (ownerClassId.has_value()) {
			d["ownerClassId"] = *ownerClassId;
		} else {
			d["ownerClassId"] = py::none();
		}
		d["isStatic"] = isStatic;
		d["hasTrailingClosure"] = hasTrailingClosure;
		d["isInfix"] = isInfix;
		d["infixPrecedence"] = infixPrecedence;
		d["params"] = std::move(params);
		d["returnType"] = std::move(returnType);
		d["description"] = description;
		d["generics"] = std::move(generics);
		return d;
	}

	static py::dict makeFunction(uint32_t id, const std::string &name,
	                             const std::string &library,
	                             std::optional<uint32_t> ownerClassId,
	                             bool isStatic, bool hasTrailingClosure,
	                             ListVar &&params,
	                             TypeResult &&returnType) {
		return makeFunction(id, name, library, ownerClassId, isStatic, hasTrailingClosure,
		                    false, -1, std::move(params), std::move(returnType));
	}

	static py::dict makeGeneric(const std::string &name, bool mustBeExtends,
	                            std::optional<uint32_t> extendClassId) {
		py::dict d;
		d["name"] = name;
		d["mustBeExtends"] = mustBeExtends;
		if (extendClassId.has_value()) {
			d["extendClassId"] = *extendClassId;
		} else {
			d["extendClassId"] = py::none();
		}
		return d;
	}

	static py::dict makeClass(uint32_t classId, const std::string &name,
	                          const std::string &library,
	                          ListGeneric &&generics,
	                          ListVar &&properties,
	                          MapFunction &&functions,
	                          ListString &&enumEntries,
	                          const std::string &description = std::string()) {
		py::dict d;
		d["classId"] = classId;
		d["name"] = name;
		d["library"] = library;
		d["generics"] = std::move(generics);
		d["properties"] = std::move(properties);
		d["functions"] = std::move(functions);
		d["enumEntries"] = std::move(enumEntries);
		d["description"] = description;
		return d;
	}

	static py::dict makeLibrary(const std::string &name, bool autoImport, bool loaded) {
		py::dict d;
		d["name"] = name;
		d["autoImport"] = autoImport;
		d["loaded"] = loaded;
		return d;
	}

	static py::dict makeAlias(const std::string &name, const std::string &target) {
		py::dict d;
		d["name"] = name;
		d["target"] = target;
		return d;
	}

	static py::dict makeIntrinsic(const std::string &name,
	                              const std::string &returnClass,
	                              bool nullable,
	                              bool elementFromArguments,
	                              int minArgs,
	                              int maxArgs) {
		py::dict d;
		d["name"] = name;
		d["returnClass"] = returnClass;
		d["nullable"] = nullable;
		d["elementFromArguments"] = elementFromArguments;
		d["minArgs"] = minArgs;
		d["maxArgs"] = maxArgs;
		return d;
	}

	static py::dict makeScopeFunction(const std::string &name,
	                                  const std::string &description,
	                                  bool passAsArgument,
	                                  bool returnsSelf) {
		py::dict d;
		d["name"] = name;
		d["description"] = description;
		d["passAsArgument"] = passAsArgument;
		d["returnsSelf"] = returnsSelf;
		return d;
	}

	static OptionalClass makeNullClass() {
		return py::none();
	}

	static OptionalFunction makeNullFunction() {
		return py::none();
	}

	static py::dict makeDiagnostic(const std::string &file, uint32_t line, uint32_t col,
	                               uint32_t endLine, uint32_t endCol,
	                               const std::string &severity,
	                               const std::string &code,
	                               const std::string &message,
	                               const DiagnosticDetails &details = {}) {
		py::dict d;
		d["file"] = file;
		d["line"] = line;
		d["col"] = col;
		d["endLine"] = endLine;
		d["endCol"] = endCol;
		d["severity"] = severity;
		d["code"] = code;
		d["message"] = message;
		d["suggestions"] = details.suggestions;
		d["expectedType"] = details.expectedType;
		d["actualType"] = details.actualType;
		return d;
	}

	static py::dict makeCheckResult(bool ok, py::list &&diagnostics) {
		py::dict d;
		d["ok"] = ok;
		d["diagnostics"] = std::move(diagnostics);
		return d;
	}

	static py::dict makeScriptSymbols(py::list &&classes, py::list &&functions, py::list &&globals) {
		py::dict d;
		d["classes"] = std::move(classes);
		d["functions"] = std::move(functions);
		d["globals"] = std::move(globals);
		return d;
	}

	static OptionalScriptSymbols makeNullScriptSymbols() {
		return py::none();
	}

	static OptionalType makeNullType() {
		return py::none();
	}
};
#endif

class ReflectionEngine {
  public:
	static inline std::string resolveLibrary(const ACompiler &compiler, const char *path) {
		if (!path || path[0] == '\0') {
			return "";
		}
		if (compiler.mainSource && compiler.mainSource->path == path) {
			return "";
		}
		if (std::strcmp(path, "stdlib") == 0) {
			return "stdlib";
		}
		auto it = compiler.builtInLibrariesMap.find(path);
		if (it != compiler.builtInLibrariesMap.end()) {
			return path;
		}
		return "";
	}

	static inline std::string resolveClassLibrary(const ACompiler &compiler, ClassId cid) {
		if (cid < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[cid]) {
			ClassInfo *cInfo = compiler.parserContext.classInfo[cid];
			if (cInfo->mode) {
				return resolveLibrary(compiler, cInfo->mode->path.c_str());
			}
		}
		return "";
	}

	template <typename Adapter>
	static typename Adapter::TypeResult buildTypeMetaFromClassId(const ACompiler &compiler, ClassId cid, bool nullable = false) {
		typename Adapter::ListType inputs;
		if (cid == DefaultClass::voidClassId || cid == DefaultClass::nullClassId ||
		    cid >= compiler.vm.data.classes.size() || !compiler.vm.data.classes[cid]) {
			return Adapter::makeType(static_cast<uint32_t>(DefaultClass::voidClassId), "Void", false, false, std::move(inputs));
		}
		std::string name;
		std::optional<uint32_t> classId = cid;
		if (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid]) {
			AClass *clazz = compiler.vm.data.classes[cid];
			if (clazz->genericBaseClassId != 0 && clazz->genericBaseClassId != DefaultClass::nullClassId) {
				classId = clazz->genericBaseClassId;
			}
			name = clazz->getName(const_cast<CompiledProgram &>(compiler.vm.data));
			auto bracketPos = name.find('<');
			if (bracketPos != std::string::npos) {
				name = name.substr(0, bracketPos);
			}
			if (cid < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[cid]) {
				ClassInfo *cInfo = compiler.parserContext.classInfo[cid];
				if (!cInfo->genericTypeId.empty()) {
					for (auto *inCd : cInfo->genericTypeId) {
						Adapter::appendList(inputs, buildTypeMeta<Adapter>(compiler, inCd));
					}
				}
			}
			if (inputs.empty() && clazz->genericType.size > 0) {
				for (size_t i = 0; i < clazz->genericType.size; ++i) {
					ClassId subId = compiler.vm.data.allGenericType[clazz->genericType.offset + i];
					bool subNullable = (clazz->genericType.offset + i < compiler.vm.data.allGenericTypeNullable.size())
					                   ? compiler.vm.data.allGenericTypeNullable[clazz->genericType.offset + i]
					                   : false;
					Adapter::appendList(inputs, buildTypeMetaFromClassId<Adapter>(compiler, subId, subNullable));
				}
			}
		}
		return Adapter::makeType(classId, name, nullable, false, std::move(inputs));
	}

	template <typename Adapter>
	static typename Adapter::TypeResult buildTypeMeta(const ACompiler &compiler, ClassDeclaration *cd) {
		typename Adapter::ListType inputs;
		if (!cd) {
			return Adapter::makeType(static_cast<uint32_t>(DefaultClass::voidClassId), "Void",
			                         false, false, std::move(inputs));
		}

		bool isGeneric = cd->isGenericDeclaration;
		bool nullable = cd->nullable;
		std::string name;
		std::optional<uint32_t> classId = std::nullopt;
		std::optional<uint32_t> specializedClassId = std::nullopt;

		if (isGeneric && cd->classId.has_value() &&
		    *cd->classId != DefaultClass::nullClassId &&
		    *cd->classId != DefaultClass::voidClassId &&
		    *cd->classId < compiler.vm.data.classes.size() &&
		    compiler.vm.data.classes[*cd->classId]) {
			if (cd->inputClassId.empty()) {
				return buildTypeMetaFromClassId<Adapter>(compiler, *cd->classId, nullable);
			}
			isGeneric = false;
			specializedClassId = *cd->classId;
			classId = *cd->classId;
			AClass *clazz = compiler.vm.data.classes[*classId];
			if (clazz->genericBaseClassId != 0 && clazz->genericBaseClassId != DefaultClass::nullClassId) {
				classId = clazz->genericBaseClassId;
			}
			name = clazz->getName(const_cast<CompiledProgram &>(compiler.vm.data));
			auto bracketPos = name.find('<');
			if (bracketPos != std::string::npos) {
				name = name.substr(0, bracketPos);
			}
		} else if (isGeneric) {
			classId = std::nullopt;
			if (cd->baseClassLexerStringId != 0 &&
			    cd->baseClassLexerStringId != lexerIdsuper &&
			    cd->baseClassLexerStringId < compiler.parserContext.lexerString.size()) {
				name = std::string(compiler.parserContext.lexerString[cd->baseClassLexerStringId]);
			}
		} else {
			if (cd->classId.has_value()) {
				specializedClassId = *cd->classId;
				classId = *cd->classId;
				if (*classId < compiler.vm.data.classes.size() && compiler.vm.data.classes[*classId]) {
					AClass *clazz = compiler.vm.data.classes[*classId];
					if (clazz->genericBaseClassId != 0 && clazz->genericBaseClassId != DefaultClass::nullClassId) {
						classId = clazz->genericBaseClassId;
					}
					name = clazz->getName(const_cast<CompiledProgram &>(compiler.vm.data));
				}
			}
			if (name.empty() || name == "super") {
				if (cd->baseClassLexerStringId != 0 &&
				    cd->baseClassLexerStringId != lexerIdsuper &&
				    cd->baseClassLexerStringId < compiler.parserContext.lexerString.size()) {
					name = std::string(compiler.parserContext.lexerString[cd->baseClassLexerStringId]);
				}
			}
			if (!classId.has_value()) {
				auto itDef = compiler.parserContext.defaultClassMap.find(cd->baseClassLexerStringId);
				if (itDef != compiler.parserContext.defaultClassMap.end()) {
					classId = itDef->second;
				}
			}
			auto bracketPos = name.find('<');
			if (bracketPos != std::string::npos) {
				name = name.substr(0, bracketPos);
			}
		}

		for (auto *inCd : cd->inputClassId) {
			Adapter::appendList(inputs, buildTypeMeta<Adapter>(compiler, inCd));
		}

		if (inputs.empty() && specializedClassId.has_value()) {
			uint32_t spCid = *specializedClassId;
			if (spCid < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[spCid]) {
				ClassInfo *cInfo = compiler.parserContext.classInfo[spCid];
				if (!cInfo->genericTypeId.empty()) {
					for (auto *inCd : cInfo->genericTypeId) {
						Adapter::appendList(inputs, buildTypeMeta<Adapter>(compiler, inCd));
					}
				}
			}
			if (inputs.empty() && spCid < compiler.vm.data.classes.size() && compiler.vm.data.classes[spCid]) {
				AClass *clazz = compiler.vm.data.classes[spCid];
				if (clazz->genericType.size > 0) {
					for (size_t i = 0; i < clazz->genericType.size; ++i) {
						ClassId subId = compiler.vm.data.allGenericType[clazz->genericType.offset + i];
						bool subNullable = (clazz->genericType.offset + i < compiler.vm.data.allGenericTypeNullable.size())
						                   ? compiler.vm.data.allGenericTypeNullable[clazz->genericType.offset + i]
						                   : false;
						Adapter::appendList(inputs, buildTypeMetaFromClassId<Adapter>(compiler, subId, subNullable));
					}
				}
			}
		}

		return Adapter::makeType(classId, name, nullable, isGeneric, std::move(inputs));
	}

	template <typename Adapter>
	static typename Adapter::FunctionResult
	buildFunctionMeta(const ACompiler &compiler, uint32_t fid,
	                  std::optional<uint32_t> ownerClassIdOpt,
	                  const std::string &nameOverride) {
		std::string name = nameOverride;
		Function *func = (fid < compiler.vm.data.functions.size()) ? compiler.vm.data.functions[fid] : nullptr;
		FunctionInfo *fInfo = (fid < compiler.parserContext.functionInfo.size()) ? compiler.parserContext.functionInfo[fid] : nullptr;

		if (name.empty()) {
			if (func) {
				name = compiler.vm.data.stringArena.get(func->nameStringOffset);
			} else if (fInfo && fInfo->tokenIndex < compiler.parserContext.tokens.size()) {
				name = std::string(compiler.parserContext.lexerString[compiler.parserContext.tokens[fInfo->tokenIndex].indexData]);
			}
		}

		std::string library;
		if (func && func->path) {
			library = resolveLibrary(compiler, func->path);
		} else if (fInfo && fInfo->clazz && fInfo->clazz->id < compiler.parserContext.classInfo.size() &&
		           compiler.parserContext.classInfo[fInfo->clazz->id] &&
		           compiler.parserContext.classInfo[fInfo->clazz->id]->mode) {
			library = resolveLibrary(compiler, compiler.parserContext.classInfo[fInfo->clazz->id]->mode->path.c_str());
		}

		std::optional<uint32_t> ownerClassId = ownerClassIdOpt;
		if (!ownerClassId.has_value()) {
			if (fInfo && fInfo->clazz) {
				ownerClassId = fInfo->clazz->id;
			}
		}

		bool isStatic = false;
		if (ownerClassId.has_value()) {
			if (func && (func->functionFlags & FunctionFlags::FUNC_IS_STATIC)) {
				isStatic = true;
			} else if (*ownerClassId < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[*ownerClassId]) {
				ClassInfo *cInfo = compiler.parserContext.classInfo[*ownerClassId];
				auto itStr = compiler.parserContext.lexerStringMap.find(name);
				if (itStr != compiler.parserContext.lexerStringMap.end()) {
					if (cInfo->staticFunc.find(itStr->second) != cInfo->staticFunc.end()) {
						isStatic = true;
					}
				}
			}
		}

		bool hasTrailingClosure = compiler.isFunctionTrailingClosure(fid);

		typename Adapter::ListVar params;
		size_t paramCount = 0;
		if (fInfo && fInfo->parameter) {
			size_t startIndex = 0;
			if (!isStatic && ownerClassId.has_value() && !fInfo->parameter->parameters.empty()) {
				DeclarationNode *firstParam = fInfo->parameter->parameters[0];
				if (firstParam && (firstParam->name == "this" || firstParam->baseName == lexerIdthis)) {
					startIndex = 1;
				}
			}
			for (size_t i = startIndex; i < fInfo->parameter->parameters.size(); ++i) {
				DeclarationNode *pNode = fInfo->parameter->parameters[i];
				if (!pNode) continue;
				paramCount++;
				std::string pName;
				if (!pNode->name.empty()) {
					pName = std::string(pNode->name);
				} else if (pNode->baseName < compiler.parserContext.lexerString.size()) {
					pName = std::string(compiler.parserContext.lexerString[pNode->baseName]);
				}
				auto pType = buildTypeMeta<Adapter>(compiler, pNode->classDeclaration);
				bool hasDef = (i >= fInfo->parameter->defaultValuePos);
				Adapter::appendList(params, Adapter::makeVar(pName, std::move(pType), false, pNode->isVal, false, hasDef));
			}
		} else if (func) {
			size_t startIndex = (!isStatic && ownerClassId.has_value() && func->argSize > 0) ? 1 : 0;
			for (size_t i = startIndex; i < func->argSize; ++i) {
				paramCount++;
				ClassId argCid = func->args ? func->args[i] : DefaultClass::voidClassId;
				std::string argName = "arg" + std::to_string(i - startIndex);
				std::string typeName;
				if (argCid < compiler.vm.data.classes.size() && compiler.vm.data.classes[argCid]) {
					typeName = compiler.vm.data.classes[argCid]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
				}
				typename Adapter::ListType inps;
				auto pType = Adapter::makeType(argCid, typeName, false, false, std::move(inps));
				Adapter::appendList(params, Adapter::makeVar(argName, std::move(pType), false, true, false, false));
			}
		}

		typename Adapter::ListGeneric generics;
		if (fInfo && fInfo->genericData) {
			for (auto *genDecl : fInfo->genericData->genericDeclarations) {
				if (!genDecl) continue;
				std::string gName;
				if (genDecl->nameId < compiler.parserContext.lexerString.size()) {
					gName = std::string(compiler.parserContext.lexerString[genDecl->nameId]);
				}
				bool mustExtends = genDecl->condition.has_value();
				std::optional<uint32_t> extClassId = std::nullopt;
				if (mustExtends && genDecl->condition->classDeclaration) {
					if (genDecl->condition->classDeclaration->classId) {
						extClassId = *genDecl->condition->classDeclaration->classId;
					} else {
						auto itDef = compiler.parserContext.defaultClassMap.find(
						    genDecl->condition->classDeclaration->baseClassLexerStringId);
						if (itDef != compiler.parserContext.defaultClassMap.end()) {
							extClassId = itDef->second;
						}
					}
				}
				Adapter::appendList(generics, Adapter::makeGeneric(gName, mustExtends, extClassId));
			}
		}

		typename Adapter::TypeResult returnType;
		if (fInfo && fInfo->returnClass) {
			returnType = buildTypeMeta<Adapter>(compiler, fInfo->returnClass);
		} else if (fInfo && fInfo->inferenceNode && fInfo->inferenceNode->value) {
			if (fInfo->inferenceNode->value->classDeclaration) {
				returnType = buildTypeMeta<Adapter>(compiler, fInfo->inferenceNode->value->classDeclaration);
			} else if (fInfo->inferenceNode->value->classId != DefaultClass::voidClassId &&
			           fInfo->inferenceNode->value->classId < compiler.vm.data.classes.size() &&
			           compiler.vm.data.classes[fInfo->inferenceNode->value->classId]) {
				std::string retName = compiler.vm.data.classes[fInfo->inferenceNode->value->classId]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
				typename Adapter::ListType inps;
				returnType = Adapter::makeType(fInfo->inferenceNode->value->classId, retName, fInfo->inferenceNode->value->isNullable(), false, std::move(inps));
			} else {
				typename Adapter::ListType inps;
				returnType = Adapter::makeType(static_cast<uint32_t>(DefaultClass::voidClassId), "Void", false, false, std::move(inps));
			}
		} else if (func) {
			std::string retName;
			if (func->returnId < compiler.vm.data.classes.size() && compiler.vm.data.classes[func->returnId]) {
				retName = compiler.vm.data.classes[func->returnId]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
			}
			typename Adapter::ListType inps;
			returnType = Adapter::makeType(func->returnId, retName, false, false, std::move(inps));
		} else {
			typename Adapter::ListType inps;
			returnType = Adapter::makeType(static_cast<uint32_t>(DefaultClass::voidClassId), "Void", false, false, std::move(inps));
		}

		bool isInfix = false;
		int infixPrecedence = -1;
		if (!isStatic && ownerClassId.has_value() && paramCount == 1) {
			if (compiler.parserContext.isInfixFunctionName(name)) {
				isInfix = true;
				infixPrecedence = compiler.parserContext.getInfixPrecedence(name);
			}
		}

		return Adapter::makeFunction(fid, name, library, ownerClassId, isStatic,
		                             hasTrailingClosure, isInfix, infixPrecedence,
		                             std::move(params), std::move(returnType),
		                             fInfo ? fInfo->description : std::string(),
		                             std::move(generics));
	}

	template <typename Adapter>
	static typename Adapter::ClassResult buildClassMeta(const ACompiler &compiler, uint32_t cid) {
		std::string name;
		if (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid]) {
			name = compiler.vm.data.classes[cid]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
		}

		std::string library = resolveClassLibrary(compiler, cid);

		typename Adapter::ListGeneric generics;
		typename Adapter::ListVar properties;
		typename Adapter::MapFunction functions;
		typename Adapter::ListString enumEntries;

		ClassInfo *cInfo = (cid < compiler.parserContext.classInfo.size()) ? compiler.parserContext.classInfo[cid] : nullptr;
		if (cInfo) {
			if (cInfo->genericData) {
				for (auto *genDecl : cInfo->genericData->genericDeclarations) {
					if (!genDecl) continue;
					std::string gName;
					if (genDecl->nameId < compiler.parserContext.lexerString.size()) {
						gName = std::string(compiler.parserContext.lexerString[genDecl->nameId]);
					}
					bool mustExtends = genDecl->condition.has_value();
					std::optional<uint32_t> extClassId = std::nullopt;
					if (mustExtends && genDecl->condition->classDeclaration) {
						if (genDecl->condition->classDeclaration->classId) {
							extClassId = *genDecl->condition->classDeclaration->classId;
						} else {
							auto itDef = compiler.parserContext.defaultClassMap.find(
							    genDecl->condition->classDeclaration->baseClassLexerStringId);
							if (itDef != compiler.parserContext.defaultClassMap.end()) {
								extClassId = itDef->second;
							}
						}
					}
					Adapter::appendList(generics, Adapter::makeGeneric(gName, mustExtends, extClassId));
				}
			}

			std::unordered_set<std::string> seenProps;
			for (auto *decl : cInfo->member) {
				if (!decl) continue;
				std::string propName;
				if (!decl->name.empty()) {
					propName = std::string(decl->name);
				} else if (decl->baseName < compiler.parserContext.lexerString.size()) {
					propName = std::string(compiler.parserContext.lexerString[decl->baseName]);
				}
				auto dotPos = propName.find_last_of('.');
				if (dotPos != std::string::npos) {
					propName = propName.substr(dotPos + 1);
				}
				if (seenProps.insert(propName).second) {
					auto propType = buildTypeMeta<Adapter>(compiler, decl->classDeclaration);
					Adapter::appendList(properties, Adapter::makeVar(propName, std::move(propType), false,
					                                                decl->isVal, decl->isLateInit, false));
				}
			}

			for (const auto &[nameId, decl] : cInfo->staticMember) {
				if (!decl) continue;
				std::string propName;
				if (!decl->name.empty()) {
					propName = std::string(decl->name);
				} else if (decl->baseName < compiler.parserContext.lexerString.size()) {
					propName = std::string(compiler.parserContext.lexerString[decl->baseName]);
				}
				auto dotPos = propName.find_last_of('.');
				if (dotPos != std::string::npos) {
					propName = propName.substr(dotPos + 1);
				}
				if (seenProps.insert(propName).second) {
					auto propType = buildTypeMeta<Adapter>(compiler, decl->classDeclaration);
					Adapter::appendList(properties, Adapter::makeVar(propName, std::move(propType), true,
					                                                decl->isVal, decl->isLateInit, false));
				}
			}

			std::unordered_set<FunctionId> seenFuncs;

			for (const auto &[nameId, fids] : cInfo->allFunction) {
				std::string fName;
				if (nameId < compiler.parserContext.lexerString.size()) {
					fName = std::string(compiler.parserContext.lexerString[nameId]);
				}
				if (fName.empty()) continue;

				for (auto fid : fids) {
					if (seenFuncs.insert(fid).second) {
						Adapter::appendMap(functions, fName, buildFunctionMeta<Adapter>(compiler, fid, cid, fName));
					}
				}
			}

			for (const auto &[nameId, nodes] : cInfo->genericFunctionMap) {
				std::string fName;
				if (nameId < compiler.parserContext.lexerString.size()) {
					fName = std::string(compiler.parserContext.lexerString[nameId]);
				}
				if (fName.empty()) continue;

				for (auto *cNode : nodes) {
					if (!cNode) continue;
					if (seenFuncs.insert(cNode->id).second) {
						Adapter::appendMap(functions, fName, buildFunctionMeta<Adapter>(compiler, cNode->id, cid, fName));
					}
				}
			}

			for (const auto &[nameId, constNode] : cInfo->constValue) {
				if (nameId < compiler.parserContext.lexerString.size()) {
					Adapter::appendList(enumEntries, std::string(compiler.parserContext.lexerString[nameId]));
				}
			}
		}

		return Adapter::makeClass(cid, name, library, std::move(generics),
		                          std::move(properties), std::move(functions), std::move(enumEntries),
		                          cInfo ? cInfo->description : std::string());
	}

	template <typename Adapter>
	static typename Adapter::ListLibrary getLibraries(const ACompiler &compiler) {
		typename Adapter::ListLibrary result;
		for (const auto &lib : compiler.builtInLibraries) {
			if (!lib) continue;
			bool autoImport = (compiler.autoImportMap.find(lib->path) != compiler.autoImportMap.end());
			bool loaded = (compiler.parserContext.importMap.find(lib->path) != compiler.parserContext.importMap.end());
			Adapter::appendList(result, Adapter::makeLibrary(lib->path, autoImport, loaded));
		}
		return result;
	}

	template <typename Adapter>
	static typename Adapter::ListClass getClasses(const ACompiler &compiler) {
		if (!compiler.loadedBuiltIn) {
			const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
		}

		typename Adapter::ListClass result;
		std::unordered_set<ClassId> seen;

		for (const auto &[nameId, cid] : compiler.parserContext.defaultClassMap) {
			if (cid >= compiler.vm.data.classes.size() || !compiler.vm.data.classes[cid]) {
				continue;
			}
			std::string className = compiler.vm.data.classes[cid]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
			if (className.find('<') != std::string::npos) {
				continue;
			}
			if (seen.insert(cid).second) {
				Adapter::appendList(result, buildClassMeta<Adapter>(compiler, cid));
			}
		}

		return result;
	}

	template <typename Adapter>
	static typename Adapter::OptionalClass getClass(const ACompiler &compiler, uint32_t classId) {
		if (!compiler.loadedBuiltIn) {
			const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
		}

		if (classId >= compiler.vm.data.classes.size() || !compiler.vm.data.classes[classId]) {
			return Adapter::makeNullClass();
		}

		std::string className = compiler.vm.data.classes[classId]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
		if (className.find('<') != std::string::npos) {
			return Adapter::makeNullClass();
		}

		return buildClassMeta<Adapter>(compiler, classId);
	}

	template <typename Adapter>
	static typename Adapter::ListFunction getFunctions(const ACompiler &compiler) {
		if (!compiler.loadedBuiltIn) {
			const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
		}

		typename Adapter::ListFunction result;
		std::unordered_set<FunctionId> seen;

		for (const auto &[nameId, fids] : compiler.parserContext.globalFunction) {
			std::string fName;
			if (nameId < compiler.parserContext.lexerString.size()) {
				fName = std::string(compiler.parserContext.lexerString[nameId]);
			}
			if (fName.empty() || fName[0] == '.') continue;

			for (auto fid : fids) {
				if (seen.insert(fid).second) {
					Adapter::appendList(result, buildFunctionMeta<Adapter>(compiler, fid, std::nullopt, fName));
				}
			}
		}

		for (const auto &[nameId, nodes] : compiler.parserContext.genericFunctionMap) {
			std::string fName;
			if (nameId < compiler.parserContext.lexerString.size()) {
				fName = std::string(compiler.parserContext.lexerString[nameId]);
			}
			if (fName.empty() || fName[0] == '.') continue;

			for (auto *cNode : nodes) {
				if (!cNode) continue;
				if (seen.insert(cNode->id).second) {
					Adapter::appendList(result, buildFunctionMeta<Adapter>(compiler, cNode->id, std::nullopt, fName));
				}
			}
		}

		return result;
	}

	template <typename Adapter>
	static typename Adapter::OptionalFunction getFunction(const ACompiler &compiler, uint32_t funcId) {
		if (!compiler.loadedBuiltIn) {
			const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
		}

		if (funcId >= compiler.vm.data.functions.size() || !compiler.vm.data.functions[funcId]) {
			return Adapter::makeNullFunction();
		}

		return buildFunctionMeta<Adapter>(compiler, funcId, std::nullopt, "");
	}

	template <typename Adapter>
	static typename Adapter::ListAlias getAliases(const ACompiler &compiler) {
		if (!compiler.loadedBuiltIn) {
			const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
		}

		typename Adapter::ListAlias result;
		std::unordered_set<std::string> seen;

		for (const auto &[aliasName, cid] : compiler.parserContext.classAliasMap) {
			std::string nameStr(aliasName);
			if (seen.insert(nameStr).second) {
				std::string target;
				if (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid]) {
					target = compiler.vm.data.classes[cid]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
				}
				Adapter::appendList(result, Adapter::makeAlias(nameStr, target));
			}
		}

		for (const auto &[nameId, typealiasData] : compiler.parserContext.typealiasMap) {
			if (nameId < compiler.parserContext.lexerString.size()) {
				std::string nameStr(compiler.parserContext.lexerString[nameId]);
				if (seen.insert(nameStr).second) {
					std::string target;
					if (typealiasData && typealiasData->classDeclaration) {
						target = typealiasData->classDeclaration->template getName<true>(
						    const_cast<CompiledProgram &>(compiler.vm.data),
						    const_cast<ParserContext &>(compiler.parserContext));
					}
					Adapter::appendList(result, Adapter::makeAlias(nameStr, target));
				}
			}
		}

		return result;
	}

	template <typename Adapter>
	static typename Adapter::ListIntrinsic getIntrinsicFunctions(const ACompiler &compiler) {
		(void)compiler;
		typename Adapter::ListIntrinsic result;
		for (const auto &entry : INTRINSIC_FUNCTION_TABLE) {
			Adapter::appendList(
			    result,
			    Adapter::makeIntrinsic(
			        std::string(entry.name),
			        std::string(entry.returnClass),
			        entry.nullable,
			        entry.elementFromArguments,
			        entry.minArgs,
			        entry.maxArgs));
		}
		return result;
	}

	template <typename Adapter>
	static typename Adapter::ListScopeFunction getScopeFunctions(const ACompiler &compiler) {
		(void)compiler;
		typename Adapter::ListScopeFunction result;
		for (const auto &entry : SCOPE_FUNCTION_TABLE) {
			Adapter::appendList(
			    result,
			    Adapter::makeScopeFunction(
			        std::string(entry.name),
			        std::string(entry.description),
			        entry.passAsArgument,
			        entry.returnsSelf));
		}
		return result;
	}

	static void collectExprRecursive(ACompiler &compiler, ExprNode *node, std::vector<HasClassIdNode *> &out,
	                                 std::unordered_set<ExprNode *> &visited) {
		if (!node || !visited.insert(node).second) {
			return;
		}

		switch (node->kind) {
			case NodeType::BLOCK:
			case NodeType::SKIP:
			case NodeType::CREATE_CLASS:
			case NodeType::CREATE_FUNC:
			case NodeType::CREATE_CONSTRUCTOR:
			case NodeType::WHILE:
			case NodeType::FOR:
			case NodeType::RET:
			case NodeType::THROW:
			case NodeType::SET:
			case NodeType::DESTRUCTURE:
			case NodeType::CLASS_ACCESS:
			case NodeType::GENERIC_DECLARATION:
				break;
			default: {
				auto *hc = static_cast<HasClassIdNode *>(node);
				if (hc) {
					out.push_back(hc);
				}
				break;
			}
		}

		switch (node->kind) {
			case NodeType::BLOCK: {
				auto *b = static_cast<BlockNode *>(node);
				for (auto *child : b->nodes) {
					collectExprRecursive(compiler, child, out, visited);
				}
				break;
			}
			case NodeType::CALL: {
				auto *c = static_cast<CallNode *>(node);
				if (c->caller) collectExprRecursive(compiler, c->caller, out, visited);
				if (c->funcObject) collectExprRecursive(compiler, c->funcObject, out, visited);
				for (auto *arg : c->arguments) {
					collectExprRecursive(compiler, arg, out, visited);
				}
				break;
			}
			case NodeType::BINARY: {
				auto *bn = static_cast<BinaryNode *>(node);
				if (bn->left) collectExprRecursive(compiler, bn->left, out, visited);
				if (bn->right) collectExprRecursive(compiler, bn->right, out, visited);
				break;
			}
			case NodeType::UNARY: {
				auto *un = static_cast<UnaryNode *>(node);
				if (un->value) collectExprRecursive(compiler, un->value, out, visited);
				break;
			}
			case NodeType::GET_PROP: {
				auto *gp = static_cast<GetPropNode *>(node);
				if (gp->caller) collectExprRecursive(compiler, gp->caller, out, visited);
				break;
			}
			case NodeType::OPTIONAL_ACCESS: {
				auto *oa = static_cast<OptionalAccessNode *>(node);
				if (oa->value) collectExprRecursive(compiler, oa->value, out, visited);
				break;
			}
			case NodeType::NULL_COALESCING: {
				auto *nc = static_cast<NullCoalescingNode *>(node);
				if (nc->left) collectExprRecursive(compiler, nc->left, out, visited);
				if (nc->right) collectExprRecursive(compiler, nc->right, out, visited);
				break;
			}
			case NodeType::SET: {
				auto *sn = static_cast<SetNode *>(node);
				if (sn->detach) collectExprRecursive(compiler, sn->detach, out, visited);
				if (sn->value) collectExprRecursive(compiler, sn->value, out, visited);
				break;
			}
			case NodeType::IF: {
				auto *ifn = static_cast<IfNode *>(node);
				if (ifn->condition) collectExprRecursive(compiler, ifn->condition, out, visited);
				collectExprRecursive(compiler, &ifn->ifTrue, out, visited);
				if (ifn->ifFalse) collectExprRecursive(compiler, ifn->ifFalse, out, visited);
				break;
			}
			case NodeType::WHEN: {
				auto *wn = static_cast<WhenNode *>(node);
				if (wn->value) collectExprRecursive(compiler, wn->value, out, visited);
				if (wn->ifNode) collectExprRecursive(compiler, wn->ifNode, out, visited);
				break;
			}
			case NodeType::WHILE: {
				auto *wn = static_cast<WhileNode *>(node);
				if (wn->condition) collectExprRecursive(compiler, wn->condition, out, visited);
				collectExprRecursive(compiler, &wn->body, out, visited);
				break;
			}
			case NodeType::FOR: {
				auto *fn = static_cast<ForNode *>(node);
				if (fn->detach) collectExprRecursive(compiler, fn->detach, out, visited);
				if (fn->detachValue) collectExprRecursive(compiler, fn->detachValue, out, visited);
				for (auto *target : fn->destructureTargets) {
					if (target) collectExprRecursive(compiler, target, out, visited);
				}
				if (fn->data) collectExprRecursive(compiler, fn->data, out, visited);
				collectExprRecursive(compiler, &fn->body, out, visited);
				break;
			}
			case NodeType::RET: {
				auto *rn = static_cast<ReturnNode *>(node);
				if (rn->value) collectExprRecursive(compiler, rn->value, out, visited);
				break;
			}
			case NodeType::THROW: {
				auto *tn = static_cast<ThrowNode *>(node);
				if (tn->value) collectExprRecursive(compiler, tn->value, out, visited);
				break;
			}
			case NodeType::TRY_CATCH: {
				auto *tcn = static_cast<TryCatchNode *>(node);
				collectExprRecursive(compiler, &tcn->body, out, visited);
				collectExprRecursive(compiler, &tcn->catchBody, out, visited);
				collectExprRecursive(compiler, &tcn->finallyBody, out, visited);
				for (auto &clause : tcn->catchClauses) {
					if (clause.exceptionDeclaration) {
						collectExprRecursive(compiler, clause.exceptionDeclaration, out, visited);
					}
					collectExprRecursive(compiler, &clause.body, out, visited);
				}
				break;
			}
			case NodeType::CAST: {
				auto *cn = static_cast<CastNode *>(node);
				if (cn->value) collectExprRecursive(compiler, cn->value, out, visited);
				break;
			}
			case NodeType::RUNTIME_CAST: {
				auto *rcn = static_cast<RuntimeCastNode *>(node);
				if (rcn->value) collectExprRecursive(compiler, rcn->value, out, visited);
				break;
			}
			case NodeType::RANGE: {
				auto *rn = static_cast<RangeNode *>(node);
				if (rn->from) collectExprRecursive(compiler, rn->from, out, visited);
				if (rn->to) collectExprRecursive(compiler, rn->to, out, visited);
				break;
			}
			case NodeType::GET_POINTER: {
				auto *gp = static_cast<GetPointerNode *>(node);
				if (gp->value) collectExprRecursive(compiler, gp->value, out, visited);
				break;
			}
			case NodeType::FUNCTION_ACCESS: {
				auto *fan = static_cast<FunctionAccessNode *>(node);
				if (fan->caller) collectExprRecursive(compiler, fan->caller, out, visited);
				if (fan->object) collectExprRecursive(compiler, fan->object, out, visited);
				break;
			}
			case NodeType::CREATE_ARRAY: {
				auto *can = static_cast<CreateArrayNode *>(node);
				for (auto *val : can->values) collectExprRecursive(compiler, val, out, visited);
				break;
			}
			case NodeType::CREATE_SET: {
				auto *csn = static_cast<CreateSetNode *>(node);
				for (auto *val : csn->values) collectExprRecursive(compiler, val, out, visited);
				break;
			}
			case NodeType::CREATE_MAP: {
				auto *cmn = static_cast<CreateMapNode *>(node);
				for (auto &pair : cmn->values) {
					collectExprRecursive(compiler, pair.first, out, visited);
					collectExprRecursive(compiler, pair.second, out, visited);
				}
				break;
			}
			case NodeType::PAIR: {
				auto *pn = static_cast<PairNode *>(node);
				if (pn->first) collectExprRecursive(compiler, pn->first, out, visited);
				if (pn->second) collectExprRecursive(compiler, pn->second, out, visited);
				break;
			}
			case NodeType::DESTRUCTURE: {
				auto *dn = static_cast<DestructureNode *>(node);
				for (auto *target : dn->targets) {
					if (target) collectExprRecursive(compiler, target, out, visited);
				}
				if (dn->sourceExpr) collectExprRecursive(compiler, dn->sourceExpr, out, visited);
				collectExprRecursive(compiler, &dn->innerBlock, out, visited);
				break;
			}
			case NodeType::CREATE_CLOSURE: {
				auto *ccn = static_cast<CreateClosureNode *>(node);
				if (ccn->parameter) {
					for (auto *param : ccn->parameter->parameters) {
						if (param) collectExprRecursive(compiler, param, out, visited);
					}
				}
				collectExprRecursive(compiler, &ccn->body, out, visited);
				if (ccn->funcId.has_value() &&
				    *ccn->funcId < compiler.parserContext.functionInfo.size() &&
				    compiler.parserContext.functionInfo[*ccn->funcId]) {
					collectExprRecursive(compiler, &compiler.parserContext.functionInfo[*ccn->funcId]->body, out, visited);
				}
				break;
			}
			case NodeType::CREATE_FUNC: {
				auto *cfn = static_cast<CreateFuncNode *>(node);
				if (cfn->parameter) {
					for (auto *param : cfn->parameter->parameters) {
						if (param) collectExprRecursive(compiler, param, out, visited);
					}
				}
				if (cfn->id < compiler.parserContext.functionInfo.size() &&
				    compiler.parserContext.functionInfo[cfn->id]) {
					collectExprRecursive(compiler, &compiler.parserContext.functionInfo[cfn->id]->body, out, visited);
				}
				break;
			}
			case NodeType::CREATE_CONSTRUCTOR: {
				auto *ccn = static_cast<CreateConstructorNode *>(node);
				if (ccn->parameter) {
					for (auto *param : ccn->parameter->parameters) {
						if (param) collectExprRecursive(compiler, param, out, visited);
					}
				}
				collectExprRecursive(compiler, &ccn->body, out, visited);
				break;
			}
			case NodeType::CREATE_CLASS: {
				auto *ccn = static_cast<CreateClassNode *>(node);
				collectExprRecursive(compiler, &ccn->body, out, visited);
				break;
			}
			default:
				break;
		}
	}

	static void collectAllExpressions(ACompiler &compiler, std::vector<HasClassIdNode *> &out) {
		std::unordered_set<ExprNode *> visited;

		// 1. Main function body (top-level script statements)
		if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
			auto *mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
			if (mainInfo) {
				collectExprRecursive(compiler, &mainInfo->body, out, visited);
			}
		}

		// 2. Script functions
		const size_t startNewFuncs = compiler.getBaselineNewFunctionsCount();
		for (size_t i = startNewFuncs; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fNode = compiler.parserContext.newFunctions[i];
			if (!fNode) continue;
			if (fNode->mode && compiler.mainSource && fNode->mode != compiler.mainSource) continue;
			FunctionId fid = fNode->id;
			if (fid < compiler.parserContext.functionInfo.size() && compiler.parserContext.functionInfo[fid]) {
				auto *fInfo = compiler.parserContext.functionInfo[fid];
				if (fInfo->parameter) {
					for (auto *param : fInfo->parameter->parameters) {
						if (param) collectExprRecursive(compiler, param, out, visited);
					}
				}
				collectExprRecursive(compiler, &fInfo->body, out, visited);
			}
		}

		// 3. Script classes
		const size_t startNewClasses = compiler.getBaselineNewClassesCount();
		for (size_t i = startNewClasses; i < compiler.parserContext.newClasses.getSize(); ++i) {
			auto *cNode = compiler.parserContext.newClasses[i];
			if (!cNode) continue;
			if (cNode->mode && compiler.mainSource && cNode->mode != compiler.mainSource) continue;
			collectExprRecursive(compiler, &cNode->body, out, visited);
		}

		// 4. Static nodes
		for (auto *sNode : compiler.parserContext.staticNode) {
			if (!sNode) continue;
			if (sNode->mode && compiler.mainSource && sNode->mode != compiler.mainSource) continue;
			collectExprRecursive(compiler, sNode, out, visited);
		}

		// 5. Declarations
		auto collectDecl = [&](DeclarationNode *decl) {
			if (!decl || decl->line == 0 || decl->col == 0 || decl->endCol == 0) return;
			if (decl->baseName == lexerIdthis) return;
			if (!decl->name.empty() && decl->name[0] == '.') return;
			if (compiler.mainSource && decl->mode != compiler.mainSource) return;
			if (visited.insert(decl).second) {
				out.push_back(decl);
			}
		};
		for (size_t i = 0; i < compiler.parserContext.declarationNodePool.getSize(); ++i) {
			collectDecl(compiler.parserContext.declarationNodePool[i]);
		}
	}

	// Phân tích code để hỏi thông tin. Lỗi nằm trong trạng thái của compiler;
	// lần gọi sau tự làm mới.
	static void analyzeCode(ACompiler &compiler, const std::string &filePath, const std::string &code) {
		if (compiler.shouldRefresh || compiler.hasError() || compiler.hasException()) {
			compiler.refresh();
		}
		compiler.shouldRefresh = true;
		const char *virtualPath = filePath.empty() ? "input.al" : filePath.c_str();
		compiler.loadMainSource(virtualPath, code.c_str(), 0, EMPTY_NATIVE_MAP);
		if (!compiler.hasError()) {
			try {
				compiler.generateBytecodes();
			} catch (...) {}
		}
	}

	// Chẩn đoán của lần phân tích vừa rồi, sắp theo vị trí và điền đủ các trường.
	static std::vector<Diagnostic> sortedDiagnostics(ACompiler &compiler) {
		std::vector<Diagnostic> result = compiler.parserContext.diagnostics;
		std::stable_sort(result.begin(), result.end(), [](const Diagnostic &a, const Diagnostic &b) {
			return (a.line != b.line) ? (a.line < b.line) : (a.col < b.col);
		});
		for (auto &d : result) {
			if (d.endLine == 0) d.endLine = d.line;
			if (d.endCol <= d.col) d.endCol = d.col + 1;
			if (d.code.empty()) d.code = classifyErrorCode(d.message);
		}
		return result;
	}

	// Biên dịch code và gom chẩn đoán đã sắp theo vị trí; ok = false nếu có lỗi.
	// Chạy song song được giữa các trình biên dịch khác nhau: không đổi hướng
	// cout/cerr (của chung cả tiến trình) mà tắt in lỗi bằng suppressErrorOutput.
	static std::vector<Diagnostic> collectDiagnostics(ACompiler &compiler, const std::string &code,
	                                                  const std::string &filePath, bool &ok) {
		SuppressErrorOutput suppressed(compiler.parserContext);
		analyzeCode(compiler, filePath, code);
		ok = !compiler.hasError() && !compiler.hasException();
		std::vector<Diagnostic> diagList = sortedDiagnostics(compiler);
		if (!ok && compiler.parserContext.diagnostics.empty()) {
			std::string msg = compiler.parserContext.lastErrorMessage;
			if (msg.empty() && compiler.hasException() && !compiler.getException().empty()) {
				msg = compiler.getException();
			}
			if (msg.empty()) msg = "Compilation error";
			std::string fallbackFile = (filePath == "input.al") ? "" : filePath;
			diagList.push_back(NativeReflectionAdapter::makeDiagnostic(
				fallbackFile, 1, 1, 1, 2, "error", classifyErrorCode(msg), msg
			));
		}
		return diagList;
	}

	template <typename Adapter>
	static typename Adapter::CheckResultResult checkScript(ACompiler &compiler, const std::string &code,
	                                                       const std::string &filePath = "input.al") {
		bool ok = false;
		std::vector<Diagnostic> diagnostics = collectDiagnostics(compiler, code, filePath, ok);
		typename Adapter::ListDiagnostic diagList;
		for (const auto &d : diagnostics) {
			Adapter::appendList(diagList, Adapter::makeDiagnostic(
				d.file, d.line, d.col, d.endLine, d.endCol, d.severity, d.code, d.message, d
			));
		}
		return Adapter::makeCheckResult(ok, std::move(diagList));
	}

	static const char *unfinishedKindName(Lexer::UnfinishedKind kind) {
		switch (kind) {
			case Lexer::UnfinishedKind::PAREN: return "paren";
			case Lexer::UnfinishedKind::BRACKET: return "bracket";
			case Lexer::UnfinishedKind::STRING: return "string";
			case Lexer::UnfinishedKind::TEMPLATE: return "template";
			case Lexer::UnfinishedKind::COMMENT: return "comment";
			case Lexer::UnfinishedKind::NONE: break;
		}
		return "";
	}

	// Các dòng đầu của câu đang viết dở có khối còn mở (vd. `val x = a.apply { ... }.run {`):
	// đi ngược từ dòng mở khối qua những khối và cặp ngoặc tròn đóng ngay trên dòng đó
	// (vd. danh sách tham số viết trên nhiều dòng).
	static std::unordered_set<uint32_t> openStatementLines(const PartialCheckResult &result,
	                                                       const Lexer::BlockStructure &structure) {
		std::vector<std::pair<uint32_t, uint32_t>> spans; // (dòng đóng, dòng mở)
		for (const auto &block : structure.closedBlocks) spans.emplace_back(block.endLine, block.line);
		for (const auto &paren : structure.multiLineParens) spans.emplace_back(paren.endLine, paren.line);
		std::sort(spans.rbegin(), spans.rend());
		std::unordered_set<uint32_t> lines;
		for (const auto &open : result.openBlocks) {
			uint32_t line = open.line;
			for (const auto &[endLine, startLine] : spans) {
				if (endLine == line && startLine < line) {
					line = startLine;
					lines.insert(line);
				}
			}
		}
		return lines;
	}

	// Câu cuối chưa viết xong: có một phần viết tiếp hợp lệ làm mất hết lỗi còn lại.
	// `body` là mã đang viết (hết bằng xuống dòng), `closers` là các '}' đóng khối còn mở.
	static bool canBeContinued(ACompiler &compiler, const std::string &body, const std::string &closers,
	                           const std::string &filePath, const std::vector<PartialDiagnostic> &pending) {
		static const char *const continuations[] = {
			"0\n",
			"true\n",
			"throw Exception(\"\")\n",
			"else { throw Exception(\"\") }\n",
			"catch (e) { throw e }\n",
			"{\nthrow Exception(\"\")\n}\n",
			"if (true) { throw Exception(\"\") } else { throw Exception(\"\") }\n",
			"{\nthrow Exception(\"\")\n}\ncatch (e) { throw e }\n",
			"{\n0\n}\ncatch (e) { 0 }\n",
			"{\nelse -> throw Exception(\"\")\n}\n",
			"{ true }\n",
		};
		for (const char *continuation : continuations) {
			bool ok = false;
			std::vector<Diagnostic> diagnostics = collectDiagnostics(compiler, body + continuation + closers, filePath, ok);
			bool resolved = true;
			for (const auto &d : diagnostics) {
				if (d.severity != "error") continue;
				// Lỗi cú pháp làm bỏ qua bước kiểm nghĩa nên không kết luận được gì
				bool stillThere = d.code == "SYNTAX";
				for (const auto &old : pending) {
					// Gọi hay tên không tồn tại tại đúng dòng đó: phần viết tiếp chỉ đổi lỗi này lấy lỗi khác
					stillThere = stillThere || (old.line == d.line && (old.message == d.message || old.code == d.code ||
					                                                   d.code == "OVERLOAD_NOT_FOUND" ||
					                                                   d.code == "UNRESOLVED_NAME"));
				}
				if (stillThere) {
					resolved = false;
					break;
				}
			}
			if (resolved) return true;
		}
		return false;
	}

	// Kiểm tra mã đang viết dở: đóng giúp các khối còn mở rồi kiểm như checkScript
	static PartialCheckResult checkPartialScript(ACompiler &compiler, const std::string &code,
	                                             const std::string &filePath = "input.al") {
		if (!compiler.loadedBuiltIn) {
			compiler.loadBuiltInFunctions();
		}
		// Bộ tách từ đẩy chuỗi vào bảng chuỗi dùng chung nên lần gọi sau phải làm mới
		compiler.shouldRefresh = true;
		std::string text(code.c_str());
		Lexer::BlockStructure structure;
		{
			SuppressErrorOutput suppressed(compiler.parserContext);
			structure = Lexer::scanBlockStructure(&compiler.parserContext, filePath, text);
		}

		PartialCheckResult result;
		result.reason = unfinishedKindName(structure.unfinished);
		result.closedBlocks.reserve(structure.closedBlocks.size());
		for (const auto &block : structure.closedBlocks) {
			result.closedBlocks.push_back({block.line, block.endLine});
		}
		for (const auto &bracket : structure.brackets) {
			if (bracket.kind == Lexer::UnfinishedKind::NONE) {
				result.openBlocks.push_back({bracket.position.line, bracket.position.col});
			} else if (bracket.kind == Lexer::UnfinishedKind::TEMPLATE) {
				break;
			}
		}
		if (structure.unfinished != Lexer::UnfinishedKind::NONE) {
			result.state = "incomplete";
			return result;
		}

		result.state = "checked";
		std::string closers;
		if (!result.openBlocks.empty()) {
			if (text.back() != '\n' && text.back() != '\r') {
				text += '\n';
			}
			for (size_t i = 0; i < result.openBlocks.size(); ++i) {
				closers += "}\n";
			}
		}
		bool ok = false;
		std::vector<Diagnostic> diagnostics = collectDiagnostics(compiler, text + closers, filePath, ok);
		const std::unordered_set<uint32_t> statementLines = openStatementLines(result, structure);
		std::vector<PartialDiagnostic> pending;
		const std::string mainFile = (filePath.empty() || filePath == "input.al") ? "" : filePath;
		result.diagnostics.reserve(diagnostics.size());
		for (auto &d : diagnostics) {
			PartialDiagnostic partial;
			static_cast<Diagnostic &>(partial) = std::move(d);
			if (partial.file == mainFile) {
				partial.provisional = partial.line > structure.lastLine;
				for (const auto &block : result.openBlocks) {
					if (block.line == partial.line) partial.provisional = true;
				}
				// Tên sai thì viết tiếp cũng không đúng lại được
				if (statementLines.count(partial.line) && partial.code != "UNRESOLVED_NAME" &&
				    partial.code != "OVERLOAD_NOT_FOUND") {
					partial.provisional = true;
				}
			}
			if (partial.severity == "error" && !partial.provisional) {
				result.ok = false;
				pending.push_back(partial);
			}
			result.diagnostics.push_back(std::move(partial));
		}
		if (!pending.empty()) {
			if (text.back() != '\n' && text.back() != '\r') {
				text += '\n';
			}
			if (canBeContinued(compiler, text, closers, filePath, pending)) {
				result.state = "incomplete";
				result.reason = "statement";
				result.ok = true;
				result.diagnostics.clear();
			}
		}
		return result;
	}

	template <typename Adapter>
	static typename Adapter::OptionalScriptSymbols getScriptSymbols(ACompiler &compiler, const std::string &code,
	                                                                const std::string &filePath = "input.al") {
		StreamSilencer silencer;
		SuppressErrorOutput suppressed(compiler.parserContext);
		analyzeCode(compiler, filePath, code);
		bool onlyMissingReturn = compiler.parserContext.onlyMissingReturnErrors &&
		                         !compiler.hasException() &&
		                         !(compiler.mainSource && compiler.mainSource->lexerContext.hasError);
		if (!onlyMissingReturn &&
		    (compiler.hasError() || compiler.parserContext.hasError ||
		     (compiler.mainSource && compiler.mainSource->lexerContext.hasError))) {
			return Adapter::makeNullScriptSymbols();
		}

		typename Adapter::ListClass classes;
		typename Adapter::ListFunction functions;
		typename Adapter::ListVar globals;

		// 1. Classes
		std::unordered_set<ClassId> seenClasses;
		const size_t startNewClasses = compiler.getBaselineNewClassesCount();
		for (size_t i = startNewClasses; i < compiler.parserContext.newClasses.getSize(); ++i) {
			auto *cNode = compiler.parserContext.newClasses[i];
			if (!cNode) continue;
			ClassId cid = cNode->classId;
			if (cid < compiler.parserContext.classInfo.size() && compiler.parserContext.classInfo[cid]) {
				ClassInfo *cInfo = compiler.parserContext.classInfo[cid];
				if (cInfo->mode == compiler.mainSource && seenClasses.insert(cid).second) {
					std::string cName;
					if (cid < compiler.vm.data.classes.size() && compiler.vm.data.classes[cid]) {
						cName = compiler.vm.data.classes[cid]->getName(const_cast<CompiledProgram &>(compiler.vm.data));
					}
					if (!cName.empty() && cName.find('<') == std::string::npos) {
						Adapter::appendList(classes, buildClassMeta<Adapter>(compiler, cid));
					}
				}
			}
		}

		// 2. Functions
		std::unordered_set<FunctionId> seenFuncs;
		const size_t startNewFuncs = compiler.getBaselineNewFunctionsCount();
		for (size_t i = startNewFuncs; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fNode = compiler.parserContext.newFunctions[i];
			if (!fNode) continue;
			if (fNode->contextCallClassId.has_value()) {
				continue;
			}
			if (fNode->mode && compiler.mainSource && fNode->mode != compiler.mainSource) {
				continue;
			}
			FunctionId fid = fNode->id;
			if (fid < compiler.vm.data.functions.size() && compiler.vm.data.functions[fid]) {
				auto *func = compiler.vm.data.functions[fid];
				if (func->path && !resolveLibrary(compiler, func->path).empty()) {
					continue;
				}
			}
			if (seenFuncs.insert(fid).second) {
				std::string fName;
				if (fid < compiler.vm.data.functions.size() && compiler.vm.data.functions[fid]) {
					fName = compiler.vm.data.stringArena.get(compiler.vm.data.functions[fid]->nameStringOffset);
				} else if (fNode->nameId < compiler.parserContext.lexerString.size()) {
					fName = std::string(compiler.parserContext.lexerString[fNode->nameId]);
				}
				if (!fName.empty() && fName[0] != '.') {
					Adapter::appendList(functions, buildFunctionMeta<Adapter>(compiler, fid, std::nullopt, fName));
				}
			}
		}

		// 3. Globals
		if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
			auto mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
			if (mainInfo && !mainInfo->scopes.scopes.empty()) {
				const auto &fileScope = mainInfo->scopes.scopes.front();
				std::unordered_set<std::string> seenVars;
				for (const auto &[nameId, decl] : fileScope) {
					if (!decl || !decl->isGlobal) continue;
					if (decl->mode && compiler.mainSource && decl->mode != compiler.mainSource) {
						continue;
					}
					std::string vName;
					if (!decl->name.empty()) {
						vName = std::string(decl->name);
					} else if (decl->baseName < compiler.parserContext.lexerString.size()) {
						vName = std::string(compiler.parserContext.lexerString[decl->baseName]);
					}
					if (vName.empty() || vName[0] == '.') continue;
					if (seenVars.insert(vName).second) {
						auto vType = buildTypeMeta<Adapter>(compiler, decl->classDeclaration);
						bool hasDef = decl->hasInitialValue;
						Adapter::appendList(globals, Adapter::makeVar(vName, std::move(vType), false, decl->isVal, decl->isLateInit, hasDef));
					}
				}
			}
		}

		return Adapter::makeScriptSymbols(std::move(classes), std::move(functions), std::move(globals));
	}

	static bool hasValidClassDeclaration(ClassDeclaration *cd) {
		if (!cd) return false;
		if (cd->isGenericDeclaration) {
			if (cd->classId.has_value() &&
			    *cd->classId != DefaultClass::nullClassId &&
			    *cd->classId != DefaultClass::voidClassId) {
				return true;
			}
			return cd->baseClassLexerStringId != 0 && cd->baseClassLexerStringId != lexerIdVoid;
		}
		if (cd->baseClassLexerStringId == 0 || cd->baseClassLexerStringId == lexerIdVoid) {
			return false;
		}
		if (cd->classId.has_value() &&
		    (*cd->classId == DefaultClass::nullClassId || *cd->classId == DefaultClass::voidClassId)) {
			return false;
		}
		return true;
	}

	static bool hasResolvedType(const ACompiler &compiler, HasClassIdNode *node) {
		return hasResolvedConcreteClassId(compiler, node) ||
		       (node && hasValidClassDeclaration(node->classDeclaration));
	}

	static bool hasResolvedConcreteClassId(const ACompiler &compiler, HasClassIdNode *node) {
		if (!node) return false;
		if (node->kind == NodeType::UNKNOW) return false;
		if (node->kind == NodeType::CALL) {
			if (!static_cast<const CallNode *>(node)->optimized) return false;
		}
		if (node->classId >= compiler.vm.data.classes.size() || !compiler.vm.data.classes[node->classId]) {
			return false;
		}
		if (node->classId == DefaultClass::nullClassId || node->classId == DefaultClass::voidClassId) {
			return false;
		}
		if (node->kind == NodeType::UNARY) {
			auto *un = static_cast<UnaryNode *>(node);
			if (!un->value || !hasResolvedType(compiler, un->value)) return false;
			if (un->op == Lexer::TokenType::NOT && node->classId == DefaultClass::intClassId) return false;
		} else if (node->kind == NodeType::BINARY) {
			auto *bn = static_cast<BinaryNode *>(node);
			if (!bn->left || !hasResolvedType(compiler, bn->left) ||
			    !bn->right || !hasResolvedType(compiler, bn->right)) {
				return false;
			}
			if (node->classId == DefaultClass::intClassId) {
				switch (bn->op) {
					case Lexer::TokenType::EQEQ:
					case Lexer::TokenType::NOTEQ:
					case Lexer::TokenType::EQEQEQ:
					case Lexer::TokenType::NOTEQEQ:
					case Lexer::TokenType::LT:
					case Lexer::TokenType::LTE:
					case Lexer::TokenType::GT:
					case Lexer::TokenType::GTE:
					case Lexer::TokenType::AND_AND:
					case Lexer::TokenType::OR_OR:
					case Lexer::TokenType::IS:
					case Lexer::TokenType::NOT_IS:
					case Lexer::TokenType::IN_:
					case Lexer::TokenType::NOT_IN:
						return false;
					case Lexer::TokenType::PLUS:
						if (bn->left->classId == DefaultClass::stringClassId ||
						    bn->right->classId == DefaultClass::stringClassId) {
							return false;
						}
						break;
					default:
						break;
				}
			}
		} else if (node->kind == NodeType::OPTIONAL_ACCESS) {
			auto *oa = static_cast<OptionalAccessNode *>(node);
			if (!oa->value || !hasResolvedType(compiler, oa->value)) return false;
		} else if (node->kind == NodeType::NULL_COALESCING) {
			auto *nc = static_cast<NullCoalescingNode *>(node);
			if ((nc->left && !hasResolvedType(compiler, nc->left)) ||
			    !nc->right || !hasResolvedType(compiler, nc->right)) {
				return false;
			}
		}
		return true;
	}

	static bool isConcreteResolvedNode(const ACompiler &compiler, HasClassIdNode *node) {
		if (!node) return false;
		if (hasResolvedConcreteClassId(compiler, node)) {
			if (!node->classDeclaration || !node->classDeclaration->isGenericDeclaration) {
				return true;
			}
			return node->classDeclaration->classId.has_value() &&
			       *node->classDeclaration->classId != DefaultClass::nullClassId &&
			       *node->classDeclaration->classId != DefaultClass::voidClassId;
		}
		if (node->classDeclaration && !node->classDeclaration->isGenericDeclaration &&
		    node->classDeclaration->classId.has_value() &&
		    *node->classDeclaration->classId != DefaultClass::nullClassId &&
		    *node->classDeclaration->classId != DefaultClass::voidClassId) {
			return true;
		}
		return false;
	}

	static bool isBetterOutermost(const ACompiler &compiler, HasClassIdNode *cand, HasClassIdNode *best) {
		if (!best) return true;
		bool candConcrete = isConcreteResolvedNode(compiler, cand);
		bool bestConcrete = isConcreteResolvedNode(compiler, best);
		if (candConcrete != bestConcrete) {
			return candConcrete;
		}
		if (cand->line != best->line) {
			return cand->line < best->line;
		}
		return cand->col < best->col;
	}

	static std::string autoCloseUnclosedBrackets(const std::string &code) {
		std::vector<char> stack;
		size_t n = code.size();
		bool inLineComment = false;
		bool inBlockComment = false;
		bool inString = false;
		bool inTripleString = false;
		char strQuote = 0;

		for (size_t i = 0; i < n; ++i) {
			char c = code[i];
			char next = (i + 1 < n) ? code[i + 1] : '\0';

			if (inLineComment) {
				if (c == '\n') inLineComment = false;
				continue;
			}
			if (inBlockComment) {
				if (c == '*' && next == '/') {
					inBlockComment = false;
					++i;
				}
				continue;
			}
			if (inTripleString) {
				if (c == '"' && next == '"' && i + 2 < n && code[i + 2] == '"') {
					inTripleString = false;
					i += 2;
				}
				continue;
			}
			if (inString) {
				if (c == '\\') {
					++i;
				} else if (c == strQuote) {
					inString = false;
				}
				continue;
			}

			if (c == '/' && next == '/') {
				inLineComment = true;
				++i;
				continue;
			}
			if (c == '/' && next == '*') {
				inBlockComment = true;
				++i;
				continue;
			}
			if (c == '"' && next == '"' && i + 2 < n && code[i + 2] == '"') {
				inTripleString = true;
				i += 2;
				continue;
			}
			if (c == '"' || c == '\'') {
				inString = true;
				strQuote = c;
				continue;
			}

			if (c == '{' || c == '(' || c == '[') {
				stack.push_back(c);
			} else if (c == '}') {
				if (!stack.empty() && stack.back() == '{') stack.pop_back();
			} else if (c == ')') {
				if (!stack.empty() && stack.back() == '(') stack.pop_back();
			} else if (c == ']') {
				if (!stack.empty() && stack.back() == '[') stack.pop_back();
			}
		}

		if (stack.empty()) return code;

		std::string closed = code;
		if (inLineComment && stack.back() != '{') {
			closed += "\n"; // không để dấu đóng rơi vào chú thích cuối
		}
		for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
			if (*it == '{') {
				closed += "\n}";
			} else if (*it == '(') {
				closed += ")";
			} else if (*it == '[') {
				closed += "]";
			}
		}
		return closed;
	}

	static inline std::string getDeclName(const ACompiler &compiler, const DeclarationNode *decl) {
		if (!decl) return "";
		if (!decl->name.empty()) return std::string(decl->name);
		if (decl->baseName < compiler.parserContext.lexerString.size()) {
			return std::string(compiler.parserContext.lexerString[decl->baseName]);
		}
		return "";
	}

	struct ActiveSmartCast {
		DeclarationNode *declaration = nullptr;
		std::string varName;
		bool nullable = false;
		bool hasTargetClass = false;
		ClassId targetClassId = 0;
		ClassDeclaration *targetClassDeclaration = nullptr;
	};

	static bool isNodeSpanContains(const ExprNode *node, uint32_t line, uint32_t col) {
		if (!node) return false;
		uint32_t sLine = node->line;
		uint32_t eLine = (node->endLine > 0) ? node->endLine : node->line;
		if (line < sLine || line > eLine) return false;
		if (sLine == eLine) {
			if (node->col > 0 && col < node->col) return false;
			if (node->endCol > 0 && col > node->endCol + 1) return false;
		} else {
			if (line == sLine && node->col > 0 && col < node->col) return false;
			if (line == eLine && node->endCol > 0 && col > node->endCol + 1) return false;
		}
		return true;
	}

	static bool isPosAfterNode(const ExprNode *node, uint32_t line, uint32_t col) {
		if (!node) return false;
		uint32_t eLine = (node->endLine > 0) ? node->endLine : node->line;
		if (line > eLine) return true;
		if (line == eLine) {
			uint32_t eCol = (node->endCol > 0) ? node->endCol : node->col;
			return col > eCol;
		}
		return false;
	}

	static bool isBlockContainsPos(const BlockNode &block, uint32_t line, uint32_t col) {
		if (block.line > 0 && block.endLine > 0) {
			if (line < block.line || line > block.endLine) return false;
			if (line == block.line && block.col > 0 && col < block.col) return false;
			if (line == block.endLine && block.endCol > 0 && col > block.endCol) return false;
			return true;
		}
		if (block.nodes.empty()) {
			return isNodeSpanContains(&block, line, col);
		}
		uint32_t sLine = block.nodes.front()->line;
		uint32_t eLine = block.nodes.back()->endLine ? block.nodes.back()->endLine : block.nodes.back()->line;
		if (line < sLine || line > eLine) return false;
		for (auto *n : block.nodes) {
			if (n && isNodeSpanContains(n, line, col)) return true;
		}
		if (line > sLine && line < eLine) return true;
		if (line == sLine && (block.nodes.front()->col == 0 || col >= block.nodes.front()->col)) return true;
		if (line == eLine && (block.nodes.back()->endCol == 0 || col <= block.nodes.back()->endCol + 1)) return true;
		return false;
	}

	static bool isIfTrueContainsPos(const IfNode *ifNode, uint32_t line, uint32_t col) {
		if (!ifNode) return false;
		if (ifNode->ifTrue.line > 0 && ifNode->ifTrue.endLine > 0) {
			return isBlockContainsPos(ifNode->ifTrue, line, col);
		}
		if (isBlockContainsPos(ifNode->ifTrue, line, col)) return true;
		if (ifNode->ifTrue.nodes.empty()) {
			uint32_t condLine = (ifNode->condition && ifNode->condition->endLine > 0)
			                    ? ifNode->condition->endLine
			                    : ifNode->line;
			if (line > condLine) {
				if (ifNode->ifFalse) {
					uint32_t falseStart = ifNode->ifFalse->line;
					if (line < falseStart) return true;
				} else {
					if (ifNode->endLine > ifNode->line) {
						if (line <= ifNode->endLine) return true;
					}
				}
			}
		}
		return false;
	}

	static bool isIfFalseContainsPos(const IfNode *ifNode, uint32_t line, uint32_t col) {
		if (!ifNode || !ifNode->ifFalse) return false;
		if (ifNode->ifFalse->line > 0 && ifNode->ifFalse->endLine > 0) {
			return isBlockContainsPos(*ifNode->ifFalse, line, col);
		}
		if (isBlockContainsPos(*ifNode->ifFalse, line, col)) return true;
		if (ifNode->ifFalse->nodes.empty()) {
			uint32_t falseStart = ifNode->ifFalse->line;
			if (line >= falseStart) {
				if (ifNode->endLine > falseStart) {
					if (line <= ifNode->endLine) return true;
				}
			}
		}
		return false;
	}

	static bool isFuncContainsPos(const CreateFuncNode *fn, const FunctionInfo *fInfo, uint32_t line, uint32_t col) {
		if (!fn) return false;
		if (fInfo && isBlockContainsPos(fInfo->body, line, col)) return true;
		if (fn->endLine > 0) {
			if (line < fn->line || line > fn->endLine) return false;
			if (line == fn->line && fn->col > 0 && col < fn->col) return false;
			if (line == fn->endLine && fn->endCol > 0 && col > fn->endCol) return false;
			return true;
		}
		uint32_t sLine = fn->line;
		uint32_t eLine = sLine + 10000;
		if (line >= sLine && line <= eLine) {
			if (line == sLine && fn->col > 0 && col < fn->col) return false;
			return true;
		}
		return false;
	}

	static bool isForNodeContainsPos(const ForNode *forNode, uint32_t line, uint32_t col) {
		if (!forNode) return false;
		if (isBlockContainsPos(forNode->body, line, col)) return true;
		if (forNode->endLine > 0) {
			if (line > forNode->endLine) return false;
			if (line == forNode->endLine && forNode->endCol > 0 && col > forNode->endCol) return false;
		}
		for (auto *n : forNode->body.nodes) {
			if (n && isNodeSpanContains(n, line, col)) return true;
		}
		if (forNode->data) {
			uint32_t dLine = (forNode->data->endLine > 0) ? forNode->data->endLine : forNode->data->line;
			uint32_t dCol = (forNode->data->endCol > 0) ? forNode->data->endCol : forNode->data->col;
			if (line > dLine) {
				if (forNode->endLine > 0 && (line > forNode->endLine || (line == forNode->endLine && forNode->endCol > 0 && col > forNode->endCol))) {
					return false;
				}
				return true;
			}
			if (line == dLine && col > dCol) {
				if (forNode->endLine > 0 && (line > forNode->endLine || (line == forNode->endLine && forNode->endCol > 0 && col > forNode->endCol))) {
					return false;
				}
				return true;
			}
		} else {
			if (line > forNode->line) {
				if (forNode->endLine > 0 && (line > forNode->endLine || (line == forNode->endLine && forNode->endCol > 0 && col > forNode->endCol))) {
					return false;
				}
				return true;
			}
			if (line == forNode->line && col >= forNode->col) {
				if (forNode->endLine > 0 && (line > forNode->endLine || (line == forNode->endLine && forNode->endCol > 0 && col > forNode->endCol))) {
					return false;
				}
				return true;
			}
		}
		return false;
	}

	static bool isClosureContainsPos(const CreateClosureNode *closure, uint32_t line, uint32_t col) {
		if (!closure) return false;
		if (isBlockContainsPos(closure->body, line, col)) return true;
		if (closure->endLine > 0) {
			if (line < closure->line || line > closure->endLine) return false;
			if (line == closure->line && closure->col > 0 && col < closure->col) return false;
			if (line == closure->endLine && closure->endCol > 0 && col > closure->endCol) return false;
			return true;
		}
		for (auto *n : closure->body.nodes) {
			if (n && isNodeSpanContains(n, line, col)) return true;
		}
		if (line > closure->line) return true;
		if (line == closure->line && col >= closure->col) return true;
		return false;
	}

	static NullCoalescingNode *extractElvisNode(ExprNode *node) {
		if (!node) return nullptr;
		if (node->kind == NodeType::NULL_COALESCING) {
			return static_cast<NullCoalescingNode *>(node);
		}
		if (node->kind == NodeType::SET) {
			auto *sn = static_cast<SetNode *>(node);
			if (sn->value) return extractElvisNode(sn->value);
		}
		return nullptr;
	}

	static DeclarationNode *extractElvisTargetDecl(ExprNode *expr) {
		if (!expr) return nullptr;
		if (expr->kind == NodeType::VAR) {
			return static_cast<VarNode *>(expr)->declaration;
		}
		if (expr->kind == NodeType::OPTIONAL_ACCESS) {
			return extractElvisTargetDecl(static_cast<OptionalAccessNode *>(expr)->value);
		}
		if (expr->kind == NodeType::GET_PROP) {
			return extractElvisTargetDecl(static_cast<GetPropNode *>(expr)->caller);
		}
		return nullptr;
	}

	static bool isElvisRightExitsEarly(NullCoalescingNode *nc) {
		if (!nc || !nc->right) return false;
		if (nc->right->kind == NodeType::RET || nc->right->kind == NodeType::THROW || nc->right->kind == NodeType::SKIP) {
			return true;
		}
		if (nc->right->kind == NodeType::BLOCK) {
			auto *block = static_cast<BlockNode *>(nc->right);
			if (!block->nodes.empty() && block->nodes.back()) {
				auto lastKind = block->nodes.back()->kind;
				return (lastKind == NodeType::RET || lastKind == NodeType::THROW || lastKind == NodeType::SKIP);
			}
		}
		return false;
	}

	static void collectSmartCastsInNodes(ACompiler &compiler,
	                                    const SmallVector<ExprNode *, 8> &nodes,
	                                    uint32_t line, uint32_t col,
	                                    std::vector<ActiveSmartCast> &activeCasts) {
		for (size_t i = 0; i < nodes.size(); ++i) {
			auto *stmt = nodes[i];
			if (!stmt) continue;
			// `when` keeps its branches as a chain of IfNode
			if (stmt->kind == NodeType::WHEN) {
				stmt = static_cast<WhenNode *>(stmt)->ifNode;
				if (!stmt) continue;
			}

			auto *nc = extractElvisNode(stmt);
			if (nc && isElvisRightExitsEarly(nc)) {
				if (isPosAfterNode(stmt, line, col)) {
					auto *targetDecl = extractElvisTargetDecl(nc->left);
					if (targetDecl) {
						ActiveSmartCast entry;
						entry.declaration = targetDecl;
						entry.varName = getDeclName(compiler, targetDecl);
						entry.nullable = false;
						entry.hasTargetClass = false;
						entry.targetClassId = targetDecl->classId;
						entry.targetClassDeclaration = targetDecl->classDeclaration;
						activeCasts.push_back(entry);
					}
				}
			}

			if (stmt->kind == NodeType::IF) {
				auto *ifNode = static_cast<IfNode *>(stmt);
				if (isIfTrueContainsPos(ifNode, line, col)) {
					for (const auto &cast : ifNode->trueCasts) {
						ActiveSmartCast entry;
						entry.declaration = cast.declaration;
						entry.varName = getDeclName(compiler, cast.declaration);
						entry.nullable = cast.targetNullable;
						entry.hasTargetClass = cast.hasTargetClass;
						entry.targetClassId = cast.targetClassId;
						entry.targetClassDeclaration = cast.targetClassDeclaration;
						activeCasts.push_back(entry);
					}
					collectSmartCastsInNodes(compiler, ifNode->ifTrue.nodes, line, col, activeCasts);
					return;
				}
				if (ifNode->ifFalse && isIfFalseContainsPos(ifNode, line, col)) {
					for (const auto &cast : ifNode->falseCasts) {
						ActiveSmartCast entry;
						entry.declaration = cast.declaration;
						entry.varName = getDeclName(compiler, cast.declaration);
						entry.nullable = cast.targetNullable;
						entry.hasTargetClass = cast.hasTargetClass;
						entry.targetClassId = cast.targetClassId;
						entry.targetClassDeclaration = cast.targetClassDeclaration;
						activeCasts.push_back(entry);
					}
					collectSmartCastsInNodes(compiler, ifNode->ifFalse->nodes, line, col, activeCasts);
					return;
				}
				if (isPosAfterNode(ifNode, line, col)) {
					if (ifNode->trueBranchReturns) {
						for (const auto &cast : ifNode->falseCasts) {
							ActiveSmartCast entry;
							entry.declaration = cast.declaration;
							entry.varName = getDeclName(compiler, cast.declaration);
							entry.nullable = cast.targetNullable;
							entry.hasTargetClass = cast.hasTargetClass;
							entry.targetClassId = cast.targetClassId;
							entry.targetClassDeclaration = cast.targetClassDeclaration;
							activeCasts.push_back(entry);
						}
					} else if (ifNode->falseBranchReturns) {
						for (const auto &cast : ifNode->trueCasts) {
							ActiveSmartCast entry;
							entry.declaration = cast.declaration;
							entry.varName = getDeclName(compiler, cast.declaration);
							entry.nullable = cast.targetNullable;
							entry.hasTargetClass = cast.hasTargetClass;
							entry.targetClassId = cast.targetClassId;
							entry.targetClassDeclaration = cast.targetClassDeclaration;
							activeCasts.push_back(entry);
						}
					}
				}
			} else if (stmt->kind == NodeType::WHILE) {
				auto *wh = static_cast<WhileNode *>(stmt);
				if (isBlockContainsPos(wh->body, line, col)) {
					for (const auto &cast : wh->trueCasts) {
						ActiveSmartCast entry;
						entry.declaration = cast.declaration;
						entry.varName = getDeclName(compiler, cast.declaration);
						entry.nullable = cast.targetNullable;
						entry.hasTargetClass = cast.hasTargetClass;
						entry.targetClassId = cast.targetClassId;
						entry.targetClassDeclaration = cast.targetClassDeclaration;
						activeCasts.push_back(entry);
					}
					collectSmartCastsInNodes(compiler, wh->body.nodes, line, col, activeCasts);
					return;
				}
			} else if (stmt->kind == NodeType::FOR) {
				auto *fn = static_cast<ForNode *>(stmt);
				if (isForNodeContainsPos(fn, line, col)) {
					collectSmartCastsInNodes(compiler, fn->body.nodes, line, col, activeCasts);
					return;
				}
			} else if (stmt->kind == NodeType::BLOCK) {
				auto *bn = static_cast<BlockNode *>(stmt);
				if (isBlockContainsPos(*bn, line, col)) {
					collectSmartCastsInNodes(compiler, bn->nodes, line, col, activeCasts);
					return;
				}
			}
		}
	}

	static void collectAllActiveSmartCasts(ACompiler &compiler, uint32_t line, uint32_t col,
	                                     std::vector<ActiveSmartCast> &activeCasts) {
		CreateFuncNode *targetFn = nullptr;
		const size_t startNewFuncs = compiler.getBaselineNewFunctionsCount();
		for (size_t i = startNewFuncs; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fn = compiler.parserContext.newFunctions[i];
			if (!fn) continue;
			if (fn->mode && compiler.mainSource && fn->mode != compiler.mainSource) continue;
			if (fn->id < compiler.parserContext.functionInfo.size()) {
				auto *fInfo = compiler.parserContext.functionInfo[fn->id];
				if (fInfo && isFuncContainsPos(fn, fInfo, line, col)) {
					if (!targetFn || fn->line >= targetFn->line) {
						targetFn = fn;
					}
				}
			}
		}
		if (targetFn) {
			auto *fInfo = compiler.parserContext.functionInfo[targetFn->id];
			collectSmartCastsInNodes(compiler, fInfo->body.nodes, line, col, activeCasts);
			return;
		}
		for (auto *closure : compiler.parserContext.allClosureNode) {
			if (closure && isClosureContainsPos(closure, line, col)) {
				collectSmartCastsInNodes(compiler, closure->body.nodes, line, col, activeCasts);
				return;
			}
		}
		if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
			auto *mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
			if (mainInfo) {
				collectSmartCastsInNodes(compiler, mainInfo->body.nodes, line, col, activeCasts);
			}
		}
	}

	template <typename Adapter>
	static void applyActiveSmartCastToTypeMeta(ACompiler &compiler,
	                                         typename Adapter::TypeResult &typeRes,
	                                         DeclarationNode *decl,
	                                         const std::string &varName,
	                                         const std::vector<ActiveSmartCast> &activeCasts) {
		for (auto it = activeCasts.rbegin(); it != activeCasts.rend(); ++it) {
			if ((decl && it->declaration == decl) || (!varName.empty() && it->varName == varName)) {
				#if defined(__PYBIND11__)
				if constexpr (std::is_same_v<typename Adapter::TypeResult, py::dict>) {
					typeRes["nullable"] = it->nullable;
					if (it->hasTargetClass) {
						typeRes["classId"] = it->targetClassId;
						if (it->targetClassId < compiler.vm.data.classes.size() && compiler.vm.data.classes[it->targetClassId]) {
							typeRes["name"] = compiler.vm.data.classes[it->targetClassId]->getName(compiler.vm.data);
						}
					}
					return;
				} else {
					typeRes.nullable = it->nullable;
					if (it->hasTargetClass) {
						typeRes.classId = it->targetClassId;
						if (it->targetClassId < compiler.vm.data.classes.size() && compiler.vm.data.classes[it->targetClassId]) {
							typeRes.name = compiler.vm.data.classes[it->targetClassId]->getName(compiler.vm.data);
						}
					}
					return;
				}
				#else
				typeRes.nullable = it->nullable;
				if (it->hasTargetClass) {
					typeRes.classId = it->targetClassId;
					if (it->targetClassId < compiler.vm.data.classes.size() && compiler.vm.data.classes[it->targetClassId]) {
						typeRes.name = compiler.vm.data.classes[it->targetClassId]->getName(compiler.vm.data);
					}
				}
				return;
				#endif
			}
		}
	}

	static void collectScopesInBlock(ACompiler &compiler,
	                                 const BlockNode &block,
	                                 uint32_t line, uint32_t col,
	                                 std::vector<std::vector<DeclarationNode *>> &scopeStack) {
		std::vector<DeclarationNode *> currentLevel;
		for (size_t i = 0; i < block.nodes.size(); ++i) {
			auto *stmt = block.nodes[i];
			if (!stmt) continue;
			// `when` keeps its branches as a chain of IfNode
			if (stmt->kind == NodeType::WHEN) {
				stmt = static_cast<WhenNode *>(stmt)->ifNode;
				if (!stmt) continue;
			}

			if (stmt->kind == NodeType::DECLARATION) {
				auto *decl = static_cast<DeclarationNode *>(stmt);
				if (decl->line < line || (decl->line == line && decl->col <= col)) {
					currentLevel.push_back(decl);
				}
			} else if (stmt->kind == NodeType::SET) {
				auto *setNode = static_cast<SetNode *>(stmt);
				if (setNode->detach && setNode->detach->kind == NodeType::VAR) {
					auto *vn = static_cast<VarNode *>(setNode->detach);
					if (vn->declaration) {
						auto *decl = vn->declaration;
						if (decl->line < line || (decl->line == line && decl->col <= col)) {
							currentLevel.push_back(decl);
						}
					}
				}
			} else if (stmt->kind == NodeType::DESTRUCTURE) {
				auto *destruct = static_cast<DestructureNode *>(stmt);
				for (auto *t : destruct->targets) {
					if (t && (t->line < line || (t->line == line && t->col <= col))) {
						currentLevel.push_back(t);
					}
				}
			} else if (stmt->kind == NodeType::FOR) {
				auto *forNode = static_cast<ForNode *>(stmt);
				if (isForNodeContainsPos(forNode, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					std::vector<DeclarationNode *> loopScope;
					if (forNode->detach && forNode->detach->declaration) {
						loopScope.push_back(forNode->detach->declaration);
					}
					if (forNode->detachValue && forNode->detachValue->declaration) {
						loopScope.push_back(forNode->detachValue->declaration);
					}
					for (auto *dt : forNode->destructureTargets) {
						if (dt) loopScope.push_back(dt);
					}
					scopeStack.push_back(std::move(loopScope));
					collectScopesInBlock(compiler, forNode->body, line, col, scopeStack);
					return;
				}
			} else if (stmt->kind == NodeType::IF) {
				auto *ifNode = static_cast<IfNode *>(stmt);
				if (isIfTrueContainsPos(ifNode, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, ifNode->ifTrue, line, col, scopeStack);
					return;
				}
				if (ifNode->ifFalse && isIfFalseContainsPos(ifNode, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, *ifNode->ifFalse, line, col, scopeStack);
					return;
				}
			} else if (stmt->kind == NodeType::WHILE) {
				auto *wh = static_cast<WhileNode *>(stmt);
				if (isBlockContainsPos(wh->body, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, wh->body, line, col, scopeStack);
					return;
				}
			} else if (stmt->kind == NodeType::BLOCK) {
				auto *bn = static_cast<BlockNode *>(stmt);
				if (isBlockContainsPos(*bn, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, *bn, line, col, scopeStack);
					return;
				}
			} else if (stmt->kind == NodeType::TRY_CATCH) {
				auto *tcn = static_cast<TryCatchNode *>(stmt);
				if (isBlockContainsPos(tcn->body, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, tcn->body, line, col, scopeStack);
					return;
				}
				for (const auto &clause : tcn->catchClauses) {
					if (isBlockContainsPos(clause.body, line, col)) {
						scopeStack.push_back(std::move(currentLevel));
						std::vector<DeclarationNode *> catchScope;
						if (clause.exceptionDeclaration) {
							catchScope.push_back(clause.exceptionDeclaration);
						}
						scopeStack.push_back(std::move(catchScope));
						collectScopesInBlock(compiler, clause.body, line, col, scopeStack);
						return;
					}
				}
				if (isBlockContainsPos(tcn->catchBody, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, tcn->catchBody, line, col, scopeStack);
					return;
				}
				if (isBlockContainsPos(tcn->finallyBody, line, col)) {
					scopeStack.push_back(std::move(currentLevel));
					collectScopesInBlock(compiler, tcn->finallyBody, line, col, scopeStack);
					return;
				}
			}
		}
		if (!currentLevel.empty()) {
			scopeStack.push_back(std::move(currentLevel));
		}
	}

	template <typename Adapter>
	static typename Adapter::OptionalType typeOf(ACompiler &compiler, const std::string &code,
	                                            uint32_t line, uint32_t col) {
		StreamSilencer silencer;
		SuppressErrorOutput suppressed(compiler.parserContext);
		if (code.empty()) {
			return Adapter::makeNullType();
		}
		std::string processedCode = autoCloseUnclosedBrackets(code);
		analyzeCode(compiler, "", processedCode);
		if (!compiler.mainSource || compiler.mainSource->lexerContext.hasError) {
			return Adapter::makeNullType();
		}

		std::vector<HasClassIdNode *> exprs;
		collectAllExpressions(compiler, exprs);

		HasClassIdNode *innermostBest = nullptr;
		uint64_t innermostScore = UINT64_MAX;
		HasClassIdNode *primaryBest = nullptr;
		HasClassIdNode *fallbackBest = nullptr;

		for (auto *node : exprs) {
			if (!node) continue;
			if (node->line == 0 || node->col == 0 || node->endCol == 0) continue;
			if (node->isImplicitSyntaxCast()) continue;
			// Chỉ xét nút thuộc mã người dùng: thân hàm thư viện/khuôn generic
			// trùng số dòng/cột nhưng ở file khác (vd. 'map' của stdlib có kiểu T).
			if (compiler.mainSource && node->mode != compiler.mainSource) continue;
			if (!hasResolvedType(compiler, node)) continue;

			uint32_t nEndLine = (node->endLine > 0) ? node->endLine : node->line;
			uint32_t nEndCol = node->endCol;

			// Ưu tiên khớp chính xác bên trong span biểu thức (innermost)
			if (line >= node->line && line <= nEndLine) {
				bool inStart = (line > node->line) || (col >= node->col);
				bool inEnd = (line < nEndLine) || (col <= nEndCol + 1);
				if (inStart && inEnd) {
					uint64_t spanLines = static_cast<uint64_t>(nEndLine - node->line);
					uint64_t spanCols = (spanLines == 0 && nEndCol >= node->col) ? static_cast<uint64_t>(nEndCol - node->col + 1) : static_cast<uint64_t>(nEndCol + 1);
					uint64_t score = spanLines * 100000ULL + spanCols;
					if (!innermostBest || score < innermostScore ||
					    (score == innermostScore && isConcreteResolvedNode(compiler, node) && !isConcreteResolvedNode(compiler, innermostBest))) {
						innermostBest = node;
						innermostScore = score;
					}
				}
			}

			if (nEndLine != line) continue;

			if (col >= 2 && nEndCol == col - 1) {
				if (isBetterOutermost(compiler, node, primaryBest)) {
					primaryBest = node;
				}
			} else if (nEndCol == col) {
				if (isBetterOutermost(compiler, node, fallbackBest)) {
					fallbackBest = node;
				}
			}
		}

		// Biểu thức kết thúc ngay trước hoặc tại col đứng trước; chỉ khi không có
		// mới lấy biểu thức trong cùng chứa vị trí (con trỏ nằm giữa biểu thức).
		HasClassIdNode *bestNode = primaryBest ? primaryBest : (fallbackBest ? fallbackBest : innermostBest);
		if (!bestNode) {
			// Fallback đuôi dòng: nếu col nằm sau biểu thức cuối cùng trên dòng line
			// (vd cursor ở sau trailing whitespace/brace cuối dòng),
			// tìm biểu thức kết thúc muộn nhất trên dòng line trước hoặc tại col.
			HasClassIdNode *trailingBest = nullptr;
			bool hasTokenAfterColOnLine = false;
			for (auto *node : exprs) {
				if (!node) continue;
				if (node->line == 0 || node->col == 0 || node->endCol == 0) continue;
				if (node->isImplicitSyntaxCast()) continue;
				if (compiler.mainSource && node->mode != compiler.mainSource) continue;
				if (node->line == line && node->col > col) {
					hasTokenAfterColOnLine = true;
					break;
				}
			}
			if (!hasTokenAfterColOnLine) {
				for (auto *node : exprs) {
					if (!node) continue;
					if (node->line == 0 || node->col == 0 || node->endCol == 0) continue;
					if (node->isImplicitSyntaxCast()) continue;
					if (compiler.mainSource && node->mode != compiler.mainSource) continue;
					if (!hasResolvedType(compiler, node)) continue;
					uint32_t nEndLine = (node->endLine > 0) ? node->endLine : node->line;
					if (nEndLine != line) continue;
					if (node->endCol <= col) {
						if (!trailingBest || node->endCol > trailingBest->endCol ||
						    (node->endCol == trailingBest->endCol && isBetterOutermost(compiler, node, trailingBest))) {
							trailingBest = node;
						}
					}
				}
				bestNode = trailingBest;
			}
		}

		if (!bestNode) {
			return Adapter::makeNullType();
		}

		std::vector<ActiveSmartCast> activeCasts;
		collectAllActiveSmartCasts(compiler, line, col, activeCasts);

		DeclarationNode *declForSmartCast = nullptr;
		std::string varNameForSmartCast;
		if (bestNode->kind == NodeType::VAR) {
			auto *vn = static_cast<VarNode *>(bestNode);
			declForSmartCast = vn->declaration;
			if (declForSmartCast) {
				varNameForSmartCast = getDeclName(compiler, declForSmartCast);
			}
		}

		if (hasResolvedConcreteClassId(compiler, bestNode)) {
			typename Adapter::TypeResult res;
			if (bestNode->classId == DefaultClass::functionClassId && bestNode->classDeclaration) {
				res = buildTypeMeta<Adapter>(compiler, bestNode->classDeclaration);
			} else {
				res = buildTypeMetaFromClassId<Adapter>(compiler, bestNode->classId, bestNode->isNullable());
			}
			applyActiveSmartCastToTypeMeta<Adapter>(compiler, res, declForSmartCast, varNameForSmartCast, activeCasts);
			return res;
		}

		if (bestNode->classDeclaration) {
			auto res = buildTypeMeta<Adapter>(compiler, bestNode->classDeclaration);
			applyActiveSmartCastToTypeMeta<Adapter>(compiler, res, declForSmartCast, varNameForSmartCast, activeCasts);
			return res;
		}

		return Adapter::makeNullType();
	}

	template <typename Adapter>
	static typename Adapter::ListVar scopeAt(ACompiler &compiler, const std::string &code,
	                                         uint32_t line, uint32_t col) {
		StreamSilencer silencer;
		SuppressErrorOutput suppressed(compiler.parserContext);
		typename Adapter::ListVar resultList;
		if (code.empty()) {
			return resultList;
		}

		std::string processedCode = autoCloseUnclosedBrackets(code);

		analyzeCode(compiler, "", processedCode);
		if (!compiler.mainSource || compiler.mainSource->lexerContext.hasError) {
			return resultList;
		}

		std::vector<ActiveSmartCast> activeCasts;
		collectAllActiveSmartCasts(compiler, line, col, activeCasts);

		std::vector<std::vector<DeclarationNode *>> scopeStack;

		// 1. Level 0: Biến toàn cục (File scope)
		std::vector<DeclarationNode *> globalDecls;
		if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
			auto mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
			if (mainInfo && !mainInfo->scopes.scopes.empty()) {
				const auto &fileScope = mainInfo->scopes.scopes.front();
				for (const auto &[nameId, decl] : fileScope) {
					if (!decl || !decl->isGlobal) continue;
					if (decl->mode && compiler.mainSource && decl->mode != compiler.mainSource) continue;
					if (decl->line == 0 || decl->line < line || (decl->line == line && decl->col <= col)) {
						globalDecls.push_back(decl);
					}
				}
			}
		}
		scopeStack.push_back(std::move(globalDecls));

		// 2. Các tầng scope hàm / block / loop / closure bao bọc (line, col)
		CreateFuncNode *enclosingFunc = nullptr;
		const size_t startNewFuncs = compiler.getBaselineNewFunctionsCount();
		for (size_t i = startNewFuncs; i < compiler.parserContext.newFunctions.getSize(); ++i) {
			auto *fn = compiler.parserContext.newFunctions[i];
			if (!fn) continue;
			if (fn->mode && compiler.mainSource && fn->mode != compiler.mainSource) continue;
			if (fn->id < compiler.parserContext.functionInfo.size()) {
				auto *fInfo = compiler.parserContext.functionInfo[fn->id];
				if (fInfo && isFuncContainsPos(fn, fInfo, line, col)) {
					if (!enclosingFunc || fn->line >= enclosingFunc->line) {
						enclosingFunc = fn;
					}
				}
			}
		}

		if (enclosingFunc) {
			auto *fInfo = compiler.parserContext.functionInfo[enclosingFunc->id];
			std::vector<DeclarationNode *> paramDecls;
			if (enclosingFunc->parameter) {
				for (auto *p : enclosingFunc->parameter->parameters) {
					if (p) paramDecls.push_back(p);
				}
			}
			scopeStack.push_back(std::move(paramDecls));
			collectScopesInBlock(compiler, fInfo->body, line, col, scopeStack);
		} else {
			if (compiler.parserContext.mainFunctionId < compiler.parserContext.functionInfo.size()) {
				auto *mainInfo = compiler.parserContext.functionInfo[compiler.parserContext.mainFunctionId];
				if (mainInfo) {
					collectScopesInBlock(compiler, mainInfo->body, line, col, scopeStack);
				}
			}
		}

		// 3. Nếu vị trí nằm trong CreateClosureNode
		for (auto *closure : compiler.parserContext.allClosureNode) {
			if (closure && isClosureContainsPos(closure, line, col)) {
				std::vector<DeclarationNode *> closureParamDecls;
				if (closure->parameter) {
					for (auto *p : closure->parameter->parameters) {
						if (p) closureParamDecls.push_back(p);
					}
				}
				scopeStack.push_back(std::move(closureParamDecls));
				collectScopesInBlock(compiler, closure->body, line, col, scopeStack);
				break;
			}
		}

		// 4. Khử che (Shadowing): Duyệt từ tầng trong cùng ra ngoài cùng
		std::unordered_set<std::string> seenNames;
		std::vector<DeclarationNode *> visibleDecls;

		for (auto it = scopeStack.rbegin(); it != scopeStack.rend(); ++it) {
			for (auto declIt = it->rbegin(); declIt != it->rend(); ++declIt) {
				DeclarationNode *decl = *declIt;
				if (!decl) continue;
				std::string name;
				if (!decl->name.empty()) {
					name = std::string(decl->name);
				} else if (decl->baseName < compiler.parserContext.lexerString.size()) {
					name = std::string(compiler.parserContext.lexerString[decl->baseName]);
				}
				if (name.empty() || name[0] == '.') continue;
				if (name == "this") continue;
				if (seenNames.insert(name).second) {
					visibleDecls.push_back(decl);
				}
			}
		}

		std::reverse(visibleDecls.begin(), visibleDecls.end());

		// 5. Chuyển thành Adapter::ListVar
		for (auto *decl : visibleDecls) {
			std::string name;
			if (!decl->name.empty()) {
				name = std::string(decl->name);
			} else if (decl->baseName < compiler.parserContext.lexerString.size()) {
				name = std::string(compiler.parserContext.lexerString[decl->baseName]);
			}

			typename Adapter::TypeResult typeRes;
			if (decl->classDeclaration) {
				typeRes = buildTypeMeta<Adapter>(compiler, decl->classDeclaration);
			} else {
				typeRes = buildTypeMetaFromClassId<Adapter>(compiler, decl->classId, decl->nullable);
			}

			applyActiveSmartCastToTypeMeta<Adapter>(compiler, typeRes, decl, name, activeCasts);

			bool isStatic = decl->isGlobal;
			bool isVal = decl->isVal;
			bool isLateinit = decl->isLateInit;
			bool hasDefault = decl->hasInitialValue;

			Adapter::appendList(resultList, Adapter::makeVar(name, std::move(typeRes), isStatic, isVal, isLateinit, hasDefault));
		}

		return resultList;
	}
};

} // namespace Autolang

#endif
