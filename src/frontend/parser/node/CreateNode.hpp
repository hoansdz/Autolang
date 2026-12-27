#ifndef CREATE_NODE_HPP
#define CREATE_NODE_HPP

#include "frontend/parser/ClassDeclaration.hpp"
#include "frontend/parser/Parameter.hpp"
#include "frontend/parser/node/Node.hpp"
#include "shared/DefaultClass.hpp"
#include "shared/SmallVector.hpp"
#include <cmath>
#include <iostream>
#include <vector>

namespace Autolang {

// var val name: className = value
// A smart cast on a member. The member declaration is shared by every instance,
// so the cast only holds for the access path it was proved for.
struct MemberCast {
	std::string path;
	ClassDeclaration *classDeclaration = nullptr;
	ClassId classId = 0;
	bool hasClass = false;
	bool nullable = false;
};

struct DeclarationNode : HasClassIdNode {
	std::optional<ClassId> contextCallClassId;
	LexerStringId baseName;
	std::string_view name;
	DeclarationOffset id;
	Lexer::TokenType accessModifier = Lexer::TokenType::PUBLIC;
	bool isGlobal;
	bool isVal;
	bool nullable;
	bool declaredNullable = false;
	bool mustInferenceNullable = false;
	bool loaded = false;
	bool isLateInit = false;
	bool isCapturedByClosure = false;
	bool hasInitialValue = true;
	// Some assignment after the declaration can store null. A read that a smart
	// cast proved non-null then still needs a check at run time.
	bool assignedNullable = false;
	bool reassigned = false;
	bool isLoopBinding = false;
	// A nullable value was assigned earlier in the block being optimized
	bool nullReassigned = false;
	// Casts of this member that hold right now, the innermost last
	std::vector<MemberCast> memberCasts;
	uint32_t tokenIndex = 0;
	ExprNode *initNode = nullptr;
	bool isInferring = false;
	void inferGlobalType(in_func);
	DeclarationNode(uint32_t line, std::optional<ClassId> contextCallClassId,
	                LexerStringId baseName, std::string_view name,
	                ClassDeclaration *classDeclaration, bool isVal,
	                bool isGlobal, bool nullable)
	    : HasClassIdNode(NodeType::DECLARATION, DefaultClass::nullClassId, line, classDeclaration),
	      contextCallClassId(contextCallClassId), baseName(baseName),
	      name(name), isGlobal(isGlobal), isVal(isVal),
	      nullable(nullable),
	      declaredNullable(nullable || (classDeclaration && classDeclaration->nullable)),
	      hasInitialValue(true) {}
	bool isNullable() override { return nullable; }
	void setNullable(bool n) override { nullable = n; }
	ExprNode *optimize(in_func) override;
	ExprNode *copy(in_func) override;
	std::string toString(in_func, bool isStatic = false);
	~DeclarationNode() {}
};

struct GenericDeclarationCondition {
	// enum Condition : uint32_t { MUST_EXTENDS, MUST_IS };
	// Condition condition;
	ClassDeclaration *classDeclaration;
};

struct GenericDeclarationNode : NullableNode {
	LexerStringId nameId;
	std::optional<GenericDeclarationCondition> condition;
	SmallVector<ClassDeclaration *, 4> allClassDeclarations;
	SmallVector<CallNode *, 4> allCallNodes;
	GenericDeclarationNode(uint32_t line, LexerStringId nameId)
	    : NullableNode(NodeType::GENERIC_DECLARATION, 0, false, line),
	      nameId(nameId) {}
};

struct CreateConstructorNode : HasClassIdNode {
	ClassId classId;
	LexerStringId nameId;
	FunctionId funcId;
	BlockNode body;
	Parameter *parameter;
	uint32_t functionFlags;
	bool isPrimary;
	bool optimized;
	CreateConstructorNode(uint32_t line, ClassId classId, LexerStringId nameId,
	                      Parameter *parameter, bool isPrimary,
	                      uint32_t functionFlags)
	    : HasClassIdNode(NodeType::CREATE_CONSTRUCTOR, 0, line),
	      classId(classId), nameId(nameId), body(line), parameter(parameter),
	      functionFlags(functionFlags), isPrimary(isPrimary), optimized(false) {
	}
	void pushFunction(in_func);
	ExprNode *copy(in_func) override;
	ExprNode *optimize(in_func) override;
	//~CreateConstructorNode(){}
};

enum class SuperLoadState : uint8_t {
	UNVISITED = 0,
	VISITING = 1,
	VISITED = 2,
};

// class name(arguments) { body }
struct CreateClassNode : HasClassIdNode {
	LexerStringId nameId;
	ClassDeclaration *superDeclaration;
	uint32_t classFlags;
	BlockNode body;
	SuperLoadState superLoadState = SuperLoadState::UNVISITED;
	bool optimized;
	uint32_t nameLine = 0;
	uint32_t nameCol = 0;
	uint32_t nameEndLine = 0;
	uint32_t nameEndCol = 0;
	CreateClassNode(uint32_t line, LexerStringId nameId, uint32_t classFlags)
	    : HasClassIdNode(NodeType::CREATE_CLASS, 0, line), body(line),
	      nameId(nameId), superDeclaration(nullptr), classFlags(classFlags),
	      optimized(false) {}
	void pushClass(in_func);
	ExprNode *optimize(in_func) override;
	void loadSuper(in_func);
	void loadSuper(in_func, SmallVector<ClassId, 8> &visitingStack);
	~CreateClassNode() {}
};

void buildClassVtable(in_func, ClassId classId);

} // namespace Autolang

#endif