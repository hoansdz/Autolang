#ifndef AUTOLANG_STANDARD_LIBRARY_CATALOG_HPP
#define AUTOLANG_STANDARD_LIBRARY_CATALOG_HPP

#include "frontend/lexer/Lexer.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace Autolang {

struct ParserContext;
struct LibraryData;

// Immutable, process-lifetime tokenized entry for a single built-in standard library.
// Contains NO ACompiler*, AVM*, ANotifier*, AObject*, PyObject*, JS handle, or mutable state.
struct StandardLibraryTokenEntry {
	std::string path;
	uint64_t sourceHash = 0;
	size_t sourceLength = 0;
	// Strings interned beyond the fixed built-in keyword table (IDs >= baseStringCount).
	size_t baseStringCount = 0;
	std::vector<std::string> strings;
	std::vector<Lexer::Token> tokens;
	Lexer::Estimate estimate;
	bool hasError = false;

	size_t approximateBytes() const noexcept;
};

struct StandardLibraryCatalogStats {
	uint64_t lexCount = 0;
	uint64_t cacheHits = 0;
	size_t entryCount = 0;
	size_t totalTokens = 0;
	size_t totalStrings = 0;
	size_t approximateBytes = 0;
};

// Thread-safe singleton catalog sharing immutable tokenized standard library data
// across all ACompiler instances in the process.
class StandardLibraryCatalog {
public:
	static StandardLibraryCatalog &instance();

	// Populates library->lexerContext.tokens and estimate from the shared immutable catalog.
	// Lexes the source at most once per (path, sourceLength, sourceHash) per process.
	// Returns true on success (false if lexing produced an error, in which case caller falls back).
	bool loadIntoLibrary(ParserContext &context, LibraryData *library);

	StandardLibraryCatalogStats getStats() const;

private:
	StandardLibraryCatalog() = default;
	StandardLibraryCatalog(const StandardLibraryCatalog &) = delete;
	StandardLibraryCatalog &operator=(const StandardLibraryCatalog &) = delete;

	static uint64_t computeHash(std::string_view sv) noexcept;
	static bool tokenUsesStringIndex(Lexer::TokenType type) noexcept;

	std::shared_ptr<const StandardLibraryTokenEntry>
	getOrLex(const std::string &path, std::string_view source,
	         const ParserContext &templateContext);

	mutable std::mutex mutex_;
	HashMap<std::string, std::shared_ptr<const StandardLibraryTokenEntry>> entries_;
	std::atomic<uint64_t> lexCount_{0};
	std::atomic<uint64_t> cacheHits_{0};
};

} // namespace Autolang

#endif // AUTOLANG_STANDARD_LIBRARY_CATALOG_HPP
