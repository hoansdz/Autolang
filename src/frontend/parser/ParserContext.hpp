#ifndef PARSER_CONTEXT_HPP
#define PARSER_CONTEXT_HPP

#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/ClassInfo.hpp"
#include "frontend/parser/FunctionEvent.hpp"
#include "frontend/parser/FunctionInfo.hpp"
#include "frontend/parser/OperatorId.hpp"
#include "frontend/parser/node/CreateFuncNode.hpp"
#include "frontend/parser/node/CreateNode.hpp"
#include "frontend/reflection/ReflectionMeta.hpp"
#include "frontend/structure/NonReallocatePool.hpp"
#include "shared/ChunkArena.hpp"
#include "shared/StringArena.hpp"
#include <array>
#include <vector>

namespace Autolang {

inline std::string classifyErrorCode(const std::string &message) {
	if (message.find("val cannot be reassigned") != std::string::npos ||
	    message.find("Cannot assign to val") != std::string::npos ||
	    message.find("Reassignment to val") != std::string::npos ||
	    message.find("val variable") != std::string::npos) {
		return "VAL_REASSIGNMENT";
	}
	if (message.find("Cannot access private") != std::string::npos ||
	    message.find("is private") != std::string::npos ||
	    message.find("private member") != std::string::npos) {
		return "VISIBILITY";
	}
	if (message.find("must implement abstract") != std::string::npos ||
	    message.find("abstract member") != std::string::npos) {
		return "ABSTRACT_MEMBER_NOT_IMPLEMENTED";
	}
	if (message.find("Type mismatch") != std::string::npos ||
	    message.find("type mismatch") != std::string::npos ||
	    message.find("does not match") != std::string::npos ||
	    message.find("Function signature") != std::string::npos ||
	    message.find("Closure expects") != std::string::npos ||
	    message.find("were given") != std::string::npos) {
		return "TYPE_MISMATCH";
	}
	if (message.find("Cannot find variable") != std::string::npos ||
	    message.find("Cannot find symbol") != std::string::npos ||
	    message.find("Cannot find global variable") != std::string::npos ||
	    message.find("Unresolved") != std::string::npos ||
	    message.find("unresolved") != std::string::npos ||
	    message.find("is not defined") != std::string::npos ||
	    message.find("Cannot find identifier") != std::string::npos) {
		return "UNRESOLVED_NAME";
	}
	if (message.find("Ambiguous type inference") != std::string::npos ||
	    message.find("Cannot infer") != std::string::npos ||
	    message.find("cannot infer") != std::string::npos ||
	    message.find("generic argument") != std::string::npos ||
	    message.find("Generic bound violation") != std::string::npos ||
	    message.find("type parameter") != std::string::npos) {
		return "CANNOT_INFER_TYPE_PARAM";
	}
	if (message.find("nullable value") != std::string::npos ||
	    message.find("Nullability mismatch") != std::string::npos ||
	    message.find("Cannot pass null to non-null") != std::string::npos ||
	    message.find("cannot be null") != std::string::npos ||
	    message.find("Cannot call nullable") != std::string::npos ||
	    message.find("Cannot assign nullable") != std::string::npos ||
	    message.find("Cannot throw nullable") != std::string::npos) {
		return "NULLABLE_NOT_CHECKED";
	}
	if (message.find("matching function overload") != std::string::npos ||
	    message.find("overload") != std::string::npos ||
	    message.find("Overload") != std::string::npos ||
	    message.find("Invalid call") != std::string::npos ||
	    message.find("were provided") != std::string::npos ||
	    message.find("Cannot find function") != std::string::npos ||
	    message.find("Cannot find member") != std::string::npos) {
		return "OVERLOAD_NOT_FOUND";
	}
	return "SYNTAX";
}

enum ModifierFlags : uint32_t {
	MF_PUBLIC = 1u << 0,
	MF_PRIVATE = 1u << 1,
	MF_PROTECTED = 1u << 2,
	MF_STATIC = 1u << 3,
	MF_LATEINIT = 1u << 4,
};

enum TypealiasState : uint8_t {
	TAS_VISITED = 1u << 0,
	TAS_VISITING = 1u << 1,
	TAS_UNVISITED = 1u << 2,
};

struct GenericData;
struct BaselineUndoLog;

struct TypealiasData {
	ClassDeclaration *classDeclaration;
	GenericData *genericData;
	TypealiasState state;
	TypealiasData(ClassDeclaration *classDeclaration, TypealiasState state,
	              GenericData *genericData = nullptr)
	    : classDeclaration(classDeclaration), genericData(genericData),
	      state(state) {}
};

enum AnnotationMetadataIndex : uint8_t {
	AMI_NATIVE = 0,
	AMI_DESCRIPTION,
	AMI_COUNT
};

enum AnnotationFlags : uint32_t {
	AN_OVERRIDE = 1u << 0,
	AN_NO_OVERRIDE = 1u << 1,
	AN_NATIVE = 1u << 2,
	AN_NO_CONSTRUCTOR = 1u << 3,
	AN_WAIT_INPUT = 1u << 4,
	AN_NO_EXTENDS = 1u << 5,
	AN_NATIVE_DATA = 1u << 6,
#ifdef __EMSCRIPTEN__
	AN_JS_OBJECT = 1u << 7,
#elif __PYBIND11__
	AN_PY_OBJECT = 1u << 7,
#endif
	AN_OPERATOR = 1u << 8,
	AN_IMPLICIT = 1u << 9,
	AN_DESCRIPTION = 1u << 10,
	AN_HOST_OBJECT = 1u << 11,
	AN_JSON = 1u << 12,
};

struct LibraryData;

constexpr LexerStringId lexerIdsuper = 0;
constexpr LexerStringId lexerIdInt = 1;
constexpr LexerStringId lexerIdFloat = 2;
constexpr LexerStringId lexerIdBool = 3;
constexpr LexerStringId lexerIdNull = 4;
constexpr LexerStringId lexerIdVoid = 5;
constexpr LexerStringId lexerIdnull = 6;
constexpr LexerStringId lexerIdtrue = 7;
constexpr LexerStringId lexerIdfalse = 8;
constexpr LexerStringId lexerId__FILE__ = 9;
constexpr LexerStringId lexerId__LINE__ = 10;
constexpr LexerStringId lexerId__FUNC__ = 11;
constexpr LexerStringId lexerId__CLASS__ = 12;
constexpr LexerStringId lexerIdgetClassId = 13;
constexpr LexerStringId lexerIdArray = 14;
constexpr LexerStringId lexerIdSet = 15;
constexpr LexerStringId lexerIdMap = 16;
constexpr LexerStringId lexerIdLRBRACKET = 17; // []
constexpr LexerStringId lexerIdget = 18;       // a[i], a[i, j]
constexpr LexerStringId lexerIdset = 19;       // a[i] = b, a[i, j] = b
constexpr LexerStringId lexerIdcontains = 20;  // in, !in
constexpr LexerStringId lexerIdthis = 21;
constexpr LexerStringId lexerIdFunction = 22;
constexpr LexerStringId lexerIdtoString = 23;    // toString()

constexpr LexerStringId lexerIdarrayOf = 24;
constexpr LexerStringId lexerIdlistOf = 25;
constexpr LexerStringId lexerIdmutableListOf = 26;
constexpr LexerStringId lexerIdarrayListOf = 27;
constexpr LexerStringId lexerIdemptyArray = 28;
constexpr LexerStringId lexerIdemptyList = 29;
constexpr LexerStringId lexerIdintArrayOf = 30;
constexpr LexerStringId lexerIdfloatArrayOf = 31;
constexpr LexerStringId lexerIddoubleArrayOf = 32;
constexpr LexerStringId lexerIdbooleanArrayOf = 33;
constexpr LexerStringId lexerIdstringArrayOf = 34;
constexpr LexerStringId lexerIdlongArrayOf = 35;
constexpr LexerStringId lexerIdbyteArrayOf = 36;
constexpr LexerStringId lexerIdsetOf = 37;
constexpr LexerStringId lexerIdmutableSetOf = 38;
constexpr LexerStringId lexerIdhashSetOf = 39;
constexpr LexerStringId lexerIdlinkedSetOf = 40;
constexpr LexerStringId lexerIdemptySet = 41;
constexpr LexerStringId lexerIdmapOf = 42;
constexpr LexerStringId lexerIdmutableMapOf = 43;
constexpr LexerStringId lexerIdhashMapOf = 44;
constexpr LexerStringId lexerIdlinkedMapOf = 45;
constexpr LexerStringId lexerIdemptyMap = 46;
constexpr LexerStringId lexerIdPair = 47;
constexpr LexerStringId lexerIdpairOf = 48;
constexpr LexerStringId lexerIdplus = 49;
constexpr LexerStringId lexerIdminus = 50;
constexpr LexerStringId lexerIdtimes = 51;
constexpr LexerStringId lexerIddiv = 52;
constexpr LexerStringId lexerIdrem = 53;
constexpr LexerStringId lexerIdrun = 54;
constexpr LexerStringId lexerIdlet = 55;
constexpr LexerStringId lexerIdalso = 56;
constexpr LexerStringId lexerIdtakeIf = 57;
constexpr LexerStringId lexerIdtakeUnless = 58;
constexpr LexerStringId lexerIdapply = 59;
constexpr LexerStringId lexerIdwith = 60;
constexpr LexerStringId lexerIddata = 61;
constexpr LexerStringId lexerIdit = 62;
constexpr LexerStringId lexerIdunderscore = 63;
constexpr LexerStringId lexerIdcompareTo = 64;
constexpr LexerStringId lexerIdunaryMinus = 65;
constexpr LexerStringId lexerIdunaryPlus = 66;
constexpr LexerStringId lexerIdnot = 67;
constexpr LexerStringId lexerIdlistOfNotNull = 68;
constexpr LexerStringId lexerIdarrayOfNotNull = 69;
constexpr LexerStringId lexerIdmutableListOfNotNull = 70;
constexpr LexerStringId lexerIdsetOfNotNull = 71;
constexpr LexerStringId lexerIdmutableSetOfNotNull = 72;
constexpr LexerStringId lexerIdChar = 73;
constexpr LexerStringId lexerIdkey = 74;
constexpr LexerStringId lexerIdvalue = 75;
constexpr LexerStringId lexerIdentry = 76;
constexpr LexerStringId lexerIdstep = 77;
constexpr LexerStringId lexerIddownTo = 78;
constexpr LexerStringId lexerIdisNullOrEmpty = 79;
constexpr LexerStringId lexerIdisNullOrBlank = 80;
constexpr LexerStringId lexerIdisNotNullOrEmpty = 81;
constexpr LexerStringId lexerIdisNotNullOrBlank = 82;
constexpr LexerStringId lexerIdUnit = 83;
/*
constexpr LexerStringId lexerIdunaryPlus = 24;   // +a
constexpr LexerStringId lexerIdunaryMinus = 25;  // -a
constexpr LexerStringId lexerIdnot = 26;         // !a
constexpr LexerStringId lexerIdinc = 27;         // ++a, a++
constexpr LexerStringId lexerIddec = 28;         // --a, a--
constexpr LexerStringId lexerIdplus = 29;        // a + b
constexpr LexerStringId lexerIdminus = 30;       // a - b
constexpr LexerStringId lexerIdtimes = 31;       // a * b
constexpr LexerStringId lexerIddiv = 32;         // a / b
constexpr LexerStringId lexerIdrem = 33;         // a % b
constexpr LexerStringId lexerIdrangeTo = 34;     // a..b
constexpr LexerStringId lexerIdrangeUntil = 35;  // a..<b
constexpr LexerStringId lexerIdplusAssign = 36;  // a += b
constexpr LexerStringId lexerIdminusAssign = 37; // a -= b
constexpr LexerStringId lexerIdtimesAssign = 38; // a *= b
constexpr LexerStringId lexerIddivAssign = 39;   // a /= b
constexpr LexerStringId lexerIdremAssign = 40;   // a %= b
constexpr LexerStringId lexerIdequals = 41;      // a == b, a != b
constexpr LexerStringId lexerIdcompareTo = 42;   // a < b, a > b, a <= b, a >= b
constexpr LexerStringId lexerIditerator = 43;    // for (x in a) -> a.iterator()
constexpr LexerStringId lexerIdhasNext = 44;     // iterator.hasNext()
constexpr LexerStringId lexerIdnext = 45;        // iterator.next()
constexpr LexerStringId lexerIdgetValue = 46;    // by delegate get
constexpr LexerStringId lexerIdsetValue = 47;    // by delegate set
constexpr LexerStringId lexerIdprovideDelegate = 48; // provideDelegate
constexpr LexerStringId lexerIdand = 49;             // a and b
constexpr LexerStringId lexerIdor = 50;              // a or b
constexpr LexerStringId lexerIdxor = 51;             // a xor b
*/

using GenericCaller = ClassDeclaration;

struct ParserContext {
	BaselineUndoLog *undoLog = nullptr;
	FunctionEvent *onError = nullptr;
	FunctionEvent *onWarning = nullptr;
	std::string lastErrorMessage;
	// StringArena dedicated for compiler strings (lexer tokens, declaration names)
	StringArena stringArena;
	std::vector<std::string_view> lexerString;
	HashMap<std::string_view, LexerStringId> lexerStringMap;

	// Phần đầu bảng chuỗi (từ khóa + thư viện sẵn có) được giữ lại khi refresh
	struct LexerStringMark {
		size_t count = 0;
		StringArena::Mark arena;
	};
	LexerStringMark stdLexerStringMark;

	Lexer::Context *mainLexerContext;
	HashMap<std::string, LibraryData *> importMap;
	std::vector<LibraryData *> loadingLibs;

	HashMap<Lexer::TokenType, OperatorId> operatorTable;

	HashMap<std::tuple<ClassId, ClassId, uint8_t>, ClassId, PairHash>
	    binaryOpResultType;
	// Parse file to tokens
	std::vector<Lexer::Token> tokens;
	// Keywords , example public, private, static
	uint32_t modifierflags = 0;
	// Anotations
	uint32_t annotationFlags = 0;
	uint32_t closureCount = 0;
	std::array<Lexer::Token, AMI_COUNT> annotationMetadata;
	// Declaration new functions by users
	CreateClosureNode *currentClosureNode = nullptr;
	std::optional<ClassId> *currentClosureCurrentClassId;
	std::vector<OpcodeLine> *currentAllOpcodeLine;
	bool *currentClosureNullable;
	// bool hasValue = false;
	bool *currentClosureIsStatic;
	std::vector<CreateClosureNode *> closureScopes;
	NonReallocatePool<CreateFuncNode> newFunctions;
	HashMap<LexerStringId, std::vector<CreateFuncNode *>> genericFunctionMap;
	std::vector<FunctionId> mustInferenceFunctionType;
	HashMap<LexerStringId, std::vector<FunctionId>> globalFunction;
	// Find, example fun load<T>(a: T)
	GenericData *preloadGenericData = nullptr;
	ChunkArena<GenericData, 8> genericDataPool;
	HashMap<DeclarationOffset, DeclarationOffset>
	    *newPositionOfStaticDeclaration = nullptr;
	HashMap<GenericDeclarationNode *, std::vector<ClassDeclaration *>>
	    checkValidateExtends;
	// Declaration new classes by user
	NonReallocatePool<CreateClassNode> newClasses;
	HashMap<LexerStringId, ClassId> defaultClassMap;

	HashMap<LexerStringId, TypealiasData *> typealiasMap;
	HashMap<std::string_view, ClassId> classAliasMap;

	HashMap<ClassId, CreateClassNode *> newDefaultClassesMap;
	HashMap<ClassId, CreateClassNode *> newGenericClassesMap;
	ChunkArena<ClassDeclaration, 64> classDeclarationAllocator;
	std::vector<ClassDeclaration *> allClassDeclarations;

	bool hasError = false;
	bool canBreakContinue = false;
	// A 'break' was parsed for the innermost loop being parsed
	bool loopHasBreak = false;
	bool allowTrailingClosure = true;
	bool ignoreForeignImports = true;
	bool kotlinCompatEnabled = true;
	bool strictMode = false;
	bool showWarnings = false;
	bool allowImplicitVarDeclaration = true;
	bool outputJsonDiagnostics = false;
	bool suppressErrorOutput = false;
	// Be used when it is static keywords, example static val a = ...
	bool justFindStatic = false;
	bool justFindStaticMember = false;
	bool isInGeneric = false;
	bool vtablesBuilt = false;
	// Be used when put bytecodes with break or continue
	uint32_t continuePos = 0;
	uint32_t breakPos = 0;
	// Try blocks around the code being emitted, outermost first. "break" and
	// "continue" leave the ones opened after loopTryScope.
	enum class TryScope : uint8_t { CATCH, FINALLY, IN_FINALLY };
	std::vector<TryScope> tryScopes;
	size_t loopTryScope = 0;
	uint32_t currentBytecodePos = 0;
	size_t currentTokenPos = 0;
	size_t currentOpcodeIndex = 0;
	JumpIfNullNode *jumpIfNullNode = nullptr;
	HasClassIdNode *mustReturnValueNode = nullptr;
	// Variables that hold null in the block being optimized (NullReassignScope)
	std::vector<DeclarationNode *> nullReassigned;

	// The class whose constructor arguments of super(...) are being optimized:
	// what it inherits does not exist yet
	std::optional<ClassId> superArgumentOf = std::nullopt;
	struct SuperArgumentScope {
		std::optional<ClassId> &slot;
		std::optional<ClassId> last;
		SuperArgumentScope(ParserContext &context, std::optional<ClassId> value)
		    : slot(context.superArgumentOf), last(slot) {
			slot = value;
		}
		~SuperArgumentScope() { slot = last; }
	};
	// The "{" after a condition written without parentheses opens the body. An
	// error thrown by the condition must not leave this setting behind.
	struct NoTrailingClosureScope {
		bool &slot;
		bool last;
		explicit NoTrailingClosureScope(ParserContext &context)
		    : slot(context.allowTrailingClosure), last(slot) {
			slot = false;
		}
		NoTrailingClosureScope(const NoTrailingClosureScope &) = delete;
		~NoTrailingClosureScope() { slot = last; }
	};
	struct SaveMustReturnValueNode {
		ParserContext &context;
		HasClassIdNode *saved;
		SaveMustReturnValueNode(ParserContext &ctx, HasClassIdNode *newNode = nullptr)
		    : context(ctx), saved(ctx.mustReturnValueNode) {
			context.mustReturnValueNode = newNode;
		}
		~SaveMustReturnValueNode() {
			context.mustReturnValueNode = saved;
		}
	};

	std::vector<GenericCaller *> genericCallers;

	// Function information in compiler time
	ChunkArena<FunctionInfo, 64> functionInfoAllocator;
	std::vector<FunctionInfo *> functionInfo;
	// Class information in compiler time
	ChunkArena<ClassInfo, 64> classInfoAllocator;
	std::vector<ClassInfo *> classInfo;
	// All static variable will be here and put bytecodes to ".main" function
	std::vector<ExprNode *> staticNode;
	std::vector<Parameter *> defaultValueParameter;
	std::vector<CreateClosureNode *> allClosureNode;

	// Typealias stack trace
	uint32_t typealiasDepth = 0;
	uint32_t typealiasTraceIndex = 0;
	std::vector<LexerStringId> typealiasStackTrace;
	SmallVector<ClassId, 8> resolvingGenericSuperBases;

	NonReallocatePool<DeclarationNode> declarationNodePool;
	ChunkArena<GenericDeclarationNode, 16> genericDeclarationNodePool;
	ChunkArena<TypealiasData, 8> typealiasPool;
	ChunkArena<Parameter, 64> parameterPool;
	ChunkArena<ReturnNode, 64> returnPool;
	ChunkArena<SetNode, 128> setValuePool;
	ChunkArena<CreateConstructorNode, 32> createConstructorPool;
	ChunkArena<BinaryNode, 128> binaryNodePool;
	ChunkArena<IfNode, 128> ifPool;
	ChunkArena<WhileNode, 32> whilePool;
	ChunkArena<TryCatchNode, 16> tryCatchPool;
	ChunkArena<ThrowNode, 32> throwPool;
	ChunkArena<CastNode, 32> castPool;
	ChunkArena<RuntimeCastNode, 16> runtimeCastPool;
	ChunkArena<VarNode, 128> varPool;
	ChunkArena<GetPropNode, 128> getPropPool;
	ChunkArena<UnknowNode, 128> unknowNodePool;
	ChunkArena<OptionalAccessNode, 32> optionalAccessNodePool;
	ChunkArena<NullCoalescingNode, 32> nullCoalescingPool;
	ChunkArena<BlockNode, 64> blockNodePool;
	ChunkArena<CallNode, 64> callNodePool;
	// ChunkArena<CallNode, 16> callFuncObjectNodePool;
	ChunkArena<ClassAccessNode, 32> classAccessPool;
	ChunkArena<ConstValueNode, 128> constValuePool;
	ChunkArena<UnaryNode, 16> unaryNodePool;
	ChunkArena<SkipNode, 16> skipNodePool;
	ChunkArena<ForNode, 32> forPool;
	ChunkArena<RangeNode, 16> rangeNode;
	ChunkArena<CreateArrayNode, 32> createArrayPool;
	ChunkArena<CreateSetNode, 16> createSetPool;
	ChunkArena<CreateMapNode, 16> createMapPool;
	ChunkArena<PairNode, 32> pairPool;
	ChunkArena<DestructureNode, 32> destructurePool;
	ChunkArena<WhenNode, 16> whenNodePool;
	ChunkArena<FunctionAccessNode, 8> functionAccessPool;
	ChunkArena<CreateClosureNode, 32> createClosurePool;
	// ChunkArena<GetPointerNode, 8> getPointerPool;

	std::optional<ClassId> currentClassId = std::nullopt;
	uint32_t mainFunctionId;
	uint32_t currentFunctionId;

	// Riêng từng luồng để nhiều trình biên dịch chạy song song được
	inline static thread_local LibraryData *mode = nullptr;

	// Đánh số biến tạm do trình biên dịch sinh ra
	uint32_t tempVariableCount = 0;

	HashMap<int64_t, Offset> constIntMap;
	HashMap<uint32_t, Offset> constCharMap;
	HashMap<double, Offset> constFloatMap;
	HashMap<AString *, Offset, AString::Hash, AString::Equal> constStringMap;

	// Constant value, example "null", "true", "false"
	HashMap<LexerStringId, ConstValueNode *> constValue;
	std::vector<Diagnostic> diagnostics;
	struct DeferredMissingReturnError {
		LibraryData *mode = nullptr;
		Lexer::LexerError error;
	};
	std::vector<DeferredMissingReturnError> deferredMissingReturnErrors;
	bool onlyMissingReturnErrors = false;
	void init(CompiledProgram &compiler);
	void logError(uint32_t line, const std::string &message, const std::string &hint = "",
	              uint32_t col = 1, uint32_t endLine = 0, uint32_t endCol = 1, const std::string &code = "",
	              const DiagnosticDetails &details = {});
	void logError(const Lexer::LexerError &err);
	void warning(uint32_t line, const std::string &message);
	void refresh(CompiledProgram &compile);
	inline static std::tuple<ClassId, ClassId, uint8_t>
	makeTuple(ClassId first, ClassId second, uint8_t op) {
		return std::make_tuple(std::min(first, second), std::max(first, second),
		                       op);
	}
	inline void addTypeResult(ClassId first, ClassId second, uint8_t op,
	                          ClassId classId) {
		binaryOpResultType[{std::min(first, second), std::max(first, second),
		                    op}] = classId;
	}

	inline bool getTypeResult(ClassId first, ClassId second, uint8_t op,
	                          ClassId &result) {
		auto it = binaryOpResultType.find(
		    {std::min(first, second), std::max(first, second), op});
		if (it == binaryOpResultType.end())
			return false;
		result = it->second;
		return true;
	}

	inline void gotoFunction(uint32_t currentFunctionId) {
		this->currentFunctionId = currentFunctionId;
	}
	inline void gotoClass(AClass *clazz) {
		if (clazz == nullptr) {
			currentClassId = std::nullopt;
			return;
		}
		currentClassId = clazz->id;
	}
	inline Function *getMainFunction(in_func) {
		return compile.functions[mainFunctionId];
	}
	inline FunctionInfo *getMainFunctionInfo(in_func) {
		return functionInfo[mainFunctionId];
	}
	inline Function *getCurrentFunction(in_func) {
		return compile.functions[currentFunctionId];
	}
	// A block belongs to the closure being parsed, or else to the function
	void pushScope(in_func);
	void popScope(in_func);
	inline FunctionInfo *getCurrentFunctionInfo(in_func) {
		return functionInfo[currentFunctionId];
	}
	inline AClass *getCurrentClass(in_func) {
		return currentClassId ? compile.classes[*currentClassId] : nullptr;
	}
	inline ClassInfo *getCurrentClassInfo(in_func) {
		return currentClassId ? classInfo[*currentClassId] : nullptr;
	}
	std::string checkValidDeclarationName(LexerStringId nameId) {
		switch (nameId) {
			case lexerId__LINE__:
			case lexerId__FILE__:
			case lexerId__CLASS__:
			case lexerId__FUNC__: {
				return std::string(lexerString[nameId]) + " is magic const value";
			}
		}
		return "";
	}
	static inline std::optional<uint32_t> getClassId(AClass *clazz) {
		if (!clazz)
			return std::nullopt;
		return clazz->id;
	}
	CreateClassNode *findCreateClassNode(uint32_t id) {
		{
			auto it = newDefaultClassesMap.find(id);
			if (it != newDefaultClassesMap.end()) {
				return it->second;
			}
		}
		{
			auto it = newGenericClassesMap.find(id);
			if (it != newGenericClassesMap.end()) {
				return it->second;
			}
		}
		return nullptr;
	}
	HasClassIdNode *findDeclaration(in_func, uint32_t line,
	                                LexerStringId nameId, bool inGlobal);
	DeclarationNode *makeDeclarationNode(
	    in_func, uint32_t line, LexerStringId baseName, std::string_view name,
	    ClassDeclaration *classDeclaration, bool isVal, bool isGlobal,
	    bool nullable, bool addToScope = true, bool loadId = true,
	    uint32_t col = 1, uint32_t endLine = 0, uint32_t endCol = 1);
	inline size_t getBoolConstValuePosition(bool b) { return b ? 1 : 2; }
	inline LexerStringId createLexerStringIfNotExists(std::string_view str) {
		auto it = lexerStringMap.find(str);
		if (it != lexerStringMap.end()) {
			return it->second;
		}
		LexerStringId id = static_cast<LexerStringId>(lexerString.size());
		std::string_view arenaStr = stringArena.allocateView(str);
		lexerStringMap[arenaStr] = id;
		lexerString.push_back(arenaStr);
		return id;
	}
	inline LexerStringMark markLexerStrings() const {
		return {lexerString.size(), stringArena.mark()};
	}
	// Bỏ các chuỗi thêm sau `mark`. Chỉ gọi khi không còn gì trỏ tới chúng.
	inline void rewindLexerStrings(const LexerStringMark &mark) {
		while (lexerString.size() > mark.count) {
			lexerStringMap.erase(lexerString.back());
			lexerString.pop_back();
		}
		stringArena.rewind(mark.arena);
	}
	static constexpr bool isInfixFunctionName(LexerStringId id) noexcept {
		return id == lexerIdstep || id == lexerIddownTo;
	}
	static constexpr int getInfixPrecedence(LexerStringId id) noexcept {
		switch (id) {
			case lexerIdstep: return 8;
			case lexerIddownTo: return 9;
			default: return -1;
		}
	}
	inline bool isInfixFunctionName(std::string_view name) const noexcept {
		auto it = lexerStringMap.find(name);
		if (it != lexerStringMap.end()) {
			return isInfixFunctionName(it->second);
		}
		return false;
	}
	inline int getInfixPrecedence(std::string_view name) const noexcept {
		auto it = lexerStringMap.find(name);
		if (it != lexerStringMap.end()) {
			return getInfixPrecedence(it->second);
		}
		return -1;
	}
	~ParserContext();
};

} // namespace Autolang

#endif