#ifndef AUTOLANG_STRUCTURED_DIAGNOSTICS_HPP
#define AUTOLANG_STRUCTURED_DIAGNOSTICS_HPP

#include "frontend/ACompiler.hpp"
#include "frontend/reflection/ReflectionMeta.hpp"
#include "shared/ErrorCodes.hpp"
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {
namespace StructuredDiagnostics {

inline void enrichDiagnostic(Diagnostic &d,
                             DiagnosticPhase forcedPhase = DiagnosticPhase::Compile,
                             ErrorCode forcedCode = ErrorCode::None) {
	ErrorCode ec = (forcedCode != ErrorCode::None)
	                   ? forcedCode
	                   : mapLegacyCodeToErrorCode(d.code, d.message);
	if (d.errorCode.empty()) {
		d.errorCode = errorCodeToString(ec);
	}
	if (d.category.empty()) {
		d.category = diagnosticCategoryToString(errorCodeCategory(ec));
	}
	if (d.phase.empty()) {
		DiagnosticPhase phase = (forcedPhase != DiagnosticPhase::Compile)
		                            ? forcedPhase
		                            : inferDiagnosticPhase(ec);
		d.phase = diagnosticPhaseToString(phase);
	}
	if (d.endLine == 0 && d.line > 0) {
		d.endLine = d.line;
	}
	if (d.col == 0 && d.line > 0) {
		d.col = 1;
	}
	if (d.endCol == 0 && d.col > 0) {
		d.endCol = d.col + 1;
	}
	if (d.structuredSuggestions.empty() && !d.suggestions.empty()) {
		for (const auto &s : d.suggestions) {
			DiagnosticSuggestion sug;
			sug.message = "Did you mean '" + s + "'?";
			sug.replacement = s;
			SourceRange sr;
			sr.file = d.file;
			sr.line = d.line;
			sr.col = d.col;
			sr.endLine = d.endLine;
			sr.endCol = d.endCol;
			sug.range = sr;
			d.structuredSuggestions.push_back(std::move(sug));
		}
	}
	if (d.structuredSuggestions.empty()) {
		switch (ec) {
			case ErrorCode::TypeMismatch:
				if (!d.expectedType.empty() && !d.actualType.empty()) {
					DiagnosticSuggestion sug;
					sug.message = "Convert the expression from '" + d.actualType +
					              "' to '" + d.expectedType + "'";
					d.structuredSuggestions.push_back(std::move(sug));
				}
				break;
			case ErrorCode::NullableAccess:
			case ErrorCode::NullableMismatch: {
				DiagnosticSuggestion sug;
				sug.message = "Check for null before accessing or use safe call ?. or Elvis operator";
				d.structuredSuggestions.push_back(std::move(sug));
				break;
			}
			case ErrorCode::GenericCannotInfer:
			case ErrorCode::GenericMismatch: {
				DiagnosticSuggestion sug;
				sug.message = "Specify explicit generic type arguments matching the declared signature";
				d.structuredSuggestions.push_back(std::move(sug));
				break;
			}
			case ErrorCode::ImportNotFound: {
				DiagnosticSuggestion sug;
				sug.message = "Verify the import path and ensure the library is registered and enabled";
				d.structuredSuggestions.push_back(std::move(sug));
				break;
			}
			case ErrorCode::ArgumentCountMismatch: {
				DiagnosticSuggestion sug;
				sug.message = "Check the function signature and supply the required number of arguments";
				d.structuredSuggestions.push_back(std::move(sug));
				break;
			}
			default:
				break;
		}
	}
}

inline Diagnostic buildRuntimeDiagnostic(const ACompiler &compiler) {
	Diagnostic d;
	ErrorCode ec = compiler.vm.terminationErrorCode;
	if (ec == ErrorCode::None) {
		switch (compiler.vm.terminationReason) {
			case TerminationReason::Cancelled:
				ec = ErrorCode::Cancelled;
				break;
			case TerminationReason::ExecutionTimeout:
				ec = ErrorCode::LimitTimeout;
				break;
			case TerminationReason::OpcodeLimitExceeded:
				ec = ErrorCode::LimitOpcode;
				break;
			case TerminationReason::MemoryLimitExceeded:
				ec = ErrorCode::MemoryLimitExceeded;
				break;
			case TerminationReason::NativeCallLimitExceeded:
				ec = ErrorCode::LimitNativeCall;
				break;
			case TerminationReason::CapabilityDenied:
				ec = ErrorCode::CapabilityDenied;
				break;
			case TerminationReason::DryRunViolation:
				ec = ErrorCode::DryRunMockMissing;
				break;
			case TerminationReason::InternalError:
				ec = ErrorCode::InternalError;
				break;
			default:
				ec = ErrorCode::RuntimeError;
				break;
		}
	}
	std::string msg = compiler.exceptionMessage ? compiler.exceptionMessage : "";
	if (msg.empty() && !compiler.vm.terminationMessage.empty()) {
		msg = compiler.vm.terminationMessage;
	}
	// Error codes are propagated directly from the throw site (no message guessing).

	d.code = errorCodeToString(ec);
	d.errorCode = errorCodeToString(ec);
	d.category = diagnosticCategoryToString(errorCodeCategory(ec));
	d.phase = diagnosticPhaseToString(DiagnosticPhase::Runtime);
	d.severity = "error";
	d.message = msg;

	if (compiler.lastExceptionInfo.has_value()) {
		const auto &ex = *compiler.lastExceptionInfo;
		d.file = ex.file;
		d.line = ex.line;
		d.col = ex.col > 0 ? ex.col : (ex.line > 0 ? 1 : 0);
		d.endLine = d.line;
		d.endCol = d.col > 0 ? (d.col + 1) : 0;
		for (size_t i = 1; i < ex.stackTrace.size() && i < 8; ++i) {
			const auto &sf = ex.stackTrace[i];
			RelatedInformation rel;
			rel.range.file = sf.file;
			rel.range.line = sf.line;
			rel.range.col = sf.col > 0 ? sf.col : (sf.line > 0 ? 1 : 0);
			rel.range.endLine = sf.line;
			rel.range.endCol = rel.range.col > 0 ? (rel.range.col + 1) : 0;
			rel.message = "Called from '" + sf.functionName + "'";
			d.relatedInformation.push_back(std::move(rel));
		}
	}
	return d;
}

inline std::vector<Diagnostic> collect(const ACompiler &compiler) {
	std::vector<Diagnostic> out;
	out.reserve(compiler.parserContext.diagnostics.size() + 1);
	for (const auto &raw : compiler.parserContext.diagnostics) {
		Diagnostic d = raw;
		enrichDiagnostic(d);
		out.push_back(std::move(d));
	}
	if (compiler.exceptionMessage != nullptr ||
	    compiler.vm.terminationReason == TerminationReason::Cancelled ||
	    compiler.vm.terminationReason == TerminationReason::ExecutionTimeout ||
	    compiler.vm.terminationReason == TerminationReason::OpcodeLimitExceeded ||
	    compiler.vm.terminationReason == TerminationReason::MemoryLimitExceeded ||
	    compiler.vm.terminationReason == TerminationReason::NativeCallLimitExceeded ||
	    compiler.vm.terminationReason == TerminationReason::CapabilityDenied ||
	    compiler.vm.terminationReason == TerminationReason::DryRunViolation ||
	    compiler.vm.terminationReason == TerminationReason::InternalError) {
		out.push_back(buildRuntimeDiagnostic(compiler));
	}
	return out;
}

inline nlohmann::json toStructuredJson(const Diagnostic &d) {
	Diagnostic copy = d;
	enrichDiagnostic(copy);

	nlohmann::json j;
	j["code"] = copy.errorCode;
	j["legacyCode"] = copy.code;
	j["severity"] = copy.severity;
	j["category"] = copy.category;
	j["phase"] = copy.phase;
	j["message"] = copy.message;
	j["file"] = copy.file;
	j["range"] = {
	    {"start", {{"line", copy.line}, {"column", copy.col}}},
	    {"end", {{"line", copy.endLine}, {"column", copy.endCol}}}
	};
	j["expected"] = copy.expectedType.empty() ? nlohmann::json(nullptr) : nlohmann::json(copy.expectedType);
	j["actual"] = copy.actualType.empty() ? nlohmann::json(nullptr) : nlohmann::json(copy.actualType);

	nlohmann::json sugs = nlohmann::json::array();
	for (const auto &s : copy.structuredSuggestions) {
		nlohmann::json sj;
		sj["message"] = s.message;
		if (s.replacement.has_value() && s.range.has_value()) {
			sj["edit"] = {
			    {"range",
			     {{"start", {{"line", s.range->line}, {"column", s.range->col}}},
			      {"end", {{"line", s.range->endLine}, {"column", s.range->endCol}}}}},
			    {"newText", *s.replacement}
			};
		}
		sugs.push_back(std::move(sj));
	}
	j["suggestions"] = std::move(sugs);

	nlohmann::json rels = nlohmann::json::array();
	for (const auto &r : copy.relatedInformation) {
		rels.push_back({
		    {"range",
		     {{"start", {{"line", r.range.line}, {"column", r.range.col}}},
		      {"end", {{"line", r.range.endLine}, {"column", r.range.endCol}}}}},
		    {"file", r.range.file},
		    {"message", r.message}
		});
	}
	j["relatedInformation"] = std::move(rels);
	return j;
}

inline std::string collectJson(const ACompiler &compiler) {
	nlohmann::json arr = nlohmann::json::array();
	for (const auto &d : collect(compiler)) {
		arr.push_back(toStructuredJson(d));
	}
	return arr.dump();
}

} // namespace StructuredDiagnostics
} // namespace Autolang

#endif
