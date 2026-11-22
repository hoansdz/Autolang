#ifndef REFLECTION_META_HPP
#define REFLECTION_META_HPP

#include "shared/Type.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <third_party/ankerl/unordered_dense.h>

namespace Autolang {

struct Diagnostic {
	std::string file;
	uint32_t line = 0;
	uint32_t col = 0;
	uint32_t endLine = 0;
	uint32_t endCol = 0;
	std::string code;
	std::string message;
	std::string severity = "error";
};

struct TypeMeta {
	std::optional<uint32_t> classId;
	std::string name;
	bool nullable = false;
	bool isGeneric = false;
	std::vector<TypeMeta> inputs;
};

struct VarMeta {
	std::string name;
	TypeMeta type;
	bool isStatic = false;
	bool isVal = false;
	bool isLateinit = false;
	bool hasDefault = false;
};

struct GenericMeta {
	std::string name;
	bool mustBeExtends = false;
	std::optional<uint32_t> extendClassId;
};

struct FunctionMeta {
	uint32_t id = 0;
	std::string name;
	std::string library;
	std::optional<uint32_t> ownerClassId;
	bool isStatic = false;
	bool hasTrailingClosure = false;
	bool isInfix = false;
	int infixPrecedence = -1;
	std::vector<VarMeta> params;
	TypeMeta returnType;
	// Text of @description("...") on the function (empty if absent)
	std::string description;
	std::vector<GenericMeta> generics;
};

struct ClassMeta {
	uint32_t classId = 0;
	std::string name;
	std::string library;
	std::vector<GenericMeta> generics;
	std::vector<VarMeta> properties;
	ankerl::unordered_dense::map<std::string, std::vector<FunctionMeta>> functions;
	std::vector<std::string> enumEntries;
	// Text of @description("...") on the class (empty if absent)
	std::string description;
};

struct CheckResult {
	bool ok = true;
	std::vector<Diagnostic> diagnostics;
};

struct ScriptSymbols {
	std::vector<ClassMeta> classes;
	std::vector<FunctionMeta> functions;
	std::vector<VarMeta> globals;
};

struct LibraryMeta {
	std::string name;
	bool autoImport = false;
	bool loaded = false;
};

struct AliasMeta {
	std::string name;
	std::string target;
};

struct IntrinsicMeta {
	std::string name;
	std::string returnClass;
	bool nullable = false;
	bool elementFromArguments = false;
	int minArgs = 0;
	int maxArgs = -1;
};

struct ScopeFunctionMeta {
	std::string name;
	std::string description;
	bool passAsArgument = false;
	bool returnsSelf = false;
};

} // namespace Autolang

#endif
