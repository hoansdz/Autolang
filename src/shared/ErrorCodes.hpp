#ifndef AUTOLANG_ERROR_CODES_HPP
#define AUTOLANG_ERROR_CODES_HPP

#include <cstdint>
#include <string>
#include <string_view>

namespace Autolang {

enum class DiagnosticCategory : uint8_t {
	None = 0,
	Lex,
	Parse,
	Type,
	Generic,
	Nullable,
	Symbol,
	Import,
	Runtime,
	Memory,
	Limit,
	Native,
	Capability,
	DryRun,
	Cancellation,
	Internal
};

enum class DiagnosticPhase : uint8_t {
	Lex = 0,
	Parse,
	Compile,
	Runtime
};

enum class ErrorCode : uint16_t {
	None = 0,

	// Lexer errors
	LexError,
	LexInvalidChar,
	LexUnterminatedString,
	LexInvalidNumber,

	// Parse errors
	ParseSyntax,
	ParseUnexpectedToken,
	ParseUnclosedBracket,

	// Type errors
	TypeMismatch,
	TypeInvalidCast,
	TypeValReassignment,
	TypeVisibility,
	TypeAbstractNotImplemented,

	// Generic errors
	GenericMismatch,
	GenericCannotInfer,
	GenericBoundViolation,

	// Nullable errors
	NullableAccess,
	NullableMismatch,

	// Symbol / Resolution errors
	SymbolNotFound,
	SymbolRedefinition,
	FunctionNotFound,
	MemberNotFound,
	ArgumentCountMismatch,
	OverloadNotFound,

	// Import errors
	ImportNotFound,
	ImportError,

	// Runtime errors
	RuntimeError,
	RuntimeDivisionByZero,
	RuntimeNullPointer,
	RuntimeIndexOutOfBounds,
	RuntimeStackOverflow,
	RuntimeAssertionFailed,

	// Memory errors
	MemoryLimitExceeded,

	// Limit errors
	LimitOpcode,
	LimitTimeout,
	LimitNativeCall,

	// Native errors
	NativeError,
	NativeNotFound,
	NativeCheckOnly,

	// Capability errors
	CapabilityDenied,
	CapabilityUnknown,

	// Dry run & mock errors
	DryRunMockMissing,
	DryRunInvalidMock,
	DryRunUnsupportedOperation,

	// Cancellation
	Cancelled,

	// Compiled Program & Typed I/O errors
	ProgramDisposed,
	ProgramInvalidated,
	CompilerDisposed,
	ProgramBindingMismatch,
	InputValidationError,
	InputMissing,
	InputTypeMismatch,

	// Internal
	InternalError,

	// Non-error warnings
	Warning
};

struct ErrorCodeInfo {
	ErrorCode code;
	const char *id;
	DiagnosticCategory category;
	const char *defaultSeverity;
	DiagnosticPhase defaultPhase;
	const char *legacyCode;
};

// Centralized single-source-of-truth registry for all standardized error codes.
inline const ErrorCodeInfo &getErrorCodeInfo(ErrorCode code) noexcept {
	static constexpr ErrorCodeInfo kRegistry[] = {
	    {ErrorCode::None, "", DiagnosticCategory::None, "error", DiagnosticPhase::Compile, "SYNTAX"},
	    // Lexer
	    {ErrorCode::LexError, "AL_LEX_ERROR", DiagnosticCategory::Lex, "error", DiagnosticPhase::Lex, "SYNTAX"},
	    {ErrorCode::LexInvalidChar, "AL_LEX_INVALID_CHAR", DiagnosticCategory::Lex, "error", DiagnosticPhase::Lex, "SYNTAX"},
	    {ErrorCode::LexUnterminatedString, "AL_LEX_UNTERMINATED_STRING", DiagnosticCategory::Lex, "error", DiagnosticPhase::Lex, "SYNTAX"},
	    {ErrorCode::LexInvalidNumber, "AL_LEX_INVALID_NUMBER", DiagnosticCategory::Lex, "error", DiagnosticPhase::Lex, "SYNTAX"},
	    // Parse
	    {ErrorCode::ParseSyntax, "AL_PARSE_SYNTAX", DiagnosticCategory::Parse, "error", DiagnosticPhase::Parse, "SYNTAX"},
	    {ErrorCode::ParseUnexpectedToken, "AL_PARSE_UNEXPECTED_TOKEN", DiagnosticCategory::Parse, "error", DiagnosticPhase::Parse, "SYNTAX"},
	    {ErrorCode::ParseUnclosedBracket, "AL_PARSE_UNCLOSED_BRACKET", DiagnosticCategory::Parse, "error", DiagnosticPhase::Parse, "SYNTAX"},
	    // Type
	    {ErrorCode::TypeMismatch, "AL_TYPE_MISMATCH", DiagnosticCategory::Type, "error", DiagnosticPhase::Compile, "TYPE_MISMATCH"},
	    {ErrorCode::TypeInvalidCast, "AL_TYPE_INVALID_CAST", DiagnosticCategory::Type, "error", DiagnosticPhase::Compile, "TYPE_MISMATCH"},
	    {ErrorCode::TypeValReassignment, "AL_TYPE_VAL_REASSIGNMENT", DiagnosticCategory::Type, "error", DiagnosticPhase::Compile, "VAL_REASSIGNMENT"},
	    {ErrorCode::TypeVisibility, "AL_TYPE_VISIBILITY", DiagnosticCategory::Type, "error", DiagnosticPhase::Compile, "VISIBILITY"},
	    {ErrorCode::TypeAbstractNotImplemented, "AL_TYPE_ABSTRACT_NOT_IMPLEMENTED", DiagnosticCategory::Type, "error", DiagnosticPhase::Compile, "ABSTRACT_MEMBER_NOT_IMPLEMENTED"},
	    // Generic
	    {ErrorCode::GenericMismatch, "AL_GENERIC_MISMATCH", DiagnosticCategory::Generic, "error", DiagnosticPhase::Compile, "CANNOT_INFER_TYPE_PARAM"},
	    {ErrorCode::GenericCannotInfer, "AL_GENERIC_CANNOT_INFER", DiagnosticCategory::Generic, "error", DiagnosticPhase::Compile, "CANNOT_INFER_TYPE_PARAM"},
	    {ErrorCode::GenericBoundViolation, "AL_GENERIC_BOUND_VIOLATION", DiagnosticCategory::Generic, "error", DiagnosticPhase::Compile, "CANNOT_INFER_TYPE_PARAM"},
	    // Nullable
	    {ErrorCode::NullableAccess, "AL_NULLABLE_ACCESS", DiagnosticCategory::Nullable, "error", DiagnosticPhase::Compile, "NULLABLE_NOT_CHECKED"},
	    {ErrorCode::NullableMismatch, "AL_NULLABLE_MISMATCH", DiagnosticCategory::Nullable, "error", DiagnosticPhase::Compile, "NULLABLE_NOT_CHECKED"},
	    // Symbol
	    {ErrorCode::SymbolNotFound, "AL_SYMBOL_NOT_FOUND", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "UNRESOLVED_NAME"},
	    {ErrorCode::SymbolRedefinition, "AL_SYMBOL_REDEFINITION", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "SYNTAX"},
	    {ErrorCode::FunctionNotFound, "AL_FUNCTION_NOT_FOUND", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "OVERLOAD_NOT_FOUND"},
	    {ErrorCode::MemberNotFound, "AL_MEMBER_NOT_FOUND", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "OVERLOAD_NOT_FOUND"},
	    {ErrorCode::ArgumentCountMismatch, "AL_ARGUMENT_COUNT_MISMATCH", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "OVERLOAD_NOT_FOUND"},
	    {ErrorCode::OverloadNotFound, "AL_OVERLOAD_NOT_FOUND", DiagnosticCategory::Symbol, "error", DiagnosticPhase::Compile, "OVERLOAD_NOT_FOUND"},
	    // Import
	    {ErrorCode::ImportNotFound, "AL_IMPORT_NOT_FOUND", DiagnosticCategory::Import, "error", DiagnosticPhase::Compile, "SYNTAX"},
	    {ErrorCode::ImportError, "AL_IMPORT_ERROR", DiagnosticCategory::Import, "error", DiagnosticPhase::Compile, "SYNTAX"},
	    // Runtime
	    {ErrorCode::RuntimeError, "AL_RUNTIME_ERROR", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::RuntimeDivisionByZero, "AL_RUNTIME_DIVISION_BY_ZERO", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::RuntimeNullPointer, "AL_RUNTIME_NULL_POINTER", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::RuntimeIndexOutOfBounds, "AL_RUNTIME_INDEX_OUT_OF_BOUNDS", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::RuntimeStackOverflow, "AL_RUNTIME_STACK_OVERFLOW", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::RuntimeAssertionFailed, "AL_RUNTIME_ASSERTION_FAILED", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Memory
	    {ErrorCode::MemoryLimitExceeded, "AL_MEMORY_LIMIT_EXCEEDED", DiagnosticCategory::Memory, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Limit
	    {ErrorCode::LimitOpcode, "AL_LIMIT_OPCODE", DiagnosticCategory::Limit, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::LimitTimeout, "AL_LIMIT_TIMEOUT", DiagnosticCategory::Limit, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::LimitNativeCall, "AL_LIMIT_NATIVE_CALL", DiagnosticCategory::Limit, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Native
	    {ErrorCode::NativeError, "AL_NATIVE_ERROR", DiagnosticCategory::Native, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::NativeNotFound, "AL_NATIVE_NOT_FOUND", DiagnosticCategory::Native, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::NativeCheckOnly, "AL_NATIVE_CHECK_ONLY", DiagnosticCategory::Native, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Capability
	    {ErrorCode::CapabilityDenied, "AL_CAPABILITY_DENIED", DiagnosticCategory::Capability, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::CapabilityUnknown, "AL_CAPABILITY_UNKNOWN", DiagnosticCategory::Capability, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Dry run & mock
	    {ErrorCode::DryRunMockMissing, "AL_DRY_RUN_MOCK_MISSING", DiagnosticCategory::DryRun, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::DryRunInvalidMock, "AL_DRY_RUN_INVALID_MOCK", DiagnosticCategory::DryRun, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::DryRunUnsupportedOperation, "AL_DRY_RUN_UNSUPPORTED_OPERATION", DiagnosticCategory::DryRun, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Cancellation
	    {ErrorCode::Cancelled, "AL_CANCELLED", DiagnosticCategory::Cancellation, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Compiled Program & Typed I/O
	    {ErrorCode::ProgramDisposed, "AL_PROGRAM_DISPOSED", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::ProgramInvalidated, "AL_PROGRAM_INVALIDATED", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::CompilerDisposed, "AL_COMPILER_DISPOSED", DiagnosticCategory::Runtime, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::ProgramBindingMismatch, "AL_PROGRAM_BINDING_MISMATCH", DiagnosticCategory::Native, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    {ErrorCode::InputValidationError, "AL_INPUT_VALIDATION_ERROR", DiagnosticCategory::Type, "error", DiagnosticPhase::Runtime, "TYPE_MISMATCH"},
	    {ErrorCode::InputMissing, "AL_INPUT_MISSING", DiagnosticCategory::Type, "error", DiagnosticPhase::Runtime, "TYPE_MISMATCH"},
	    {ErrorCode::InputTypeMismatch, "AL_INPUT_TYPE_MISMATCH", DiagnosticCategory::Type, "error", DiagnosticPhase::Runtime, "TYPE_MISMATCH"},
	    // Internal
	    {ErrorCode::InternalError, "AL_INTERNAL_ERROR", DiagnosticCategory::Internal, "error", DiagnosticPhase::Runtime, "SYNTAX"},
	    // Warning
	    {ErrorCode::Warning, "AL_WARNING", DiagnosticCategory::None, "warning", DiagnosticPhase::Compile, "WARNING"},
	};
	constexpr size_t kCount = sizeof(kRegistry) / sizeof(kRegistry[0]);
	size_t idx = static_cast<size_t>(code);
	if (idx < kCount && kRegistry[idx].code == code) {
		return kRegistry[idx];
	}
	for (const auto &entry : kRegistry) {
		if (entry.code == code) {
			return entry;
		}
	}
	return kRegistry[kCount - 2]; // AL_INTERNAL_ERROR
}

inline const char *errorCodeToString(ErrorCode code) noexcept {
	return getErrorCodeInfo(code).id;
}

inline DiagnosticCategory errorCodeCategory(ErrorCode code) noexcept {
	return getErrorCodeInfo(code).category;
}

inline const char *errorCodeDefaultSeverity(ErrorCode code) noexcept {
	return getErrorCodeInfo(code).defaultSeverity;
}

inline DiagnosticPhase inferDiagnosticPhase(ErrorCode code) noexcept {
	return getErrorCodeInfo(code).defaultPhase;
}

inline const char *errorCodeToLegacyCode(ErrorCode code) noexcept {
	return getErrorCodeInfo(code).legacyCode;
}

inline const char *diagnosticCategoryToString(DiagnosticCategory category) noexcept {
	switch (category) {
		case DiagnosticCategory::None: return "general";
		case DiagnosticCategory::Lex: return "lex";
		case DiagnosticCategory::Parse: return "parse";
		case DiagnosticCategory::Type: return "type";
		case DiagnosticCategory::Generic: return "generic";
		case DiagnosticCategory::Nullable: return "nullable";
		case DiagnosticCategory::Symbol: return "symbol";
		case DiagnosticCategory::Import: return "import";
		case DiagnosticCategory::Runtime: return "runtime";
		case DiagnosticCategory::Memory: return "memory";
		case DiagnosticCategory::Limit: return "limit";
		case DiagnosticCategory::Native: return "native";
		case DiagnosticCategory::Capability: return "capability";
		case DiagnosticCategory::DryRun: return "dry_run";
		case DiagnosticCategory::Cancellation: return "cancellation";
		case DiagnosticCategory::Internal: return "internal";
	}
	return "internal";
}

inline const char *diagnosticPhaseToString(DiagnosticPhase phase) noexcept {
	switch (phase) {
		case DiagnosticPhase::Lex: return "lex";
		case DiagnosticPhase::Parse: return "parse";
		case DiagnosticPhase::Compile: return "compile";
		case DiagnosticPhase::Runtime: return "runtime";
	}
	return "compile";
}

// Maps legacy compile-time diagnostic codes (SYNTAX, TYPE_MISMATCH, ...) to
// standardized ErrorCode values for backward compatibility with existing parser
// diagnostics that do not yet carry an explicit ErrorCode.
// Runtime errors MUST pass ErrorCode directly at the throw site.
inline ErrorCode mapLegacyCodeToErrorCode(std::string_view legacyCode,
                                          std::string_view message = {}) noexcept {
	if (legacyCode == "WARNING") return ErrorCode::Warning;
	if (legacyCode == "VAL_REASSIGNMENT") return ErrorCode::TypeValReassignment;
	if (legacyCode == "VISIBILITY") return ErrorCode::TypeVisibility;
	if (legacyCode == "ABSTRACT_MEMBER_NOT_IMPLEMENTED") return ErrorCode::TypeAbstractNotImplemented;
	if (legacyCode == "TYPE_MISMATCH") {
		if (message.find("cast") != std::string_view::npos ||
		    message.find("Cast") != std::string_view::npos) {
			return ErrorCode::TypeInvalidCast;
		}
		if (message.find("expects ") != std::string_view::npos &&
		    (message.find("argument") != std::string_view::npos ||
		     message.find("were given") != std::string_view::npos)) {
			return ErrorCode::ArgumentCountMismatch;
		}
		return ErrorCode::TypeMismatch;
	}
	if (legacyCode == "UNRESOLVED_NAME") return ErrorCode::SymbolNotFound;
	if (legacyCode == "CANNOT_INFER_TYPE_PARAM") {
		if (message.find("bound violation") != std::string_view::npos ||
		    message.find("constraint violation") != std::string_view::npos) {
			return ErrorCode::GenericBoundViolation;
		}
		if (message.find("Cannot infer") != std::string_view::npos ||
		    message.find("cannot infer") != std::string_view::npos ||
		    message.find("Ambiguous type inference") != std::string_view::npos) {
			return ErrorCode::GenericCannotInfer;
		}
		return ErrorCode::GenericMismatch;
	}
	if (legacyCode == "NULLABLE_NOT_CHECKED") {
		if (message.find("Nullability mismatch") != std::string_view::npos ||
		    message.find("Cannot assign nullable") != std::string_view::npos ||
		    message.find("Cannot pass null to non-null") != std::string_view::npos) {
			return ErrorCode::NullableMismatch;
		}
		return ErrorCode::NullableAccess;
	}
	if (legacyCode == "OVERLOAD_NOT_FOUND") {
		if (message.find("Cannot find function") != std::string_view::npos) {
			return ErrorCode::FunctionNotFound;
		}
		if (message.find("Cannot find member") != std::string_view::npos ||
		    message.find("has no member") != std::string_view::npos ||
		    message.find("has no property") != std::string_view::npos) {
			return ErrorCode::MemberNotFound;
		}
		if (message.find("argument") != std::string_view::npos &&
		    (message.find("expects") != std::string_view::npos ||
		     message.find("were provided") != std::string_view::npos ||
		     message.find("were given") != std::string_view::npos)) {
			return ErrorCode::ArgumentCountMismatch;
		}
		return ErrorCode::OverloadNotFound;
	}

	if (!message.empty()) {
		if (message.find("Unterminated string") != std::string_view::npos) {
			return ErrorCode::LexUnterminatedString;
		}
		if (message.find("Invalid character") != std::string_view::npos ||
		    message.find("Invalid UTF-8") != std::string_view::npos ||
		    message.find("Unsupported non-ASCII") != std::string_view::npos ||
		    message.find("Unexpected character") != std::string_view::npos) {
			return ErrorCode::LexInvalidChar;
		}
		if (message.find("Invalid number") != std::string_view::npos ||
		    message.find("Invalid numeric") != std::string_view::npos ||
		    message.find("Invalid hex") != std::string_view::npos ||
		    message.find("Invalid binary") != std::string_view::npos ||
		    message.find("Invalid octal") != std::string_view::npos) {
			return ErrorCode::LexInvalidNumber;
		}
		if (message.find("Unclosed ") != std::string_view::npos ||
		    message.find("unclosed ") != std::string_view::npos) {
			return ErrorCode::ParseUnclosedBracket;
		}
		if (message.find("Redefinition of") != std::string_view::npos ||
		    message.find("already defined") != std::string_view::npos) {
			return ErrorCode::SymbolRedefinition;
		}
		if (message.find("Native function name") != std::string_view::npos &&
		    message.find("could not be found") != std::string_view::npos) {
			return ErrorCode::NativeNotFound;
		}
		if (message.find("Cannot find import") != std::string_view::npos ||
		    (message.find("import") != std::string_view::npos &&
		     message.find("not found") != std::string_view::npos) ||
		    (message.find("File '") != std::string_view::npos &&
		     message.find("does not exist") != std::string_view::npos)) {
			return ErrorCode::ImportNotFound;
		}
		if (message.find("Type constraint violation") != std::string_view::npos) {
			return ErrorCode::GenericBoundViolation;
		}
		if (message.find("Unexpected token") != std::string_view::npos) {
			return ErrorCode::ParseUnexpectedToken;
		}
	}
	return ErrorCode::ParseSyntax;
}

} // namespace Autolang

#endif
