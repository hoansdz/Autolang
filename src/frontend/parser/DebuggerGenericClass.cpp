#ifndef DEBUGGER_GENERIC_CLASS_CPP
#define DEBUGGER_GENERIC_CLASS_CPP

#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "frontend/parser/IntrinsicFunctions.hpp"
#include "shared/ClassFlags.hpp"
#include <algorithm>
#include "frontend/parser/NameSuggestions.hpp"

namespace Autolang {

GenericData *loadGenericParameters(in_func, size_t &i) {
	Lexer::Token *token = nullptr;
	uint32_t firstLine = context.tokens[i].line;
	GenericData *genericData = context.genericDataPool.push();
	context.isInGeneric = true;
	while (true) {
		if (!nextToken(&token, context.tokens, i) ||
		    !expect(token, Lexer::TokenType::IDENTIFIER)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected class name but not found", "Provide "
			    "generic type parameter name, e.g. '<T>'");
		}
		auto &genericDeclarationName = context.lexerString[token->indexData];
		if (genericData->findDeclaration(token->indexData)) {
			throw ParserError(
			    firstLine,
			    "Redefined " + std::string(genericDeclarationName) +
			        "", "Use unique generic type parameter names");
		}
		Offset id = genericData->genericDeclarations.size();
		auto declarationData = context.genericDeclarationNodePool.push(
		    firstLine, token->indexData);
		genericData->genericDeclarations.push_back(declarationData);
		genericData->genericDeclarationMap[token->indexData] = id;
		if (!nextToken(&token, context.tokens, i)) {
			--i;
			throw ParserError(
			    context.tokens[i].line,
			    "Expected '>' after class name but not found", ""
			    "Close generic parameter list with '>'");
		}
		switch (token->type) {
			case Lexer::TokenType::COLON:
			case Lexer::TokenType::EXTENDS: {
				auto classDeclaration =
				    loadClassDeclaration(in_data, i, token->line, false);
				if (!nextToken(&token, context.tokens, i)) {
					throw ParserError(
					    firstLine, "Expected '>' after class name but "
					               "not found", "Close generic "
					               "parameter list with '>'");
				}
				declarationData->condition =
				    GenericDeclarationCondition{classDeclaration};
				switch (token->type) {
					case Lexer::TokenType::COMMA: {
						break;
					}
					case Lexer::TokenType::GT: {
						return genericData;
					}
					default: {
						throw ParserError(
						    firstLine,
						    "Expected '>' after class "
						    "name but not found", "Close generic "
						    "parameter list with '>'");
					}
				}
				break;
			}
			case Lexer::TokenType::COMMA: {
				break;
			}
			case Lexer::TokenType::GT: {
				return genericData;
			}
			default: {
				throw ParserError(firstLine,
				                  "Expected '>' after class name but "
				                  "not found", "Close generic "
				                  "parameter list with '>'");
			}
		}
	}
}

// Helper: reset classId recursively on ClassDeclaration tree to prepare for reloading
static void resetClassDeclTreeHelper(ClassDeclaration *decl, int depth) {
	if (!decl || depth > 16)
		return;
	if (!decl->isGenericDeclaration && !decl->inputClassId.empty()) {
		decl->classId = std::nullopt;
	}
	for (auto *child : decl->inputClassId) {
		if (child && child != decl) {
			resetClassDeclTreeHelper(child, depth + 1);
		}
	}
}

void resetClassDeclTree(ClassDeclaration *decl) {
	resetClassDeclTreeHelper(decl, 0);
}

template <bool isLazy>
ClassId loadClassGenerics(in_func, std::string &name,
                          ClassDeclaration *classDeclaration) {
	auto it =
	    context.defaultClassMap.find(classDeclaration->baseClassLexerStringId);
	if (it == context.defaultClassMap.end()) {
		std::string targetName(
		    context.lexerString[classDeclaration->baseClassLexerStringId]);
		NameSuggestions suggestions = suggestClassNames(in_data, targetName);
		std::string errorMsg =
		    "Cannot find class name '" + targetName + "'";
		errorMsg += suggestions.didYouMean();
		errorMsg +=
		    "", "Ensure base class for generic instantiation is defined "
		    "and imported.";
		classDeclaration->throwError(errorMsg, "", "", suggestions.details());
	}
	ClassId classId = it->second;
	auto clazz = compile.classes[it->second];
	auto classInfo = context.classInfo[it->second];
	{
		auto it = compile.classMap.find(name);
		if (it != compile.classMap.end()) {
			return it->second;
		}
	}

	ParserContext::SaveMustReturnValueNode mustReturnGuard(context);
	if (!classInfo->genericData) {
		classDeclaration->throwError(
		    clazz->getName(compile) +
		    " is not generic", "Do not pass type parameters '<...>' to a non-generic "
		    "class");
	}
	auto baseCreateClassNode = context.findCreateClassNode(clazz->id);
	LexerStringId newNameId = context.createLexerStringIfNotExists(name);

	auto newCreateClassNode = context.newClasses.push(
	    baseCreateClassNode->line, newNameId, baseCreateClassNode->classFlags);
	newCreateClassNode->pushClass(in_data);
	// std::cerr << "CLASS " << context.lexerString[newNameId] << "\n";
	newCreateClassNode->superDeclaration =
	    baseCreateClassNode->superDeclaration;
	auto newClassId = newCreateClassNode->classId;
	context.defaultClassMap[newNameId] = newClassId;
	context.newDefaultClassesMap[newClassId] = newCreateClassNode;

	std::vector<ClassDeclaration *> genericTypeId;
	genericTypeId.reserve(classInfo->genericData->genericDeclarations.size());

	// Snapshot state of GenericDeclarationNode to restore after use
	struct ClassDeclSnapshot {
		ClassDeclaration *cd;
		std::optional<ClassId> classId;
		bool nullable;
		LexerStringId baseClassLexerStringId;
		std::vector<ClassDeclaration *> inputClassId;
	};

	struct GenDeclSnapshot {
		GenericDeclarationNode *decl;
		ClassId classId;
		bool nullable;
		std::vector<ClassDeclSnapshot> cdSnapshots;
	};
	std::vector<GenDeclSnapshot> genericDeclSnapshots;
	genericDeclSnapshots.reserve(classInfo->genericData->genericDeclarations.size());

	// The arguments may be type parameters of this very template, as in
	// `P<V, K>` inside `class P<K, V>`: read all of them before the loop
	// below rebinds the parameters one by one
	std::vector<ClassDeclaration *> boundArguments;
	boundArguments.reserve(classInfo->genericData->genericDeclarations.size());
	for (size_t i = 0; i < classInfo->genericData->genericDeclarations.size(); ++i) {
		auto &inputClass = classDeclaration->inputClassId[i];
		ClassId inputClassId = *inputClass->classId;
		ClassDeclaration *newClassDeclaration;
		if (inputClass->isGeneric) {
			newClassDeclaration = context.classDeclarationAllocator.push();
			newClassDeclaration->classId = inputClassId;
			newClassDeclaration->nullable = inputClass->nullable;
			newClassDeclaration->line =
			    classInfo->genericData->genericDeclarations[i]->line;
			newClassDeclaration->isGeneric = true;
			if (inputClass->baseClassLexerStringId != 0) {
				newClassDeclaration->baseClassLexerStringId = inputClass->baseClassLexerStringId;
			} else {
				ClassId nameClassId = (compile.classes[inputClassId]->genericBaseClassId != 0)
				    ? compile.classes[inputClassId]->genericBaseClassId
				    : inputClassId;
				newClassDeclaration->baseClassLexerStringId = context.createLexerStringIfNotExists(
				    compile.classes[nameClassId]->getName(compile));
			}
			if (!inputClass->inputClassId.empty()) {
				newClassDeclaration->inputClassId.reserve(
				    inputClass->inputClassId.size());
				for (auto classDeclaration : inputClass->inputClassId) {
					newClassDeclaration->inputClassId.push_back(
					    classDeclaration ? classDeclaration->copy(in_data, false) : nullptr);
				}
			}
		} else {
			newClassDeclaration = inputClass;
		}
		boundArguments.push_back(newClassDeclaration);
	}

	for (size_t i = 0; i < classInfo->genericData->genericDeclarations.size();
	     ++i) {
		auto &genericDeclaration =
		    classInfo->genericData->genericDeclarations[i];
		auto *newClassDeclaration = boundArguments[i];

		ClassId inputClassId = *newClassDeclaration->classId;

		// Save snapshot before mutating
		GenDeclSnapshot snap;
		snap.decl = genericDeclaration;
		snap.classId = genericDeclaration->classId;
		snap.nullable = genericDeclaration->nullable;
		snap.cdSnapshots.reserve(genericDeclaration->allClassDeclarations.size());
		for (auto *cd : genericDeclaration->allClassDeclarations) {
			if (cd) {
				snap.cdSnapshots.push_back({cd, cd->classId, cd->nullable, cd->baseClassLexerStringId, cd->inputClassId});
			}
		}
		genericDeclSnapshots.push_back(std::move(snap));

		// Change callnode name
		if (!genericDeclaration->allCallNodes.empty()) {
			const std::string &name =
			    compile.classes[inputClassId]->getName(compile);
			auto nameId = context.createLexerStringIfNotExists(name);
			for (auto *callNode : genericDeclaration->allCallNodes) {
				callNode->nameId = nameId;
			}
		}
		// Change generics type
		genericDeclaration->classId = inputClassId;
		genericDeclaration->nullable = newClassDeclaration->nullable;
		genericTypeId.push_back(newClassDeclaration);

		if (genericDeclaration->condition) {
			auto &condition = *genericDeclaration->condition;
			// if (condition.condition ==
			// GenericDeclarationCondition::MUST_EXTENDS) {
			if (!condition.classDeclaration->classId) {
				condition.classDeclaration->template load<true>(in_data);
				if (!condition.classDeclaration->classId) {
					condition.classDeclaration->throwError(
					    "Unresolved " +
					    condition.classDeclaration->getName(in_data) +
					    "", "Ensure type constraint class is defined or imported");
				}
			} else if (condition.classDeclaration->classId ==
			           DefaultClass::functionClassId) {
				condition.classDeclaration->template load<true>(in_data);
			}
			context.checkValidateExtends[genericDeclaration].push_back(
			    newClassDeclaration);
			// }
		}

		for (auto *classDeclaration :
		     genericDeclaration->allClassDeclarations) {
			classDeclaration->classId = inputClassId;
			classDeclaration->inputClassId = newClassDeclaration->inputClassId;
			if (classDeclaration->mustInference) {
				classDeclaration->nullable = newClassDeclaration->nullable;
				// classDeclaration->mustInference = false;
			}
		}
	}

	struct MustRenameSnapshot {
		ClassDeclaration *decl;
		std::optional<ClassId> classId;
		bool nullable;
		LexerStringId baseClassLexerStringId;
		std::vector<ClassDeclaration *> inputClassId;
		bool isFunction;
		ExprNode *node;
		LexerStringId nodeNameId;
	};
	std::vector<MustRenameSnapshot> mustRenameSnapshots;
	mustRenameSnapshots.reserve(classInfo->genericData->mustRenameNodes.size());
	for (auto &[cd, n] : classInfo->genericData->mustRenameNodes) {
		LexerStringId nid = 0;
		if (n->kind == NodeType::CALL) {
			nid = static_cast<CallNode *>(n)->nameId;
		} else if (n->kind == NodeType::UNKNOW) {
			nid = static_cast<UnknowNode *>(n)->nameId;
		}
		mustRenameSnapshots.push_back({cd, cd->classId, cd->nullable, cd->baseClassLexerStringId, cd->inputClassId, cd->isFunction, n, nid});
	}

	struct DeclNodeSnapshot {
		DeclarationNode *node;
		ClassId classId;
		bool nullable;
		bool loaded;
	};
	std::vector<DeclNodeSnapshot> declNodeSnapshots;
	for (auto *declNode : classInfo->allDeclarationNode) {
		if (declNode) {
			declNodeSnapshots.push_back({declNode, declNode->classId, declNode->nullable, declNode->loaded});
		}
	}
	for (auto *memberNode : classInfo->member) {
		if (memberNode) {
			declNodeSnapshots.push_back({memberNode, memberNode->classId, memberNode->nullable, memberNode->loaded});
		}
	}

	for (auto &[classDeclaration, node] :
	     classInfo->genericData->mustRenameNodes) {
		if (!classDeclaration->classId) {
			bool isKnownTypeOrIntrinsic =
			    context.defaultClassMap.find(
			        classDeclaration->baseClassLexerStringId) !=
			        context.defaultClassMap.end() ||
			    context.typealiasMap.find(
			        classDeclaration->baseClassLexerStringId) !=
			        context.typealiasMap.end() ||
			    findIntrinsicByLexerId(
			        classDeclaration->baseClassLexerStringId) != nullptr;

			if (node->kind == NodeType::CALL &&
			    static_cast<CallNode *>(node)->caller == nullptr &&
			    !isKnownTypeOrIntrinsic) {
				classDeclaration->template load<false, true, isLazy, true>(in_data);
				if (!classDeclaration->classId) {
					classDeclaration->template load<true, true, isLazy, true>(in_data);
				}
			} else {
				classDeclaration->template load<false, true, isLazy, false>(in_data);
				if (!classDeclaration->classId) {
					classDeclaration->template load<true, true, isLazy, false>(in_data);
				}
			}
			if (!classDeclaration->classId && !classDeclaration->isFunction) {
				classDeclaration->throwError(
				    "Unsolved " + classDeclaration->getName(in_data) +
				    "", "Ensure type parameter or class is defined");
			}
		}
		auto name = classDeclaration->getName(in_data);
		switch (node->kind) {
			case NodeType::UNKNOW: {
				auto unknowNode = static_cast<UnknowNode *>(node);
				auto it = context.lexerStringMap.find(std::string_view(name));
				if (it != context.lexerStringMap.end()) {
					unknowNode->nameId = it->second;
				} else {
					unknowNode->nameId = context.createLexerStringIfNotExists(name);
				}
				break;
			}
			case NodeType::CALL: {
				auto callNode = static_cast<CallNode *>(node);
				auto it = context.lexerStringMap.find(std::string_view(name));
				if (it != context.lexerStringMap.end()) {
					callNode->nameId = it->second;
				} else {
					callNode->nameId = context.createLexerStringIfNotExists(name);
				}
				break;
			}
			default:
				break;
		}
		// Reset: classId and isFunction to prevent state leakage to subsequent instantiations
		classDeclaration->classId = std::nullopt;
		classDeclaration->isFunction = false;
	}

	auto newClass = compile.classes[newClassId];
	newClass->memberMap = clazz->memberMap;
	auto newClassInfo = context.classInfo[newClassId];
	newClassInfo->memberMap = classInfo->memberMap;
	newClass->genericType.offset = compile.allGenericType.size();
	newClass->genericType.size = genericTypeId.size();
	newClass->genericBaseClassId = classId;
	for (auto genericType : genericTypeId) {
		ClassId cid = (genericType && genericType->classId.has_value()) ? *genericType->classId : DefaultClass::nullClassId;
		compile.allGenericType.push_back(cid);
		compile.allGenericTypeNullable.push_back(genericType ? genericType->nullable : true);
	}
	newClassInfo->genericTypeId = std::move(genericTypeId);
	newClassInfo->declarationThis = context.declarationNodePool.push(
	    classInfo->declarationThis->line, newClassId, lexerIdthis, "this",
	    nullptr, true, false, false);
	newClassInfo->declarationThis->id = 0;
	newClassInfo->declarationThis->classId = newClassId;
	auto lastCurrentClassId = context.currentClassId;
	context.currentClassId = newClassId;

	// std::cerr << "Created " << newClass->getName(compile) << "\n ";

	if (baseCreateClassNode->superDeclaration) {
		auto itCycle = std::find(context.resolvingGenericSuperBases.begin(),
		                         context.resolvingGenericSuperBases.end(),
		                         classId);
		if (itCycle != context.resolvingGenericSuperBases.end()) {
			std::string cycleChain;
			for (; itCycle != context.resolvingGenericSuperBases.end(); ++itCycle) {
				if (!cycleChain.empty()) {
					cycleChain += " -> ";
				}
				cycleChain += compile.classes[*itCycle]->getName(compile);
			}
			cycleChain += " -> " + clazz->getName(compile);
			classDeclaration->throwError(
			    "Cyclic inheritance detected: " + cycleChain,
			    "Break circular dependency in class hierarchy.");
		}
		struct GenericSuperGuard {
			SmallVector<ClassId, 8> &bases;
			SuperLoadState &nodeState;
			ClassDeclaration *superDecl;
			GenericSuperGuard(SmallVector<ClassId, 8> &b, ClassId cid,
			                  SuperLoadState &st, ClassDeclaration *sd)
			    : bases(b), nodeState(st), superDecl(sd) {
				bases.push_back(cid);
				nodeState = SuperLoadState::VISITING;
			}
			~GenericSuperGuard() {
				bases.pop_back();
				nodeState = SuperLoadState::UNVISITED;
				if (superDecl) {
					superDecl->classId = std::nullopt;
				}
			}
		} genericSuperGuard(context.resolvingGenericSuperBases, classId,
		                    newCreateClassNode->superLoadState,
		                    baseCreateClassNode->superDeclaration);

		baseCreateClassNode->superDeclaration->classId = std::nullopt;
		baseCreateClassNode->superDeclaration->template load<true>(in_data);
		if (baseCreateClassNode->superDeclaration->classId) {
			auto superClassId = *baseCreateClassNode->superDeclaration->classId;
			if (superClassId == newClassId) {
				classDeclaration->throwError(
				    "Cyclic inheritance detected: " +
				        newClass->getName(compile) + " -> " +
				        newClass->getName(compile),
				    "Break circular dependency in class hierarchy.");
			}
			auto *superNode = context.findCreateClassNode(superClassId);
			if (superNode &&
			    superNode->superLoadState == SuperLoadState::VISITING) {
				classDeclaration->throwError(
				    "Cyclic inheritance detected: " +
				        newClass->getName(compile) + " -> " +
				        compile.classes[superClassId]->getName(compile),
				    "Break circular dependency in class hierarchy.");
			}
			newClass->parentId = superClassId;
			auto superDecl = context.classDeclarationAllocator.push();
			superDecl->classId = superClassId;
			superDecl->baseClassLexerStringId = context.createLexerStringIfNotExists(
			    compile.classes[superClassId]->getName(compile));
			superDecl->line = baseCreateClassNode->line;
			superDecl->mode = baseCreateClassNode->mode;
			newCreateClassNode->superDeclaration = superDecl;
		}
	}

	for (auto *member : classInfo->member) {
		if (member->classDeclaration) {
			if (!member->classDeclaration->classId) {
				member->classDeclaration->template load<true>(in_data);
				if (!member->classDeclaration->classId) {
					classDeclaration->throwError(
					    "Unsolved " +
					    member->classDeclaration->getName(in_data) +
					    "", "Ensure member variable type is defined or imported");
				}
			}
			member->classId = *member->classDeclaration->classId;
			member->nullable =
			    member->nullable || member->classDeclaration->nullable;
			if (!member->classDeclaration->isGenerics(in_data)) {
				newClassInfo->member.push_back(member);
				continue;
			}
			// std::cerr
			//     << "Member declaration: "
			//     <<
			//     compile.classes[*member->classDeclaration->classId]->getName(compile)
			//     << "\n";
		} else {
			// std::cerr << "No" << "\n";
		}
		newClassInfo->member.push_back(
		    static_cast<DeclarationNode *>(member->copy(in_data)));
	}

	newClassInfo->declarationThis->classId = newClassId;
	// newClassInfo->func = classInfo->func;
	newClassInfo->staticFunc = classInfo->staticFunc;

	// newClass->funcMap = clazz->funcMap;

	ParserContext::mode = baseCreateClassNode->mode;

	for (auto *declarationNode : classInfo->allDeclarationNode) {
		if (declarationNode->classDeclaration) {
			if (!declarationNode->classDeclaration->classId) {
				declarationNode->classDeclaration->template load<false>(in_data);
				if (!declarationNode->classDeclaration->classId) {
					declarationNode->classDeclaration->template load<true>(in_data);
				}
				if (!declarationNode->classDeclaration->classId) {
					classDeclaration->throwError(
					    "Bug: Cannot find class name " +
					    declarationNode->classDeclaration->getName(in_data) +
					    "", "Check variable declaration type in generic class");
				}
				// std::cerr << "loaded "
				//           <<
				//           declarationNode->classDeclaration->getName(in_data)
				//           << "\n";
				declarationNode->optimize(in_data);
				declarationNode->classDeclaration->classId = std::nullopt;
				// declarationNode->classDeclaration = nullptr;
				continue;
			}
		}
		declarationNode->optimize(in_data);
		// declarationNode->classDeclaration = nullptr;
	}

	for (auto &[declarationNode, value] :
	     classInfo->genericData->staticDeclaration) {
		auto node = context.makeDeclarationNode(
		    in_data, declarationNode->line, declarationNode->baseName,
		    newClass->getName(compile) + "." +
		        std::string(context.lexerString[declarationNode->baseName]),
		    declarationNode->classDeclaration, declarationNode->isVal, true,
		    declarationNode->nullable, false, true);
		newClassInfo->staticMember[declarationNode->baseName] = node;
		if (node->classDeclaration) {
			if (!node->classDeclaration->classId) {
				node->classDeclaration->template load<false, false, isLazy>(in_data);
				if (!node->classDeclaration->classId) {
					classDeclaration->throwError(
					    "Bug: Cannot find class name " +
					    node->classDeclaration->getName(in_data) +
					    "", "Check static member type in generic class");
				}
				node->optimize(in_data);
				node->classDeclaration->classId = std::nullopt;
				// declarationNode->classDeclaration = nullptr;
			} else {
				node->classId = *node->classDeclaration->classId;
			}
			// std::cerr << "loaded " <<
			// (compile.classes[node->classId]->getName(compile))
			//           << " "
			//           << declarationNode->classDeclaration->getName(in_data)
			//           << "\n";
		}
		node->optimize(in_data);
		if (value) {
			auto varNode =
			    context.varPool.push(declarationNode->line, node, false, true);
			auto setNode = context.setValuePool.push(declarationNode->line,
			                                         varNode, value, true);
			context.staticNode.push_back(setNode);
			// std::cerr << "Added " << node->getName(compile) << "\n";
		}
		// declarationNode->classDeclaration = nullptr;
	}

	auto *currentFuncInfo = context.getCurrentFunctionInfo(in_data);
	HashMap<DeclarationNode *, DeclarationNode *> savedReflectMap;
	if (currentFuncInfo) {
		savedReflectMap = currentFuncInfo->reflectDeclarationMap;
		if (classInfo->declarationThis) {
			currentFuncInfo->reflectDeclarationMap[classInfo->declarationThis] =
			    newClassInfo->declarationThis;
		}
		for (size_t mi = 0; mi < classInfo->member.size() && mi < newClassInfo->member.size(); ++mi) {
			if (classInfo->member[mi]) {
				currentFuncInfo->reflectDeclarationMap[classInfo->member[mi]] =
				    newClassInfo->member[mi];
			}
		}
	}

	newCreateClassNode->body.nodes.reserve(
	    baseCreateClassNode->body.nodes.size());
	for (auto *node : baseCreateClassNode->body.nodes) {
		newCreateClassNode->body.nodes.push_back(node->copy(in_data));
	}

	if (currentFuncInfo) {
		currentFuncInfo->reflectDeclarationMap = std::move(savedReflectMap);
	}

	if (classInfo->primaryConstructor) {
		auto constructor = context.createConstructorPool.push(
		    classInfo->primaryConstructor->line, newClassId, newNameId,
		    classInfo->primaryConstructor->parameter->copy(in_data), true,
		    classInfo->primaryConstructor->functionFlags);
		newClassInfo->primaryConstructor = constructor;
		constructor->pushFunction(in_data);
		constructor->optimize(in_data);
	} else {
		newClassInfo->secondaryConstructor.reserve(
		    classInfo->secondaryConstructor.size());
		for (auto *constructor : classInfo->secondaryConstructor) {
			auto newConstructor = context.createConstructorPool.push(
			    constructor->line, newClassId, newNameId,
			    constructor->parameter->copy(in_data), false,
			    constructor->functionFlags);
			newClassInfo->secondaryConstructor.push_back(newConstructor);
			newConstructor->pushFunction(in_data);
			// ParserContext::mode = constructor->mode;
			auto lastCurrentFunctionId = context.currentFunctionId;
			context.gotoFunction(newConstructor->funcId);
			newConstructor->body.nodes.reserve(constructor->body.nodes.size());
			for (auto &[declarationNode, value] :
			     context.functionInfo[constructor->funcId]
			         ->reflectDeclarationMap) {
				value = static_cast<DeclarationNode *>(
				    declarationNode->copy(in_data));
			}
			for (auto *node : constructor->body.nodes) {
				newConstructor->body.nodes.push_back(node->copy(in_data));
			}
			context.gotoFunction(lastCurrentFunctionId);
			newConstructor->optimize(in_data);
		}
	}

	auto lastCurrentFunctionId = context.currentFunctionId;

	auto substituteClassGenDecl = [&](auto &self, ClassDeclaration *cd, GenericData *funcGenData, int depth) -> void {
		if (!cd || depth > 20) return;
		if (cd->isGenericDeclaration) {
			bool isFuncGen = false;
			if (funcGenData) {
				for (auto &genDecl : funcGenData->genericDeclarations) {
					if (cd->baseClassLexerStringId == genDecl->nameId) {
						if (context.undoLog && context.undoLog->active) {
							context.undoLog->recordGenericDeclAllDeclsTouch(genDecl, genDecl->allClassDeclarations.size());
						}
						genDecl->allClassDeclarations.push_back(cd);
						isFuncGen = true;
						break;
					}
				}
			}
			if (!isFuncGen && classInfo->genericData) {
				for (size_t ci = 0; ci < classInfo->genericData->genericDeclarations.size() && ci < genericTypeId.size(); ++ci) {
					auto *classGenDecl = classInfo->genericData->genericDeclarations[ci];
					if (cd->baseClassLexerStringId == classGenDecl->nameId) {
						auto *typeDecl = genericTypeId[ci];
						if (typeDecl && typeDecl->classId) {
							cd->classId = *typeDecl->classId;
							if (cd->mustInference) cd->nullable = cd->nullable || typeDecl->nullable;
							if (!typeDecl->isGenericDeclaration) {
								cd->isGenericDeclaration = false;
								cd->isGeneric = typeDecl->isGeneric;
								cd->baseClassLexerStringId = typeDecl->baseClassLexerStringId;
							}
							cd->inputClassId = typeDecl->inputClassId;
						}
						break;
					}
				}
			}
		}
		for (auto *child : cd->inputClassId) {
			if (child && child != cd) {
				self(self, child, funcGenData, depth + 1);
			}
		}
	};

	for (auto *createFuncNode : classInfo->createFunctionNodes) {
		auto funcInfo = context.functionInfo[createFuncNode->id];
		auto paramCopy = createFuncNode->parameter->copy(in_data);
		if (!paramCopy->parameters.empty() &&
		    paramCopy->parameters[0]->baseName == lexerIdthis) {
			paramCopy->parameters[0] = newClassInfo->declarationThis;
		}
		if (funcInfo->genericData != nullptr) {
			// Issue 4: Save and restore currentClassId when creating generic function node
			auto savedClassId = context.currentClassId;
			context.currentClassId = newClassId;
			auto returnClassCopy = createFuncNode->classDeclaration
			                           ? createFuncNode->classDeclaration->copy(in_data)
			                           : nullptr;
			auto newCreateFuncNode = context.newFunctions.push(
			    createFuncNode->line, createFuncNode->tokenIndex, newClassId,
			    createFuncNode->nameId == lexerId__CLASS__ ? newNameId
			                                               : createFuncNode->nameId,
			    returnClassCopy, paramCopy,
			    createFuncNode->functionFlags | FunctionFlags::FUNC_SKIP_LOAD);
			newCreateFuncNode->mode = createFuncNode->mode;
			if (createFuncNode->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
				newCreateFuncNode->pushNativeFunction(
				    in_data, compile.functions[createFuncNode->id]->native);
				compile.functions[newCreateFuncNode->id]->nativeNameStringOffset =
				    compile.functions[createFuncNode->id]->nativeNameStringOffset;
			} else {
				newCreateFuncNode->pushFunction(in_data);
			}
			auto newFuncInfo = context.functionInfo[newCreateFuncNode->id];
			newFuncInfo->genericData = funcInfo->genericData;
			newFuncInfo->body = funcInfo->body;
			newCreateFuncNode->classDeclaration = returnClassCopy;
			newFuncInfo->returnClass = returnClassCopy;
			if (returnClassCopy && returnClassCopy->classId) {
				compile.functions[newCreateFuncNode->id]->returnId = *returnClassCopy->classId;
			}
			compile.functions[newCreateFuncNode->id]->maxDeclaration =
			    compile.functions[createFuncNode->id]->maxDeclaration;
			newFuncInfo->declaration = funcInfo->declaration;
				
			// Synchronize reflectDeclarationMap of cloned generic functions in class,
			// so class-scoped member declarations are not missing during later compilation
			// generic function bodies from this generic class instance.
			if (newClassInfo->declarationThis) {
				newFuncInfo->reflectDeclarationMap[newClassInfo->declarationThis] =
				    newClassInfo->declarationThis;
			}
			for (auto *memberDecl : newClassInfo->member) {
				if (memberDecl &&
				    newFuncInfo->reflectDeclarationMap.find(memberDecl) ==
				        newFuncInfo->reflectDeclarationMap.end()) {
					newFuncInfo->reflectDeclarationMap[memberDecl] = memberDecl;
				}
			}

			for (auto *param : paramCopy->parameters) {
				if (!param || !param->classDeclaration) continue;
				substituteClassGenDecl(substituteClassGenDecl, param->classDeclaration, newFuncInfo->genericData, 0);
			}
			if (returnClassCopy) {
				substituteClassGenDecl(substituteClassGenDecl, returnClassCopy, newFuncInfo->genericData, 0);
			}

			newClassInfo->genericFunctionMap[createFuncNode->nameId].push_back(
			    newCreateFuncNode);
			newClassInfo->createFunctionNodes.push_back(newCreateFuncNode);
			context.currentClassId = savedClassId;
			continue;
		}
		for (auto *param : paramCopy->parameters) {
			if (!param || !param->classDeclaration) continue;
			substituteClassGenDecl(substituteClassGenDecl, param->classDeclaration, nullptr, 0);
		}
		auto newCreateFuncNode = context.newFunctions.push(
		    createFuncNode->line, createFuncNode->tokenIndex, newClassId,
		    createFuncNode->nameId == lexerId__CLASS__ ? newNameId
		                                               : createFuncNode->nameId,
		    nullptr, paramCopy,
		    createFuncNode->functionFlags & ~FunctionFlags::FUNC_SKIP_LOAD);
		newCreateFuncNode->mode = createFuncNode->mode;
		if (createFuncNode->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
			newCreateFuncNode->pushNativeFunction(
			    in_data, compile.functions[createFuncNode->id]->native);
			compile.functions[newCreateFuncNode->id]->nativeNameStringOffset =
			    compile.functions[createFuncNode->id]->nativeNameStringOffset;
		} else {
			newCreateFuncNode->pushFunction(in_data);
		}
		auto newFunc = compile.functions[newCreateFuncNode->id];
		auto newFuncInfo = context.functionInfo[newCreateFuncNode->id];
		newFunc->returnId = compile.functions[createFuncNode->id]->returnId;
		if (createFuncNode->classDeclaration) {
			ClassDeclaration *retDecl = createFuncNode->classDeclaration;
			if (retDecl->isGenericDeclaration) {
				ClassId resolvedId = retDecl->classId ? *retDecl->classId : DefaultClass::voidClassId;
				newFunc->returnId = resolvedId;
				newFuncInfo->returnClass = retDecl->copy(in_data);
				newFuncInfo->returnClass->classId = resolvedId;
				substituteClassGenDecl(substituteClassGenDecl, newFuncInfo->returnClass, nullptr, 0);
				if (retDecl->nullable || newFuncInfo->returnClass->nullable) {
					newFunc->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
					newCreateFuncNode->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
				}
			} else {
				bool isSameGenericClass = false;
				if (retDecl->baseClassLexerStringId == baseCreateClassNode->nameId &&
				    retDecl->inputClassId.size() == classInfo->genericData->genericDeclarations.size()) {
					isSameGenericClass = true;
					for (size_t k = 0; k < retDecl->inputClassId.size(); ++k) {
						auto *arg = retDecl->inputClassId[k];
						if (!arg || !arg->isGenericDeclaration ||
						    arg->baseClassLexerStringId != classInfo->genericData->genericDeclarations[k]->nameId) {
							isSameGenericClass = false;
							break;
						}
					}
				}
				if (isSameGenericClass) {
					newFunc->returnId = newClassId;
					newFuncInfo->returnClass = retDecl->copy(in_data);
					newFuncInfo->returnClass->classId = newClassId;
					if (retDecl->nullable || (newFuncInfo->returnClass && newFuncInfo->returnClass->nullable)) {
						newFunc->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
						newCreateFuncNode->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
					}
					newCreateFuncNode->classDeclaration = newFuncInfo->returnClass;
				} else {
					resetClassDeclTree(retDecl);
					if (retDecl->inputClassId.empty()) {
						if (!retDecl->classId) {
							retDecl->template load<true>(in_data);
						}
						newFunc->returnId = retDecl->classId ? *retDecl->classId : DefaultClass::nullClassId;
						newFuncInfo->returnClass = retDecl->copy(in_data);
					} else {
						newFuncInfo->returnClass = retDecl->copy(in_data, false);
						newFunc->returnId = DefaultClass::nullClassId;
						newCreateFuncNode->functionFlags |= FunctionFlags::FUNC_SKIP_LOAD;
					}

					if (retDecl->nullable ||
					    (newFuncInfo->returnClass && newFuncInfo->returnClass->nullable)) {
						newFunc->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
						newCreateFuncNode->functionFlags |= FunctionFlags::FUNC_RETURN_NULLABLE;
					}
					newCreateFuncNode->classDeclaration = newFuncInfo->returnClass;
					if (newFuncInfo->returnClass && newFuncInfo->returnClass->classId) {
						newCreateFuncNode->classDeclaration->classId = newFuncInfo->returnClass->classId;
					}
					resetClassDeclTree(retDecl);
				}
			}
		}
		context.gotoFunction(newCreateFuncNode->id);
		// ParserContext::mode = createFuncNode->mode; //Loaded in new class
		newFuncInfo->body.nodes.reserve(funcInfo->body.nodes.size());
		for (auto &[declarationNode, value] : funcInfo->reflectDeclarationMap) {
			value =
			    static_cast<DeclarationNode *>(declarationNode->copy(in_data));
		}
		for (auto *node : funcInfo->body.nodes) {
			newFuncInfo->body.nodes.push_back(node->copy(in_data));
		}
		if (funcInfo->inferenceNode && !createFuncNode->classDeclaration) {
			newFuncInfo->inferenceNode =
			    static_cast<ReturnNode *>(newFuncInfo->body.nodes[0]);
			newFuncInfo->inferenceNode->loaded = false;
			newFunc->returnId = DefaultClass::nullClassId;
			context.mustInferenceFunctionType.push_back(newFunc->id);
		}

		newCreateFuncNode->optimize(in_data);
	}

	context.gotoFunction(lastCurrentFunctionId);
	context.currentClassId = lastCurrentClassId;

	if (newCreateClassNode->classFlags & ClassFlags::CLASS_HAS_PARENT) {
		newCreateClassNode->loadSuper(in_data);
	}

	// Restore snapshot of GenericDeclarationNode to be ready for next instantiation
	for (auto &snap : genericDeclSnapshots) {
		snap.decl->classId = snap.classId;
		snap.decl->nullable = snap.nullable;
		for (auto &cdSnap : snap.cdSnapshots) {
			cdSnap.cd->classId = cdSnap.classId;
			cdSnap.cd->nullable = cdSnap.nullable;
			cdSnap.cd->baseClassLexerStringId = cdSnap.baseClassLexerStringId;
			cdSnap.cd->inputClassId = cdSnap.inputClassId;
		}
	}

	for (auto &snap : mustRenameSnapshots) {
		snap.decl->classId = snap.classId;
		snap.decl->nullable = snap.nullable;
		snap.decl->baseClassLexerStringId = snap.baseClassLexerStringId;
		snap.decl->inputClassId = snap.inputClassId;
		snap.decl->isFunction = snap.isFunction;
		if (snap.node->kind == NodeType::CALL) {
			static_cast<CallNode *>(snap.node)->nameId = snap.nodeNameId;
		} else if (snap.node->kind == NodeType::UNKNOW) {
			static_cast<UnknowNode *>(snap.node)->nameId = snap.nodeNameId;
		}
	}

	for (auto &snap : declNodeSnapshots) {
		snap.node->classId = snap.classId;
		snap.node->nullable = snap.nullable;
		snap.node->loaded = snap.loaded;
	}

	if (baseCreateClassNode->superDeclaration) {
		baseCreateClassNode->superDeclaration->classId = std::nullopt;
	}

	if constexpr (isLazy) {
		newCreateClassNode->optimize(in_data);
	}

	// std::cerr << "Created " << newClass->getName(compile) << "\n";
	return newClassId;
}

template ClassId loadClassGenerics<false>(in_func, std::string &name,
                                         ClassDeclaration *classDeclaration);
template ClassId loadClassGenerics<true>(in_func, std::string &name,
                                        ClassDeclaration *classDeclaration);


} // namespace Autolang
#endif
