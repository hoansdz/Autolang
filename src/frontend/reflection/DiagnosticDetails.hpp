#ifndef DIAGNOSTIC_DETAILS_HPP
#define DIAGNOSTIC_DETAILS_HPP

#include <string>
#include <utility>
#include <vector>

namespace Autolang {

// Structured part of a compile error, so tools do not have to parse the message
struct DiagnosticDetails {
	// Existing names close to the misspelled one, closest first
	std::vector<std::string> suggestions;
	// Type names of a type mismatch, empty for other errors
	std::string expectedType;
	std::string actualType;

	static DiagnosticDetails names(std::vector<std::string> suggestions) {
		DiagnosticDetails details;
		details.suggestions = std::move(suggestions);
		return details;
	}
	static DiagnosticDetails typeMismatch(std::string expectedType, std::string actualType) {
		DiagnosticDetails details;
		details.expectedType = std::move(expectedType);
		details.actualType = std::move(actualType);
		return details;
	}
};

} // namespace Autolang

#endif
