#include "frontend/stdlib/StandardLibraryCatalog.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/ParserContext.hpp"

namespace Autolang {

size_t StandardLibraryTokenEntry::approximateBytes() const noexcept {
	size_t bytes = path.capacity();
	bytes += tokens.capacity() * sizeof(Lexer::Token);
	bytes += strings.capacity() * sizeof(std::string);
	for (const auto &s : strings) {
		bytes += s.capacity();
	}
	return bytes;
}

StandardLibraryCatalog &StandardLibraryCatalog::instance() {
	static StandardLibraryCatalog catalog;
	return catalog;
}

uint64_t StandardLibraryCatalog::computeHash(std::string_view sv) noexcept {
	return ankerl::unordered_dense::detail::wyhash::hash(sv.data(), sv.size());
}

bool StandardLibraryCatalog::tokenUsesStringIndex(Lexer::TokenType type) noexcept {
	switch (type) {
		case Lexer::TokenType::IDENTIFIER:
		case Lexer::TokenType::NUMBER:
		case Lexer::TokenType::STRING:
		case Lexer::TokenType::CHAR:
		case Lexer::TokenType::NOT:
		case Lexer::TokenType::TO:
		case Lexer::TokenType::VAL:
			return true;
		default:
			return false;
	}
}

std::shared_ptr<const StandardLibraryTokenEntry>
StandardLibraryCatalog::getOrLex(const std::string &path, std::string_view source,
                                 const ParserContext &templateContext) {
	const uint64_t hash = computeHash(source);
	const size_t len = source.size();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = entries_.find(path);
		if (it != entries_.end() && it->second &&
		    it->second->sourceLength == len &&
		    it->second->sourceHash == hash) {
			cacheHits_.fetch_add(1, std::memory_order_relaxed);
			return it->second;
		}
	}

	// Build entry in a completely isolated ParserContext and LibraryData
	// seeded with the fixed built-in keyword table (IDs 0..baseStringCount-1).
	auto entry = std::make_shared<StandardLibraryTokenEntry>();
	entry->path = path;
	entry->sourceHash = hash;
	entry->sourceLength = len;

	// Determine the fixed base string count (must be the pre-seeded keywords from ParserContext::init).
	constexpr size_t kFixedBaseCount = static_cast<size_t>(lexerIdUnit) + 1;
	if (templateContext.lexerString.size() < kFixedBaseCount) {
		return nullptr;
	}
	entry->baseStringCount = kFixedBaseCount;

	ParserContext localCtx;
	localCtx.suppressErrorOutput = true;
	localCtx.ignoreForeignImports = templateContext.ignoreForeignImports;
	localCtx.kotlinCompatEnabled = templateContext.kotlinCompatEnabled;
	localCtx.lexerString.reserve(kFixedBaseCount + 256);
	localCtx.lexerStringMap.reserve(kFixedBaseCount + 256);
	for (size_t i = 0; i < kFixedBaseCount; ++i) {
		std::string_view sv = localCtx.stringArena.allocateView(templateContext.lexerString[i]);
		localCtx.lexerString.push_back(sv);
		localCtx.lexerStringMap[sv] = static_cast<LexerStringId>(i);
	}

	LibraryData localLib(path, LibraryFlags::IS_BUILT_IN | LibraryFlags::IS_STANDARD_LIB);
	localLib.rawData.assign(source.data(), source.size());
	std::vector<Offset> importOffsets;

	LibraryData *prevMode = ParserContext::mode;
	Lexer::load(&localCtx, &localLib, &importOffsets);
	ParserContext::mode = prevMode;

	// Do not cache libraries that contain @import or lex errors (let caller handle normally).
	if (localLib.lexerContext.hasError || localCtx.hasError || !importOffsets.empty() ||
	    localLib.lexerContext.unclosedBracket.has_value()) {
		return nullptr;
	}

	entry->estimate = localLib.lexerContext.estimate;
	entry->tokens = std::move(localLib.lexerContext.tokens);
	entry->tokens.shrink_to_fit();

	const size_t extraCount = localCtx.lexerString.size() - kFixedBaseCount;
	entry->strings.reserve(extraCount);
	for (size_t i = kFixedBaseCount; i < localCtx.lexerString.size(); ++i) {
		entry->strings.emplace_back(localCtx.lexerString[i]);
	}
	entry->strings.shrink_to_fit();

	lexCount_.fetch_add(1, std::memory_order_relaxed);

	std::lock_guard<std::mutex> lock(mutex_);
	entries_[path] = entry;
	return entry;
}

bool StandardLibraryCatalog::loadIntoLibrary(ParserContext &context, LibraryData *library) {
	if (!library || library->rawData.empty()) {
		return false;
	}
	// Only cache pure standard libraries without pre-existing dependencies or errors.
	if (!(library->flags & LibraryFlags::IS_STANDARD_LIB)) {
		return false;
	}

	auto entry = getOrLex(library->path, library->rawData, context);
	if (!entry) {
		return false;
	}

	// Build local remap table: [0..baseStringCount) map identically (asserted by kFixedBaseCount).
	const size_t baseCount = entry->baseStringCount;
	if (context.lexerString.size() < baseCount) {
		return false;
	}
	std::vector<LexerStringId> remap;
	remap.resize(entry->strings.size());
	for (size_t i = 0; i < entry->strings.size(); ++i) {
		remap[i] = context.createLexerStringIfNotExists(entry->strings[i]);
	}

	auto &dstTokens = library->lexerContext.tokens;
	dstTokens.clear();
	dstTokens.reserve(entry->tokens.size());
	for (const Lexer::Token &tok : entry->tokens) {
		Lexer::Token copied = tok;
		if (tokenUsesStringIndex(tok.type) && tok.indexData >= baseCount) {
			const size_t extraIdx = static_cast<size_t>(tok.indexData) - baseCount;
			if (extraIdx < remap.size()) {
				copied.indexData = remap[extraIdx];
			}
		}
		dstTokens.push_back(copied);
	}
	library->lexerContext.estimate = entry->estimate;
	library->lexerContext.hasError = false;
	library->lexerContext.unclosedBracket.reset();
	library->lexerContext.bracketStack.clear();
	std::string().swap(library->rawData);
	return true;
}

StandardLibraryCatalogStats StandardLibraryCatalog::getStats() const {
	StandardLibraryCatalogStats stats;
	stats.lexCount = lexCount_.load(std::memory_order_relaxed);
	stats.cacheHits = cacheHits_.load(std::memory_order_relaxed);
	std::lock_guard<std::mutex> lock(mutex_);
	stats.entryCount = entries_.size();
	for (const auto &[_, entry] : entries_) {
		if (!entry) continue;
		stats.totalTokens += entry->tokens.size();
		stats.totalStrings += entry->strings.size();
		stats.approximateBytes += entry->approximateBytes();
	}
	return stats;
}

} // namespace Autolang
