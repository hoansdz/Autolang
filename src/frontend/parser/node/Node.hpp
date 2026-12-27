#ifndef NODE_HPP
#define NODE_HPP

#include "backend/vm/Opcode.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/Parameter.hpp"
#include "frontend/parser/node/OptimizeNode.hpp"
#include "shared/CompiledProgram.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/SmallVector.hpp"
#include "shared/Type.hpp"
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace Autolang {

struct ParserContext;
struct DeclarationNode;
struct ParserError;

inline void put_opcode_u32(std::vector<uint8_t> &code, uint32_t value) {
	code.push_back((value >> 0) & 0xFF);
	code.push_back((value >> 8) & 0xFF);
	code.push_back((value >> 16) & 0xFF);
	code.push_back((value >> 24) & 0xFF);
}

inline void rewrite_opcode_u32(uint8_t *code, uint32_t pos, uint32_t value) {
	code[pos] = (value >> 0) & 0xFF;
	code[pos + 1] = (value >> 8) & 0xFF;
	code[pos + 2] = (value >> 16) & 0xFF;
	code[pos + 3] = (value >> 24) & 0xFF;
}

enum NodeType : uint8_t {
	UNKNOW,
	VAR,
	BINARY,
	CONST_VAL,
	GET_PROP,
	DECLARATION,
	CALL,
	CAST,
	SET,
	UNARY,
	IF,
	BLOCK,
	WHILE,
	FOR,
	CREATE_FUNC,
	CREATE_CLASS,
	CREATE_CONSTRUCTOR,
	RET,
	SKIP,
	CLASS_ACCESS,
	FUNCTION_ACCESS,
	OPTIONAL_ACCESS,
	NULL_COALESCING,
	TRY_CATCH,
	THROW,
	RUNTIME_CAST,
	GENERIC_DECLARATION,
	RANGE,
	CREATE_ARRAY,
	CREATE_SET,
	CREATE_MAP,
	CREATE_CLOSURE,
	CREATE_ENUM_VALUE,
	WHEN,
	GET_POINTER,
	PAIR,
	DESTRUCTURE,
};

struct DeclarationNode;
struct AccessNode;

struct Scopes {
	std::vector<HashMap<LexerStringId, DeclarationNode *>> scopes;
	inline void pop() { scopes.pop_back(); }
	inline HashMap<LexerStringId, DeclarationNode *> &back() {
		return scopes.back();
	}
	inline HashMap<LexerStringId, DeclarationNode *> &operator[](size_t index) {
		return scopes[index];
	}
	inline void emplace_back() { scopes.emplace_back(); }
	AccessNode *findDeclaration(in_func, uint32_t line, LexerStringId nameId,
	                            bool isStatic = false);
	Scopes() { scopes.emplace_back(); }
};

struct ExprNode {
	LibraryData *mode; // Library include path (can be std/http or D:\...)
	uint32_t line;
	uint32_t col = 1;
	uint32_t endLine = 0;
	uint32_t endCol = 1;
	NodeType kind;
	ExprNode(NodeType kind, uint32_t line = 0, uint32_t col = 1, uint32_t endLine = 0, uint32_t endCol = 1);
	static inline uint32_t tokenLastCol(const Lexer::Token &tok) {
		return (tok.endCol > tok.col) ? (tok.endCol - 1) : (tok.col ? tok.col : 1);
	}
	inline void setSpan(const Lexer::Token &startTok, const Lexer::Token &endTok) {
		line = startTok.line;
		col = startTok.col;
		endLine = endTok.endLine ? endTok.endLine : endTok.line;
		endCol = tokenLastCol(endTok);
	}
	inline void setEndFromToken(const Lexer::Token &endTok) {
		endLine = endTok.endLine ? endTok.endLine : endTok.line;
		endCol = tokenLastCol(endTok);
	}
	inline void copySpanFrom(const ExprNode *other) {
		if (!other) return;
		line = other->line;
		col = other->col;
		endLine = other->endLine;
		endCol = other->endCol;
	}
	inline bool isImplicitSyntaxCast() const {
		return kind == NodeType::CAST && col == 0;
	}
	[[noreturn]] void throwError(std::string message, std::string hint = "", std::string code = "", DiagnosticDetails details = {});
	void warning(in_func, std::string message);
	static inline void deleteNode(ExprNode *node) {};
	void loadOpcodeLine(in_func, std::vector<uint8_t> &bytecodes);
	std::string getNodeType();
	static bool canCast(in_func, ClassDeclaration *from, ClassDeclaration *to);
	static bool canCast(in_func, ClassId from, ClassId to);
	static ClassId getCommonSuperType(in_func, ClassId a, ClassId b);
	static ClassDeclaration *getOrCreateClassDeclaration(in_func, ClassId classId, uint32_t line, bool nullable = false);
	inline bool isNullableNode() {
		switch (kind) {
			case NodeType::VAR:
			case NodeType::GET_PROP:
			case NodeType::UNKNOW:
			case NodeType::CALL:
			case NodeType::CAST:
			case NodeType::IF:
			case NodeType::OPTIONAL_ACCESS:
			case NodeType::NULL_COALESCING:
			case NodeType::RUNTIME_CAST:
			case NodeType::WHEN:
				return true;
			default:
				return false;
		}
	}
	virtual ExprNode *resolve(in_func) { return this; }
	virtual ExprNode *optimize(in_func) { return this; }
	virtual void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) {};
	virtual bool putBytecodesIfMustBeCalled(in_func,
	                                        std::vector<uint8_t> &bytecodes) {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	// True for expressions that unconditionally diverge (e.g., throw) and never produce a normal value.
	virtual bool isNeverReturns() const { return false; }
	virtual void rewrite(in_func, uint8_t *bytecodes) {}
	virtual ExprNode *copy(in_func) { return nullptr; }
	virtual ~ExprNode() {}
};

struct HasClassIdNode : ExprNode {
	ClassDeclaration *classDeclaration;
	ClassId classId;
	inline std::string getClassName(in_func) {
		if (classId == DefaultClass::functionClassId) {
			return classDeclaration->getName(in_data) +
			       (isNullable() ? "?" : "");
		}
		return compile.classes[classId]->getName(compile) +
		       +(isNullable() ? "?" : "");
	}
	HasClassIdNode(NodeType kind, ClassId classId, uint32_t line,
	               ClassDeclaration *classDeclaration = nullptr,
	               uint32_t col = 1, uint32_t endLine = 0, uint32_t endCol = 1)
	    : ExprNode(kind, line, col, endLine, endCol), classDeclaration(classDeclaration),
	      classId(classId) {}
	virtual bool putBytecodesIfMustBeCalled(in_func,
	                                        std::vector<uint8_t> &bytecodes) override {
		return false;
	}
	virtual bool isNullable() { return false; }
	virtual bool isStaticValue() { return false; }
	virtual void setNullable(bool nullable) {}
	virtual void setIsStatic(bool isStatic) {}
	virtual ~HasClassIdNode() {}
};

struct SkipNode : HasClassIdNode {
	Lexer::TokenType type;
	BytecodePos jumpBytePos;
	SkipNode(Lexer::TokenType type, uint32_t line)
	    : HasClassIdNode(NodeType::SKIP, DefaultClass::voidClassId, line), type(type) {}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	ExprNode *copy(in_func) override;
};

struct BlockNode : HasClassIdNode {
	SmallVector<ExprNode *, 8> nodes;
	bool hasValueAllCases = false;
	bool autoCastToFloat = false;
	bool nullable = false;
	bool isStatic = false;

	inline bool hasValue() const {
		return classId != DefaultClass::voidClassId;
	}
	bool isNeverReturns() const override {
		return !nodes.empty() && nodes.back() && nodes.back()->isNeverReturns();
	}

	BlockNode(uint32_t line)
	    : HasClassIdNode(NodeType::BLOCK, DefaultClass::voidClassId, line) {}

	bool isNullable() override { return nullable; }
	void setNullable(bool n) override { nullable = n; }
	bool isStaticValue() override { return isStatic; }
	void setIsStatic(bool s) override { isStatic = s; }
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}

	void loadReturnValueClassId(in_func, uint32_t line,
	                            std::optional<ClassId> &currentClassId,
	                            ClassId newClassId);
	inline void loadClassNode(in_func, ExprNode *&node,
	                          std::optional<ClassId> &currentClassId,
	                          bool &nullable, bool &isStatic, bool &hasValue,
	                          ClassDeclaration *&newClassDeclaration);
	inline void loadClassAndOptimize(in_func);
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	ExprNode *resolve(in_func) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	void refresh();
	inline void addJumpPosition(in_func, BytecodePos pos);
	ExprNode *copy(in_func) override;
	~BlockNode();
};

struct CanBreakContinueNode : ExprNode {
	BytecodePos continuePos = 0; // Support "continue" command
	BytecodePos breakPos = 0;    // Support "break" command
	BlockNode body;
	CanBreakContinueNode(NodeType kind, uint32_t line)
	    : ExprNode(kind, line), body(line) {}
	ExprNode *resolve(in_func) override { return body.resolve(in_data); };
	void putBody(in_func, std::vector<uint8_t> &bytecodes);
	void rewrite(in_func, uint8_t *bytecodes) override;
};

struct NullableNode : HasClassIdNode {
	bool nullable;
	bool isForceNonNull = false;
	NullableNode(NodeType kind, ClassId classId, bool nullable, uint32_t line)
	    : HasClassIdNode(kind, classId, line), nullable(nullable) {}
	bool isNullable() override { return nullable; }
	void setNullable(bool nullable) override { this->nullable = nullable; }
};

struct JumpIfNullNode : NullableNode {
	BytecodePos jumpIfNullPos;
	bool returnNullIfNull = true;
	JumpIfNullNode(NodeType kind, uint32_t line)
	    : NullableNode(kind, 0, true, line) {}
};

struct OptionalAccessNode : JumpIfNullNode {
	HasClassIdNode *value;
	OptionalAccessNode(uint32_t line, HasClassIdNode *value)
	    : JumpIfNullNode(NodeType::OPTIONAL_ACCESS, line), value(value) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (classId != DefaultClass::voidClassId) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	// Forced by '!': null is an error instead of a result
	bool isNullable() override { return !isForceNonNull; }
	void setNullable(bool nullable) override {}
	bool isStaticValue() override { return value->isStaticValue(); }
	~OptionalAccessNode();
};

struct NullCoalescingNode : JumpIfNullNode {
	HasClassIdNode *left;
	HasClassIdNode *right;
	NullCoalescingNode(uint32_t line, HasClassIdNode *left,
	                   HasClassIdNode *right)
	    : JumpIfNullNode(NodeType::NULL_COALESCING, line), left(left),
	      right(right) {
		classId = DefaultClass::nullClassId;
		returnNullIfNull = false;
	}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (classId != DefaultClass::voidClassId) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override {
		return left->isStaticValue() && right->isStaticValue();
	}
	bool isNeverReturns() const override {
		return (!left && right && right->isNeverReturns()) ||
		       (left && left->isNeverReturns());
	}
	~NullCoalescingNode();
};

struct UnknowNode : NullableNode {
	LexerStringId nameId;
	uint32_t tokenIndex;
	std::optional<ClassId> contextCallClassId;
	FunctionId contextCallFuncId;
	bool justFindStaticMember;
	bool forceGlobal = false;
	bool autoDeclare = false;
	bool explicitNullable = false;
	UnknowNode(uint32_t line, uint32_t tokenIndex,
	           std::optional<ClassId> contextCallClassId,
	           FunctionId contextCallFuncId, LexerStringId nameId,
	           bool nullable, bool justFindStaticMember,
	           bool forceGlobal = false)
	    : NullableNode(NodeType::UNKNOW, 0, nullable, line), nameId(nameId),
	      tokenIndex(tokenIndex),
	      contextCallClassId(contextCallClassId),
	      contextCallFuncId(contextCallFuncId),
	      justFindStaticMember(justFindStaticMember),
	      forceGlobal(forceGlobal) {}
	void setNullable(bool n) override {
		nullable = n;
		explicitNullable = n;
	}
	ExprNode *resolve(in_func) override;
	ExprNode *copy(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
};

struct AccessNode : NullableNode {
	DeclarationNode *declaration;
	bool isStore;
	bool isVal;
	bool cloneable;
	bool isGetPointer;
	AccessNode(NodeType kind, uint32_t line, DeclarationNode *declaration,
	           bool nullable, ClassId classId = 0, bool isVal = false,
	           bool isStore = false)
	    : NullableNode(kind, classId, nullable, line), declaration(declaration),
	      isStore(isStore), isVal(isVal), cloneable(true), isGetPointer(false) {
	}
};

//"7e5", 72, 1.6, 1e5, ...
struct ConstValueNode : HasClassIdNode {
	union {
		std::string *str;
		int64_t i;
		AChar chr;
		double f;
		AObject *obj;
	};
	uint32_t id = UINT32_MAX;
	bool isLoadPrimary = false;
	ConstValueNode()
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::intClassId, line) {}
	ConstValueNode(uint32_t line, int64_t i)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::intClassId, line),
	      i(i) {}
	ConstValueNode(uint32_t line, AChar c)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::charClassId, line),
	      chr(c) {}
	ConstValueNode(uint32_t line, double f)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::floatClassId, line),
	      f(f) {}
	ConstValueNode(uint32_t line, std::string str)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::stringClassId, line),
	      str(new std::string(std::move(str))) {}
	ConstValueNode(uint32_t line, std::string_view str)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::stringClassId, line),
	      str(new std::string(str)) {}
	ConstValueNode(uint32_t line, bool b)
	    : HasClassIdNode(NodeType::CONST_VAL,
	                     Autolang::DefaultClass::boolClassId, line),
	      obj(ObjectManager::createBoolObject(b)), id(b ? 1 : 2) {}
	ConstValueNode(uint32_t line, AObject *obj, uint32_t id)
	    : HasClassIdNode(NodeType::CONST_VAL, obj->type, line), obj(obj),
	      id(id) {}
	static inline uint32_t getBoolId(bool b) { return b ? 1 : 2; }
	bool isNullable() override {
		return classId == Autolang::DefaultClass::nullClassId;
	}
	bool isStaticValue() override { return true; }
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	ExprNode *copy(in_func) override;
	~ConstValueNode();
};

struct GetPointerNode : NullableNode {
	HasClassIdNode *value;
	GetPointerNode(uint32_t line, HasClassIdNode *value)
	    : NullableNode(NodeType::GET_POINTER, DefaultClass::nullClassId, true,
	                   line),
	      value(value) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		return false;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override { return value->isStaticValue(); }
};

struct ReturnNode : HasClassIdNode {
	// Current function
	HasClassIdNode *value;
	FunctionId funcId;
	bool loaded = false;
	bool throwErrIfVoid = false;
	ReturnNode(uint32_t line, FunctionId funcId, HasClassIdNode *value)
	    : HasClassIdNode(NodeType::RET, DefaultClass::voidClassId, line), value(value), funcId(funcId) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	static void putOptimizedBytecodes(in_func, HasClassIdNode *value,
	                                  std::vector<uint8_t> &bytecodes);
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		if (value)
			value->rewrite(in_data, bytecodes);
	}
	ExprNode *copy(in_func) override;
	~ReturnNode();
};

struct IndexedIncDecLowering {
	SmallVector<ExprNode *, 2> setupStatements;
	ExprNode *storeOldStmt = nullptr;
	HasClassIdNode *ptrVar = nullptr;
	HasClassIdNode *setCall = nullptr;
	HasClassIdNode *resultVar = nullptr;
};

struct UnaryNode : HasClassIdNode {
	HasClassIdNode *value;
	Lexer::TokenType op;
	bool isLeft;
	IndexedIncDecLowering *indexedLowering = nullptr;
	UnaryNode(uint32_t line, Lexer::TokenType op, HasClassIdNode *value,
	          bool isLeft = true)
	    : HasClassIdNode(NodeType::UNARY, 0, line), value(value), op(op),
	      isLeft(isLeft) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	ExprNode *optimizeIndexedIncDec(in_func);
	void emitIndexedIncDec(in_func, std::vector<uint8_t> &bytecodes,
	                       bool needValue);
	template <Opcode normal, Opcode local, Opcode global, Opcode local_member,
	          Opcode global_member>
	void putOptimizedBytecodes(in_func, std::vector<uint8_t> &bytecodes);
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		if (indexedLowering) {
			emitIndexedIncDec(in_data, bytecodes, false);
			return true;
		}
		if (op == Lexer::TokenType::PLUS_PLUS || op == Lexer::TokenType::MINUS_MINUS) {
			putBytecodes(in_data, bytecodes);
			bytecodes.emplace_back(Opcode::POP);
			return true;
		}
		return value ? value->putBytecodesIfMustBeCalled(in_data, bytecodes) : false;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		if (indexedLowering) {
			for (auto *stmt : indexedLowering->setupStatements) {
				if (stmt)
					stmt->rewrite(in_data, bytecodes);
			}
			if (indexedLowering->storeOldStmt)
				indexedLowering->storeOldStmt->rewrite(in_data, bytecodes);
			if (indexedLowering->ptrVar)
				indexedLowering->ptrVar->rewrite(in_data, bytecodes);
			if (indexedLowering->setCall)
				indexedLowering->setCall->rewrite(in_data, bytecodes);
			if (indexedLowering->resultVar)
				indexedLowering->resultVar->rewrite(in_data, bytecodes);
			return;
		}
		value->rewrite(in_data, bytecodes);
	}
	bool isNullable() override { return false; }
	bool isStaticValue() override {
		return indexedLowering ? false : value->isStaticValue();
	}
	ExprNode *copy(in_func) override;
	~UnaryNode();
};

// 1 + 2 * 3 ...
struct BinaryNode : HasClassIdNode {
	std::optional<ClassId> contextCallClassId;
	HasClassIdNode *left;
	HasClassIdNode *right;
	uint32_t tokenIndex;
	Lexer::TokenType op;
	bool optimized =
	    false; // For && to skip right expression or || to jump to end
	BinaryNode(uint32_t line, uint32_t tokenIndex,
	           std::optional<ClassId> contextCallClassId, Lexer::TokenType op,
	           HasClassIdNode *left, HasClassIdNode *right)
	    : HasClassIdNode(NodeType::BINARY, 0, line),
	      contextCallClassId(contextCallClassId), left(left), right(right),
	      tokenIndex(tokenIndex), op(op) {}
	ExprNode *nullableOperand();
	ExprNode *leftOpRight(in_func, ConstValueNode *l, ConstValueNode *r);
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		bool l = left ? left->putBytecodesIfMustBeCalled(in_data, bytecodes) : false;
		bool r = right ? right->putBytecodesIfMustBeCalled(in_data, bytecodes) : false;
		return l || r;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	static bool putOptimizedBytecode(in_func, std::vector<uint8_t> &bytecodes,
	                                 Lexer::TokenType op, HasClassIdNode *left,
	                                 HasClassIdNode *right);
	ExprNode *copy(in_func) override;
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		if (optimized) {
			if (op == Lexer::TokenType::IS || op == Lexer::TokenType::NOT_IS) {
				left->rewrite(in_data, bytecodes);
			}
			return;
		}
		left->rewrite(in_data, bytecodes);
		right->rewrite(in_data, bytecodes);
	}
	bool isStaticValue() override {
		return left->isStaticValue() && right->isStaticValue();
	}
	~BinaryNode();
};

struct CastNode : NullableNode { // #
	HasClassIdNode *value;
	CastNode(HasClassIdNode *value, ClassId classId)
	    : NullableNode(NodeType::CAST, classId, value->isNullable(),
	                   value->line),
	      value(value) {
		col = 0;
		endCol = 0;
	}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		return value ? value->putBytecodesIfMustBeCalled(in_data, bytecodes) : false;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		value->rewrite(in_data, bytecodes);
	}
	bool isStaticValue() override { return value->isStaticValue(); }
	ExprNode *copy(in_func) override;
	~CastNode();
};

struct RuntimeCastNode : NullableNode { // #
	HasClassIdNode *value;
	bool isSafeCast;
	bool isTargetNullable;
	uint32_t targetLine = 0;
	uint32_t targetCol = 0;
	uint32_t targetEndLine = 0;
	uint32_t targetEndCol = 0;
	RuntimeCastNode(HasClassIdNode *value, ClassId classId, bool isSafeCast,
	                bool isTargetNullable = false)
	    : NullableNode(NodeType::RUNTIME_CAST, classId,
	                   isSafeCast || isTargetNullable, value->line),
	      value(value), isSafeCast(isSafeCast),
	      isTargetNullable(isTargetNullable) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		bytecodes.emplace_back(Opcode::POP);
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		value->rewrite(in_data, bytecodes);
	}
	bool isStaticValue() override { return value->isStaticValue(); }
	ExprNode *copy(in_func) override;
	~RuntimeCastNode();
};

// caller.name
struct GetPropNode : AccessNode {
	std::optional<ClassId> contextCallClassId;
	HasClassIdNode *caller;
	LexerStringId nameId;
	MemberOffset id;
	BytecodePos jumpIfNullPos;
	bool isInitial;
	bool isStatic;
	bool accessNullable;
	// '?.' on a variable that a smart cast says is not null
	bool castAccess = false;
	uint32_t memberLine = 0;
	uint32_t memberCol = 0;
	uint32_t memberEndLine = 0;
	uint32_t memberEndCol = 0;
	GetPropNode(uint32_t line, DeclarationNode *declaration,
	            std::optional<ClassId> contextCallClassId,
	            HasClassIdNode *caller, LexerStringId nameId, bool isInitial,
	            bool nullable, bool accessNullable)
	    : AccessNode(NodeType::GET_PROP, line, declaration, nullable,
	                 Autolang::DefaultClass::nullClassId),
	      contextCallClassId(contextCallClassId), caller(caller),
	      nameId(nameId), isInitial(isInitial), isStatic(false),
	      accessNullable(accessNullable) {}
	[[noreturn]] void throwMemberError(std::string message, std::string hint = "", std::string code = "", DiagnosticDetails details = {});
	ExprNode *resolve(in_func) override;
	bool optimizeSkipIfNotFoundMember(in_func);
	void applyMemberCast();
	// The null check comes from a smart cast, not from '!'
	bool checkedByCast = false;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		return caller ? caller->putBytecodesIfMustBeCalled(in_data, bytecodes) : false;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override { return isStatic; }
	void setIsStatic(bool isStatic) override { this->isStatic = isStatic; }
	~GetPropNode();
};

// Identifies what an access expression reads ('a.q', 'this.items[0].next').
// Empty when two evaluations cannot be assumed to read the same place.
std::string accessPath(HasClassIdNode *node);

struct AccessTarget {
	DeclarationNode *declaration = nullptr;
	// Only for members, see MemberCast
	std::string path;
	explicit operator bool() const { return declaration != nullptr; }
	bool operator==(const AccessTarget &other) const {
		return declaration == other.declaration && path == other.path;
	}
};

struct SmartCastInfo {
	DeclarationNode *declaration = nullptr;
	std::string path;
	ClassDeclaration *targetClassDeclaration = nullptr;
	ClassDeclaration *originalClassDeclaration = nullptr;

	ClassId targetClassId = 0;
	ClassId originalClassId = 0;

	bool targetNullable = false;
	bool hasTargetClass = false;
	bool originalNullable = false;
	bool originalNullReassigned = false;
	// Inferred from a safe access chain (x?.f == value)
	bool fromSafeAccess = false;
	// Null check of a member that nothing can change afterwards
	bool fromStableMember = false;

	void apply();
	void restore();
	AccessTarget target() const { return {declaration, path}; }
	// Points at the declarations of the generic copy being made
	void reflect(in_func);
};

AccessTarget accessTargetOf(HasClassIdNode *access);

void extractSmartCasts(in_func, HasClassIdNode *cond,
                       SmallVector<SmartCastInfo, 2> &trueCasts,
                       SmallVector<SmartCastInfo, 2> &falseCasts,
                       bool typesKnown = false);

// Adds the casts of 'x?.f == value' that need the type of 'value', so the
// condition must be optimized first. Pass nullptr for a list that is not used.
void mergeSafeAccessCasts(in_func, HasClassIdNode *cond,
                          SmallVector<SmartCastInfo, 2> *trueCasts,
                          SmallVector<SmartCastInfo, 2> *falseCasts);

// True when the statement always leaves the block it is in: return, throw,
// break, continue, or an if/when whose branches all do.
bool alwaysExits(const ExprNode *node);

struct IfNode : NullableNode {
	HasClassIdNode *condition;
	BlockNode ifTrue;
	BlockNode *ifFalse = nullptr;
	bool mustReturnValue = false;
	bool isStatic = false;
	bool trueBranchReturns = false;
	bool falseBranchReturns = false;
	SmallVector<BytecodePos, 4> jumpPosition;
	SmallVector<SmartCastInfo, 2> trueCasts;
	SmallVector<SmartCastInfo, 2> falseCasts;
	IfNode(uint32_t line, bool mustReturnValue)
	    : NullableNode(NodeType::IF, DefaultClass::nullClassId, false, line),
	      ifTrue(line), mustReturnValue(mustReturnValue) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (mustReturnValue) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override { return isStatic; }
	void setIsStatic(bool isStatic) override { this->isStatic = isStatic; }
	bool isNeverReturns() const override {
		return ifFalse && ifTrue.isNeverReturns() && ifFalse->isNeverReturns();
	}
	~IfNode();
};

struct WhileNode : CanBreakContinueNode {
	HasClassIdNode *condition;
	SmallVector<SmartCastInfo, 2> trueCasts;
	// Hold after the loop when no "break" leaves it
	SmallVector<SmartCastInfo, 2> falseCasts;
	// The step of "for (init; condition; step)": runs after "continue" too
	BlockNode step;
	bool hasBreak = false;
	// "while (true)" without a break: nothing after the loop runs
	bool isEndless() const;
	WhileNode(uint32_t line)
	    : CanBreakContinueNode(NodeType::WHILE, line), step(line) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override {
		if (condition->kind == NodeType::CONST_VAL) {
			// Is bool because optimize forbiddened others
			if (!static_cast<ConstValueNode *>(condition)->obj->b) {
				return;
			}
		}
		condition->rewrite(in_data, bytecodes);
		CanBreakContinueNode::rewrite(in_data, bytecodes);
		step.rewrite(in_data, bytecodes);
	}
	ExprNode *copy(in_func) override;
	~WhileNode();
};

// detach = value
struct SetNode : HasClassIdNode {
	HasClassIdNode *detach;
	HasClassIdNode *value;
	Lexer::TokenType op;
	bool justDetachStatic = false;
	SetNode(uint32_t line, HasClassIdNode *detach, HasClassIdNode *value,
	        bool justDetachStatic,
	        Lexer::TokenType op = Lexer::TokenType::EQUAL)
	    : HasClassIdNode(NodeType::SET, 0, line), detach(detach),
	      value(value), op(op), justDetachStatic(justDetachStatic) {
		if (op == Lexer::TokenType::EQUAL && detach && detach->kind == NodeType::UNKNOW) {
			static_cast<UnknowNode *>(detach)->autoDeclare = true;
		}
	}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	bool putBytecodesIfMustBeCalled(
	    in_func, std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	void rewrite(in_func, uint8_t *bytecodes) override {
		if (detach)
			detach->rewrite(in_data, bytecodes);
		value->rewrite(in_data, bytecodes);
	}
	bool isStaticValue() override { return false; }
	ExprNode *copy(in_func) override;
	~SetNode();
};

// getName(id) => variable
struct VarNode : AccessNode {
	bool isInitDeclaration = false;
	bool isCaptureRawBox = false;
	// Created from a name in the source, so 'nullable' is the state of the
	// declaration at that point
	bool fromLookup = false;
	// Null is a valid operand here (p == null, p is A)
	bool skipNullCheck = false;
	VarNode(uint32_t line, DeclarationNode *declaration, bool isStore,
	        bool nullable)
	    : AccessNode(NodeType::VAR, line, declaration, nullable,
	                 Autolang::DefaultClass::nullClassId, true, isStore) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override;
	// The value read must be checked against null before it is used
	bool needsNullCheck();
	bool isBoxed();
};

// 'node' reads a variable directly, but the bytecodes that access variables in
// place cannot be used: the read needs a null check, or the variable lives in a
// box because a closure captured it
bool cannotReadInPlace(HasClassIdNode *node);

// Null is valid where the value of 'node' goes, so variables that a smart cast
// says are not null are read without a check. Returns true if the value may be
// null at run time even though its type says it is not.
// Whether an element of a collection literal can be null
bool isNullableElement(HasClassIdNode *node);
// The element type of a collection literal: never changes the declaration of
// the variable that the element comes from
ClassDeclaration *createElementDeclaration(in_func,
                                           ClassDeclaration *declaration,
                                           bool nullable);
bool acceptNull(HasClassIdNode *node);

// 'node' is 'this' inside the arguments of super(...)
bool isThisBeforeSuper(in_func, HasClassIdNode *node);
[[noreturn]] void throwThisBeforeSuper(in_func, ExprNode *node);

// 'node' reads a variable whose declared type is nullable while its current
// type may not be
bool isDeclaredNullableVar(HasClassIdNode *node);

// The declaration that stands for 'declaration' in the generic instance being
// copied. Every node that keeps a declaration must go through here, a closure
// moves its locals to other slots.
DeclarationNode *reflectDeclaration(in_func, DeclarationNode *declaration);

// Forgets, at the end of a block, the null assignments seen inside it. Other
// paths may skip them; the run-time check covers what is left.
struct NullReassignScope {
	std::vector<DeclarationNode *> &list;
	size_t start;
	explicit NullReassignScope(std::vector<DeclarationNode *> &list)
	    : list(list), start(list.size()) {}
	~NullReassignScope();
};

// for (detach in from..to) body
struct ForNode : CanBreakContinueNode {
	VarNode *iteratorNode;
	VarNode *detach;
	VarNode *detachValue = nullptr;
	VarNode *collectionNode = nullptr;
	HasClassIdNode *data;
	std::vector<DeclarationNode *> destructureTargets;
	ForNode(uint32_t line, VarNode *detach, HasClassIdNode *data,
	        VarNode *iteratorNode, VarNode *detachValue = nullptr,
	        VarNode *collectionNode = nullptr,
	        std::vector<DeclarationNode *> destructureTargets = {})
	    : CanBreakContinueNode(NodeType::FOR, line), iteratorNode(iteratorNode),
	      detach(detach), detachValue(detachValue),
	      collectionNode(collectionNode), data(data),
	      destructureTargets(std::move(destructureTargets)) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putOptimizedRangeBytecode(in_func, std::vector<uint8_t> &bytecodes,
	                               BytecodePos &jumpIfFalseByte,
	                               BytecodePos &firstSkipByte);
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	inline void rewrite(in_func, uint8_t *bytecodes) override {
		data->rewrite(in_data, bytecodes);
		CanBreakContinueNode::rewrite(in_data, bytecodes);
	}
	ExprNode *copy(in_func) override;
	~ForNode();
};

struct ClassAccessNode : HasClassIdNode {
	bool nullable = false;
	bool isUnit = false;
	ClassAccessNode(uint32_t line, ClassId type, bool nullable = false,
	                bool isUnit = false)
	    : HasClassIdNode(NodeType::CLASS_ACCESS, type, line),
	      nullable(nullable), isUnit(isUnit) {}
	[[noreturn]] void throwCannotUseAsValue(in_func);
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	ExprNode *copy(in_func) override { return this; }
	bool isStaticValue() override { return true; }
	bool isNullable() override { return nullable; }
	void setNullable(bool nullable) override { this->nullable = nullable; }
};

struct FunctionAccessNode : HasClassIdNode {
	LexerStringId nameId;
	uint32_t count;
	HasClassIdNode *caller;
	HasClassIdNode *object;
	std::vector<FunctionId> *funcs[2];
	SmallVector<BytecodePos, 4> jumpPosition;
	std::optional<FunctionId> funcId;
	FunctionAccessNode(uint32_t line, HasClassIdNode *caller,
	                   LexerStringId nameId)
	    : HasClassIdNode(NodeType::FUNCTION_ACCESS,
	                     DefaultClass::functionClassId, line),
	      nameId(nameId), count(0), caller(caller), object(nullptr) {
		funcs[0] = nullptr;
		funcs[1] = nullptr;
	}
	FunctionAccessNode(uint32_t line, HasClassIdNode *caller,
	                   LexerStringId nameId, uint32_t count,
	                   HasClassIdNode *object, std::vector<FunctionId> **funcs)
	    : HasClassIdNode(NodeType::FUNCTION_ACCESS,
	                     DefaultClass::functionClassId, line),
	      nameId(nameId), count(count), caller(caller), object(object) {
		if (count >= 1)
			this->funcs[0] = funcs[0];
		if (count >= 2)
			this->funcs[1] = funcs[1];
	}
	ExprNode *resolve(in_func) override;
	ExprNode *copy(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	bool isStaticValue() override { return true; }
};

struct CreateClosureNode : HasClassIdNode {
	std::vector<ReturnNode *> inferredReturns;
	bool inferReturn = false;
	SmallVector<HasClassIdNode *, 4> objects;
	SmallVector<DeclarationNode *, 4> newDeclaration;
	std::vector<uint8_t> currentBytecodes;
	std::vector<OpcodeLine> currentOpcodeLine;
	Parameter *parameter;
	BlockNode body;
	std::optional<FunctionId> funcId;
	Scopes scopes;
	DeclarationNode *declarationThis = nullptr;
	uint32_t declarationCount;
	uint32_t maxDeclaration;
	uint32_t parameterCountFirstTime;
	bool mustInfer = false;
	bool canImplicitIt = false;
	CreateClosureNode(uint32_t line, Parameter *parameter)
	    : HasClassIdNode(NodeType::CREATE_CLOSURE,
	                     DefaultClass::functionClassId, line),
	      parameter(std::move(parameter)), body(line),
	      declarationCount(this->parameter->parameters.size()),
	      maxDeclaration(this->parameter->parameters.size()),
	      parameterCountFirstTime(this->parameter->parameters.size()) {}
	ExprNode *copy(in_func) override;
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	void inferFrom(in_func, ClassDeclaration *from);
	bool tryInferReturnType(in_func, ClassDeclaration *expectedFuncType = nullptr);
	bool isStaticValue() override { return false; }
};

struct CreateEnumValueNode : HasClassIdNode {
	DeclarationNode *declarationNode;
	CreateEnumValueNode(uint32_t line, uint32_t type,
	                    DeclarationNode *declarationNode)
	    : HasClassIdNode(NodeType::CREATE_ENUM_VALUE, type, line),
	      declarationNode(declarationNode) {}
	ExprNode *copy(in_func) override { return this; }
};

struct MatchOverload {
	Function *func;
	FunctionId id;
	uint8_t score;
	uint8_t errorNonNullIfMatchCount = 0;
};

// caller.name(arguments)
struct CallNode : NullableNode {
	std::optional<ClassId> contextCallClassId;
	HasClassIdNode *caller;
	HasClassIdNode *funcObject;
	uint32_t tokenIndex;
	LexerStringId nameId;
	SmallVector<HasClassIdNode *, 4> arguments;
	SmallVector<LexerStringId, 4> argumentNames;
	ClassDeclaration *inputGenericArguments = nullptr;
	FunctionId funcId = 0;
	BytecodePos jumpIfNullPos = 0;
	bool justFindStatic = false;
	bool pauseVM = false;
	bool accessNullable;
	// '?.' on a variable that a smart cast says is not null
	bool castAccess = false;
	bool isSuper = false;
	bool optimized = false;
	// Position of the called name after '.', 0 when the call has no receiver
	uint32_t nameLine = 0;
	uint32_t nameCol = 0;
	uint32_t nameEndLine = 0;
	uint32_t nameEndCol = 0;
	CallNode(uint32_t line, uint32_t tokenIndex,
	         std::optional<ClassId> contextCallClassId, HasClassIdNode *caller,
	         LexerStringId nameId, std::vector<HasClassIdNode *> arguments,
	         bool justFindStatic, bool nullable, bool accessNullable,
	         std::vector<LexerStringId> argumentNames = {})
	    : NullableNode(NodeType::CALL, 0, nullable, line),
	      contextCallClassId(contextCallClassId), caller(caller),
	      funcObject(nullptr), tokenIndex(tokenIndex), nameId(nameId),
	      arguments(std::move(arguments)),
	      argumentNames(std::move(argumentNames)),
	      justFindStatic(justFindStatic),
	      accessNullable(accessNullable) {}
	CallNode(uint32_t line, uint32_t tokenIndex,
	         std::optional<ClassId> contextCallClassId,
	         HasClassIdNode *funcObject, LexerStringId nameId,
	         bool justFindStatic, std::vector<HasClassIdNode *> arguments,
	         bool nullable, bool accessNullable,
	         std::vector<LexerStringId> argumentNames = {})
	    : NullableNode(NodeType::CALL, 0, nullable, line),
	      contextCallClassId(contextCallClassId), caller(nullptr),
	      funcObject(funcObject), tokenIndex(tokenIndex), nameId(nameId),
	      arguments(std::move(arguments)),
	      argumentNames(std::move(argumentNames)),
	      justFindStatic(justFindStatic),
	      accessNullable(accessNullable) {}
	[[noreturn]] void throwNameError(std::string message, std::string code, DiagnosticDetails details);
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (isSuper) {
			bytecodes.emplace_back(Opcode::POP_NO_RELEASE);
		} else if (classId != DefaultClass::voidClassId) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool match(in_func, MatchOverload &match,
	           std::vector<FunctionId> &functions, int &i,
	           bool mustInferenceGenericType);
	void matchFunction(in_func, bool mustInferenceGenericType);
	void matchFunction(in_func, ClassDeclaration *detach,
	                   ClassDeclaration *value);
	FunctionId matchObjectFunction(in_func, std::vector<FunctionId> &funcs);
	bool isStaticValue() override { return false; }
	~CallNode();
};

struct CatchClause {
	DeclarationNode *exceptionDeclaration = nullptr;
	ClassDeclaration *classDeclaration = nullptr;
	ClassId exceptionClassId = DefaultClass::exceptionClassId;
	bool isCatchAll = false;
	BlockNode body;
	CatchClause(uint32_t line) : body(line) {}
};

struct TryCatchNode : HasClassIdNode {
	DeclarationNode *exceptionDeclaration = nullptr;
	BlockNode body;
	BlockNode catchBody;
	BlockNode finallyBody;
	std::vector<CatchClause> catchClauses;
	DeclarationNode *tempExceptionVar = nullptr;
	bool hasCatch = false;
	bool hasFinally = false;
	bool mustReturnValue = false;
	bool nullable = false;

	TryCatchNode(uint32_t line, bool mustReturnValue = false)
	    : HasClassIdNode(NodeType::TRY_CATCH, DefaultClass::voidClassId, line),
	      body(line), catchBody(line), finallyBody(line),
	      mustReturnValue(mustReturnValue) {}

	bool isNullable() override { return nullable; }
	void setNullable(bool n) override { nullable = n; }
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (mustReturnValue) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void emitCatchClauses(in_func, std::vector<uint8_t> &bytecodes);
	bool isNeverReturns() const override {
		if (!body.isNeverReturns() || !hasCatch || catchClauses.empty()) {
			return false;
		}
		for (const auto &clause : catchClauses) {
			if (!clause.body.isNeverReturns()) {
				return false;
			}
		}
		return true;
	}
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
};

struct ThrowNode : HasClassIdNode {
	HasClassIdNode *value;
	ThrowNode(uint32_t line, HasClassIdNode *value)
	    : HasClassIdNode(NodeType::THROW, DefaultClass::voidClassId, line), value(value) {}
	bool isNeverReturns() const override { return true; }
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	bool putBytecodesIfMustBeCalled(
	    in_func, std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	~ThrowNode();
};

struct RangeNode : HasClassIdNode {
	HasClassIdNode *from;
	HasClassIdNode *to;
	bool lessThan;
	RangeNode(uint32_t line, HasClassIdNode *from, HasClassIdNode *to,
	          bool lessThan)
	    : HasClassIdNode(NodeType::RANGE, DefaultClass::intClassId, line),
	      from(from), to(to), lessThan(lessThan) {}
	bool isNullable() override {
		return false;
	}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		return true;
	}
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override {
		return from->isStaticValue() && to->isStaticValue();
	}
	~RangeNode();
};

struct PairNode : HasClassIdNode {
	HasClassIdNode *first;
	HasClassIdNode *second;
	FunctionId constructorFuncId = 0;
	PairNode(uint32_t line, HasClassIdNode *first, HasClassIdNode *second)
	    : HasClassIdNode(NodeType::PAIR, DefaultClass::nullClassId, line),
	      first(first), second(second) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isStaticValue() override {
		return first->isStaticValue() && second->isStaticValue();
	}
	~PairNode();
};

struct CreateArrayNode : HasClassIdNode {
	SmallVector<HasClassIdNode *, 4> values;
	bool canSkipFindType = false;
	CreateArrayNode(uint32_t line, ClassDeclaration *classDeclaration,
	                std::vector<HasClassIdNode *> values)
	    : HasClassIdNode(NodeType::CREATE_ARRAY, DefaultClass::nullClassId,
	                     line, classDeclaration),
	      values(std::move(values)) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void optimizeAndInferenceType(in_func);
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	~CreateArrayNode();
};

struct CreateSetNode : HasClassIdNode {
	SmallVector<HasClassIdNode *, 4> values;
	bool canSkipFindType = false;
	CreateSetNode(uint32_t line, ClassDeclaration *classDeclaration,
	              std::vector<HasClassIdNode *> values)
	    : HasClassIdNode(NodeType::CREATE_SET, DefaultClass::nullClassId, line,
	                     classDeclaration),
	      values(std::move(values)) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void optimizeAndInferenceType(in_func);
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	~CreateSetNode();
};

struct CreateMapNode : HasClassIdNode {
	SmallVector<std::pair<HasClassIdNode *, HasClassIdNode *>, 4> values;
	bool canSkipFindType = false;
	CreateMapNode(
	    uint32_t line, ClassDeclaration *classDeclaration,
	    std::vector<std::pair<HasClassIdNode *, HasClassIdNode *>> values)
	    : HasClassIdNode(NodeType::CREATE_MAP, DefaultClass::nullClassId, line,
	                     classDeclaration),
	      values(std::move(values)) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	void optimizeAndInferenceType(in_func);
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	~CreateMapNode();
};

struct WhenNode : NullableNode {
	HasClassIdNode *value;
	IfNode *ifNode;
	WhenNode(uint32_t line, HasClassIdNode *value, IfNode *ifNode)
	    : NullableNode(NodeType::WHEN, DefaultClass::nullClassId, true, line),
	      value(value), ifNode(ifNode) {}
	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		putBytecodes(in_data, bytecodes);
		if (ifNode && ifNode->mustReturnValue) {
			bytecodes.emplace_back(Opcode::POP);
		}
		return true;
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	bool isNullable() override { return nullable; }
	bool isStaticValue() override {
		return !ifNode ? true : ifNode->isStaticValue();
	}
	bool isNeverReturns() const override {
		return ifNode && ifNode->isNeverReturns();
	}
	~WhenNode();
};

struct DestructureNode : HasClassIdNode {
	HasClassIdNode *sourceExpr;
	SmallVector<DeclarationNode *, 8> targets;
	DeclarationNode *tempDecl = nullptr;
	BlockNode innerBlock;
	bool isResolved = false;

	DestructureNode(uint32_t line, HasClassIdNode *sourceExpr,
	                SmallVector<DeclarationNode *, 8> targets,
	                DeclarationNode *tempDecl = nullptr)
	    : HasClassIdNode(NodeType::DESTRUCTURE, DefaultClass::voidClassId, line),
	      sourceExpr(sourceExpr), targets(std::move(targets)), tempDecl(tempDecl), innerBlock(line) {}

	ExprNode *resolve(in_func) override;
	ExprNode *optimize(in_func) override;
	bool putBytecodesIfMustBeCalled(in_func,
	                                std::vector<uint8_t> &bytecodes) override {
		return innerBlock.putBytecodesIfMustBeCalled(in_data, bytecodes);
	}
	void putBytecodes(in_func, std::vector<uint8_t> &bytecodes) override;
	void rewrite(in_func, uint8_t *bytecodes) override;
	ExprNode *copy(in_func) override;
	~DestructureNode();
};

} // namespace Autolang

#endif
