#ifndef CLASS_DECLARATION_HPP
#define CLASS_DECLARATION_HPP

#include "frontend/parser/node/OptimizeNode.hpp"
#include "frontend/reflection/DiagnosticDetails.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/Type.hpp"
#include <optional>
#include <vector>

namespace Autolang {

struct ParserContext;
struct CompiledProgram;
struct LibraryData;
struct TypealiasData;

struct ClassDeclaration {
	LibraryData *mode;
	uint32_t line = 0;
	uint32_t col = 1;
	uint32_t endLine = 0;
	uint32_t endCol = 1;
	LexerStringId baseClassLexerStringId = 0;
	bool nullable = false;
	// class A<T> => T is generic declaration
	bool isGenericDeclaration = false;
	bool mustInference = true;
	// class A<T> => A<T> has generic declaration
	bool isGeneric = false;
	bool isFunction = false;
	std::vector<ClassDeclaration *> inputClassId;
	std::optional<uint32_t> classId;
	inline bool isGenerics(in_func) { return isGeneric; }
	template <bool changeGenericsClassId, bool canBeFunction = false,
	          bool isLazy = false, bool mustBeFunction = false>
	void load(in_func);
	template <bool changeGenericsClassId, bool canBeFunction = false,
	          bool mustBeFunction = false>
	void onLoadTypealias(in_func, TypealiasData *typealias);
	int64_t loadHash() {
		uint64_t hash = 14695981039346656037ull;
		auto mix = [](uint64_t h, uint64_t val) {
			for (int i = 0; i < 8; ++i) {
				h ^= (val & 0xFF);
				h *= 1099511628211ull;
				val >>= 8;
			}
			return h;
		};
		if (classId) {
			hash = mix(hash, *classId);
		}
		for (auto classDeclaration : inputClassId) {
			if (!classDeclaration) continue;
			if (classDeclaration->classId && *classDeclaration->classId == DefaultClass::functionClassId) {
				hash = mix(hash, classDeclaration->loadHash());
			} else if (classDeclaration->classId) {
				hash = mix(hash, *classDeclaration->classId);
			}
		}
		return static_cast<int64_t>(hash);
	}
	template <bool addNullable = false> std::string getName(in_func);
	ClassDeclaration *copy(in_func, bool eagerLoad = true, int depth = 0);
	bool isSame(ClassDeclaration *classDeclaration);
	bool isMatch(ClassDeclaration *classDeclaration);
	ClassDeclaration();
	[[noreturn]] void throwError(std::string message, std::string hint = "", std::string code = "", DiagnosticDetails details = {});
};

bool hasUnresolvedGenericDecl(ClassDeclaration *cd, int depth = 0);

} // namespace Autolang

#endif