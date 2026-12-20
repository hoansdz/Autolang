#ifndef CLASS_DECLARATION_CPP
#define CLASS_DECLARATION_CPP

#include "frontend/parser/ClassDeclaration.hpp"
#include "ParserContext.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/FunctionInfo.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "shared/CompiledProgram.hpp"
#include <rapidfuzz/fuzz.hpp>

namespace Autolang {

ClassDeclaration::ClassDeclaration() { mode = ParserContext::mode; }

void ClassDeclaration::throwError(std::string message, std::string hint, std::string code) {
	ParserContext::mode = mode;
	if (code.empty()) {
		code = classifyErrorCode(message);
	}
	throw ParserError(line, col ? col : 1, endLine ? endLine : line, endCol ? endCol : (col ? col + 1 : 2),
	                  std::move(message), std::move(hint), std::move(code));
}

bool hasUnresolvedGenericDecl(ClassDeclaration *cd, int depth) {
	if (!cd || depth > 16) return false;
	if (cd->isGenericDeclaration &&
	    (!cd->classId || *cd->classId == DefaultClass::nullClassId)) {
		return true;
	}
	for (auto *child : cd->inputClassId) {
		if (!child) return true;
		if (hasUnresolvedGenericDecl(child, depth + 1)) return true;
	}
	return false;
}

bool ClassDeclaration::isSame(ClassDeclaration *classDeclaration) {
	if (!this || !classDeclaration) {
		return this == classDeclaration;
	}
	if (classId != classDeclaration->classId ||
	    inputClassId.size() != classDeclaration->inputClassId.size()) {
		return false;
	}
	for (int i = 0; i < inputClassId.size(); ++i) {
		if (!inputClassId[i] || !classDeclaration->inputClassId[i]) {
			if (inputClassId[i] != classDeclaration->inputClassId[i]) return false;
			continue;
		}
		if (inputClassId[i]->classId !=
		    classDeclaration->inputClassId[i]->classId) {
			return false;
		}
	}
	return true;
}

bool ClassDeclaration::isMatch(ClassDeclaration *classDeclaration) {
	if (!this || !classDeclaration) {
		return this == classDeclaration;
	}
	if (inputClassId.size() != classDeclaration->inputClassId.size()) {
		return false;
	}
	return true;
	// if (classId != classDeclaration->classId ||
	//     inputClassId.size() != classDeclaration->inputClassId.size()) {
	// 	return false;
	// }
	// for (int i = 0; i < inputClassId.size(); ++i) {
	// 	if (!inputClassId[i] || !classDeclaration->inputClassId[i]) {
	// 		continue;
	// 	}
	// 	if (inputClassId[i]->classId !=
	// 	    classDeclaration->inputClassId[i]->classId) {
	// 		return false;
	// 	}
	// 	if (inputClassId[i]->classId == DefaultClass::functionClassId &&
	// 	    !inputClassId[i]->isMatch(classDeclaration->inputClassId[i])) {
	// 		return false;
	// 	}
	// }
	// return true;
}

ClassDeclaration *ClassDeclaration::copy(in_func, bool eagerLoad, int depth) {
	if (!this) {
		return nullptr;
	}
	if (depth > 20) {
		return this;
	}
	if (baseClassLexerStringId == lexerIdVoid || baseClassLexerStringId == lexerIdUnit) {
		classId = DefaultClass::voidClassId;
		return this;
	}
	bool isUnresolvedGeneric = hasUnresolvedGenericDecl(this);
	if (!classId && !isUnresolvedGeneric && !isGeneric && eagerLoad) {
		load<true>(in_data);
	}
	if (!classId && !isUnresolvedGeneric && !isGeneric && eagerLoad) {
		if (!context.suppressErrorOutput) {
			std::cerr << getName(in_data) << "\n";
		}
		throwError(
		    "Cannot copy class declaration because class not exists", ""
		    "Ensure target class is declared before copying its declaration");
	}
	if (!isGeneric && !isUnresolvedGeneric && inputClassId.empty()) {
		return this;
	}
	auto newClassDeclaration = context.classDeclarationAllocator.push();
	newClassDeclaration->baseClassLexerStringId = baseClassLexerStringId;
	newClassDeclaration->isGeneric = isGeneric;
	newClassDeclaration->mode = mode;
	newClassDeclaration->line = line;
	newClassDeclaration->col = col;
	newClassDeclaration->endLine = endLine;
	newClassDeclaration->endCol = endCol;
	newClassDeclaration->nullable = nullable;
	newClassDeclaration->isGenericDeclaration = isGenericDeclaration;
	newClassDeclaration->mustInference = mustInference;
	if (!inputClassId.empty()) {
		newClassDeclaration->inputClassId.reserve(inputClassId.size());
		for (auto *inputClass : inputClassId) {
			newClassDeclaration->inputClassId.push_back(
			    inputClass ? inputClass->copy(in_data, eagerLoad, depth + 1) : nullptr);
		}
	}
	newClassDeclaration->classId = classId;
	newClassDeclaration->isFunction = isFunction;
	return newClassDeclaration;
}

template <bool changeGenericsClassId, bool canBeFunction, bool mustBeFunction>
void ClassDeclaration::onLoadTypealias(in_func, TypealiasData *typealias) {
	if (typealias->genericData) {
		if (typealias->genericData->genericDeclarations.size() !=
		    inputClassId.size()) {
			throwError(
			    "Typealias " + std::string(context.lexerString[baseClassLexerStringId]) +
			    " expects " +
			    std::to_string(
			        typealias->genericData->genericDeclarations.size()) +
			    " type argument but " + std::to_string(inputClassId.size()) +
			    " were given", "Check number of type "
			    "arguments "
			    "passed to the generic typealias");
		}
	} else {
		if (inputClassId.size()) {
			throwError("Typealias " +
			           std::string(context.lexerString[baseClassLexerStringId]) +
			           " expects no type argument but " +
			           std::to_string(inputClassId.size()) +
			           " were given", ""
			           "Remove type arguments from typealias");
		}
	}
	switch (typealias->state) {
		case TypealiasState::TAS_UNVISITED: {
			typealias->state = TAS_VISITING;
			++context.typealiasDepth;
			// if (!typealias->classDeclaration->classId) {
			if (typealias->genericData) {
				for (size_t i = 0; i < inputClassId.size(); ++i) {
					auto &genericDeclaration =
					    typealias->genericData->genericDeclarations[i];
					auto *inputClass = inputClassId[i];
					ClassId inputClassId = *inputClass->classId;
					// Change generics type
					genericDeclaration->classId = inputClassId;
					genericDeclaration->nullable = inputClass->nullable;
					ClassDeclaration *newClassDeclaration;
					if (inputClass->isGeneric) {
						newClassDeclaration =
						    context.classDeclarationAllocator.push();
						newClassDeclaration->classId = inputClassId;
						newClassDeclaration->nullable = inputClass->nullable;
						newClassDeclaration->line = genericDeclaration->line;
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
							for (auto classDeclaration :
							     inputClass->inputClassId) {
								newClassDeclaration->inputClassId.push_back(
								    classDeclaration->copy(in_data));
							}
						}
					} else {
						newClassDeclaration = inputClass;
					}

					if (genericDeclaration->condition) {
						auto &condition = *genericDeclaration->condition;
						// if (condition.condition ==
						// GenericDeclarationCondition::MUST_EXTENDS) {
						if (!condition.classDeclaration->classId) {
							condition.classDeclaration->template load<true>(in_data);
							if (!condition.classDeclaration->classId) {
								condition.classDeclaration->throwError(
								    "Unresolved " +
								    condition.classDeclaration->getName(
								        in_data) +
								    "", "Ensure type constraint class "
								    "is defined or imported");
							}
						} else if (condition.classDeclaration->classId ==
						           DefaultClass::functionClassId) {
							condition.classDeclaration->template load<true>(in_data);
						}
						context.checkValidateExtends[genericDeclaration]
						    .push_back(newClassDeclaration);
						// }
					}
					for (auto *classDeclaration :
					     genericDeclaration->allClassDeclarations) {
						classDeclaration->classId = inputClassId;
						classDeclaration->inputClassId =
						    newClassDeclaration->inputClassId;
						if (classDeclaration->mustInference) {
							classDeclaration->nullable = inputClass->nullable;
							// classDeclaration->mustInference = false;
						}
						classDeclaration->baseClassLexerStringId =
						    inputClass->baseClassLexerStringId;
					}
				}
			}
			typealias->classDeclaration->template load<true>(in_data);
			// }
			if (context.typealiasTraceIndex) {
				if (--context.typealiasTraceIndex) {
					context.typealiasStackTrace[context.typealiasTraceIndex] =
					    baseClassLexerStringId;
					typealias->state = TAS_UNVISITED;
					return;
				} else {
					context.typealiasStackTrace[0] = baseClassLexerStringId;
					std::string errorMsg = "Circular typealias detected: ";
					bool first = true;
					for (auto nameId : context.typealiasStackTrace) {
						if (!first)
							errorMsg += " -> ";
						errorMsg += context.lexerString[nameId];
						first = false;
					}
					context.typealiasDepth = 0;
					typealias->state = TAS_UNVISITED;
					throwError(errorMsg);
				}
			} else {
				--context.typealiasDepth;
				typealias->state = TAS_VISITED;
			}
			break;
		}
		case TypealiasState::TAS_VISITING: {
			context.typealiasTraceIndex = context.typealiasDepth++;
			context.typealiasStackTrace.resize(context.typealiasDepth);
			context.typealiasStackTrace[context.typealiasTraceIndex] =
			    baseClassLexerStringId;
			return;
		}
		default:
			break;
	}
	auto *classDeclaration = typealias->classDeclaration->copy(in_data);
	if (!classDeclaration->classId) {
		classDeclaration->template load<true>(in_data);
	}
	classId = classDeclaration->classId;
	baseClassLexerStringId = classDeclaration->baseClassLexerStringId;
	inputClassId = classDeclaration->inputClassId;
	if (classDeclaration->nullable) {
		nullable = true;
	}
	if (typealias->genericData || classDeclaration->isGeneric) {
		typealias->state = TAS_UNVISITED;
		typealias->classDeclaration->classId = std::nullopt;
	}
}

template <bool changeGenericsClassId, bool canBeFunction, bool isLazy,
          bool mustBeFunction>
void ClassDeclaration::load(in_func) {
	if (!classId && baseClassLexerStringId == lexerIdFunction) {
		classId = DefaultClass::functionClassId;
	}
	if (classId) {
		if (classId == DefaultClass::functionClassId) {
			for (size_t i = 0; i < inputClassId.size(); ++i) {
				auto *classDeclaration = inputClassId[i];
				if (!classDeclaration) continue;
				if (classDeclaration->classId) {
					if (classDeclaration->classId ==
					    DefaultClass::functionClassId) {
						classDeclaration->template load<changeGenericsClassId>(in_data);
						continue;
					}
				} else {
					if (classDeclaration->isGeneric) {
						classDeclaration->template load<false>(in_data);
						classDeclaration->classId = std::nullopt;
					} else {
						classDeclaration->template load<true>(in_data);
					}
					continue;
				}
			}
		}
		return;
	}
	if (inputClassId.empty()) {
		if (isGenericDeclaration)
			return;
		if constexpr (canBeFunction || mustBeFunction) {
			auto it = compile.funcMap.find(
			    std::string(context.lexerString[baseClassLexerStringId]));
			if (it != compile.funcMap.end()) {
				// Generics no overload
				auto funcId = it->second[0];
				auto func = compile.functions[funcId];
				auto funcInfo = context.functionInfo[funcId];
				if (funcInfo->genericData) {
					throwError(
					    "'" + std::string(context.lexerString[baseClassLexerStringId]) +
					    "' expects " +
					    std::to_string(
					        funcInfo->genericData->genericDeclarations.size()) +
					    " type argument but 0 were given", "Provide "
					    "required generic type arguments '<...>' for the "
					    "function");
				}
				if (inputClassId.size() !=
				    funcInfo->genericData->genericDeclarations.size()) {
					throwError(
					    "Function '" +
					    std::string(context.lexerString[baseClassLexerStringId]) +
					    "' expects " +
					    std::to_string(funcInfo->genericTypeId.size()) +
					    " type argument but " +
					    std::to_string(inputClassId.size()) +
					    " were given", "Check number of type arguments "
					    "passed to the generic function");
				}
				isFunction = true;
				return;
			} else if constexpr (mustBeFunction) {
				std::string targetName(context.lexerString[baseClassLexerStringId]);
				std::string bestSuggestion;
				double bestScore = 0.0;
				auto checkSuggestion = [&](std::string_view candidate) {
					double score =
					    rapidfuzz::fuzz::ratio(targetName, candidate);
					if (score > bestScore && score >= 60.0) {
						bestScore = score;
						bestSuggestion = candidate;
					}
				};
				for (const auto &[name, _] : compile.funcMap) {
					checkSuggestion(name);
				}
				std::string errorMsg =
				    "Cannot find function '" + targetName + "'";
				if (!bestSuggestion.empty() && bestSuggestion != targetName) {
					errorMsg += "\nDid you mean: '" + bestSuggestion + "'?";
				}
				errorMsg += "\nHint: Ensure the function name is spelled "
				            "correctly and declared or imported.";
				throwError(errorMsg);
			}
		}
		{
			if (baseClassLexerStringId == lexerIdVoid || baseClassLexerStringId == lexerIdUnit) {
				classId = DefaultClass::voidClassId;
				return;
			}
			auto it = context.defaultClassMap.find(baseClassLexerStringId);
			if (it == context.defaultClassMap.end()) {
				auto typealiasResult =
				    context.typealiasMap.find(baseClassLexerStringId);
				if (typealiasResult != context.typealiasMap.end()) {
					auto typealias = typealiasResult->second;
					onLoadTypealias<changeGenericsClassId, canBeFunction,
					                mustBeFunction>(in_data, typealias);
					return;
				}
				std::string targetName(context.lexerString[baseClassLexerStringId]);
				std::string bestSuggestion;
				double bestScore = 0.0;
				auto checkSuggestion = [&](std::string_view candidate) {
					double score =
					    rapidfuzz::fuzz::ratio(targetName, candidate);
					if (score > bestScore && score >= 60.0) {
						bestScore = score;
						bestSuggestion = candidate;
					}
				};
				for (const auto [name, classId] : context.defaultClassMap) {
					checkSuggestion(context.lexerString[name]);
				}
				for (const auto &clazz : compile.classes) {
					if (clazz) {
						checkSuggestion(clazz->getName(compile));
					}
				}

				std::string errorMsg =
				    "Cannot find class name '" + targetName + "'";
				if (!bestSuggestion.empty() && bestSuggestion != targetName) {
					errorMsg += "\nDid you mean: '" + bestSuggestion + "'?";
				}
				errorMsg += "\nHint: Verify that the class name is spelled "
				            "correctly and defined or imported.";
				throwError(errorMsg);
			}
			classId = it->second;
			auto classInfo = context.classInfo[*classId];
			if (classInfo->genericData) {
				throwError(
				    "'" + std::string(context.lexerString[baseClassLexerStringId]) +
				    "' expects " +
				    std::to_string(
				        classInfo->genericData->genericDeclarations.size()) +
				    " type argument but 0 were given", "Provide "
				    "required "
				    "generic type arguments '<...>' for the class");
			}
			if (inputClassId.size() != classInfo->genericTypeId.size()) {
				throwError("'" + std::string(context.lexerString[baseClassLexerStringId]) +
				           "' expects " +
				           std::to_string(classInfo->genericTypeId.size()) +
				           " type argument but " +
				           std::to_string(inputClassId.size()) +
				           " were given", "Check number of type arguments "
				           "passed to the generic class");
			}
			return;
		}
	}
	{
		if (isGenericDeclaration) {
			throwError(
			    "Type parameter '" +
			    std::string(context.lexerString[baseClassLexerStringId]) +
			    "' cannot have type arguments", "Generic type "
			    "parameters "
			    "(like T, U) cannot accept further type arguments '<...>'");
		}
	}

	if constexpr (canBeFunction || mustBeFunction) {
		auto it =
		    compile.funcMap.find(std::string(context.lexerString[baseClassLexerStringId]));
		// std::cerr << context.lexerString[baseClassLexerStringId] << "\n";
		if (it != compile.funcMap.end()) {
			bool foundGeneric = false;
			for (FunctionId funcId : it->second) {
				auto func = compile.functions[funcId];
				auto funcInfo = context.functionInfo[funcId];
				if (!funcInfo->genericData) {
					continue;
				}
				foundGeneric = true;
				if (inputClassId.size() !=
				    funcInfo->genericData->genericDeclarations.size()) {
					continue;
				}
				for (size_t i = 0; i < inputClassId.size(); ++i) {
					auto *classDeclaration = inputClassId[i];
					if (!classDeclaration->classId) {
						classDeclaration->template load<changeGenericsClassId>(in_data);
						if (!classDeclaration->classId) {
							throwError(
							    "Unresolved class " +
							    classDeclaration->getName(in_data) +
							    "", "Ensure type parameter or class is "
							    "defined or imported");
						}
					} else if (classDeclaration->classId ==
					           DefaultClass::functionClassId) {
						classDeclaration->template load<changeGenericsClassId>(in_data);
					}
				}
				std::string name = getName(in_data);
				bool hasUnresolved = false;
				for (auto *arg : inputClassId) {
					if (hasUnresolvedGenericDecl(arg)) {
						hasUnresolved = true;
						break;
					}
				}
				if (!hasUnresolved) {
					loadFunctionGenerics(in_data, name, this);
				}
				isFunction = true;
				return;
			}
			if (foundGeneric) {
				auto funcInfo = context.functionInfo[it->second[0]];
				if (inputClassId.size() !=
				    funcInfo->genericData->genericDeclarations.size()) {
					throwError(
					    "Function '" + std::string(context.lexerString[baseClassLexerStringId]) +
					    "' expects " +
					    std::to_string(
					        funcInfo->genericData->genericDeclarations.size()) +
					    " type argument but " +
					    std::to_string(inputClassId.size()) +
					    " were given", "Match number of type arguments "
					    "with "
					    "function generic parameters");
				}
			} else if constexpr (mustBeFunction) {
				throwError(
				    "'" + std::string(context.lexerString[baseClassLexerStringId]) +
				    "' isn't generic function", "Do not pass type "
				    "arguments '<...>' to a non-generic function");
			}
		} else if constexpr (mustBeFunction) {
			std::string targetName(context.lexerString[baseClassLexerStringId]);
			std::string bestSuggestion;
			double bestScore = 0.0;
			auto checkSuggestion = [&](std::string_view candidate) {
				double score =
				    rapidfuzz::fuzz::ratio(targetName, candidate);
				if (score > bestScore && score >= 60.0) {
					bestScore = score;
					bestSuggestion = candidate;
				}
			};
			for (const auto &[name, _] : compile.funcMap) {
				checkSuggestion(name);
			}
			std::string errorMsg =
			    "Cannot find function '" + targetName + "'";
			if (!bestSuggestion.empty() && bestSuggestion != targetName) {
				errorMsg += "\nDid you mean: '" + bestSuggestion + "'?";
			}
			errorMsg += "\nHint: Ensure the function name is spelled "
			            "correctly or defined before use.";
			throwError(errorMsg);
		}
	}
	if (isFunction) {
		return;
	}

	TypealiasData *typealias = nullptr;

	{
		auto it = context.defaultClassMap.find(baseClassLexerStringId);
		if (it == context.defaultClassMap.end()) {
			auto typealiasResult =
			    context.typealiasMap.find(baseClassLexerStringId);
			if (typealiasResult != context.typealiasMap.end()) {
				typealias = typealiasResult->second;
				goto continueLoad;
			}
			std::string targetName(context.lexerString[baseClassLexerStringId]);
			std::string bestSuggestion;
			double bestScore = 0.0;
			auto checkSuggestion = [&](std::string_view candidate) {
				double score = rapidfuzz::fuzz::ratio(targetName, candidate);
				if (score > bestScore && score >= 60.0) {
					bestScore = score;
					bestSuggestion = candidate;
				}
			};
			for (const auto &pair : context.defaultClassMap) {
				checkSuggestion(context.lexerString[pair.first]);
			}
			for (const auto &clazz : compile.classes) {
				if (clazz) {
					checkSuggestion(clazz->getName(compile));
				}
			}

			std::string errorMsg =
			    "Cannot find class name '" + targetName + "'";
			if (!bestSuggestion.empty() && bestSuggestion != targetName) {
				errorMsg += "\nDid you mean: '" + bestSuggestion + "'?";
			}
			errorMsg +=
			    "", "Ensure target class name is defined or imported.";
			throwError(errorMsg);
		}
	}

	continueLoad:;

	std::string name;
	if constexpr (!changeGenericsClassId) {
		bool mustInfer = true;
		for (size_t i = 0; i < inputClassId.size(); ++i) {
			if (hasUnresolvedGenericDecl(inputClassId[i])) {
				mustInfer = false;
				break;
			}
		}
		if (!mustInfer)
			return;
		std::unique_ptr<bool[]> marked(new bool[inputClassId.size()]());
		for (size_t i = 0; i < inputClassId.size(); ++i) {
			auto *classDeclaration = inputClassId[i];
			if (!classDeclaration) continue;
			if (!classDeclaration->classId) {
				if (classDeclaration->isGeneric) {
					classDeclaration->template load<changeGenericsClassId>(in_data);
					marked[i] = true;
					mustInfer = false;
				} else {
					classDeclaration->template load<true>(in_data);
				}
			} else if (classDeclaration->classId ==
			           DefaultClass::functionClassId) {
				if (classDeclaration->isGeneric) {
					classDeclaration->template load<changeGenericsClassId>(in_data);
				} else {
					classDeclaration->template load<true>(in_data);
				}
			}
		}
		name = getName(in_data);
		for (size_t i = 0; i < inputClassId.size(); ++i) {
			if (marked[i]) {
				inputClassId[i]->classId = std::nullopt;
			}
		}
		if (!mustInfer)
			return;
	} else {
		bool mustInfer = true;
		for (size_t i = 0; i < inputClassId.size(); ++i) {
			auto *classDeclaration = inputClassId[i];
			if (!classDeclaration) {
				mustInfer = false;
				break;
			}
			if (hasUnresolvedGenericDecl(classDeclaration)) {
				mustInfer = false;
				break;
			}
			if (!classDeclaration->classId) {
				classDeclaration->template load<true>(in_data);
				if (!classDeclaration->classId ||
				    hasUnresolvedGenericDecl(classDeclaration)) {
					mustInfer = false;
					break;
				}
			} else if (classDeclaration->classId ==
			           DefaultClass::functionClassId) {
				classDeclaration->template load<true>(in_data);
			}
		}
		if (!mustInfer)
			return;
		name = getName(in_data);
	}
	if (typealias) {
		onLoadTypealias<changeGenericsClassId, canBeFunction, mustBeFunction>(
		    in_data, typealias);
		return;
	}
	{
		auto it = compile.classMap.find(name);
		if (it != compile.classMap.end()) {
			classId = it->second;
			return;
		}
	}
	classId = Autolang::loadClassGenerics<isLazy>(in_data, name, this);
	auto classInfo = context.classInfo[*classId];
	if (inputClassId.size() != classInfo->genericTypeId.size()) {
		// int* x = nullptr; *x = 5;
		throwError(
		    "'" + std::string(context.lexerString[baseClassLexerStringId]) + "' expects " +
		    std::to_string(classInfo->genericTypeId.size()) +
		    " type argument but " + std::to_string(inputClassId.size()) +
		    " were given", "Match number of type arguments with class "
		    "generic parameters");
	}
}

template <bool addNullable> std::string ClassDeclaration::getName(in_func) {
	if (classId) {
		if (classId == DefaultClass::functionClassId) {
			if (inputClassId.empty()) {
				if constexpr (!addNullable) {
					return compile.classes[*classId]->getName(compile);
				}
				if (nullable) {
					return compile.classes[*classId]->getName(compile) + "?";
				}
				return compile.classes[*classId]->getName(compile);
			}
			std::string result = "(";
			bool isFirst = true;
			for (int i = 1; i < inputClassId.size(); ++i) {
				auto inputClass = inputClassId[i];
				if (isFirst) {
					isFirst = false;
				} else {
					result += ", ";
				}
				if (!inputClass) {
					result += "Null";
					continue;
				}
				result += inputClass->getName(in_data);
			}
			result += ")->";
			if (inputClassId[0]) {
				result += inputClassId[0]->getName(in_data);
			} else {
				result += "Null";
			}
			if (nullable)
				result += "?";
			return result;
		}
		if constexpr (!addNullable) {
			return compile.classes[*classId]->getName(compile);
		}
		if (nullable) {
			return compile.classes[*classId]->getName(compile) + "?";
		}
		return compile.classes[*classId]->getName(compile);
	}
	if (inputClassId.empty()) {
		if constexpr (!addNullable) {
			return std::string(context.lexerString[baseClassLexerStringId]);
		}
		if (nullable) {
			return std::string(context.lexerString[baseClassLexerStringId]) + "?";
		}
		return std::string(context.lexerString[baseClassLexerStringId]);
	}
	std::string name = std::string(context.lexerString[baseClassLexerStringId]) + "<";
	bool isFirst = true;
	for (auto classDeclaration : inputClassId) {
		if (!isFirst) {
			name += ",";
		} else {
			isFirst = false;
		}
		name += classDeclaration->getName<true>(in_data);
	}
	if constexpr (!addNullable) {
		return name + ">";
	}
	if (nullable) {
		name += ">?";
	} else {
		name += ">";
	}
	return name;
}

template void ClassDeclaration::load<false, false>(in_func);
template void ClassDeclaration::load<true, false>(in_func);
template void ClassDeclaration::load<false, true>(in_func);
template void ClassDeclaration::load<true, true>(in_func);
template void ClassDeclaration::load<false, false, true>(in_func);
template void ClassDeclaration::load<true, false, true>(in_func);
template void ClassDeclaration::load<false, true, true>(in_func);
template void ClassDeclaration::load<true, true, true>(in_func);

template void ClassDeclaration::load<false, false, false, true>(in_func);
template void ClassDeclaration::load<true, false, false, true>(in_func);
template void ClassDeclaration::load<false, true, false, true>(in_func);
template void ClassDeclaration::load<true, true, false, true>(in_func);
template void ClassDeclaration::load<false, false, true, true>(in_func);
template void ClassDeclaration::load<true, false, true, true>(in_func);
template void ClassDeclaration::load<false, true, true, true>(in_func);
template void ClassDeclaration::load<true, true, true, true>(in_func);

template std::string ClassDeclaration::getName<false>(in_func);
template std::string ClassDeclaration::getName<true>(in_func);

} // namespace Autolang

#endif