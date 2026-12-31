#ifndef REFLECTION_META_HPP
#define REFLECTION_META_HPP

#include "frontend/reflection/DiagnosticDetails.hpp"
#include "shared/ErrorCodes.hpp"
#include "shared/Type.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <third_party/ankerl/unordered_dense.h>

namespace Autolang {

struct SourcePosition {
	uint32_t line = 0; // 1-based
	uint32_t col = 0;  // 1-based, Unicode code point
};

struct SourceRange {
	std::string file;
	uint32_t line = 0;    // 1-based
	uint32_t col = 0;     // 1-based, Unicode code point
	uint32_t endLine = 0; // 1-based
	uint32_t endCol = 0;  // 1-based, exclusive
};

struct DiagnosticSuggestion {
	std::string message;
	std::optional<std::string> replacement;
	std::optional<SourceRange> range;
};

struct RelatedInformation {
	SourceRange range;
	std::string message;
};

struct Diagnostic : DiagnosticDetails {
	std::string file;
	uint32_t line = 0;
	uint32_t col = 0;
	uint32_t endLine = 0;
	uint32_t endCol = 0;
	std::string code;      // Legacy code kept for backward compatibility
	std::string errorCode; // Standardized AL_* error code
	std::string category;  // e.g. "type", "symbol", "limit", "runtime"
	std::string phase;     // "lex" | "parse" | "compile" | "runtime"
	std::string message;
	std::string severity = "error";
	std::vector<DiagnosticSuggestion> structuredSuggestions;
	std::vector<RelatedInformation> relatedInformation;
};

enum class ApiSchemaFormat : uint8_t {
	Json = 0,
	Markdown = 1,
	Compact = 2
};

struct ApiSchemaOptions {
	ApiSchemaFormat format = ApiSchemaFormat::Json;
	bool includeBuiltins = true;
	bool includeStandardLibrary = true;
	bool includeNativeLibraries = true;
	bool includeDocumentation = true;
	bool includePrivate = false;
	std::vector<std::string> libraries;
	std::vector<std::string> classes;
};

struct TypeMeta {
	std::optional<uint32_t> classId;
	std::string name;
	bool nullable = false;
	bool isGeneric = false;
	std::vector<TypeMeta> inputs;
};

struct VarMeta {
	std::string id;
	std::string name;
	std::string kind;
	std::string module;
	std::string parentId;
	TypeMeta type;
	bool isStatic = false;
	bool isVal = false;
	bool isLateinit = false;
	bool hasDefault = false;
	std::optional<SourceRange> range;
	std::optional<SourceRange> selectionRange;
};

struct GenericMeta {
	std::string name;
	bool mustBeExtends = false;
	std::optional<uint32_t> extendClassId;
};

struct FunctionMeta {
	uint32_t id = 0;
	std::string symbolId;
	std::string name;
	std::string kind;
	std::string library;
	std::string module;
	std::string parentId;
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
	std::optional<SourceRange> range;
	std::optional<SourceRange> selectionRange;
};

struct ClassMeta {
	uint32_t classId = 0;
	std::string symbolId;
	std::string name;
	std::string kind;
	std::string library;
	std::string module;
	std::vector<GenericMeta> generics;
	std::vector<VarMeta> properties;
	ankerl::unordered_dense::map<std::string, std::vector<FunctionMeta>> functions;
	std::vector<std::string> enumEntries;
	// Text of @description("...") on the class (empty if absent)
	std::string description;
	std::optional<SourceRange> range;
	std::optional<SourceRange> selectionRange;
};

struct SymbolLocation {
	std::string symbolId;
	std::string name;
	std::string kind;
	std::string module;
	std::string type;
	std::string signature;
	std::string description;
	bool isBuiltin = false;
	std::optional<SourceRange> range;
	std::optional<SourceRange> selectionRange;
};

struct ReferenceItem {
	std::string symbolId;
	SourceRange range;
	std::string kind; // "declaration" | "read" | "write" | "call" | "type_reference"
};

struct TextEdit {
	SourceRange range;
	std::string newText;
};

struct PrepareRenameResult {
	bool canRename = false;
	std::string placeholder;
	std::optional<SourceRange> range;
	std::string reason;
};

struct RenameResult {
	bool ok = false;
	std::vector<TextEdit> edits;
	std::string reason;
};

struct CompletionItem {
	std::string label;
	std::string kind; // "variable" | "property" | "method" | "function" | "class" | "enum" | "enum_member" | "keyword"
	std::string detail;
	std::string documentation;
	std::string insertText;
	bool isStatic = false;
	bool isVal = false;
};

struct SignatureParameterInfo {
	std::string label;
	std::string type;
	bool hasDefault = false;
};

struct SignatureInfo {
	std::string label;
	std::string documentation;
	std::string returnType;
	std::vector<SignatureParameterInfo> parameters;
};

struct SignatureHelpResult {
	std::vector<SignatureInfo> signatures;
	uint32_t activeSignature = 0;
	uint32_t activeParameter = 0;
};

struct CheckResult {
	bool ok = true;
	std::vector<Diagnostic> diagnostics;
};

// Chẩn đoán của mã chưa viết xong. provisional: lỗi có thể tự hết khi khối còn mở được viết tiếp
struct PartialDiagnostic : Diagnostic {
	bool provisional = false;
};

struct BlockPosition {
	uint32_t line = 0; // 1-based
	uint32_t col = 0;  // 1-based, Unicode code point
};

struct BlockSpan {
	uint32_t line = 0;    // dòng của '{'
	uint32_t endLine = 0; // dòng của '}'
};

struct PartialCheckResult {
	std::string state;  // "incomplete" | "checked"
	std::string reason; // "" | "paren" | "bracket" | "string" | "template" | "comment"
	bool ok = true;     // không có lỗi nào ngoài lỗi provisional
	std::vector<PartialDiagnostic> diagnostics;
	std::vector<BlockPosition> openBlocks; // khối ngoài đứng trước
	std::vector<BlockSpan> closedBlocks;   // theo thứ tự đóng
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
