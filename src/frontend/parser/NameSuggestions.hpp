#ifndef NAME_SUGGESTIONS_HPP
#define NAME_SUGGESTIONS_HPP

#include "frontend/parser/node/OptimizeNode.hpp"
#include "frontend/reflection/DiagnosticDetails.hpp"
#include <algorithm>
#include <rapidfuzz/fuzz.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Autolang {

struct CompiledProgram;
struct ParserContext;

// Collects the existing names that are close to a name that cannot be found
class NameSuggestions {
  public:
	static constexpr double MIN_SCORE = 60.0;
	static constexpr size_t MAX_NAMES = 5;

	explicit NameSuggestions(std::string targetName) : targetName(std::move(targetName)) {}

	void add(std::string_view name, bool isFunction = false, const std::string &description = "") {
		double score = rapidfuzz::fuzz::ratio(targetName, name);
		if (score < MIN_SCORE) return;
		if (score > bestScore) {
			bestScore = score;
			bestName = name;
			bestDescription = description;
			bestIsFunction = isFunction;
		}
		candidates.emplace_back(score, std::string(name));
	}

	// False if nothing is close, or the closest name is the wanted one itself
	bool hasBest() const { return !bestName.empty() && bestName != targetName; }
	const std::string &best() const { return bestName; }
	const std::string &description() const { return bestDescription; }
	bool isFunction() const { return bestIsFunction; }

	std::string didYouMean() const {
		return hasBest() ? "\nDid you mean: '" + bestName + "'?" : "";
	}

	// The closest names, best first, without the wanted name itself
	std::vector<std::string> names() const {
		auto sorted = candidates;
		std::sort(sorted.begin(), sorted.end(), [&](const auto &a, const auto &b) {
			if (a.first != b.first) return a.first > b.first;
			bool aIsBest = a.second == bestName, bIsBest = b.second == bestName;
			if (aIsBest != bIsBest) return aIsBest;
			return a.second < b.second;
		});
		std::vector<std::string> result;
		for (auto &candidate : sorted) {
			if (candidate.second == targetName ||
			    std::find(result.begin(), result.end(), candidate.second) != result.end()) {
				continue;
			}
			result.push_back(std::move(candidate.second));
			if (result.size() == MAX_NAMES) break;
		}
		return result;
	}

	DiagnosticDetails details() const { return DiagnosticDetails::names(names()); }

  private:
	std::string targetName;
	std::string bestName;
	std::string bestDescription;
	bool bestIsFunction = false;
	double bestScore = 0.0;
	std::vector<std::pair<double, std::string>> candidates;
};

NameSuggestions suggestClassNames(in_func, std::string targetName);
NameSuggestions suggestFunctionNames(in_func, std::string targetName);

} // namespace Autolang

#endif
