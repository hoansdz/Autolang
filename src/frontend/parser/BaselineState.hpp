#ifndef AUTOLANG_BASELINE_STATE_HPP
#define AUTOLANG_BASELINE_STATE_HPP

#include "frontend/lexer/Lexer.hpp"
#include "frontend/structure/NonReallocatePool.hpp"
#include "shared/ChunkArena.hpp"
#include "shared/SmallVector.hpp"
#include "shared/StringArena.hpp"
#include "shared/Type.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class AString;

namespace Autolang {

struct AClass;
struct AObject;
struct ClassDeclaration;
struct ClassInfo;
struct CompiledProgram;
struct CreateClassNode;
struct CreateClosureNode;
struct CreateConstructorNode;
struct CreateFuncNode;
struct DeclarationNode;
struct DestructureNode;
struct ExprNode;
struct Function;
struct FunctionInfo;
struct GenericData;
struct GenericDeclarationNode;
struct BinaryNode;
struct BlockNode;
struct CallNode;
struct CastNode;
struct ClassAccessNode;
struct ConstValueNode;
struct CreateArrayNode;
struct CreateMapNode;
struct CreateSetNode;
struct ForNode;
struct FunctionAccessNode;
struct GetPropNode;
struct IfNode;
struct LibraryData;
struct NullCoalescingNode;
struct OpcodeLine;
struct OptionalAccessNode;
struct PairNode;
struct Parameter;
struct ParserContext;
struct RangeNode;
struct ReturnNode;
struct RuntimeCastNode;
struct SetNode;
struct SkipNode;
struct ThrowNode;
struct TryCatchNode;
struct TypealiasData;
struct UnaryNode;
struct UnknowNode;
struct VarNode;
struct WhenNode;
struct WhileNode;

// Tracks ONLY mutations performed by user code against baseline entries or baseline maps.
// Empty when a user script does not modify baseline classes/functions/maps.
struct BaselineUndoLog {
	// VM / CompiledProgram maps
	std::vector<std::string> addedClassMapKeys;
	std::vector<std::string> touchedFuncMapKeys;

	// ParserContext global maps
	std::vector<LexerStringId> addedDefaultClassKeys;
	std::vector<LexerStringId> addedTypealiasKeys;
	std::vector<std::string_view> addedClassAliasKeys;
	std::vector<ClassId> addedNewDefaultClassKeys;
	std::vector<ClassId> addedNewGenericClassKeys;
	std::vector<LexerStringId> touchedGlobalFuncKeys;
	std::vector<LexerStringId> touchedGenericFuncKeys;

	// Mutations to baseline AClass / ClassInfo entries (cid < baseClasses)
	std::vector<std::pair<ClassId, std::string_view>> touchedClassFuncMap;
	std::vector<std::pair<ClassId, LexerStringId>> touchedClassAllFunc;
	std::vector<std::pair<ClassId, LexerStringId>> touchedClassGenericFunc;
	std::vector<std::pair<ClassId, size_t>> touchedClassCreateFuncNodes;
	std::vector<std::pair<ClassId, size_t>> touchedClassChildClasses;
	struct SavedClassFuncHash {
		ClassId cid;
		LexerStringId nameId;
		HashValue hash;
		bool isStatic;
		bool existed;
		FunctionId oldFid;
	};
	std::vector<SavedClassFuncHash> touchedClassFuncHash;
	struct SavedVtable {
		ClassId cid;
		SmallVector<FunctionId, 4> vtable;
	};
	std::vector<SavedVtable> savedClassVtables;
	HashSet<ClassId> savedVtableIds;

	// Mutations to baseline Function / FunctionInfo entries (fid < baseFunctions)
	struct SavedFuncVirtual {
		FunctionId fid;
		uint32_t flags;
		Offset virtualPos;
		bool hasVirtualPos;
	};
	std::vector<SavedFuncVirtual> savedFuncVirtuals;
	HashSet<FunctionId> savedFuncVirtualIds;

	// Mutations to baseline GenericDeclarationNode entries
	std::vector<std::pair<GenericDeclarationNode *, size_t>> touchedGenericDeclAllDecls;
	std::vector<std::pair<GenericDeclarationNode *, size_t>> touchedGenericDeclAllCalls;
	HashSet<GenericDeclarationNode *> touchedGenericDeclAllDeclsSet;
	HashSet<GenericDeclarationNode *> touchedGenericDeclAllCallsSet;

	// Const pool keys added by user code
	std::vector<int64_t> addedConstIntKeys;
	std::vector<uint32_t> addedConstCharKeys;
	std::vector<double> addedConstFloatKeys;
	std::vector<AString *> addedConstStringKeys;

	bool active = false;
	size_t baseClasses = 0;
	size_t baseFunctions = 0;
	size_t baseClassInfo = 0;
	size_t baseFuncInfo = 0;

	void clear() {
		addedClassMapKeys.clear();
		touchedFuncMapKeys.clear();
		addedDefaultClassKeys.clear();
		addedTypealiasKeys.clear();
		addedClassAliasKeys.clear();
		addedNewDefaultClassKeys.clear();
		addedNewGenericClassKeys.clear();
		touchedGlobalFuncKeys.clear();
		touchedGenericFuncKeys.clear();
		touchedClassFuncMap.clear();
		touchedClassAllFunc.clear();
		touchedClassGenericFunc.clear();
		touchedClassCreateFuncNodes.clear();
		touchedClassChildClasses.clear();
		touchedClassFuncHash.clear();
		savedClassVtables.clear();
		savedVtableIds.clear();
		savedFuncVirtuals.clear();
		savedFuncVirtualIds.clear();
		touchedGenericDeclAllDecls.clear();
		touchedGenericDeclAllCalls.clear();
		touchedGenericDeclAllDeclsSet.clear();
		touchedGenericDeclAllCallsSet.clear();
		addedConstIntKeys.clear();
		addedConstCharKeys.clear();
		addedConstFloatKeys.clear();
		addedConstStringKeys.clear();
	}

	inline void recordClassMapAdd(const std::string &key) {
		if (active) addedClassMapKeys.push_back(key);
	}
	inline void recordFuncMapTouch(const std::string &key) {
		if (active) touchedFuncMapKeys.push_back(key);
	}
	inline void recordDefaultClassAdd(LexerStringId id) {
		if (active) addedDefaultClassKeys.push_back(id);
	}
	inline void recordTypealiasAdd(LexerStringId id) {
		if (active) addedTypealiasKeys.push_back(id);
	}
	inline void recordClassAliasAdd(std::string_view key) {
		if (active) addedClassAliasKeys.push_back(key);
	}
	inline void recordNewDefaultClassAdd(ClassId cid) {
		if (active && cid >= baseClasses) addedNewDefaultClassKeys.push_back(cid);
	}
	inline void recordNewGenericClassAdd(ClassId cid) {
		if (active && cid >= baseClasses) addedNewGenericClassKeys.push_back(cid);
	}
	inline void recordGlobalFuncTouch(LexerStringId id) {
		if (active) touchedGlobalFuncKeys.push_back(id);
	}
	inline void recordGenericFuncTouch(LexerStringId id) {
		if (active) touchedGenericFuncKeys.push_back(id);
	}
	inline void recordClassFuncMapTouch(ClassId cid, std::string_view name) {
		if (active && cid < baseClasses) touchedClassFuncMap.emplace_back(cid, name);
	}
	inline void recordClassAllFuncTouch(ClassId cid, LexerStringId nameId) {
		if (active && cid < baseClassInfo) touchedClassAllFunc.emplace_back(cid, nameId);
	}
	inline void recordClassGenericFuncTouch(ClassId cid, LexerStringId nameId) {
		if (active && cid < baseClassInfo) touchedClassGenericFunc.emplace_back(cid, nameId);
	}
	inline void recordClassCreateFuncNodesTouch(ClassId cid, size_t oldSize) {
		if (active && cid < baseClassInfo) touchedClassCreateFuncNodes.emplace_back(cid, oldSize);
	}
	inline void recordClassChildClassesTouch(ClassId cid, size_t oldSize) {
		if (active && cid < baseClassInfo) touchedClassChildClasses.emplace_back(cid, oldSize);
	}
	inline void recordClassFuncHashTouch(ClassId cid, LexerStringId nameId, HashValue hash,
	                                     bool isStatic, bool existed, FunctionId oldFid) {
		if (active && cid < baseClassInfo) {
			touchedClassFuncHash.push_back({cid, nameId, hash, isStatic, existed, oldFid});
		}
	}
	inline void recordClassVtableSave(ClassId cid, const SmallVector<FunctionId, 4> &vtable) {
		if (active && cid < baseClasses && savedVtableIds.insert(cid).second) {
			savedClassVtables.push_back({cid, vtable});
		}
	}
	inline void recordFuncVirtualSave(FunctionId fid, uint32_t flags,
	                                  Offset virtualPos, bool hasVirtualPos) {
		if (active && fid < baseFuncInfo && savedFuncVirtualIds.insert(fid).second) {
			savedFuncVirtuals.push_back({fid, flags, virtualPos, hasVirtualPos});
		}
	}
	inline void recordGenericDeclAllDeclsTouch(GenericDeclarationNode *gd, size_t oldSize) {
		if (active && gd && touchedGenericDeclAllDeclsSet.insert(gd).second) {
			touchedGenericDeclAllDecls.emplace_back(gd, oldSize);
		}
	}
	inline void recordGenericDeclAllCallsTouch(GenericDeclarationNode *gd, size_t oldSize) {
		if (active && gd && touchedGenericDeclAllCallsSet.insert(gd).second) {
			touchedGenericDeclAllCalls.emplace_back(gd, oldSize);
		}
	}
};

// High-water marks captured once after compiling auto-imported standard libraries
// (and any auto-imported host libraries) on a single ACompiler instance.
struct CompilerBaseline {
	bool valid = false;
	bool disabled = false;
	bool kotlinCompat = true;

	std::vector<std::string> includedAutoImports;
	uint64_t stdlibBuildCount = 0;
	uint64_t reuseCount = 0;

	// CompiledProgram marks
	size_t classesCount = 0;
	size_t functionsCount = 0;
	size_t constPoolCount = 0;
	size_t allBytecodesCount = 0;
	size_t allOpcodeLinesCount = 0;
	size_t allMemberIdCount = 0;
	size_t allMemberNullableCount = 0;
	size_t allGenericTypeCount = 0;
	size_t allGenericTypeNullableCount = 0;
	StringArena::Mark vmStringArenaMark;
	ChunkArena<Function, 64>::Mark functionAllocMark;
	ChunkArena<AClass, 64>::Mark classAllocMark;
	ChunkArena<AObject, 32>::Mark constObjectAllocMark;

	// Saved baseline .main static initializer bytecode (e.g. PI, E, Int.MIN/MAX_VALUE)
	std::vector<uint8_t> mainBytecodes;
	std::vector<OpcodeLine> mainOpcodeLines;

	// ParserContext marks
	size_t classInfoCount = 0;
	size_t functionInfoCount = 0;
	size_t staticNodeCount = 0;
	size_t allClassDeclarationsCount = 0;
	size_t defaultValueParameterCount = 0;
	uint32_t mainDeclarationCount = 0;
	uint32_t tempVariableCount = 0;
	HashMap<LexerStringId, DeclarationNode *> mainScope0;
	StringArena::Mark pCtxStringArenaMark;
	size_t lexerStringCount = 0;

	NonReallocatePool<CreateFuncNode>::Mark newFunctionsMark;
	NonReallocatePool<CreateClassNode>::Mark newClassesMark;
	NonReallocatePool<DeclarationNode>::Mark declNodeMark;

	ChunkArena<GenericData, 8>::Mark genericDataMark;
	ChunkArena<ClassDeclaration, 64>::Mark classDeclMark;
	ChunkArena<FunctionInfo, 64>::Mark funcInfoMark;
	ChunkArena<ClassInfo, 64>::Mark classInfoMark;
	ChunkArena<GenericDeclarationNode, 16>::Mark genericDeclNodeMark;
	ChunkArena<TypealiasData, 8>::Mark typealiasMark;
	ChunkArena<Parameter, 64>::Mark parameterMark;
	ChunkArena<ReturnNode, 64>::Mark returnMark;
	ChunkArena<SetNode, 128>::Mark setValueMark;
	ChunkArena<CreateConstructorNode, 32>::Mark createConstructorMark;
	ChunkArena<BinaryNode, 128>::Mark binaryNodeMark;
	ChunkArena<IfNode, 128>::Mark ifMark;
	ChunkArena<WhileNode, 32>::Mark whileMark;
	ChunkArena<TryCatchNode, 16>::Mark tryCatchMark;
	ChunkArena<ThrowNode, 32>::Mark throwMark;
	ChunkArena<CastNode, 32>::Mark castMark;
	ChunkArena<RuntimeCastNode, 16>::Mark runtimeCastMark;
	ChunkArena<VarNode, 128>::Mark varMark;
	ChunkArena<GetPropNode, 128>::Mark getPropMark;
	ChunkArena<UnknowNode, 128>::Mark unknowNodeMark;
	ChunkArena<OptionalAccessNode, 32>::Mark optionalAccessNodeMark;
	ChunkArena<NullCoalescingNode, 32>::Mark nullCoalescingMark;
	ChunkArena<BlockNode, 64>::Mark blockNodeMark;
	ChunkArena<CallNode, 64>::Mark callNodeMark;
	ChunkArena<ClassAccessNode, 32>::Mark classAccessMark;
	ChunkArena<ConstValueNode, 128>::Mark constValueMark;
	ChunkArena<UnaryNode, 16>::Mark unaryMark;
	ChunkArena<SkipNode, 16>::Mark skipMark;
	ChunkArena<ForNode, 32>::Mark forMark;
	ChunkArena<RangeNode, 16>::Mark rangeMark;
	ChunkArena<CreateArrayNode, 32>::Mark createArrayMark;
	ChunkArena<CreateSetNode, 16>::Mark createSetMark;
	ChunkArena<CreateMapNode, 16>::Mark createMapMark;
	ChunkArena<PairNode, 32>::Mark pairMark;
	ChunkArena<DestructureNode, 32>::Mark destructureMark;
	ChunkArena<WhenNode, 16>::Mark whenMark;
	ChunkArena<FunctionAccessNode, 8>::Mark functionAccessMark;
	ChunkArena<CreateClosureNode, 32>::Mark createClosureMark;

	BaselineUndoLog undo;

	// Optional cached built-in reflection/symbol metadata for LanguageIntelligence (invalidated with baseline).
	mutable std::shared_ptr<const void> analysisBuiltinCache;
};

} // namespace Autolang

#endif // AUTOLANG_BASELINE_STATE_HPP
