#ifndef ACOMPILER_CPP
#define ACOMPILER_CPP

#include "ACompiler.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "frontend/stdlib/StandardLibraryCatalog.hpp"
#include "frontend/reflection/ReflectionEngine.hpp"
#include "frontend/reflection/ApiSchemaExporter.hpp"
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "frontend/reflection/StructuredDiagnostics.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include "frontend/libs/bytes.hpp"
#include "frontend/libs/math.hpp"
#include "frontend/libs/stdlib.hpp"
#include "frontend/libs/time.hpp"
#include "frontend/libs/vm.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/DefaultFunction.hpp"
#include "shared/Profiler.hpp"
#include "shared/Utils.hpp"
#include <functional>

#ifndef NO_INCLUDE_LIBS_FILE
#include "frontend/libs/file.hpp"
#endif
#ifndef NO_INCLUDE_LIBS_DATE
#include "frontend/libs/date.hpp"
#endif
#ifndef NO_INCLUDE_LIBS_REGEX
#include "frontend/libs/regex.hpp"
#endif
#ifndef NO_INCLUDE_LIBS_JSON
#include "frontend/libs/json.hpp"
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
#include "frontend/libs/http.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <unordered_set>

namespace Autolang {

LibraryData *ACompiler::requestImport(LibraryData *currentLibrary,
                                      const char *path) {
	{
		auto it = builtInLibrariesMap.find(std::string(path));
		if (it != builtInLibrariesMap.end()) {
			return builtInLibraries[it->second].get();
		}
	}

#ifdef __EMSCRIPTEN__
	return nullptr;
#else
	std::filesystem::path input = path;
	std::filesystem::path currentPath;
	if (currentLibrary && (currentLibrary->flags & LibraryFlags::IS_FILE)) {
		currentPath = std::filesystem::path(currentLibrary->path).parent_path();
	} else {
		currentPath = std::filesystem::current_path();
	}
	std::filesystem::path resolved = (currentPath / input).lexically_normal();
	if (!std::filesystem::exists(resolved)) {
		if (mainSource && (mainSource->flags & LibraryFlags::IS_FILE)) {
			std::filesystem::path mainPath =
			    std::filesystem::path(mainSource->path).parent_path();
			std::filesystem::path mainResolved =
			    (mainPath / input).lexically_normal();
			if (std::filesystem::exists(mainResolved)) {
				resolved = mainResolved;
			} else {
				return nullptr;
			}
		} else {
			return nullptr;
		}
	}
	std::string libPath = resolved.string();
	// std::cerr << libPath << "\n";
	{
		auto it = generatedLibraryMap.find(libPath);
		if (it != generatedLibraryMap.end()) {
			return generatedLibraries[it->second].get();
		}
	}
	// std::cerr << "START    " << input << "\n"
	//           << currentPath << "\n"
	//           << resolved << "\n";
	auto library = std::make_unique<LibraryData>(
	    libPath, 0,
	    currentLibrary ? currentLibrary->nativeFuncMap : EMPTY_NATIVE_MAP);
	LibraryData *libPtr = library.get();
	generatedLibraryMap[libPath] = generatedLibraries.size();
	generatedLibraries.push_back(std::move(library));
	if (currentLibrary) {
		libPtr->flags = currentLibrary->flags;
	}
	Lexer::loadFile(&parserContext, libPtr);
	return libPtr;
#endif
}

void ACompiler::lexerTextToToken(LibraryData *library) {
	switch (state) {
		case CompilerState::CT_BYTECODE_READY:
			throw std::logic_error("Bytecode already generated. Call run() to "
			                       "execute or refresh() to register.");
			break;
		case CompilerState::CT_ERROR:
			throw std::logic_error("Compiler is in ERROR state. Call refresh() "
			                       "before register source.");
		default:
			break;
	}
	auto &context = parserContext;
	auto &compile = vm.data;

	loadSource(library);
	// Thư viện sẵn có sống suốt đời trình biên dịch nên trả lại phần nhớ dư
	std::string().swap(library->rawData);
	library->lexerContext.tokens.shrink_to_fit();
}

static void reportUnclosedBracket(ParserContext &context, LibraryData *library) {
	auto &lexerContext = library->lexerContext;
	if (!lexerContext.unclosedBracket) return;
	auto prevMode = ParserContext::mode;
	ParserContext::mode = library;
	context.logError(*lexerContext.unclosedBracket);
	ParserContext::mode = prevMode;
	context.hasError = true;
	lexerContext.hasError = true;
	lexerContext.unclosedBracket.reset();
}

void ACompiler::loadSource(LibraryData *library) {
	auto &context = parserContext;
	auto &compile = vm.data;
	std::vector<Offset> importOffset;
	lexerData(in_data, *this, library, &importOffset);
	// for (auto& token : lexerContext.tokens) {
	// 	std::cerr<<token.toString(context)<<" ";
	// }
	// std::cerr<<"h "<<source.mode.path<<": "<<source.end<<"\n";
	reportUnclosedBracket(context, library);
	if (library->lexerContext.hasError) {
		state = CompilerState::CT_ERROR;
		return;
	}
	parserCursor = {};
	try {
		for (auto &pos : importOffset) {
			auto lib =
			    loadImport(in_data, library, library->lexerContext.tokens,
			               *this, (size_t)pos);
			for (auto &[key, l] : lib->dependencies) {
				library->dependencies[key] = l;
			}
			library->dependencies[lib->path] = lib;
		}
		state = CompilerState::CT_ANALYZED;
	} catch (ParserError &err) {
		locateParserError(library->lexerContext.tokens, err,
		                  library->lexerContext.tokens.size());
		context.logError(err);
		state = CompilerState::CT_ERROR;
	}
}

ANativeFunctionData *LibraryData::findNativeFunction(const std::string &name) {
	auto it = nativeFuncMap.find(name);
	if (it != nativeFuncMap.end()) {
		return &it->second;
	}
	if (!(flags & LibraryFlags::CHECK_ONLY)) {
		return nullptr;
	}
	static ANativeFunctionData checkOnlyFunction(ANativeLambdaFunction(
	    [](NativeFuncInData) -> AObject * {
		    notifier.throwException(ErrorCode::NativeCheckOnly,
		                            "Library is registered for checking only, "
		                            "native functions cannot be called");
		    return nullptr;
	    }));
	return &checkOnlyFunction;
}

static uint32_t builtInLibraryFlags(const LibraryConfig &config) {
	uint32_t flags = LibraryFlags::IS_BUILT_IN;
	if (config.autoImport) {
		flags |= LibraryFlags::AUTO_IMPORT;
	}
	if (config.allowLateinitKeyword) {
		flags |= LibraryFlags::ALLOW_LATEINIT_KEYWORD;
	}
	if (config.allowNonNullAssertion) {
		flags |= LibraryFlags::ALLOW_NON_NULL_ASSERTION;
	}
	if (config.checkOnly) {
		flags |= LibraryFlags::CHECK_ONLY;
	}
	return flags;
}

LibraryData *
ACompiler::registerBuiltInLibrary(const char *path, LibraryConfig config,
                                  const ANativeMap &nativeFuncMap) {
	if (loadedBuiltIn) {
		throw std::logic_error("Cannot register built-in library: Compiler has "
		                       "already analyzed or generated bytecodes.");
	}
	uint32_t flags = builtInLibraryFlags(config);
	uint32_t libraryOffset = builtInLibraries.size();
	auto lib = std::make_unique<LibraryData>(path, flags, nativeFuncMap);
	LibraryData *libPtr = lib.get();
	builtInLibraries.push_back(std::move(lib));
	builtInLibrariesMap[path] = libraryOffset;
	bumpLibraryGeneration();
	invalidateSchemaCache();
	Lexer::loadFile(&parserContext, libPtr);
	if (config.autoImport) {
		autoImportMap[path] = libPtr;
	}
	return libPtr;
}

LibraryData *
ACompiler::registerBuiltInLibrary(const char *path, const char *data,
                                  LibraryConfig config,
                                  const ANativeMap &nativeFuncMap) {
	if (loadedBuiltIn) {
		throw std::logic_error("Cannot register built-in library: Compiler has "
		                       "already analyzed or generated bytecodes.");
	}
	uint32_t flags = builtInLibraryFlags(config);
	uint32_t libraryOffset = builtInLibraries.size();
	auto lib = std::make_unique<LibraryData>(path, flags, nativeFuncMap);
	LibraryData *libPtr = lib.get();
	libPtr->rawData = data;
	builtInLibraries.push_back(std::move(lib));
	builtInLibrariesMap[path] = libraryOffset;
	bumpLibraryGeneration();
	invalidateSchemaCache();
	if (config.autoImport) {
		autoImportMap[path] = libPtr;
	}
	return libPtr;
}

void ACompiler::loadBuiltInFunctions() {
	AUTOLANG_PROFILE_MARK("Compile: Load Built-in Stdlib Start");
	auto &catalog = StandardLibraryCatalog::instance();
	for (size_t i = 0; i < builtInLibraries.size(); ++i) {
		auto &library = builtInLibraries[i];
		if (!library->lexerContext.tokens.empty())
			continue;
		if (i < standardLibraryCount) {
			if (!catalog.loadIntoLibrary(parserContext, library.get())) {
				lexerTextToToken(library.get());
			}
		} else {
			// Giữ mã nguồn thư viện người dùng: phân tích mã viết dở phải đăng ký lại nó
			std::string source = library->rawData;
			lexerTextToToken(library.get());
			library->rawData = std::move(source);
		}
		library->lexerContext.bracketStack.clear();
		library->lexerContext.bracketStack.shrink_to_fit();
	}
	parserContext.importMap.clear();
	loadedBuiltIn = true;
	parserContext.stdLexerStringMark = parserContext.markLexerStrings();
	AUTOLANG_PROFILE_MARK("Compile: Built-in Stdlib Done");
}

bool ACompiler::isBaselineValid() const noexcept {
	return baseline && baseline->valid;
}

uint64_t ACompiler::getStdlibBuildCount() const noexcept {
	return baseline ? baseline->stdlibBuildCount : 0;
}

uint64_t ACompiler::getBaselineReuseCount() const noexcept {
	return baseline ? baseline->reuseCount : 0;
}

size_t ACompiler::getBaselineNewClassesCount() const noexcept {
	if (!baseline || !baseline->valid) return 0;
	return (baseline->newClassesMark.vecsSize == 0)
	           ? baseline->newClassesMark.index
	           : (parserContext.newClasses.size + baseline->newClassesMark.vecsSize);
}

size_t ACompiler::getBaselineNewFunctionsCount() const noexcept {
	if (!baseline || !baseline->valid) return 0;
	return (baseline->newFunctionsMark.vecsSize == 0)
	           ? baseline->newFunctionsMark.index
	           : (parserContext.newFunctions.size + baseline->newFunctionsMark.vecsSize);
}

size_t ACompiler::getBaselineAllClassDeclsCount() const noexcept {
	if (!baseline || !baseline->valid) return 0;
	return baseline->allClassDeclarationsCount;
}

void ACompiler::invalidateBaseline() {
	if (baseline) {
		baseline->undo.active = false;
		baseline->valid = false;
		baseline->analysisBuiltinCache.reset();
	}
	vm.data.undoLog = nullptr;
	parserContext.undoLog = nullptr;
	activeProgramId = 0;
	invalidateNativeBindingIndex();
	bumpCompilerGeneration();
}

static bool autoImportMatchesBaseline(const HashMap<std::string, LibraryData *> &autoImportMap,
                                      const CompilerBaseline &b) {
	if (autoImportMap.size() != b.includedAutoImports.size()) return false;
	for (const auto &p : b.includedAutoImports) {
		if (autoImportMap.find(p) == autoImportMap.end()) return false;
	}
	return true;
}

void ACompiler::buildBaseline() {
	if (!baseline) {
		baseline = std::make_unique<CompilerBaseline>();
	}
	if (baseline->valid || baseline->disabled || !loadedBuiltIn || autoImportMap.empty()) {
		return;
	}

	// Remember which auto-import libraries are compiled into this baseline,
	// preserving exact built-in registration order (so "stdlib" is always first,
	// followed by "std/bytes", "std/file", and host auto-import libraries).
	baseline->includedAutoImports.clear();
	baseline->includedAutoImports.reserve(autoImportMap.size());
	for (const auto &lib : builtInLibraries) {
		if (lib && autoImportMap.find(lib->path) != autoImportMap.end()) {
			baseline->includedAutoImports.push_back(lib->path);
		}
	}
	baseline->kotlinCompat = parserContext.kotlinCompatEnabled;
	baseline->undo.active = false;
	vm.data.undoLog = nullptr;
	parserContext.undoLog = nullptr;

	// Save & suppress error output during baseline probe; if a host registered a
	// broken auto-import library, fall back to the legacy path so errors report verbatim.
	bool prevShouldRefresh = shouldRefresh;
	bool prevSuppress = parserContext.suppressErrorOutput;
	auto *prevOnError = parserContext.onError;
	auto *prevOnWarning = parserContext.onWarning;
	parserContext.suppressErrorOutput = true;
	parserContext.onError = nullptr;
	parserContext.onWarning = nullptr;
	size_t prevDiagCount = parserContext.diagnostics.size();

	auto baseLib = std::make_unique<LibraryData>("__autolang_baseline__", 0);
	LibraryData *baseLibPtr = baseLib.get();
	std::string autoImportStr;
	for (const auto &p : baseline->includedAutoImports) {
		autoImportStr += "@import(\"" + p + "\")";
	}
	baseLibPtr->rawData = autoImportStr;
	parserContext.importMap.clear();
	parserContext.loadingLibs.clear();
	mainSource = baseLibPtr;

	auto &context = parserContext;
	auto &compile = vm.data;
	bool ok = false;
	try {
		std::vector<Offset> importOffset;
		lexerData(in_data, *this, baseLibPtr, &importOffset);
		baseLibPtr->rawData.clear();
		if (!baseLibPtr->lexerContext.hasError) {
			if (!baseLibPtr->lexerContext.tokens.empty()) {
				baseLibPtr->lexerContext.tokens.pop_back();
			}
			parserCursor = {};
			for (auto &pos : importOffset) {
				auto lib = loadImport(in_data, baseLibPtr, baseLibPtr->lexerContext.tokens,
				                      *this, static_cast<size_t>(pos));
				for (auto &[key, l] : lib->dependencies) {
					baseLibPtr->dependencies[key] = l;
				}
				baseLibPtr->dependencies[lib->path] = lib;
			}
			parserContext.mode = baseLibPtr;
			parserContext.tokens = baseLibPtr->lexerContext.tokens;
			parserContext.mainLexerContext = &baseLibPtr->lexerContext;
			parserContext.loadingLibs.reserve(8);
			parserContext.loadingLibs.push_back(baseLibPtr);
			loadedMainSource = true;
			state = CompilerState::CT_ANALYZED;
			buildingBaseline = true;
			try {
				generateBytecodes();
			} catch (...) {
				buildingBaseline = false;
				throw;
			}
			buildingBaseline = false;
			ok = (state == CompilerState::CT_BYTECODE_READY &&
			      !parserContext.hasError &&
			      parserContext.allClosureNode.empty());
		}
	} catch (...) {
		ok = false;
	}

	parserContext.suppressErrorOutput = prevSuppress;
	parserContext.onError = prevOnError;
	parserContext.onWarning = prevOnWarning;

	if (!ok) {
		baseline->disabled = true;
		baseline->valid = false;
		baseline->includedAutoImports.clear();
		mainSource = nullptr;
		loadedMainSource = false;
		shouldRefresh = false;
		// Full legacy reset so subsequent normal compile reports the exact error.
		refresh();
		shouldRefresh = prevShouldRefresh;
		return;
	}

	// Trim any diagnostics/warnings generated? Keep empty baseline diagnostics.
	parserContext.diagnostics.resize(prevDiagCount);

	// Extract .main baseline static initializer bytecode from the tail of allBytecodes.
	Function *mainFunc = vm.data.functions[vm.data.mainFunctionId];
	const size_t mainBcOff = mainFunc->bytecodes.offset;
	const size_t mainBcSize = mainFunc->bytecodes.size;
	const size_t mainOpOff = mainFunc->opcodeIndex;
	const size_t mainOpCount = mainFunc->opcodeLineCount;
	if (mainBcOff + mainBcSize <= vm.data.allBytecodes.size() &&
	    mainOpOff + mainOpCount <= vm.data.allOpcodeLines.size()) {
		baseline->mainBytecodes.assign(
		    vm.data.allBytecodes.begin() + mainBcOff,
		    vm.data.allBytecodes.begin() + mainBcOff + mainBcSize);
		baseline->mainOpcodeLines.assign(
		    vm.data.allOpcodeLines.begin() + mainOpOff,
		    vm.data.allOpcodeLines.begin() + mainOpOff + mainOpCount);
		vm.data.allBytecodes.resize(mainBcOff);
		vm.data.allOpcodeLines.erase(vm.data.allOpcodeLines.begin() + mainOpOff,
		                             vm.data.allOpcodeLines.end());
	} else {
		baseline->mainBytecodes.clear();
		baseline->mainOpcodeLines.clear();
	}
	mainFunc->bytecodes.offset = 0;
	mainFunc->bytecodes.size = 0;
	mainFunc->opcodeIndex = 0;
	mainFunc->opcodeLineCount = 0;
	mainFunc->path = "";

	// Capture CompiledProgram marks.
	baseline->classesCount = vm.data.classes.size();
	baseline->functionsCount = vm.data.functions.size();
	baseline->constPoolCount = vm.data.constPool.size();
	baseline->allBytecodesCount = vm.data.allBytecodes.size();
	baseline->allOpcodeLinesCount = vm.data.allOpcodeLines.size();
	baseline->allMemberIdCount = vm.data.allMemberId.size();
	baseline->allMemberNullableCount = vm.data.allMemberNullable.size();
	baseline->allGenericTypeCount = vm.data.allGenericType.size();
	baseline->allGenericTypeNullableCount = vm.data.allGenericTypeNullable.size();
	baseline->vmStringArenaMark = vm.data.stringArena.mark();
	baseline->functionAllocMark = vm.data.functionAllocator.mark();
	baseline->classAllocMark = vm.data.classAllocator.mark();
	baseline->constObjectAllocMark = vm.data.constObjectAllocator.mark();

	// Capture ParserContext marks.
	baseline->classInfoCount = parserContext.classInfo.size();
	baseline->functionInfoCount = parserContext.functionInfo.size();
	baseline->staticNodeCount = parserContext.staticNode.size();
	baseline->allClassDeclarationsCount = parserContext.allClassDeclarations.size();
	baseline->defaultValueParameterCount = parserContext.defaultValueParameter.size();
	auto *mainFuncInfo = parserContext.functionInfo[parserContext.mainFunctionId];
	baseline->mainDeclarationCount = mainFuncInfo ? mainFuncInfo->declaration : 0;
	baseline->tempVariableCount = parserContext.tempVariableCount;
	baseline->mainScope0.clear();
	if (mainFuncInfo && !mainFuncInfo->scopes.scopes.empty()) {
		baseline->mainScope0 = mainFuncInfo->scopes.scopes.front();
	}
	baseline->pCtxStringArenaMark = parserContext.stringArena.mark();
	baseline->lexerStringCount = parserContext.lexerString.size();

	baseline->newFunctionsMark = parserContext.newFunctions.mark();
	baseline->newClassesMark = parserContext.newClasses.mark();
	baseline->declNodeMark = parserContext.declarationNodePool.mark();

	baseline->genericDataMark = parserContext.genericDataPool.mark();
	baseline->classDeclMark = parserContext.classDeclarationAllocator.mark();
	baseline->funcInfoMark = parserContext.functionInfoAllocator.mark();
	baseline->classInfoMark = parserContext.classInfoAllocator.mark();
	baseline->genericDeclNodeMark = parserContext.genericDeclarationNodePool.mark();
	baseline->typealiasMark = parserContext.typealiasPool.mark();
	baseline->parameterMark = parserContext.parameterPool.mark();
	baseline->returnMark = parserContext.returnPool.mark();
	baseline->setValueMark = parserContext.setValuePool.mark();
	baseline->createConstructorMark = parserContext.createConstructorPool.mark();
	baseline->binaryNodeMark = parserContext.binaryNodePool.mark();
	baseline->ifMark = parserContext.ifPool.mark();
	baseline->whileMark = parserContext.whilePool.mark();
	baseline->tryCatchMark = parserContext.tryCatchPool.mark();
	baseline->throwMark = parserContext.throwPool.mark();
	baseline->castMark = parserContext.castPool.mark();
	baseline->runtimeCastMark = parserContext.runtimeCastPool.mark();
	baseline->varMark = parserContext.varPool.mark();
	baseline->getPropMark = parserContext.getPropPool.mark();
	baseline->unknowNodeMark = parserContext.unknowNodePool.mark();
	baseline->optionalAccessNodeMark = parserContext.optionalAccessNodePool.mark();
	baseline->nullCoalescingMark = parserContext.nullCoalescingPool.mark();
	baseline->blockNodeMark = parserContext.blockNodePool.mark();
	baseline->callNodeMark = parserContext.callNodePool.mark();
	baseline->classAccessMark = parserContext.classAccessPool.mark();
	baseline->constValueMark = parserContext.constValuePool.mark();
	baseline->unaryMark = parserContext.unaryNodePool.mark();
	baseline->skipMark = parserContext.skipNodePool.mark();
	baseline->forMark = parserContext.forPool.mark();
	baseline->rangeMark = parserContext.rangeNode.mark();
	baseline->createArrayMark = parserContext.createArrayPool.mark();
	baseline->createSetMark = parserContext.createSetPool.mark();
	baseline->createMapMark = parserContext.createMapPool.mark();
	baseline->pairMark = parserContext.pairPool.mark();
	baseline->destructureMark = parserContext.destructurePool.mark();
	baseline->whenMark = parserContext.whenNodePool.mark();
	baseline->functionAccessMark = parserContext.functionAccessPool.mark();
	baseline->createClosureMark = parserContext.createClosurePool.mark();

	// Configure undo log for future user compilations.
	baseline->undo.clear();
	baseline->undo.baseClasses = baseline->classesCount;
	baseline->undo.baseFunctions = baseline->functionsCount;
	baseline->undo.baseClassInfo = baseline->classInfoCount;
	baseline->undo.baseFuncInfo = baseline->functionInfoCount;
	baseline->undo.active = true;
	vm.data.undoLog = &baseline->undo;
	parserContext.undoLog = &baseline->undo;

	baseline->valid = true;
	baseline->stdlibBuildCount++;
	++baselineId;
	if (aliveState) aliveState->baselineId = baselineId;
	activeProgramId = 0;
	invalidateNativeBindingIndex();

	// Clear temporary baseline wrapper source state so user compile starts cleanly.
	parserContext.tokens.clear();
	parserContext.importMap.clear();
	parserContext.loadingLibs.clear();
	parserContext.mainLexerContext = nullptr;
	parserContext.currentClassId = std::nullopt;
	parserContext.vtablesBuilt = false;
	parserContext.gotoFunction(vm.data.mainFunctionId);
	if (mainFuncInfo) {
		mainFuncInfo->body.refresh();
		mainFuncInfo->body.nodes.clear();
	}
	mainSource = nullptr;
	loadedMainSource = false;
	shouldRefresh = prevShouldRefresh;
	state = CompilerState::CT_READY;
}

void ACompiler::rollbackToBaseline() {
	auto &b = *baseline;
	auto &u = b.undo;
	u.active = false;

	// 1. Replay undo log in reverse (LIFO) BEFORE rewinding string arenas.
	for (size_t i = u.touchedGenericDeclAllDecls.size(); i-- > 0;) {
		auto [gd, oldSize] = u.touchedGenericDeclAllDecls[i];
		if (gd && gd->allClassDeclarations.size() > oldSize) {
			gd->allClassDeclarations.resize(oldSize);
		}
	}
	for (size_t i = u.touchedGenericDeclAllCalls.size(); i-- > 0;) {
		auto [gd, oldSize] = u.touchedGenericDeclAllCalls[i];
		if (gd && gd->allCallNodes.size() > oldSize) {
			gd->allCallNodes.resize(oldSize);
		}
	}
	for (size_t i = u.savedFuncVirtuals.size(); i-- > 0;) {
		const auto &sv = u.savedFuncVirtuals[i];
		if (sv.fid < vm.data.functions.size() && vm.data.functions[sv.fid]) {
			vm.data.functions[sv.fid]->functionFlags = sv.flags;
		}
		if (sv.fid < parserContext.functionInfo.size() && parserContext.functionInfo[sv.fid]) {
			parserContext.functionInfo[sv.fid]->virtualPosition = sv.virtualPos;
			parserContext.functionInfo[sv.fid]->hasVirtualPosition = sv.hasVirtualPos;
		}
	}
	for (size_t i = u.savedClassVtables.size(); i-- > 0;) {
		const auto &sv = u.savedClassVtables[i];
		if (sv.cid < vm.data.classes.size() && vm.data.classes[sv.cid]) {
			vm.data.classes[sv.cid]->vtable = sv.vtable;
		}
	}
	for (size_t i = u.touchedClassFuncHash.size(); i-- > 0;) {
		const auto &e = u.touchedClassFuncHash[i];
		if (e.cid < parserContext.classInfo.size() && parserContext.classInfo[e.cid]) {
			auto *ci = parserContext.classInfo[e.cid];
			auto &tbl = e.isStatic ? ci->staticFunc : ci->func;
			auto itName = tbl.find(e.nameId);
			if (itName != tbl.end()) {
				if (e.existed) {
					itName->second[e.hash] = e.oldFid;
				} else {
					itName->second.erase(e.hash);
					if (itName->second.empty()) tbl.erase(itName);
				}
			}
		}
	}
	for (size_t i = u.touchedClassChildClasses.size(); i-- > 0;) {
		auto [cid, oldSize] = u.touchedClassChildClasses[i];
		if (cid < parserContext.classInfo.size() && parserContext.classInfo[cid] &&
		    parserContext.classInfo[cid]->childClasses.size() > oldSize) {
			parserContext.classInfo[cid]->childClasses.resize(oldSize);
		}
	}
	for (size_t i = u.touchedClassCreateFuncNodes.size(); i-- > 0;) {
		auto [cid, oldSize] = u.touchedClassCreateFuncNodes[i];
		if (cid < parserContext.classInfo.size() && parserContext.classInfo[cid] &&
		    parserContext.classInfo[cid]->createFunctionNodes.size() > oldSize) {
			parserContext.classInfo[cid]->createFunctionNodes.resize(oldSize);
		}
	}
	for (size_t i = u.touchedClassGenericFunc.size(); i-- > 0;) {
		auto [cid, nameId] = u.touchedClassGenericFunc[i];
		if (cid < parserContext.classInfo.size() && parserContext.classInfo[cid]) {
			auto &m = parserContext.classInfo[cid]->genericFunctionMap;
			auto it = m.find(nameId);
			if (it != m.end()) {
				auto &vec = it->second;
				while (!vec.empty() && vec.back()->id >= b.functionsCount) vec.pop_back();
				if (vec.empty()) m.erase(it);
			}
		}
	}
	for (size_t i = u.touchedClassAllFunc.size(); i-- > 0;) {
		auto [cid, nameId] = u.touchedClassAllFunc[i];
		if (cid < parserContext.classInfo.size() && parserContext.classInfo[cid]) {
			auto &m = parserContext.classInfo[cid]->allFunction;
			auto it = m.find(nameId);
			if (it != m.end()) {
				auto &vec = it->second;
				while (!vec.empty() && vec.back() >= b.functionsCount) vec.pop_back();
				if (vec.empty()) m.erase(it);
			}
		}
	}
	for (size_t i = u.touchedClassFuncMap.size(); i-- > 0;) {
		auto [cid, name] = u.touchedClassFuncMap[i];
		if (cid < vm.data.classes.size() && vm.data.classes[cid]) {
			auto &m = vm.data.classes[cid]->funcMap;
			auto it = m.find(name);
			if (it != m.end()) {
				auto &vec = it->second;
				while (!vec.empty() && vec.back() >= b.functionsCount) vec.pop_back();
				if (vec.empty()) m.erase(it);
			}
		}
	}
	for (size_t i = u.touchedGlobalFuncKeys.size(); i-- > 0;) {
		LexerStringId nameId = u.touchedGlobalFuncKeys[i];
		auto it = parserContext.globalFunction.find(nameId);
		if (it != parserContext.globalFunction.end()) {
			auto &vec = it->second;
			while (!vec.empty() && vec.back() >= b.functionsCount) vec.pop_back();
			if (vec.empty()) parserContext.globalFunction.erase(it);
		}
	}
	for (size_t i = u.touchedGenericFuncKeys.size(); i-- > 0;) {
		LexerStringId nameId = u.touchedGenericFuncKeys[i];
		auto it = parserContext.genericFunctionMap.find(nameId);
		if (it != parserContext.genericFunctionMap.end()) {
			auto &vec = it->second;
			while (!vec.empty() && vec.back()->id >= b.functionsCount) vec.pop_back();
			if (vec.empty()) parserContext.genericFunctionMap.erase(it);
		}
	}
	for (const auto &k : u.addedClassAliasKeys) {
		parserContext.classAliasMap.erase(k);
	}
	for (LexerStringId id : u.addedTypealiasKeys) {
		parserContext.typealiasMap.erase(id);
	}
	for (LexerStringId id : u.addedDefaultClassKeys) {
		parserContext.defaultClassMap.erase(id);
	}
	for (const auto &k : u.touchedFuncMapKeys) {
		auto it = vm.data.funcMap.find(k);
		if (it != vm.data.funcMap.end()) {
			auto &vec = it->second;
			while (!vec.empty() && vec.back() >= b.functionsCount) vec.pop_back();
			if (vec.empty()) vm.data.funcMap.erase(it);
		}
	}
	for (const auto &k : u.addedClassMapKeys) {
		vm.data.classMap.erase(k);
	}
	// Remove user-defined entries from newDefaultClassesMap / newGenericClassesMap
	for (auto it = parserContext.newDefaultClassesMap.begin(); it != parserContext.newDefaultClassesMap.end();) {
		if (it->first >= b.classesCount) it = parserContext.newDefaultClassesMap.erase(it);
		else ++it;
	}
	for (auto it = parserContext.newGenericClassesMap.begin(); it != parserContext.newGenericClassesMap.end();) {
		if (it->first >= b.classesCount) it = parserContext.newGenericClassesMap.erase(it);
		else ++it;
	}
	// Remove user const pool map entries & delete user AString wrappers (data lives in stringArena)
	for (int64_t k : u.addedConstIntKeys) parserContext.constIntMap.erase(k);
	for (uint32_t k : u.addedConstCharKeys) parserContext.constCharMap.erase(k);
	for (double k : u.addedConstFloatKeys) parserContext.constFloatMap.erase(k);
	for (AString *s : u.addedConstStringKeys) {
		parserContext.constStringMap.erase(s);
		delete s;
	}
	u.clear();

	// 2. Refresh user AST node bodies (only user functions/classes above baseline).
	const size_t baseNewClasses = (b.newClassesMark.vecsSize == 0)
	                                  ? b.newClassesMark.index
	                                  : (parserContext.newClasses.size + b.newClassesMark.vecsSize);
	for (size_t i = baseNewClasses; i < parserContext.newClasses.getSize(); ++i) {
		parserContext.newClasses[i]->body.refresh();
		parserContext.newClasses[i]->body.nodes.clear();
	}
	for (size_t i = b.functionInfoCount; i < parserContext.functionInfo.size(); ++i) {
		if (parserContext.functionInfo[i]) {
			parserContext.functionInfo[i]->body.refresh();
		}
	}
	if (parserContext.mainFunctionId < parserContext.functionInfo.size() &&
	    parserContext.functionInfo[parserContext.mainFunctionId]) {
		auto *mainInfo = parserContext.functionInfo[parserContext.mainFunctionId];
		mainInfo->body.refresh();
		mainInfo->body.nodes.clear();
		mainInfo->scopes.scopes.resize(1);
		mainInfo->scopes.scopes[0] = b.mainScope0;
		mainInfo->declaration = b.mainDeclarationCount;
	}

	// 3. Truncate vectors & rewind arenas to baseline marks.
	vm.data.manager.refresh();
	vm.data.functionAllocator.rewind(b.functionAllocMark);
	vm.data.functions.resize(b.functionsCount);
	vm.data.classAllocator.rewind(b.classAllocMark);
	vm.data.classes.resize(b.classesCount);
	vm.data.constObjectAllocator.rewind(b.constObjectAllocMark);
	vm.data.constPool.resize(b.constPoolCount);
	vm.data.allBytecodes.resize(b.allBytecodesCount);
	if (vm.data.allOpcodeLines.size() > b.allOpcodeLinesCount) {
		vm.data.allOpcodeLines.erase(vm.data.allOpcodeLines.begin() + b.allOpcodeLinesCount,
		                             vm.data.allOpcodeLines.end());
	}
	vm.data.allMainFunctionOpcodeLines.clear();
	vm.data.allMemberId.resize(b.allMemberIdCount);
	vm.data.allMemberNullable.resize(b.allMemberNullableCount);
	vm.data.allGenericType.resize(b.allGenericTypeCount);
	vm.data.allGenericTypeNullable.resize(b.allGenericTypeNullableCount);
	vm.data.allHandlers.clear();
	vm.data.allFinallyStates.clear();
	vm.data.stringArena.rewind(b.vmStringArenaMark);

	if (vm.data.mainFunctionId < vm.data.functions.size() && vm.data.functions[vm.data.mainFunctionId]) {
		Function *mainFunc = vm.data.functions[vm.data.mainFunctionId];
		mainFunc->bytecodes.offset = 0;
		mainFunc->bytecodes.size = 0;
		mainFunc->opcodeIndex = 0;
		mainFunc->opcodeLineCount = 0;
		mainFunc->path = "";
	}

	parserContext.diagnostics.clear();
	parserContext.deferredMissingReturnErrors.clear();
	parserContext.nullReassigned.clear();
	parserContext.onlyMissingReturnErrors = false;
	parserContext.loadingLibs.clear();
	parserContext.tokens.clear();
	parserContext.importMap.clear();
	parserContext.mainLexerContext = nullptr;
	parserContext.staticNode.resize(b.staticNodeCount);
	parserContext.allClassDeclarations.resize(b.allClassDeclarationsCount);
	parserContext.defaultValueParameter.resize(b.defaultValueParameterCount);
	parserContext.mustInferenceFunctionType.clear();
	parserContext.genericCallers.clear();
	parserContext.checkValidateExtends.clear();
	parserContext.allClosureNode.clear();
	parserContext.classInfo.resize(b.classInfoCount);
	parserContext.functionInfo.resize(b.functionInfoCount);

	parserContext.newFunctions.rewind(b.newFunctionsMark);
	parserContext.newClasses.rewind(b.newClassesMark);
	parserContext.declarationNodePool.rewind(b.declNodeMark);

	parserContext.genericDataPool.rewind(b.genericDataMark);
	parserContext.classDeclarationAllocator.rewind(b.classDeclMark);
	parserContext.functionInfoAllocator.rewind(b.funcInfoMark);
	parserContext.classInfoAllocator.rewind(b.classInfoMark);
	parserContext.genericDeclarationNodePool.rewind(b.genericDeclNodeMark);
	parserContext.typealiasPool.rewind(b.typealiasMark);
	parserContext.parameterPool.rewind(b.parameterMark);
	parserContext.returnPool.rewind(b.returnMark);
	parserContext.setValuePool.rewind(b.setValueMark);
	parserContext.createConstructorPool.rewind(b.createConstructorMark);
	parserContext.binaryNodePool.rewind(b.binaryNodeMark);
	parserContext.ifPool.rewind(b.ifMark);
	parserContext.whilePool.rewind(b.whileMark);
	parserContext.tryCatchPool.rewind(b.tryCatchMark);
	parserContext.throwPool.rewind(b.throwMark);
	parserContext.castPool.rewind(b.castMark);
	parserContext.runtimeCastPool.rewind(b.runtimeCastMark);
	parserContext.varPool.rewind(b.varMark);
	parserContext.getPropPool.rewind(b.getPropMark);
	parserContext.unknowNodePool.rewind(b.unknowNodeMark);
	parserContext.optionalAccessNodePool.rewind(b.optionalAccessNodeMark);
	parserContext.nullCoalescingPool.rewind(b.nullCoalescingMark);
	parserContext.blockNodePool.rewind(b.blockNodeMark);
	parserContext.callNodePool.rewind(b.callNodeMark);
	parserContext.classAccessPool.rewind(b.classAccessMark);
	parserContext.constValuePool.rewind(b.constValueMark);
	parserContext.unaryNodePool.rewind(b.unaryMark);
	parserContext.skipNodePool.rewind(b.skipMark);
	parserContext.forPool.rewind(b.forMark);
	parserContext.rangeNode.rewind(b.rangeMark);
	parserContext.createArrayPool.rewind(b.createArrayMark);
	parserContext.createSetPool.rewind(b.createSetMark);
	parserContext.createMapPool.rewind(b.createMapMark);
	parserContext.pairPool.rewind(b.pairMark);
	parserContext.destructurePool.rewind(b.destructureMark);
	parserContext.whenNodePool.rewind(b.whenMark);
	parserContext.functionAccessPool.rewind(b.functionAccessMark);
	parserContext.createClosurePool.rewind(b.createClosureMark);

	parserContext.hasError = false;
	parserContext.canBreakContinue = false;
	parserContext.loopHasBreak = false;
	parserContext.justFindStatic = false;
	parserContext.justFindStaticMember = false;
	parserContext.allowTrailingClosure = true;
	parserContext.isInGeneric = false;
	parserContext.vtablesBuilt = false;
	parserContext.typealiasDepth = 0;
	parserContext.typealiasTraceIndex = 0;
	parserContext.typealiasStackTrace.clear();
	parserContext.resolvingGenericSuperBases.clear();
	parserContext.closureCount = 0;
	parserContext.currentClosureNode = nullptr;
	parserContext.closureScopes.clear();
	parserContext.continuePos = 0;
	parserContext.breakPos = 0;
	parserContext.tryScopes.clear();
	parserContext.loopTryScope = 0;
	parserContext.jumpIfNullNode = nullptr;
	parserContext.mustReturnValueNode = nullptr;
	parserContext.newPositionOfStaticDeclaration = nullptr;
	parserContext.preloadGenericData = nullptr;
	parserContext.currentClassId = std::nullopt;
	parserContext.vtablesBuilt = false;
	parserContext.gotoFunction(vm.data.mainFunctionId);
	parserContext.mainFunctionId = vm.data.mainFunctionId;
	parserContext.tempVariableCount = b.tempVariableCount;
	parserContext.lastErrorMessage.clear();
	while (parserContext.lexerString.size() > b.lexerStringCount) {
		parserContext.lexerStringMap.erase(parserContext.lexerString.back());
		parserContext.lexerString.pop_back();
	}
	parserContext.stringArena.rewind(b.pCtxStringArenaMark);

	if (mainSource) {
		mainSource->lexerContext.refresh();
		mainSource = nullptr;
	}
	generatedLibraryMap.clear();
	generatedLibraries.clear();

	u.active = true;
	vm.data.undoLog = &u;
	parserContext.undoLog = &u;
	activeProgramId = 0;
	invalidateNativeBindingIndex();
	b.reuseCount++;
}

void ACompiler::loadMainSource(const char *path, LibraryConfig config,
                               const ANativeMap &nativeFuncMap) {
	if (!loadedBuiltIn) {
		loadBuiltInFunctions();
	}
	if (!path || !path[0]) {
		throw std::runtime_error("File path cannot be empty.");
	}
	if (baseline && baseline->valid &&
	    (parserContext.kotlinCompatEnabled != baseline->kotlinCompat ||
	     !autoImportMatchesBaseline(autoImportMap, *baseline))) {
		invalidateBaseline();
		refresh();
	}
	if ((!baseline || (!baseline->valid && !baseline->disabled)) &&
	    loadedBuiltIn && !autoImportMap.empty() &&
	    !parserContext.hasError && state == CompilerState::CT_READY &&
	    parserContext.newClasses.getSize() == 0 && parserContext.newFunctions.getSize() == 0) {
		buildBaseline();
	}
	LibraryData *library = requestImport(nullptr, path);
	if (!library) {
		throw std::runtime_error(
		    "File '" + std::string(path) +
		    "' does not exist\nHint: Check file path spelling and ensure the "
		    "file exists at specified relative path.");
	}
	parserContext.importMap[library->path] = library;
	library->nativeFuncMap = nativeFuncMap;
	if (config.allowLateinitKeyword) {
		library->flags |= LibraryFlags::ALLOW_LATEINIT_KEYWORD;
	}
	if (config.allowNonNullAssertion) {
		library->flags |= LibraryFlags::ALLOW_NON_NULL_ASSERTION;
	}
	loadMainSource(library);
}

void ACompiler::loadMainSource(const char *path, const char *data,
                               LibraryConfig config,
                               const ANativeMap &nativeFuncMap) {
	if (!loadedBuiltIn) {
		loadBuiltInFunctions();
	}
	auto ensureBaseline = [&]() {
		if ((!baseline || (!baseline->valid && !baseline->disabled)) &&
		    loadedBuiltIn && !autoImportMap.empty() &&
		    !parserContext.hasError && state == CompilerState::CT_READY &&
		    parserContext.newClasses.getSize() == 0 && parserContext.newFunctions.getSize() == 0) {
			buildBaseline();
		}
	};
	if (baseline && baseline->valid &&
	    (parserContext.kotlinCompatEnabled != baseline->kotlinCompat ||
	     !autoImportMatchesBaseline(autoImportMap, *baseline))) {
		invalidateBaseline();
		refresh();
	}
	ensureBaseline();
	auto library = std::make_unique<LibraryData>(path, 0, nativeFuncMap);
	LibraryData *libPtr = library.get();
	parserContext.importMap[path] = libPtr;
	libPtr->rawData = data;
	generatedLibraryMap[path] = generatedLibraries.size();
	generatedLibraries.push_back(std::move(library));
	if (config.allowLateinitKeyword) {
		libPtr->flags |= LibraryFlags::ALLOW_LATEINIT_KEYWORD;
	}
	if (config.allowNonNullAssertion) {
		libPtr->flags |= LibraryFlags::ALLOW_NON_NULL_ASSERTION;
	}
	loadMainSource(libPtr);
}

void ACompiler::loadMainSource(LibraryData *library) {
	auto &context = parserContext;
	auto &compile = vm.data;

	// Note: baseline build is triggered before allocating mainSource in loadMainSource(path, ...).
	// If called directly via loadMainSource(LibraryData*), caller owns library outside generatedLibraries.
	if (baseline && baseline->valid &&
	    (parserContext.kotlinCompatEnabled != baseline->kotlinCompat ||
	     !autoImportMatchesBaseline(autoImportMap, *baseline))) {
		invalidateBaseline();
		refresh();
	}

	mainSource = library;

	const bool useBaseline = (baseline && baseline->valid);
	std::string autoImportStr;
	if (useBaseline) {
		for (const auto &p : baseline->includedAutoImports) {
			auto it = builtInLibrariesMap.find(p);
			if (it != builtInLibrariesMap.end() && it->second < builtInLibraries.size()) {
				context.importMap[p] = builtInLibraries[it->second].get();
			}
		}
	} else {
		for (auto &[k, lib] : autoImportMap) {
			autoImportStr += "@import(\"" + lib->path + "\")";
		}
	}
	if (!autoImportStr.empty()) {
		library->rawData = autoImportStr + library->rawData;
	}

	AUTOLANG_PROFILE_MARK("Compile: Main Source Lexer Start");
	std::vector<Offset> importOffset;
	size_t firstLexerDiagnostic = parserContext.diagnostics.size();
	lexerData(in_data, *this, library, &importOffset);
	library->rawData.clear();

	if (!autoImportStr.empty()) {
		uint32_t autoImportLen = static_cast<uint32_t>(autoImportStr.size());
		for (auto &tok : library->lexerContext.tokens) {
			if (tok.line == 1 && tok.col > autoImportLen) {
				tok.col -= autoImportLen;
				if (tok.endCol > autoImportLen) {
					tok.endCol -= autoImportLen;
				}
			}
		}
		auto &unclosed = library->lexerContext.unclosedBracket;
		if (unclosed && unclosed->line == 1 && unclosed->col > autoImportLen) {
			unclosed->col -= autoImportLen;
			unclosed->endCol -= autoImportLen;
		}
		for (size_t k = firstLexerDiagnostic; k < parserContext.diagnostics.size(); ++k) {
			auto &diag = parserContext.diagnostics[k];
			if (diag.line == 1 && diag.col > autoImportLen) {
				diag.col -= autoImportLen;
				if (diag.endLine == 1 && diag.endCol > autoImportLen) {
					diag.endCol -= autoImportLen;
				}
			}
		}
	}

	if (mainSource->lexerContext.hasError) {
		reportUnclosedBracket(context, library);
		state = CompilerState::CT_ERROR;
		return;
	}

	library->lexerContext.tokens.pop_back();

	parserCursor = {};
	try {
		for (auto &pos : importOffset) {
			auto lib =
			    loadImport(in_data, library, library->lexerContext.tokens,
			               *this, (size_t)pos);
			for (auto &[key, l] : lib->dependencies) {
				library->dependencies[key] = l;
			}
			library->dependencies[lib->path] = lib;
		}
	} catch (ParserError &err) {
		locateParserError(library->lexerContext.tokens, err,
		                  library->lexerContext.tokens.size());
		context.logError(err);
		state = CompilerState::CT_ERROR;
		context.currentClassId = std::nullopt;
		context.currentFunctionId = context.mainFunctionId;
		return;
	}
	AUTOLANG_PROFILE_MARK("Compile: Main & Imports Tokenized");

	auto &newEstimate = mainSource->lexerContext.estimate;

	for (auto &[name, lib] : library->dependencies) {
		const auto &libEstimate = lib->lexerContext.estimate;

		newEstimate.declaration += libEstimate.declaration;
		newEstimate.classes += libEstimate.classes;
		newEstimate.functions += libEstimate.functions;
		newEstimate.constructorNode += libEstimate.constructorNode;
		// newEstimate.ifNode += libEstimate.ifNode;
		// newEstimate.whileNode += libEstimate.whileNode;
		// newEstimate.returnNode += libEstimate.returnNode;
		// newEstimate.setNode += libEstimate.setNode;
		// newEstimate.binaryNode += libEstimate.binaryNode;
		// newEstimate.tryCatchNode += libEstimate.tryCatchNode;
		// newEstimate.throwNode += libEstimate.throwNode;
	}

	context.mode = library;
	context.tokens = mainSource->lexerContext.tokens;
	context.mainLexerContext = &library->lexerContext;
	context.loadingLibs.reserve(8);
	context.loadingLibs.push_back(library);
	loadedMainSource = true;
	state = CompilerState::CT_ANALYZED;
}

bool ACompiler::compileAndRun(const char *path, LibraryConfig config,
                              const ANativeMap &nativeFuncMap) {
	requireIdle("compile");
	try {
		if (!compile(path, config, nativeFuncMap))
			return false;
		run();
		return !hasException();
	} catch (const std::exception &e) {
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		std::string msg = e.what();
		char *str = new char[msg.size() + 1];
		memcpy(str, msg.c_str(), msg.size() + 1);
		exceptionMessage = str;
		lastExecutionReport.success = false;
		lastExecutionReport.terminationReason = TerminationReason::InternalError;
		lastExecutionReport.errorCode = errorCodeToString(ErrorCode::InternalError);
		lastExecutionReport.errorMessage = msg;
		discardProgram();
	}
	return false;
}

bool ACompiler::compileAndRun(const char *path, const char *data,
                              LibraryConfig config,
                              const ANativeMap &nativeFuncMap) {
	requireIdle("compile");
	try {
		if (!compile(path, data, config, nativeFuncMap))
			return false;
		run();
		return !hasException();
	} catch (const std::exception &e) {
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		std::string msg = e.what();
		char *str = new char[msg.size() + 1];
		memcpy(str, msg.c_str(), msg.size() + 1);
		exceptionMessage = str;
		lastExecutionReport.success = false;
		lastExecutionReport.terminationReason = TerminationReason::InternalError;
		lastExecutionReport.errorCode = errorCodeToString(ErrorCode::InternalError);
		lastExecutionReport.errorMessage = msg;
		discardProgram();
	}
	return false;
}

bool ACompiler::compileAndRun(const char *path, const char *data,
                              const CancellationToken &token,
                              LibraryConfig config,
                              const ANativeMap &nativeFuncMap) {
	requireIdle("compile");
	if (token.valid() && token.isCancelled()) {
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		lastExceptionInfo = std::nullopt;
		const char *msg = "Execution cancelled before compilation started";
		char *str = new char[strlen(msg) + 1];
		memcpy(str, msg, strlen(msg) + 1);
		exceptionMessage = str;
		vm.terminationReason = TerminationReason::Cancelled;
		vm.terminationErrorCode = ErrorCode::Cancelled;
		vm.terminationMessage = msg;
		lastExecutionReport = ExecutionReport{};
		lastExecutionReport.success = false;
		lastExecutionReport.terminationReason = TerminationReason::Cancelled;
		lastExecutionReport.errorCode = errorCodeToString(ErrorCode::Cancelled);
		lastExecutionReport.errorMessage = msg;
		lastExecutionReport.detailedMetricsCollected = vm.collectDetailedMetrics;
		if (vm.traceConfig.enabled) {
			vm.executionTrace.beginExecution();
			TraceEvent ev;
			ev.type = TraceEventType::ExecutionCancelled;
			ev.errorCode = errorCodeToString(ErrorCode::Cancelled);
			ev.message = msg;
			vm.executionTrace.record(vm.traceConfig, std::move(ev));
		}
		return false;
	}
	try {
		if (!compile(path, data, config, nativeFuncMap))
			return false;
		return run(token);
	} catch (const std::exception &e) {
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		std::string msg = e.what();
		char *str = new char[msg.size() + 1];
		memcpy(str, msg.c_str(), msg.size() + 1);
		exceptionMessage = str;
		lastExecutionReport.success = false;
		lastExecutionReport.terminationReason = TerminationReason::InternalError;
		lastExecutionReport.errorCode = errorCodeToString(ErrorCode::InternalError);
		lastExecutionReport.errorMessage = msg;
		discardProgram();
	}
	return false;
}

bool ACompiler::compile(const char *path, LibraryConfig config,
                        const ANativeMap &nativeFuncMap) {
	requireIdle("compile");
	activeProgramId = 0;
	invalidateNativeBindingIndex();
	if (shouldRefresh || hasError() || hasException()) {
		refresh();
	}
	shouldRefresh = true;
	auto t0 = std::chrono::steady_clock::now();
	loadMainSource(path, config, nativeFuncMap);
	if (hasError()) {
		auto t1 = std::chrono::steady_clock::now();
		lastCompileTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
		lastCompileSucceeded = false;
		captureCompileFailureReport();
		return false;
	}
	generateBytecodes();
	auto t1 = std::chrono::steady_clock::now();
	lastCompileTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
	if (hasError()) {
		lastCompileSucceeded = false;
		captureCompileFailureReport();
		return false;
	}
	lastCompileSucceeded = true;
	return true;
}

bool ACompiler::compile(const char *path, const char *data,
                        LibraryConfig config, const ANativeMap &nativeFuncMap) {
	requireIdle("compile");
	activeProgramId = 0;
	invalidateNativeBindingIndex();
	if (shouldRefresh || hasError() || hasException()) {
		refresh();
	}
	shouldRefresh = true;
	auto t0 = std::chrono::steady_clock::now();
	loadMainSource(path, data, config, nativeFuncMap);
	if (hasError()) {
		auto t1 = std::chrono::steady_clock::now();
		lastCompileTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
		lastCompileSucceeded = false;
		captureCompileFailureReport();
		return false;
	}
	generateBytecodes();
	auto t1 = std::chrono::steady_clock::now();
	lastCompileTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
	if (hasError()) {
		lastCompileSucceeded = false;
		captureCompileFailureReport();
		return false;
	}
	lastCompileSucceeded = true;
	return true;
}

void ACompiler::generateBytecodes() {
	switch (state) {
		case CompilerState::CT_BYTECODE_READY:
			throw std::logic_error("Bytecode already generated. Call run() to "
			                       "execute instead of generating again.");
			break;
		case CompilerState::CT_ERROR:
			throw std::logic_error("Compiler is in ERROR state. Call refresh() "
			                       "before generate bytecode.");
		case CompilerState::CT_READY:
			throw std::logic_error(
			    "No bytecode generated. Compile source before generating.");
		default:
			break;
	}

	if (!loadedMainSource) {
		throw std::logic_error(
		    "No main source generated. Compile main source before generating.");
	}

	auto &context = parserContext;
	auto &compile = vm.data;
	auto flushDeferredMissingReturnErrors = [&]() {
		if (context.deferredMissingReturnErrors.empty()) {
			return;
		}
		if (!context.hasError) {
			context.onlyMissingReturnErrors = true;
		}
		auto prevMode = ParserContext::mode;
		for (const auto &item : context.deferredMissingReturnErrors) {
			ParserContext::mode = item.mode;
			context.hasError = true;
			context.logError(item.error);
		}
		ParserContext::mode = prevMode;
		context.deferredMissingReturnErrors.clear();
	};

	estimate(in_data, mainSource->lexerContext);
	if (!pendingInputs.empty() && !buildingBaseline) {
		if (!injectPendingInputs()) {
			state = CompilerState::CT_ERROR;
			return;
		}
	}
	// long long line = context.tokens.empty() ? 0 : context.tokens[0].line;
	// for (auto& token : context.tokens) {
	// 	if(line != token.line) {
	// 		std::cerr<<"\n";
	// 		line = token.line;
	// 	}
	// 	std::cerr<<token.toString(context)<<" ";
	// }
	// std::cerr<<"\n";

	AUTOLANG_PROFILE_MARK("Compile: AST Construction Start");
	context.currentAllOpcodeLine = &compile.allOpcodeLines;
	context.currentTokenPos = 0;
	size_t &i = context.currentTokenPos;
	parserCursor = {};
	while (i < context.tokens.size()) {
		try {
			auto node = loadLine(in_data, i);
			ensureEndline(in_data, i);
			++i;
			if (node == nullptr) {
				continue;
			}
			// if (context.annotationFlags || context.modifierflags) {
			// 	throw ParserError(node->line, "Bug: Annotations and modifiers
			// hasn't reset yet");
			// }
			context.getCurrentFunctionInfo(in_data)->body.nodes.push_back(node);
		} catch (const std::runtime_error &err) {
			context.hasError = true;
			if (!context.suppressErrorOutput) {
				std::cerr << "Unexpected exception: " << err.what() << '\n';
			}
		} catch (ParserError &err) {
			context.hasError = true;
			locateParserError(context.tokens, err, i);
			context.logError(err);
			context.annotationFlags = 0;
			context.modifierflags = 0;
			if (i >= context.tokens.size())
				break;
			uint32_t line = context.tokens[i].line;
			Lexer::Token *token = &context.tokens[i];
			int32_t countScope = 0;
			
			// Check current token
			if (token->type == Lexer::TokenType::LBRACE) ++countScope;
			else if (token->type == Lexer::TokenType::RBRACE) --countScope;
			
			while (nextTokenSameLine(&token, context.tokens, i, line)) {
				switch (token->type) {
					case Lexer::TokenType::LBRACE: {
						++countScope;
						break;
					}
					case Lexer::TokenType::RBRACE: {
						--countScope;
						break;
					}
				}
			}
			if (countScope >= 1) {
				while (nextToken(&token, context.tokens, i)) {
					switch (token->type) {
						case Lexer::TokenType::LBRACE: {
							++countScope;
							break;
						}
						case Lexer::TokenType::RBRACE: {
							--countScope;
							if (countScope == 0) {
								nextToken(&token, context.tokens, i);
								goto finishedCatch;
							}
							break;
						}
					}
				}
			} else {
				// Nếu không nằm trong khối lệnh, tìm đến cuối dòng
				uint32_t line = context.tokens[i].line;
				Lexer::Token *nextTokenPtr;
				while (nextTokenSameLine(&nextTokenPtr, context.tokens, i, line)) {
				}
			}
		finishedCatch:;
		}
	}
	if (!context.hasError) {
		reportUnclosedBracket(context, mainSource);
	}
	// auto parserTime = std::chrono::high_resolution_clock::now();
	// std::cerr << "Generated node : "
	//           << std::chrono::duration_cast<std::chrono::milliseconds>(
	//                  parserTime - startParserTime)
	//                  .count()
	//           << " ms" << '\n';

	if (context.hasError) {
		flushDeferredMissingReturnErrors();
		state = CompilerState::CT_ERROR;
		return;
	}

	AUTOLANG_PROFILE_MARK("Compile: AST Nodes Created");

	{
		LexerStringId mainNameId = context.createLexerStringIfNotExists("main");
		auto mainIt = compile.funcMap.find("main");
		if (mainIt != compile.funcMap.end() && !mainIt->second.empty()) {
			auto mainFuncInfo = context.getMainFunctionInfo(in_data);
			bool alreadyHasMainCall = false;
			for (auto *stmt : mainFuncInfo->body.nodes) {
				if (stmt && stmt->kind == NodeType::CALL) {
					auto callStmt = static_cast<CallNode *>(stmt);
					if (callStmt->nameId == mainNameId) {
						alreadyHasMainCall = true;
						break;
					}
				}
			}
			if (!alreadyHasMainCall) {
				auto callMainNode = context.callNodePool.push(
				    1, 0, std::nullopt, nullptr, mainNameId,
				    std::vector<HasClassIdNode *>(), false, false, false);
				callMainNode->col = 0;
				callMainNode->endCol = 0;
				mainFuncInfo->body.nodes.push_back(callMainNode);
			}
		}
	}

	const bool useBaseline = (baseline && baseline->valid);
	const size_t baseNewClasses = useBaseline
	                                  ? ((baseline->newClassesMark.vecsSize == 0)
	                                         ? baseline->newClassesMark.index
	                                         : (context.newClasses.size + baseline->newClassesMark.vecsSize))
	                                  : 0;
	const size_t baseNewFunctions = useBaseline
	                                    ? ((baseline->newFunctionsMark.vecsSize == 0)
	                                           ? baseline->newFunctionsMark.index
	                                           : (context.newFunctions.size + baseline->newFunctionsMark.vecsSize))
	                                    : 0;
	const size_t baseDeclObjIndex = useBaseline ? baseline->declNodeMark.index : 0;
	const size_t baseDeclVecIndex = useBaseline ? baseline->declNodeMark.vecsSize : 0;
	const size_t baseAllClassDecls = useBaseline ? baseline->allClassDeclarationsCount : 0;
	const size_t baseDefaultValParams = useBaseline ? baseline->defaultValueParameterCount : 0;
	const size_t baseStaticNodes = useBaseline ? baseline->staticNodeCount : 0;

	try {
		printDebug("-----------------AST Node-----------------\n");

		printDebug("Load all generic call");
		for (auto *declaration : context.genericCallers) {
			declaration->template load<true, true>(in_data);
		}

		printDebug("Load all class declarations");
		// Load class declaration (generics as T won't have class id)
		for (size_t dIdx = baseAllClassDecls; dIdx < context.allClassDeclarations.size(); ++dIdx) {
			context.allClassDeclarations[dIdx]->template load<true>(in_data);
		}

		printDebug("Start optimize classes");
		size_t sizeNewClasses = context.newClasses.getSize();
		for (size_t i = baseNewClasses; i < sizeNewClasses; ++i) {
			context.newClasses[i]->optimize(in_data);
			// auto classInfo =
			// context.classInfo[context.newClasses[i]->classId];
		}

		printDebug("Start optimize declaration nodes in functions");
		for (size_t i = baseDeclObjIndex; i < context.declarationNodePool.index; ++i) {
			context.declarationNodePool.objects[i].optimize(in_data);
		}
		for (size_t i = baseDeclVecIndex; i < context.declarationNodePool.vecs.size(); ++i) {
			context.declarationNodePool.vecs[i]->optimize(in_data);
		}

		printDebug("Start optimize constructor nodes");
		for (size_t i = baseNewClasses; i < sizeNewClasses; ++i) {
			auto *node = context.newClasses[i];
			auto clazz = compile.classes[node->classId];
			auto classInfo = context.classInfo[clazz->id];
			if (classInfo->genericData)
				continue;
			if (classInfo->primaryConstructor) {
				classInfo->primaryConstructor->optimize(in_data);
			} else {
				for (auto *constructor : classInfo->secondaryConstructor) {
					constructor->optimize(in_data);
				}
			}
		}
		printDebug("Start optimize functions");
		size_t sizeNewFunctions = context.newFunctions.getSize();
		for (size_t i = baseNewFunctions; i < sizeNewFunctions; ++i) {
			auto *createFunctionNode = context.newFunctions[i];
			auto funcInfo = context.functionInfo[createFunctionNode->id];
			if ((createFunctionNode->functionFlags &
			     FunctionFlags::FUNC_SKIP_LOAD) ||
			    createFunctionNode->optimized) {
				continue;
			}
			if (createFunctionNode->contextCallClassId) {
				auto classInfo =
				    context.classInfo[*createFunctionNode->contextCallClassId];
				if (classInfo->genericData)
					continue;
			}
			createFunctionNode->optimize(in_data);
		}

		printDebug("Start load virtual");
		for (size_t i = baseNewClasses; i < context.newClasses.getSize(); ++i) {
			auto *newClass = context.newClasses[i];
			auto classInfo = context.classInfo[newClass->classId];
			if (classInfo->genericData)
				continue;
			newClass->loadSuper(in_data);
		}
		for (size_t i = baseNewClasses; i < context.newClasses.getSize(); ++i) {
			auto *newClass = context.newClasses[i];
			auto classInfo = context.classInfo[newClass->classId];
			if (classInfo->genericData)
				continue;
			buildClassVtable(in_data, newClass->classId);
		}
		context.vtablesBuilt = true;

		printDebug("Validate @json classes");
		std::function<void(ClassId, const std::string &, const std::string &, uint32_t, HashSet<ClassId> &)>
		    validateJsonSerializableType = [&](ClassId typeClassId, const std::string &fieldName,
		                                       const std::string &ownerClassName, uint32_t line,
		                                       HashSet<ClassId> &visiting) {
			if (typeClassId >= compile.classes.size() || !compile.classes[typeClassId]) {
				throw ParserError(
				    line,
				    "@json class '" + ownerClassName + "' field '" + fieldName +
				        "' has unresolved type",
				    "Ensure the field type is declared and JSON-serializable (Int, Float, Bool, String, Json, @json class, Array<T>, Map<String, T>, Set<T>).");
			}
			switch (typeClassId) {
				case DefaultClass::intClassId:
				case DefaultClass::floatClassId:
				case DefaultClass::boolClassId:
				case DefaultClass::stringClassId:
				case DefaultClass::jsonClassId:
					return;
				default:
					break;
			}
			auto typeClass = compile.classes[typeClassId];
			if (typeClass->classFlags & ClassFlags::CLASS_IS_JSON) {
				if (visiting.count(typeClassId)) {
					return;
				}
				visiting.insert(typeClassId);
				auto nestedInfo = context.classInfo[typeClassId];
				if (nestedInfo && nestedInfo->genericData) {
					throw ParserError(
					    line,
					    "@json class '" + ownerClassName + "' field '" + fieldName +
					        "' uses generic @json class '" + typeClass->getName(compile) + "'",
					    "Only concrete (non-generic) @json classes are currently supported.");
				}
				return;
			}
			if (typeClass->genericBaseClassId == DefaultClass::arrayClassId ||
			    typeClass->genericBaseClassId == DefaultClass::setClassId) {
				if (typeClass->genericType.size == 1 &&
				    typeClass->genericType.offset < compile.allGenericType.size()) {
					ClassId elemClassId = compile.allGenericType[typeClass->genericType.offset];
					validateJsonSerializableType(elemClassId, fieldName, ownerClassName, line, visiting);
					return;
				}
			}
			if (typeClass->genericBaseClassId == DefaultClass::mapClassId) {
				if (typeClass->genericType.size == 2 &&
				    typeClass->genericType.offset + 1 < compile.allGenericType.size()) {
					ClassId keyClassId = compile.allGenericType[typeClass->genericType.offset];
					bool keyNullable = compile.allGenericTypeNullable[typeClass->genericType.offset];
					if (keyClassId != DefaultClass::stringClassId || keyNullable) {
						std::string keyName = (keyClassId < compile.classes.size() && compile.classes[keyClassId])
						                          ? compile.classes[keyClassId]->getName(compile)
						                          : "unknown";
						if (keyNullable) keyName += "?";
						throw ParserError(
						    line,
						    "@json class '" + ownerClassName + "' field '" + fieldName +
						        "' has Map key type '" + keyName + "'; JSON object keys must be non-nullable String",
						    "Change the Map key type to 'String'.");
					}
					ClassId valClassId = compile.allGenericType[typeClass->genericType.offset + 1];
					validateJsonSerializableType(valClassId, fieldName, ownerClassName, line, visiting);
					return;
				}
			}
			throw ParserError(
			    line,
			    "@json class '" + ownerClassName + "' field '" + fieldName +
			        "' has non-JSON-serializable type '" + typeClass->getName(compile) + "'",
			    "Use Int, Float, Bool, String, Json, another @json class, or Array<T>, Map<String, T>, Set<T> containing valid JSON types.");
		};
		{
			LibraryData *savedMode = context.mode;
			for (size_t i = baseNewClasses; i < context.newClasses.getSize(); ++i) {
				auto *newClass = context.newClasses[i];
				auto clazz = compile.classes[newClass->classId];
				if (!clazz || !(clazz->classFlags & ClassFlags::CLASS_IS_JSON))
					continue;
				auto classInfo = context.classInfo[newClass->classId];
				if (classInfo && classInfo->mode) {
					context.mode = classInfo->mode;
				}
				std::string className = clazz->getName(compile);
				if (classInfo->genericData) {
					throw ParserError(
					    newClass->line,
					    "@json is not supported on generic class '" + className + "'",
					    "Remove generic type parameters from the @json class or remove the @json annotation.");
				}
				for (auto *member : classInfo->member) {
					if (!member) continue;
					HashSet<ClassId> visiting;
					visiting.insert(newClass->classId);
					std::string fieldName(member->name);
					validateJsonSerializableType(member->classId, fieldName, className, member->line, visiting);
				}
				context.mode = savedMode;
			}
			context.mode = savedMode;
		}

		printDebug("Validate generic declaration condition");
		for (auto &[declaration, vec] : context.checkValidateExtends) {
			ClassId conditionClassId =
			    *(*declaration->condition).classDeclaration->classId;
			for (auto *inputClass : vec) {
				ClassId inputClassId = *inputClass->classId;
				if (!compile.classes[inputClassId]->inheritance.get(
				        conditionClassId) &&
				    inputClassId != conditionClassId) {
					throw ParserError(
					    declaration->line,
					    "Type constraint violation: generic argument '" +
					        compile.classes[inputClassId]->getName(compile) +
					        "' does not extend required base class '" +
					        compile.classes[conditionClassId]->getName(
					            compile) +
					        "'", "Generic argument type must implement or "
					        "inherit the constraint type.");
				}
			}
		}

		printDebug("Start optimize parameter default value");
		for (size_t pIdx = baseDefaultValParams; pIdx < context.defaultValueParameter.size(); ++pIdx) {
			auto parameters = context.defaultValueParameter[pIdx];
			for (auto &parameter : parameters->parameterDefaultValues) {
				parameter =
				    static_cast<HasClassIdNode *>(parameter->resolve(in_data));
				parameter =
				    static_cast<HasClassIdNode *>(parameter->optimize(in_data));
			}
		}

		printDebug("Start optimize detach member default value");
		for (size_t i = baseNewClasses; i < sizeNewClasses; ++i) {
			auto *newClass = context.newClasses[i];
			auto classInfo = context.classInfo[newClass->classId];
			if (classInfo->genericData)
				continue;
			newClass->body.resolve(in_data);
			newClass->body.optimize(in_data);
		}

		printDebug("Start optimize static nodes");
		for (size_t sIdx = baseStaticNodes; sIdx < context.staticNode.size(); ++sIdx) {
			auto &node = context.staticNode[sIdx];
			ParserContext::mode = node->mode;
			node = node->resolve(in_data);
			node = node->optimize(in_data);
		}
		if (context.hasError) {
			flushDeferredMissingReturnErrors();
			state = CompilerState::CT_ERROR;
			return;
		}

		printDebug("Start put bytecodes constructor");
		HashSet<FunctionId> emittedConstructors;
		auto emitConstructors = [&]() {
			for (size_t i = baseNewClasses; i < context.newClasses.getSize(); ++i) {
				auto *node = context.newClasses[i];
				auto classInfo =
				    context.classInfo[compile.classes[node->classId]->id];
				if (classInfo->genericData)
					continue;
				if (classInfo->primaryConstructor) {
					// Put initial bytecodes, example val a = 5 => SetNode
					//  node->body.optimize(in_data);
					auto func =
					    compile.functions[classInfo->primaryConstructor->funcId];
					if (emittedConstructors.count(func->id))
						continue;
					emittedConstructors.insert(func->id);
					context.currentBytecodePos = compile.allBytecodes.size();
					context.currentOpcodeIndex = compile.allOpcodeLines.size();
					func->bytecodes.offset = context.currentBytecodePos;
					func->opcodeIndex = context.currentOpcodeIndex;
					context.currentClassId = node->classId;
					node->body.resolve(in_data);
					node->body.optimize(in_data);
					context.currentFunctionId = func->id;
					node->body.putBytecodes(in_data, compile.allBytecodes);
					node->body.rewrite(in_data, compile.allBytecodes.data() +
					                                context.currentBytecodePos);

					classInfo->primaryConstructor->body.resolve(in_data);
					classInfo->primaryConstructor->body.optimize(in_data);
					classInfo->primaryConstructor->body.putBytecodes(
					    in_data, compile.allBytecodes);
					classInfo->primaryConstructor->body.rewrite(
					    in_data,
					    compile.allBytecodes.data() + context.currentBytecodePos);

					func->bytecodes.size =
					    compile.allBytecodes.size() - func->bytecodes.offset;
					func->opcodeLineCount =
					    compile.allOpcodeLines.size() - func->opcodeIndex;
				} else {
					for (auto &constructor : classInfo->secondaryConstructor) {
						auto func = compile.functions[constructor->funcId];
						if (emittedConstructors.count(func->id))
							continue;
						emittedConstructors.insert(func->id);
						context.currentBytecodePos = compile.allBytecodes.size();
						context.currentOpcodeIndex = compile.allOpcodeLines.size();
						func->bytecodes.offset = context.currentBytecodePos;
						func->opcodeIndex = context.currentOpcodeIndex;

						// Put initial bytecodes, example val a = 5 => SetNode a
						// and value 5
						context.currentClassId = node->classId;
						context.currentFunctionId = func->id;
						node->body.resolve(in_data);
						node->body.optimize(in_data);
						node->body.putBytecodes(in_data, compile.allBytecodes);
						node->body.rewrite(in_data, compile.allBytecodes.data() +
						                                context.currentBytecodePos);
						// Put constructor bytecodes
						constructor->body.resolve(in_data);
						constructor->body.optimize(in_data);
						constructor->body.putBytecodes(in_data,
						                               compile.allBytecodes);
						constructor->body.rewrite(in_data,
						                          compile.allBytecodes.data() +
						                              context.currentBytecodePos);

						func->bytecodes.size =
						    compile.allBytecodes.size() - func->bytecodes.offset;
						func->opcodeLineCount =
						    compile.allOpcodeLines.size() - func->opcodeIndex;
					}
				}
				context.currentClassId = std::nullopt;
			}
		};
		emitConstructors();

		std::vector<uint8_t> mainFunctionBytecodes;
		std::vector<OpcodeLine> mainOpcodeLine;
		if (useBaseline) {
			mainFunctionBytecodes = baseline->mainBytecodes;
			mainOpcodeLine = baseline->mainOpcodeLines;
		}

		context.currentAllOpcodeLine = &mainOpcodeLine;

		printDebug("Start put bytecodes static nodes");
		context.currentBytecodePos = static_cast<uint32_t>(mainFunctionBytecodes.size());
		context.currentOpcodeIndex = mainOpcodeLine.size();
		context.currentFunctionId = context.mainFunctionId;
		for (size_t sIdx = baseStaticNodes; sIdx < context.staticNode.size(); ++sIdx) {
			auto &node = context.staticNode[sIdx];
			node->putBytecodes(in_data, mainFunctionBytecodes);
			node->rewrite(in_data, mainFunctionBytecodes.data());
		}

		printDebug("Inference function type");
		for (FunctionId id : context.mustInferenceFunctionType) {
			auto *funcInfo = context.functionInfo[id];
			if (funcInfo->genericData) {
				continue;
			}
			if (!funcInfo->inferenceNode->loaded) {
				auto lastFuncId = context.currentFunctionId;
				auto lastClassId = context.currentClassId;
				context.gotoFunction(id);
				if (funcInfo->clazz) {
					context.currentClassId = funcInfo->clazz->id;
				}
				funcInfo->inferenceNode->resolve(in_data);
				funcInfo->inferenceNode->optimize(in_data);
				funcInfo->inferenceNode->loaded = true;
				if (funcInfo->inferenceNode->value->classId ==
				    DefaultClass::voidClassId) {
					funcInfo->body.nodes[0] = funcInfo->inferenceNode->value;
				}
				context.gotoFunction(lastFuncId);
				context.currentClassId = lastClassId;
			}
		}

		printDebug("Start optimize bytecodes in main");
		auto mainFunc = context.getMainFunction(in_data);
		auto mainFuncInfo = context.getMainFunctionInfo(in_data);
		mainFunc->path = mainSource->path.c_str();
		for (auto *&node : mainFuncInfo->body.nodes) {
			if (!node) continue;
			ParserContext::mode = node->mode;
			try {
				node = node->resolve(in_data);
			} catch (const ParserError &err) {
				context.hasError = true;
				context.logError(err);
				node = nullptr;
			}
		}
		context.currentAllOpcodeLine = &compile.allOpcodeLines;
		mainFuncInfo->body.optimize(in_data);
		if (context.hasError) {
			flushDeferredMissingReturnErrors();
			state = CompilerState::CT_ERROR;
			return;
		}
		for (size_t i = baseNewFunctions; i < context.newFunctions.getSize(); ++i) {
			auto *node = context.newFunctions[i];
			if (node->contextCallClassId) {
				auto classInfo = context.classInfo[*node->contextCallClassId];
				if (classInfo->genericData)
					continue;
			}
			auto func = compile.functions[node->id];
			auto funcInfo = context.functionInfo[node->id];
			if (func->functionFlags & FunctionFlags::FUNC_SKIP_LOAD) {
				continue;
			}
			if ((func->functionFlags & FunctionFlags::FUNC_OVERRIDE) &&
			    !(func->functionFlags & FunctionFlags::FUNC_IS_VIRTUAL)) {
				throw ParserError(
				    *node,
				    "Function " +
				        context.functionInfo[node->id]->toString(in_data) +
				        " is marked @override but no virtual function was "
				        "found in superclass", "Check method name and "
				        "signature, and ensure base class method is marked "
				        "virtual.");
			}
			if (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE)
				continue;
			context.currentFunctionId = func->id;
			context.currentClassId = node->contextCallClassId;
			if (!funcInfo->inferenceNode) {
				funcInfo->body.resolve(in_data);
				funcInfo->body.optimize(in_data);
			} else if (!funcInfo->inferenceNode->loaded) {
				funcInfo->inferenceNode->resolve(in_data);
				funcInfo->inferenceNode->optimize(in_data);
				funcInfo->inferenceNode->loaded = true;
				if (funcInfo->inferenceNode->value->classId ==
				    DefaultClass::voidClassId) {
					funcInfo->body.nodes[0] = funcInfo->inferenceNode->value;
				}
			}
			context.currentClassId = std::nullopt;
		}
		flushDeferredMissingReturnErrors();
		if (context.hasError) {
			state = CompilerState::CT_ERROR;
			return;
		}
		printDebug("Start put bytecodes in functions");
		for (size_t i = baseNewFunctions; i < context.newFunctions.getSize(); ++i) {
			auto *node = context.newFunctions[i];
			if (node->contextCallClassId) {
				auto classInfo = context.classInfo[*node->contextCallClassId];
				if (classInfo->genericData)
					continue;
			}
			auto func = compile.functions[node->id];
			auto funcInfo = context.functionInfo[node->id];
			if (func->functionFlags & FunctionFlags::FUNC_SKIP_LOAD) {
				continue;
			}
			if (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE)
				continue;
			context.currentFunctionId = func->id;
			context.currentClassId = node->contextCallClassId;
			context.currentBytecodePos = compile.allBytecodes.size();
			context.currentOpcodeIndex = compile.allOpcodeLines.size();
			func->bytecodes.offset = context.currentBytecodePos;
			func->opcodeIndex = context.currentOpcodeIndex;
			funcInfo->body.putBytecodes(in_data, compile.allBytecodes);
			funcInfo->body.rewrite(in_data, compile.allBytecodes.data() +
			                                    context.currentBytecodePos);
			func->bytecodes.size =
			    compile.allBytecodes.size() - func->bytecodes.offset;
			func->opcodeLineCount =
			    compile.allOpcodeLines.size() - func->opcodeIndex;
			context.currentClassId = std::nullopt;
		}

		emitConstructors();

		printDebug("Start put bytecodes in main");
		context.currentBytecodePos = compile.allBytecodes.size();
		context.currentOpcodeIndex = compile.allOpcodeLines.size();
		mainFunc->bytecodes.offset = context.currentBytecodePos;
		mainFunc->opcodeIndex = context.currentOpcodeIndex;
		compile.allBytecodes.insert(compile.allBytecodes.end(),
		                            mainFunctionBytecodes.begin(),
		                            mainFunctionBytecodes.end());
		compile.allOpcodeLines.insert(compile.allOpcodeLines.end(),
		                              mainOpcodeLine.begin(),
		                              mainOpcodeLine.end());
		context.currentFunctionId = context.mainFunctionId;
		mainFuncInfo->body.putBytecodes(in_data, compile.allBytecodes);
		mainFuncInfo->body.rewrite(in_data, compile.allBytecodes.data() +
		                                        context.currentBytecodePos);
		mainFunc->bytecodes.size =
		    compile.allBytecodes.size() - mainFunc->bytecodes.offset;
		mainFunc->opcodeLineCount =
		    compile.allOpcodeLines.size() - mainFunc->opcodeIndex;

		printDebug("Start put closure's bytecode on vector allBytecodes");
		for (auto closure : context.allClosureNode) {
			auto func = compile.functions[*closure->funcId];
			func->bytecodes.offset = compile.allBytecodes.size();
			func->opcodeIndex = compile.allOpcodeLines.size();
			func->bytecodes.size = closure->currentBytecodes.size();
			compile.allBytecodes.insert(compile.allBytecodes.end(),
			                            closure->currentBytecodes.begin(),
			                            closure->currentBytecodes.end());
			compile.allOpcodeLines.insert(compile.allOpcodeLines.end(),
			                              closure->currentOpcodeLine.begin(),
			                              closure->currentOpcodeLine.end());
			func->opcodeLineCount = closure->currentOpcodeLine.size();
		}

		printDebug("Put member data to classes");
		HashSet<ClassId> processedClassMembers;
		for (size_t i = baseNewClasses; i < context.newClasses.getSize(); ++i) {
			auto *node = context.newClasses[i];
			auto clazz = compile.classes[node->classId];
			auto classInfo = context.classInfo[clazz->id];
			if (classInfo->genericData || classInfo->member.empty())
				continue;
			if (processedClassMembers.count(clazz->id))
				continue;
			processedClassMembers.insert(clazz->id);
			clazz->memberIdOffset = compile.allMemberId.size();
			for (auto member : classInfo->member) {
				compile.allMemberId.push_back(member->classId);
				compile.allMemberNullable.push_back(member->nullable);
			}
		}

		printDebug("Real Declarations: " +
		           std::to_string(context.declarationNodePool.index +
		                          context.declarationNodePool.vecs.size()));
		printDebug("Real New classes: " +
		           std::to_string(context.newClasses.getSize()));
		printDebug("Real New functions: " +
		           std::to_string(context.newFunctions.getSize()));
		printDebug("Real ClassInfo: " +
		           std::to_string(context.classInfo.size()));
		printDebug("Real FunctionInfo: " +
		           std::to_string(context.functionInfo.size()));

		printDebug("Real Classes: " + std::to_string(compile.classes.size()));
		printDebug("Real Functions: " +
		           std::to_string(compile.functions.size()));
		printDebug("Real ClassMap: " + std::to_string(compile.classMap.size()));
		printDebug("Real FuncMap: " + std::to_string(compile.funcMap.size()));
		// size_t total = 0;
		// for (auto& [k, v] : compile.funcMap)
		// 	++total;

		// printDebug("TOTAL FUNC IN MAP: " + std::to_string(total));
	} catch (const ParserError &err) {
		context.hasError = true;
		context.logError(err);
	} catch (const std::exception &err) {
		context.hasError = true;
		if (!context.suppressErrorOutput) {
			std::cerr << "Unexpected exception: " << err.what() << '\n';
		}
	}

	// auto resolveTime = std::chrono::high_resolution_clock::now();
	// std::cerr << "Optimize and Putbytecode time : "
	//           << std::chrono::duration_cast<std::chrono::milliseconds>(
	//                  resolveTime - parserTime)
	//                  .count()
	//           << " ms" << '\n';

	flushDeferredMissingReturnErrors();
	if (context.hasError) {
		state = CompilerState::CT_ERROR;
		return;
	}

	AUTOLANG_PROFILE_MARK("Compile: Bytecodes Generated");
	state = CompilerState::CT_BYTECODE_READY;
}

void ACompiler::captureCompileFailureReport() {
	lastExecutionReport = ExecutionReport{};
	lastExecutionReport.success = false;
	lastExecutionReport.terminationReason = TerminationReason::CompileError;
	lastExecutionReport.compilationTimeMs = lastCompileTimeMs;
	lastExecutionReport.executionTimeMs = 0.0;
	lastExecutionReport.totalTimeMs = lastCompileTimeMs.value_or(0.0);
	lastExecutionReport.detailedMetricsCollected = vm.collectDetailedMetrics;
	if (!parserContext.diagnostics.empty()) {
		for (const auto &d : parserContext.diagnostics) {
			if (d.severity == "error") {
				ErrorCode ec = mapLegacyCodeToErrorCode(d.code, d.message);
				lastExecutionReport.errorCode = d.errorCode.empty()
				                                    ? std::string(errorCodeToString(ec))
				                                    : d.errorCode;
				lastExecutionReport.errorMessage = d.message;
				break;
			}
		}
	}
	if (!lastExecutionReport.errorMessage.has_value() &&
	    !parserContext.lastErrorMessage.empty()) {
		lastExecutionReport.errorMessage = parserContext.lastErrorMessage;
		lastExecutionReport.errorCode = errorCodeToString(ErrorCode::ParseSyntax);
	}
}

void ACompiler::captureExecutionReport(double executionTimeMs,
                                       bool hasCompilationTime) {
	ExecutionReport &r = lastExecutionReport;
	r = ExecutionReport{};
	r.detailedMetricsCollected = vm.collectDetailedMetrics;
	r.compilationTimeMs = hasCompilationTime ? lastCompileTimeMs : std::nullopt;
	r.executionTimeMs = executionTimeMs;
	r.totalTimeMs = executionTimeMs + r.compilationTimeMs.value_or(0.0);
	r.executedOpcodes = vm.getExecutedOpcodes();
	r.peakMemoryBytes = vm.data.manager.areaAllocator.peakManagedMemory;
	r.currentMemoryBytes = vm.data.manager.areaAllocator.currentManagedMemory;
	r.allocatedBytes = vm.data.manager.areaAllocator.allocatedBytes;
	r.freedBytes = vm.data.manager.areaAllocator.freedBytes;
	r.gcCount = vm.data.manager.gcCount;
	if (vm.collectDetailedMetrics) {
		r.gcTimeMs = vm.data.manager.gcTimeMs;
		r.nativeExecutionTimeMs = vm.nativeExecutionTimeMs;
		r.nativeCallsByFunction = vm.nativeCallsByFunction;
	}
	r.nativeCallCount = vm.nativeCallCount;
	r.rejectedNativeCallCount = vm.rejectedNativeCallCount;
	r.maxCallDepth = vm.maxCallDepth;
	r.remainingOpcodeBudget = vm.getRemainingOpcodeBudget();

	if (exceptionMessage == nullptr && vm.state == VMState::HALTED &&
	    vm.terminationReason == TerminationReason::NotStarted) {
		r.success = true;
		r.terminationReason = TerminationReason::Completed;
	} else {
		r.success = false;
		if (vm.terminationReason != TerminationReason::NotStarted) {
			r.terminationReason = vm.terminationReason;
			r.errorCode = errorCodeToString(vm.terminationErrorCode);
			r.limit = vm.terminationLimit;
			r.function = vm.terminationFunction;
		} else if (exceptionMessage != nullptr) {
			r.terminationReason = TerminationReason::RuntimeError;
			Diagnostic rtDiag = StructuredDiagnostics::buildRuntimeDiagnostic(*this);
			r.errorCode = rtDiag.errorCode;
		} else {
			r.terminationReason = TerminationReason::InternalError;
			r.errorCode = errorCodeToString(ErrorCode::InternalError);
		}
		if (exceptionMessage != nullptr) {
			r.errorMessage = std::string(exceptionMessage);
		} else if (!vm.terminationMessage.empty()) {
			r.errorMessage = vm.terminationMessage;
		}
	}
}

void ACompiler::run() {
	requireIdle("run");
	switch (state) {
		case CompilerState::CT_BYTECODE_READY:
			break;
		case CompilerState::CT_ERROR:
			throw std::logic_error("Compiler is in ERROR state. Call "
			                       "refresh() before running.");

		case CompilerState::CT_READY:
			throw std::logic_error("Bytecode not generated. Call "
			                       "generateBytecodes() before running.");

		case CompilerState::CT_ANALYZED:
			throw std::logic_error(
			    "Source is analyzed but bytecode not generated. "
			    "Call generateBytecodes() before running.");
	}
	AUTOLANG_PROFILE_MARK("Runtime: VM Execution Start");
	releaseProgram();
	vm.resetExecutionMetrics();
	const bool hadCompileTime = lastCompileSucceeded && lastCompileTimeMs.has_value();

	bindNativeMetadataAndMocks(nullptr);
	std::string limitError = bindAndValidateNativeLimits();
	if (!limitError.empty()) {
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		char *str = new char[limitError.size() + 1];
		memcpy(str, limitError.c_str(), limitError.size() + 1);
		exceptionMessage = str;
		vm.terminationReason = TerminationReason::InternalError;
		vm.terminationErrorCode = ErrorCode::NativeNotFound;
		vm.terminationMessage = limitError;
		captureExecutionReport(0.0, hadCompileTime);
		lastCompileTimeMs.reset();
		lastCompileSucceeded = false;
		discardProgram();
		return;
	}

	auto execStart = std::chrono::steady_clock::now();
	try {
		ExecutionScope scope(*this);
		vm.start();
	} catch (const std::exception &e) {
		auto execEnd = std::chrono::steady_clock::now();
		double execMs =
		    std::chrono::duration<double, std::milli>(execEnd - execStart).count();
		if (exceptionMessage) {
			delete[] exceptionMessage;
			exceptionMessage = nullptr;
		}
		std::string msg = e.what();
		char *str = new char[msg.size() + 1];
		memcpy(str, msg.c_str(), msg.size() + 1);
		exceptionMessage = str;
		ExceptionInfo exInfo;
		exInfo.message = msg;
		exInfo.type = "VMException";
		lastExceptionInfo = std::move(exInfo);
		if (vm.terminationReason == TerminationReason::NotStarted) {
			vm.terminationReason = TerminationReason::InternalError;
			vm.terminationErrorCode = ErrorCode::InternalError;
		}
		captureExecutionReport(execMs, hadCompileTime);
		lastCompileTimeMs.reset();
		lastCompileSucceeded = false;
		discardProgram();
		state = CompilerState::CT_READY;
		return;
	}
	auto execEnd = std::chrono::steady_clock::now();
	double execMs =
	    std::chrono::duration<double, std::milli>(execEnd - execStart).count();
	if (exceptionMessage) {
		delete[] exceptionMessage;
	}
	if (vm.callFrames[0]->exception) {
		lastExceptionInfo = vm.getExceptionInfo();
		auto e = vm.callFrames[0]->exception->member->data[0]->str;
		char *str = new char[e->size + 1];
		memcpy(str, e->data, e->size);
		str[e->size] = '\0';
		exceptionMessage = str;
	} else {
		exceptionMessage = nullptr;
		lastExceptionInfo = std::nullopt;
	}
	captureExecutionReport(execMs, hadCompileTime);
	lastCompileTimeMs.reset();
	lastCompileSucceeded = false;
	if (host.keepAliveAfterRun && !exceptionMessage &&
	    vm.state == VMState::HALTED) {
		host.alive = true;
	} else {
		discardProgram();
	}
	// Reset internal cancellation request after finishing this execution so
	// subsequent runs on the same compiler are not stuck cancelled (including
	// when a cancel raced with completion, timeout, or runtime error).
	if (vm.cancelFlag == defaultCancelToken.raw() &&
	    defaultCancelToken.isCancelled()) {
		defaultCancelToken.reset();
	}
	AUTOLANG_PROFILE_MARK("Runtime: VM Execution Finished");
}

bool ACompiler::run(const CancellationToken &token) {
	struct CancelFlagGuard {
		AVM &vm;
		std::shared_ptr<std::atomic<bool>> prev;
		CancelFlagGuard(AVM &v, std::shared_ptr<std::atomic<bool>> next)
		    : vm(v), prev(v.cancelFlag) {
			vm.setCancelFlag(std::move(next));
		}
		~CancelFlagGuard() { vm.setCancelFlag(std::move(prev)); }
	};
	if (token.valid()) {
		CancelFlagGuard guard(vm, token.raw());
		run();
		return !hasException();
	}
	run();
	return !hasException();
}

#ifdef AUTOLANG_LIMIT_OPCODE
void ACompiler::setLimitOpcodeCount(uint32_t limitOpcodeCount) {
	vm.limitOpcodeCount = limitOpcodeCount;
}
uint32_t ACompiler::getLimitOpcodeCount() { return vm.limitOpcodeCount; }
#endif

static std::string escapeRegexLiteral(const std::string &str) {
	static const std::string specialChars = ".^$*+?()[]{}|\\-";
	std::string result = "";
	for (char c : str) {
		if (specialChars.find(c) != std::string::npos) {
			result += '\\';
		}
		result += c;
	}
	return result;
}

static void replaceAllowRulesRegex(std::regex *&target,
                                   const std::vector<AllowRule> &rules) {
	if (target) {
		delete target;
		target = nullptr;
	}
	if (rules.empty()) {
		return;
	}
	std::string mergedPattern;
	for (size_t i = 0; i < rules.size(); ++i) {
		if (i > 0) {
			mergedPattern += "|";
		}
		std::string pattern = (rules[i].type == AllowRuleType::PLAIN_PREFIX)
		                          ? (escapeRegexLiteral(rules[i].value) + ".*")
		                          : rules[i].value;
		mergedPattern += "(?:" + pattern + ")";
	}
	try {
		target = new std::regex(mergedPattern);
	} catch (const std::regex_error &e) {
		throw std::invalid_argument(std::string("Invalid regex pattern: ") +
		                            e.what());
	}
}

#ifndef NO_INCLUDE_LIBS_HTTP
void ACompiler::setAllowedDomainsRules(const std::vector<AllowRule> &rules) {
	replaceAllowRulesRegex(vm.allowedDomainsRegex, rules);
}
#endif

#ifndef NO_INCLUDE_LIBS_FILE
void ACompiler::setAllowFileRead(bool allow) { vm.allowFileRead = allow; }
void ACompiler::setAllowFileWrite(bool allow) { vm.allowFileWrite = allow; }
void ACompiler::setAllowFileDelete(bool allow) { vm.allowFileDelete = allow; }

void ACompiler::setAllowedFilePathsRules(const std::vector<AllowRule> &rules) {
	replaceAllowRulesRegex(vm.allowedFilePathsRegex, rules);
}

void ACompiler::setFileBasePath(const std::string &path) {
	vm.fileBasePath = path;
}
#endif

void ACompiler::refresh() {
	AUTOLANG_PROFILE_MARK("Cleanup: Refresh Start");
	requireIdle("refresh");
	releaseProgram();
	// ParserContext::refresh cắt bảng chuỗi về stdLexerStringMark, vốn chỉ
	// được ghi trong loadBuiltInFunctions. Gọi refresh() trên compiler chưa
	// nạp thư viện sẵn có sẽ xóa trắng bảng chuỗi -> nạp trước.
	if (!loadedBuiltIn && state != CompilerState::CT_ERROR) {
		loadBuiltInFunctions();
	}
	if (baseline && baseline->valid &&
	    (parserContext.kotlinCompatEnabled != baseline->kotlinCompat ||
	     !autoImportMatchesBaseline(autoImportMap, *baseline))) {
		invalidateBaseline();
	}
	if (baseline && baseline->valid) {
		rollbackToBaseline();
	} else {
		parserContext.refresh(vm.data);
		freeData(vm.data, parserContext);
		if (mainSource) {
			mainSource->lexerContext.refresh();
			mainSource = nullptr;
		}
		generatedLibraryMap.clear();
		generatedLibraries.clear();
		vm.data.destroy();
		vm.data.mainFunctionId = vm.data.registerFunction(
		    "", nullptr, ".main", nullptr, 0,
		    static_cast<uint32_t>(FunctionFlags::FUNC_IS_STATIC));
		parserContext.functionInfo.push_back(
		    parserContext.functionInfoAllocator.push());
	}
	state = CompilerState::CT_READY;
	loadedMainSource = false;
	shouldRefresh = false;
	activeProgramId = 0;
	invalidateNativeBindingIndex();
	vm.isFatalException = false;
	vm.nativeLimitBuckets.clear();
	vm.nativeMetaEntries.clear();
	vm.nativeMockEntries.clear();
	vm.dryRunCalls.clear();
	vm.terminationReason = TerminationReason::NotStarted;
	vm.terminationErrorCode = ErrorCode::None;
	vm.terminationLimit.reset();
	vm.terminationFunction.reset();
	vm.terminationMessage.clear();
	defaultCancelToken.reset();
	lastCompileTimeMs.reset();
	lastCompileSucceeded = false;
	if (vm.globalVariables) {
		delete[] vm.globalVariables;
		vm.globalVariables = nullptr;
		vm.globalVariablesCapacity = 0;
	}
	if (exceptionMessage) {
		delete[] exceptionMessage;
		exceptionMessage = nullptr;
	}
	lastExceptionInfo = std::nullopt;
	discardProgram();
	AUTOLANG_PROFILE_MARK("Cleanup: Refresh Finished");
}

ACompiler::ACompiler(ACompilerConfig config) {
	// auto startCompiler = std::chrono::high_resolution_clock::now();
	parserContext.kotlinCompatEnabled = config.enableKotlinCompat;
	parserContext.strictMode = config.strictMode;
	parserContext.showWarnings = config.showWarnings;
	parserContext.allowImplicitVarDeclaration = config.allowImplicitVarDeclaration;
	parserContext.outputJsonDiagnostics = config.outputJsonDiagnostics;
	vm.setEnableGC(config.enableGC);
	host.keepAliveAfterRun = config.keepAliveAfterRun;

	Autolang::Libs::stdlib::init(*this);
	Autolang::DefaultClass::init(*this);
	Autolang::DefaultFunction::init(*this);
	Autolang::Libs::time::init(*this);
	// Autolang::Libs::vm::init(*this);

	vm.data.constPool.push_back(DefaultClass::nullObject);
	vm.data.constPool.push_back(DefaultClass::trueObject);
	vm.data.constPool.push_back(DefaultClass::falseObject);

	vm.data.mainFunctionId = vm.data.registerFunction(
	    "", nullptr, ".main", nullptr, 0,
	    static_cast<uint32_t>(FunctionFlags::FUNC_IS_STATIC));
	parserContext.functionInfo.push_back(
	    parserContext.functionInfoAllocator.push());
	parserContext.mainFunctionId = vm.data.mainFunctionId;
	parserContext.gotoFunction(vm.data.mainFunctionId);
	// Autolang::DefaultClass::init(vm.data);
	// Autolang::DefaultFunction::init(vm.data);

	parserContext.init(vm.data);

	// std::cerr << "Init time : "
	//           << std::chrono::duration_cast<std::chrono::milliseconds>(
	//                  std::chrono::high_resolution_clock::now() -
	//                  startCompiler) .count()
	//           << " ms" << '\n';
	state = CompilerState::CT_READY;
	if (config.addStdMath) {
		Autolang::Libs::Math::init(*this);
	}
	// state = CompilerState::CT_READY;
#ifndef NO_INCLUDE_LIBS_FILE
	if (config.addStdFile) {
		Autolang::Libs::file::init(*this);
	}
#endif
#ifndef NO_INCLUDE_LIBS_DATE
	if (config.addStdDate) {
		Autolang::Libs::date::init(*this);
	}
#endif
#ifndef NO_INCLUDE_LIBS_REGEX
	if (config.addStdRegex) {
		Autolang::Libs::regex::init(*this);
	}
#endif
#ifndef NO_INCLUDE_LIBS_JSON
	if (config.addStdJson) {
		Autolang::Libs::json::init(*this);
	}
#endif
#ifndef NO_INCLUDE_LIBS_HTTP
	if (config.addStdHttp) {
		Autolang::Libs::http::init(*this);
	}
#endif
	if (config.addStdBytes) {
		Autolang::Libs::bytes::init(*this);
	}
	standardLibraryCount = builtInLibraries.size();
	for (size_t i = 0; i < standardLibraryCount; ++i) {
		if (builtInLibraries[i]) {
			builtInLibraries[i]->flags |= LibraryFlags::IS_STANDARD_LIB;
		}
	}
	nativeMetadataRegistry.initStandardLibraryDefaults();
	vm.setCancelFlag(defaultCancelToken.raw());
}

ACompiler::~ACompiler() {
	if (aliveState) {
		aliveState->alive.store(false, std::memory_order_release);
		aliveState->compiler = nullptr;
	}
	if (baseline) {
		baseline->undo.active = false;
		baseline->valid = false;
	}
	vm.data.undoLog = nullptr;
	parserContext.undoLog = nullptr;
	if (host.alive) {
		discardProgram();
	}
	auto &context = parserContext;
	auto &compile = vm.data;
	freeData(in_data);
	parserContext.refresh(vm.data);
	if (mainSource) {
		mainSource->lexerContext.refresh();
		mainSource = nullptr;
	}
	vm.data.destroy();
	if (exceptionMessage) {
		delete[] exceptionMessage;
	}
}

void ACompiler::setMaxManagedMemory(size_t limit) {
	vm.setMaxManagedMemory(limit);
}

size_t ACompiler::getMaxManagedMemory() { return vm.getMaxManagedMemory(); }

size_t ACompiler::getCurrentManagedMemory() {
	return vm.getCurrentManagedMemory();
}

void ACompiler::setEnableGC(bool enable) { vm.setEnableGC(enable); }

bool ACompiler::getEnableGC() const { return vm.getEnableGC(); }

void ACompiler::setExecutionTimeoutMs(uint32_t executionTimeoutMs) {
	vm.setExecutionTimeoutMs(executionTimeoutMs);
}

uint32_t ACompiler::getExecutionTimeoutMs() const {
	return vm.getExecutionTimeoutMs();
}

std::string ACompiler::getExecutionReportJson() const {
	return RIJson::executionReportToJson(lastExecutionReport).dump();
}

void ACompiler::setCollectDetailedMetrics(bool enable) {
	vm.setCollectDetailedMetrics(enable);
}

bool ACompiler::getCollectDetailedMetrics() const {
	return vm.getCollectDetailedMetrics();
}

void ACompiler::setNativeCallLimits(const NativeCallLimitConfig &config) {
	vm.nativeCallLimitConfig = config;
}

void ACompiler::setMaxNativeCalls(std::optional<uint64_t> limit) {
	vm.nativeCallLimitConfig.maxNativeCalls = limit;
}

void ACompiler::setNativeFunctionLimit(const std::string &name, uint64_t limit) {
	vm.nativeCallLimitConfig.nativeFunctionLimits[name] = limit;
}

void ACompiler::clearNativeCallLimits() {
	vm.nativeCallLimitConfig.clear();
	vm.nativeLimitBuckets.clear();
}

void ACompiler::bumpCompilerGeneration() noexcept {
	if (aliveState) {
		++aliveState->compilerGeneration;
	}
	invalidateNativeBindingIndex();
}

void ACompiler::bumpLibraryGeneration() noexcept {
	if (aliveState) {
		++aliveState->libraryGeneration;
	}
	invalidateNativeBindingIndex();
}

uint64_t ACompiler::getCompilerGeneration() const noexcept {
	return aliveState ? aliveState->compilerGeneration : 0;
}

uint64_t ACompiler::getLibraryGeneration() const noexcept {
	return aliveState ? aliveState->libraryGeneration : 0;
}

void ACompiler::invalidateNativeBindingIndex() noexcept {
	nativeBindingIndex.valid = false;
	nativeBindingIndex.metaBound = false;
	nativeBindingIndex.boundMetaIds.clear();
	nativeBindingIndex.boundMockIds.clear();
	nativeBindingIndex.boundLimitIds.clear();
}

void ACompiler::clearBoundMockIds() {
	for (FunctionId fid : nativeBindingIndex.boundMockIds) {
		if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
			vm.data.functions[fid]->nativeMockId = UINT32_MAX;
		}
	}
	nativeBindingIndex.boundMockIds.clear();
}

void ACompiler::clearBoundLimitIds() {
	for (FunctionId fid : nativeBindingIndex.boundLimitIds) {
		if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
			vm.data.functions[fid]->nativeLimitId = UINT32_MAX;
		}
	}
	nativeBindingIndex.boundLimitIds.clear();
}

void ACompiler::rebuildNativeBindingIndex() {
	auto &idx = nativeBindingIndex;
	idx.hostNativeIds.clear();
	idx.boundMetaIds.clear();
	idx.boundMockIds.clear();
	idx.boundLimitIds.clear();
	idx.nameToFunctionIds.clear();
	idx.aliasGroups.clear();
	idx.libMetaIdByPath.clear();
	idx.cachedMetaEntries.clear();
	idx.cachedMetaBindings.clear();
	idx.metaBound = false;
	idx.hasAnyMetaEntries = false;

	const auto &fnMetaMap = nativeMetadataRegistry.functionMeta;
	const bool hasFnMeta = !fnMetaMap.empty();

	// Deduplicate library-level default metadata entries once per index build.
	auto getOrCreateLibMetaId = [&](std::string_view libPath) -> uint32_t {
		if (libPath.empty()) return UINT32_MAX;
		std::string libKey(libPath);
		auto cit = idx.libMetaIdByPath.find(libKey);
		if (cit != idx.libMetaIdByPath.end()) return cit->second;
		auto itLib = nativeMetadataRegistry.libraryMeta.find(libKey);
		uint32_t id = UINT32_MAX;
		if (itLib != nativeMetadataRegistry.libraryMeta.end()) {
			id = static_cast<uint32_t>(idx.cachedMetaEntries.size());
			idx.cachedMetaEntries.push_back(itLib->second);
		}
		idx.libMetaIdByPath.emplace(std::move(libKey), id);
		return id;
	};

	HashSet<std::string_view> interestingBareNames;
	if (hasFnMeta) {
		interestingBareNames.reserve(fnMetaMap.size() * 2);
		for (const auto &[k, _] : fnMetaMap) {
			interestingBareNames.insert(k);
			auto dot = k.rfind('.');
			if (dot != std::string::npos && dot + 1 < k.size()) {
				interestingBareNames.insert(std::string_view(k).substr(dot + 1));
			}
		}
	}

	// Track native pointers -> FunctionIds so aliases/wrappers share metadata, mocks, and limits.
	HashMap<ANativeFunctionData *, std::vector<FunctionId>> ptrToFids;
	HashMap<ANativeFunctionData *, uint32_t> ptrToMeta;

	auto addNameKey = [&](const std::string &key, FunctionId fid) {
		if (key.empty()) return;
		auto &vec = idx.nameToFunctionIds[key];
		if (vec.empty() || vec.back() != fid) {
			vec.push_back(fid);
		}
	};

	const size_t nFuncs = vm.data.functions.size();
	std::string fullName, className, rawNativeName, qualifiedName, libQualified, libFuncName;
	for (size_t fid = 0; fid < nFuncs; ++fid) {
		Function *func = vm.data.functions[fid];
		if (!func) continue;
		func->nativeMetaId = UINT32_MAX;
		func->nativeMockId = UINT32_MAX;
		func->nativeLimitId = UINT32_MAX;
		if (!(func->functionFlags & FunctionFlags::FUNC_IS_NATIVE)) continue;

		const FunctionId fId = static_cast<FunctionId>(fid);
		const bool isHost = (func->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE) != 0;
		if (isHost) {
			idx.hostNativeIds.push_back(fId);
		}
		if (func->native) {
			ptrToFids[func->native].push_back(fId);
		}

		std::string_view libPathView =
		    (func->path && func->path[0] != '\0')
		        ? std::string_view(func->path)
		        : (isHost ? std::string_view{} : std::string_view("stdlib"));

		const char *rawFnCStr = vm.data.stringArena.get(func->nameStringOffset);
		std::string_view fullFuncView = rawFnCStr ? std::string_view(rawFnCStr) : std::string_view{};
		std::string_view bareFuncView = fullFuncView;
		auto fDot = fullFuncView.rfind('.');
		if (fDot != std::string_view::npos && fDot + 1 < fullFuncView.size()) {
			bareFuncView = fullFuncView.substr(fDot + 1);
		}
		const char *rawNatCStr = (func->nativeNameStringOffset != 0)
		                             ? vm.data.stringArena.get(func->nativeNameStringOffset)
		                             : nullptr;
		std::string_view rawNatView = rawNatCStr ? std::string_view(rawNatCStr) : std::string_view{};

		// Build name index for fast O(1) lookup of mocks and per-function limits.
		// Only index host functions, non-pure/overridden functions, and explicit symbol names.
		fullName.assign(fullFuncView);
		className.clear();
		if (fid < parserContext.functionInfo.size() &&
		    parserContext.functionInfo[fid] &&
		    parserContext.functionInfo[fid]->clazz) {
			className = parserContext.functionInfo[fid]->clazz->getName(vm.data);
		}
		qualifiedName = (!className.empty() && !fullName.empty() &&
		                 fullName.rfind(className + ".", 0) != 0)
		                    ? (className + "." + fullName)
		                    : fullName;

		addNameKey(fullName, fId);
		if (qualifiedName != fullName) addNameKey(qualifiedName, fId);
		if (!rawNatView.empty()) {
			rawNativeName.assign(rawNatView);
			addNameKey(rawNativeName, fId);
		} else {
			rawNativeName.clear();
		}
		if (!libPathView.empty()) {
			if (!qualifiedName.empty()) {
				libQualified.assign(libPathView);
				libQualified.push_back('.');
				libQualified.append(qualifiedName);
				addNameKey(libQualified, fId);
			}
			if (!fullName.empty() && fullName != qualifiedName) {
				libFuncName.assign(libPathView);
				libFuncName.push_back('.');
				libFuncName.append(fullName);
				addNameKey(libFuncName, fId);
			}
		}

		const bool maybeHasOverride =
		    hasFnMeta &&
		    ((interestingBareNames.count(fullFuncView) > 0) ||
		     (interestingBareNames.count(bareFuncView) > 0) ||
		     (!rawNatView.empty() && interestingBareNames.count(rawNatView) > 0));

		uint32_t metaId = UINT32_MAX;
		if (maybeHasOverride) {
			std::string libPathStr(libPathView);
			auto merged = nativeMetadataRegistry.resolveMerged(
			    qualifiedName, rawNativeName, fullName, libPathStr);
			if (merged.has_value()) {
				if (merged->name.empty()) merged->name = qualifiedName;
				metaId = static_cast<uint32_t>(idx.cachedMetaEntries.size());
				idx.cachedMetaEntries.push_back(std::move(*merged));
			}
		} else {
			metaId = getOrCreateLibMetaId(libPathView);
		}

		if (metaId != UINT32_MAX) {
			idx.cachedMetaBindings.emplace_back(fId, metaId);
			if (func->native) {
				ptrToMeta.emplace(func->native, metaId);
			}
		}
	}

	// Keep only true alias groups (2+ functions sharing ANativeFunctionData*).
	for (auto &[ptr, fids] : ptrToFids) {
		if (fids.size() > 1) {
			auto itMeta = ptrToMeta.find(ptr);
			if (itMeta != ptrToMeta.end()) {
				// Propagate metadata to aliases lacking explicit meta
				for (FunctionId afid : fids) {
					bool found = false;
					for (const auto &[bfid, _] : idx.cachedMetaBindings) {
						if (bfid == afid) { found = true; break; }
					}
					if (!found) {
						idx.cachedMetaBindings.emplace_back(afid, itMeta->second);
					}
				}
			}
			idx.aliasGroups.emplace(ptr, std::move(fids));
		}
	}

	idx.hasAnyMetaEntries = !idx.cachedMetaEntries.empty();
	idx.valid = true;
	idx.programKey = activeProgramId;
	idx.functionsSize = nFuncs;
	idx.metadataVersion = nativeMetadataRegistry.version;
	idx.libraryGeneration = getLibraryGeneration();
	++idx.rebuildCount;
}

std::string ACompiler::bindAndValidateNativeLimits() {
	const auto &limits = vm.nativeCallLimitConfig.nativeFunctionLimits;
	if (limits.empty()) {
		if (!vm.nativeLimitBuckets.empty() || !nativeBindingIndex.boundLimitIds.empty()) {
			clearBoundLimitIds();
			vm.nativeLimitBuckets.clear();
		}
		return "";
	}

	const bool indexFresh =
	    nativeBindingIndex.valid &&
	    nativeBindingIndex.programKey == activeProgramId &&
	    nativeBindingIndex.functionsSize == vm.data.functions.size() &&
	    nativeBindingIndex.metadataVersion == nativeMetadataRegistry.version &&
	    nativeBindingIndex.libraryGeneration == getLibraryGeneration();
	if (!indexFresh) {
		rebuildNativeBindingIndex();
	} else {
		clearBoundLimitIds();
		++nativeBindingIndex.fastHitCount;
	}

	vm.nativeLimitBuckets.clear();
	vm.nativeLimitBuckets.reserve(limits.size());

	// Track which limit keys matched directly or via registered libraries.
	auto knownInRegisteredLibraries = [&](const std::string &key) -> bool {
		for (const auto &lib : builtInLibraries) {
			if (!lib) continue;
			if (lib->nativeFuncMap.find(key) != lib->nativeFuncMap.end()) {
				return true;
			}
		}
		auto dotPos = key.find('.');
		if (dotPos != std::string::npos) {
			std::string clsName = key.substr(0, dotPos);
			std::string memName = key.substr(dotPos + 1);
			auto itCls = vm.data.classMap.find(clsName);
			if (itCls != vm.data.classMap.end() && itCls->second < parserContext.classInfo.size()) {
				auto *cInfo = parserContext.classInfo[itCls->second];
				auto itStr = parserContext.lexerStringMap.find(memName);
				if (cInfo && itStr != parserContext.lexerStringMap.end()) {
					if (cInfo->allFunction.find(itStr->second) != cInfo->allFunction.end()) {
						return true;
					}
					if (cInfo->genericFunctionMap.find(itStr->second) != cInfo->genericFunctionMap.end()) {
						return true;
					}
				}
			}
		}
		return false;
	};

	uint32_t bucketIdx = 0;
	for (const auto &[name, limitVal] : limits) {
		NativeLimitBucket bucket;
		bucket.limit = limitVal;
		bucket.count = 0;
		bucket.canonicalName = name;
		vm.nativeLimitBuckets.push_back(std::move(bucket));

		bool matched = false;
		auto itIds = nativeBindingIndex.nameToFunctionIds.find(name);
		if (itIds != nativeBindingIndex.nameToFunctionIds.end()) {
			matched = true;
			for (FunctionId fid : itIds->second) {
				if (fid >= vm.data.functions.size() || !vm.data.functions[fid]) continue;
				Function *func = vm.data.functions[fid];
				if (func->nativeLimitId == UINT32_MAX) {
					func->nativeLimitId = bucketIdx;
					nativeBindingIndex.boundLimitIds.push_back(fid);
				}
				if (func->native) {
					auto itAlias = nativeBindingIndex.aliasGroups.find(func->native);
					if (itAlias != nativeBindingIndex.aliasGroups.end()) {
						for (FunctionId afid : itAlias->second) {
							if (afid < vm.data.functions.size() && vm.data.functions[afid] &&
							    vm.data.functions[afid]->nativeLimitId == UINT32_MAX) {
								vm.data.functions[afid]->nativeLimitId = bucketIdx;
								nativeBindingIndex.boundLimitIds.push_back(afid);
							}
						}
					}
				}
			}
		}
		if (!matched && !knownInRegisteredLibraries(name)) {
			return "Unknown native function in nativeFunctionLimits: '" + name + "'";
		}
		++bucketIdx;
	}
	return "";
}

CancellationToken ACompiler::createCancellationToken() const {
	return CancellationToken::create();
}

void ACompiler::requestCancel() {
	defaultCancelToken.cancel();
}

void ACompiler::resetCancel() {
	defaultCancelToken.reset();
}

bool ACompiler::isCancelled() const noexcept {
	return defaultCancelToken.isCancelled();
}

static std::string buildSchemaCacheKey(const ApiSchemaOptions &opts,
                                       const CapabilityPolicy &policy,
                                       uint64_t metaVersion,
                                       uint64_t schemaVersion) {
	std::string k;
	k.reserve(128);
	k += std::to_string(schemaVersion) + "|" + std::to_string(metaVersion) + "|";
	k += std::to_string(static_cast<int>(opts.format)) + "|";
	k += (opts.includeBuiltins ? '1' : '0');
	k += (opts.includeStandardLibrary ? '1' : '0');
	k += (opts.includeNativeLibraries ? '1' : '0');
	k += (opts.includeDocumentation ? '1' : '0');
	k += (opts.includePrivate ? '1' : '0');
	k += "|L:";
	for (const auto &l : opts.libraries) { k += l; k += ','; }
	k += "|C:";
	for (const auto &c : opts.classes) { k += c; k += ','; }
	k += "|P:";
	k += (policy.enabled ? '1' : '0');
	k += (policy.strict ? '1' : '0');
	for (const auto &cap : policy.allowedCapabilities) { k += cap; k += ','; }
	return k;
}

std::string ACompiler::exportApiSchema(const ApiSchemaOptions &options) const {
	std::string key = buildSchemaCacheKey(options, vm.capabilityPolicy,
	                                      nativeMetadataRegistry.version,
	                                      schemaCacheVersion);
	auto it = schemaCache.find(key);
	if (it != schemaCache.end() && it->second.version == schemaCacheVersion) {
		return it->second.value;
	}
	std::string out = ApiSchemaExporter::exportSchema(*this, options);
	if (schemaCache.size() >= 16) schemaCache.clear();
	schemaCache[key] = SchemaCacheEntry{schemaCacheVersion, key, out};
	return out;
}

std::string ACompiler::exportApiMarkdown(const ApiSchemaOptions &options) const {
	ApiSchemaOptions opts = options;
	opts.format = ApiSchemaFormat::Markdown;
	std::string key = buildSchemaCacheKey(opts, vm.capabilityPolicy,
	                                      nativeMetadataRegistry.version,
	                                      schemaCacheVersion);
	auto it = schemaCache.find(key);
	if (it != schemaCache.end() && it->second.version == schemaCacheVersion) {
		return it->second.value;
	}
	std::string out = ApiSchemaExporter::exportMarkdown(*this, opts);
	if (schemaCache.size() >= 16) schemaCache.clear();
	schemaCache[key] = SchemaCacheEntry{schemaCacheVersion, key, out};
	return out;
}

std::string ACompiler::exportCompactSchema(const ApiSchemaOptions &options) const {
	ApiSchemaOptions opts = options;
	opts.format = ApiSchemaFormat::Compact;
	std::string key = buildSchemaCacheKey(opts, vm.capabilityPolicy,
	                                      nativeMetadataRegistry.version,
	                                      schemaCacheVersion);
	auto it = schemaCache.find(key);
	if (it != schemaCache.end() && it->second.version == schemaCacheVersion) {
		return it->second.value;
	}
	std::string out = ApiSchemaExporter::exportCompact(*this, opts);
	if (schemaCache.size() >= 16) schemaCache.clear();
	schemaCache[key] = SchemaCacheEntry{schemaCacheVersion, key, out};
	return out;
}

std::vector<Diagnostic> ACompiler::getStructuredDiagnostics() const {
	return StructuredDiagnostics::collect(*this);
}

std::string ACompiler::getStructuredDiagnosticsJson() const {
	return StructuredDiagnostics::collectJson(*this);
}

// =========================================================================
// AI Developer Experience: Execution Trace, Metadata, Capabilities, Mocks, Dry Run
// =========================================================================

void ACompiler::setTraceConfig(const TraceConfig &config) {
	vm.traceConfig = config;
}

void ACompiler::setTraceConfigJson(const std::string &configJson) {
	if (configJson.empty()) return;
	auto j = nlohmann::json::parse(configJson);
	vm.traceConfig = RIJson::parseTraceConfig(j);
}

std::string ACompiler::getExecutionTraceJson() const {
	return RIJson::executionTraceToJson(vm.executionTrace).dump();
}

void ACompiler::clearExecutionTrace() {
	vm.executionTrace.clear();
}

void ACompiler::registerNativeMetadata(const std::string &name,
                                       const NativeFunctionMetadata &meta) {
	nativeMetadataRegistry.registerFunctionMetadata(name, meta);
	invalidateSchemaCache();
}

void ACompiler::registerNativeMetadataJson(const std::string &jsonStr) {
	if (jsonStr.empty()) return;
	auto j = nlohmann::json::parse(jsonStr);
	if (!j.is_object()) return;
	for (auto it = j.begin(); it != j.end(); ++it) {
		if (!it.value().is_object()) continue;
		auto meta = RIJson::parseNativeFunctionMetadata(it.key(), it.value());
		nativeMetadataRegistry.registerFunctionMetadata(it.key(), meta);
	}
	invalidateSchemaCache();
}

void ACompiler::registerLibraryMetadata(const std::string &libraryPath,
                                        const NativeFunctionMetadata &meta) {
	nativeMetadataRegistry.registerLibraryMetadata(libraryPath, meta);
	invalidateSchemaCache();
}

void ACompiler::clearNativeMetadata() {
	nativeMetadataRegistry.clear();
	nativeMetadataRegistry.initStandardLibraryDefaults();
	invalidateNativeBindingIndex();
	invalidateSchemaCache();
}

void ACompiler::setCapabilityPolicy(const CapabilityPolicy &policy) {
	vm.capabilityPolicy = policy;
	invalidateSchemaCache();
}

void ACompiler::setCapabilityPolicyJson(const std::string &jsonStr) {
	if (jsonStr.empty()) return;
	auto j = nlohmann::json::parse(jsonStr);
	vm.capabilityPolicy = RIJson::parseCapabilityPolicy(j);
	invalidateSchemaCache();
}

void ACompiler::allowCapability(const std::string &capability) {
	vm.capabilityPolicy.enabled = true;
	vm.capabilityPolicy.allow(capability);
	invalidateSchemaCache();
}

void ACompiler::clearCapabilityPolicy() {
	vm.capabilityPolicy.clear();
	invalidateSchemaCache();
}

void ACompiler::bindNativeMetadataAndMocks(
    const std::map<std::string, NativeMockEntry> *extraMocks) {
	const auto *mockMap = extraMocks ? extraMocks : &configuredMocks;
	const bool hasMocks = (mockMap && !mockMap->empty());
	const bool needMetadata =
	    vm.capabilityPolicy.enabled || vm.dryRunMode || vm.traceConfig.enabled || hasMocks;

	// Fast clear of previously bound mocks (O(prevMocks), NOT O(3020))
	if (!nativeBindingIndex.boundMockIds.empty()) {
		clearBoundMockIds();
	}
	vm.nativeMockEntries.clear();

	if (!needMetadata) {
		if (!vm.nativeMetaEntries.empty()) {
			vm.nativeMetaEntries.clear();
		}
		return;
	}

	const bool indexFresh =
	    nativeBindingIndex.valid &&
	    nativeBindingIndex.programKey == activeProgramId &&
	    nativeBindingIndex.functionsSize == vm.data.functions.size() &&
	    nativeBindingIndex.metadataVersion == nativeMetadataRegistry.version &&
	    nativeBindingIndex.libraryGeneration == getLibraryGeneration();

	if (!indexFresh) {
		rebuildNativeBindingIndex();
	} else {
		++nativeBindingIndex.fastHitCount;
	}

	// Bind metadata entries once per (program, metadataVersion).
	// Subsequent executions on the same program skip touching all ~3,020 functions!
	if (!nativeBindingIndex.metaBound || vm.nativeMetaEntries.size() != nativeBindingIndex.cachedMetaEntries.size()) {
		vm.nativeMetaEntries = nativeBindingIndex.cachedMetaEntries;
		nativeBindingIndex.boundMetaIds.clear();
		nativeBindingIndex.boundMetaIds.reserve(nativeBindingIndex.cachedMetaBindings.size());
		for (const auto &[fid, metaId] : nativeBindingIndex.cachedMetaBindings) {
			if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
				vm.data.functions[fid]->nativeMetaId = metaId;
				nativeBindingIndex.boundMetaIds.push_back(fid);
			}
		}
		nativeBindingIndex.metaBound = true;
	}

	// Bind mocks in O(numMocks + numAliases) via nameToFunctionIds.
	if (hasMocks) {
		vm.nativeMockEntries.reserve(mockMap->size());
		uint32_t mockIdx = 0;
		for (const auto &[mockKey, entry] : *mockMap) {
			vm.nativeMockEntries.push_back(entry);
			vm.nativeMockEntries.back().resetCursor();
			auto itIds = nativeBindingIndex.nameToFunctionIds.find(mockKey);
			if (itIds != nativeBindingIndex.nameToFunctionIds.end()) {
				for (FunctionId fid : itIds->second) {
					if (fid >= vm.data.functions.size() || !vm.data.functions[fid]) continue;
					Function *func = vm.data.functions[fid];
					if (func->nativeMockId == UINT32_MAX) {
						func->nativeMockId = mockIdx;
						nativeBindingIndex.boundMockIds.push_back(fid);
					}
					if (func->native) {
						auto itAlias = nativeBindingIndex.aliasGroups.find(func->native);
						if (itAlias != nativeBindingIndex.aliasGroups.end()) {
							for (FunctionId afid : itAlias->second) {
								if (afid < vm.data.functions.size() && vm.data.functions[afid] &&
								    vm.data.functions[afid]->nativeMockId == UINT32_MAX) {
									vm.data.functions[afid]->nativeMockId = mockIdx;
									nativeBindingIndex.boundMockIds.push_back(afid);
								}
							}
						}
					}
				}
			}
			++mockIdx;
		}
	}
}

void ACompiler::storeAnalysisSnapshot(const std::shared_ptr<AnalysisSnapshot> &snap) {
	if (!snap) return;
	snap->id = nextAnalysisId++;
	lastAnalysis = snap;
	analyses[snap->id] = snap;
	while (analyses.size() > kMaxRetainedAnalyses) {
		auto oldest = analyses.begin();
		if (oldest->second == lastAnalysis) {
			++oldest;
			if (oldest == analyses.end()) break;
		}
		if (oldest->second) oldest->second->dispose();
		analyses.erase(oldest);
	}
}

std::shared_ptr<AnalysisSnapshot> ACompiler::resolveAnalysis(uint64_t analysisId) const {
	if (analysisId == 0) {
		return (lastAnalysis && !lastAnalysis->disposed) ? lastAnalysis : nullptr;
	}
	auto it = analyses.find(analysisId);
	if (it != analyses.end() && it->second && !it->second->disposed) {
		return it->second;
	}
	return nullptr;
}

void ACompiler::disposeAnalysis(uint64_t analysisId) {
	if (analysisId == 0) {
		if (lastAnalysis) {
			analyses.erase(lastAnalysis->id);
			lastAnalysis->dispose();
			lastAnalysis.reset();
		}
		return;
	}
	auto it = analyses.find(analysisId);
	if (it != analyses.end()) {
		if (it->second == lastAnalysis) lastAnalysis.reset();
		if (it->second) it->second->dispose();
		analyses.erase(it);
	}
}

DependencyReport ACompiler::getDependencies(uint64_t analysisId) const {
	auto snap = resolveAnalysis(analysisId);
	if (!snap) {
		DependencyReport empty;
		empty.complete = false;
		return empty;
	}
	return ScriptAnalysis::computeDependencies(*snap);
}

std::string ACompiler::getDependenciesJson(uint64_t analysisId) const {
	return ScriptAnalysis::dependencyReportToJson(getDependencies(analysisId)).dump();
}

std::string ACompiler::analyzeDependenciesJson(const std::string &filePath,
                                               const std::string &code) {
	auto snap = analyze(filePath, code);
	return snap ? getDependenciesJson(snap->id)
	            : ScriptAnalysis::dependencyReportToJson(DependencyReport{}).dump();
}

CapabilityManifest ACompiler::getRequiredCapabilities(uint64_t analysisId) const {
	auto snap = resolveAnalysis(analysisId);
	if (!snap) {
		CapabilityManifest empty;
		empty.complete = false;
		return empty;
	}
	return ScriptAnalysis::computeCapabilities(*snap, nativeMetadataRegistry);
}

std::string ACompiler::getRequiredCapabilitiesJson(uint64_t analysisId) const {
	return ScriptAnalysis::capabilityManifestToJson(getRequiredCapabilities(analysisId)).dump();
}

SideEffectReport ACompiler::getSideEffects(uint64_t analysisId) const {
	auto snap = resolveAnalysis(analysisId);
	if (!snap) {
		SideEffectReport empty;
		empty.complete = false;
		empty.hasUnknownEffects = true;
		return empty;
	}
	return ScriptAnalysis::computeSideEffects(*snap, nativeMetadataRegistry);
}

std::string ACompiler::getSideEffectsJson(uint64_t analysisId) const {
	return ScriptAnalysis::sideEffectReportToJson(getSideEffects(analysisId)).dump();
}

void ACompiler::setNativeMockJson(const std::string &name, const std::string &valueJson) {
	NativeMockEntry entry;
	entry.kind = MockKind::JsonValue;
	entry.jsonValue = valueJson;
	configuredMocks[name] = std::move(entry);
}

void ACompiler::setNativeMockSequenceJson(const std::string &name,
                                          const std::vector<std::string> &valuesJson) {
	NativeMockEntry entry;
	entry.kind = MockKind::Sequence;
	entry.sequenceJson = valuesJson;
	configuredMocks[name] = std::move(entry);
}

void ACompiler::setNativeMockNull(const std::string &name) {
	NativeMockEntry entry;
	entry.kind = MockKind::Null;
	entry.jsonValue = "null";
	configuredMocks[name] = std::move(entry);
}

void ACompiler::setNativeMockVoid(const std::string &name) {
	NativeMockEntry entry;
	entry.kind = MockKind::Void;
	configuredMocks[name] = std::move(entry);
}

void ACompiler::setNativeMockError(const std::string &name, const std::string &message) {
	NativeMockEntry entry;
	entry.kind = MockKind::Error;
	entry.errorMessage = message;
	configuredMocks[name] = std::move(entry);
}

void ACompiler::setNativeMockCallback(const std::string &name, ANativeLambdaFunction cb) {
	NativeMockEntry entry;
	entry.kind = MockKind::Callback;
	entry.callback = std::move(cb);
	configuredMocks[name] = std::move(entry);
}

void ACompiler::clearNativeMocks() {
	configuredMocks.clear();
	vm.nativeMockEntries.clear();
}

DryRunReport ACompiler::dryRun(const std::string &filePath, const std::string &code,
                               const DryRunOptions &options) {
	requireIdle("dryRun");

	// Save & restore execution-scoped state unconditionally (exception/timeout/cancel safe)
	struct DryRunGuard {
		ACompiler &self;
		bool prevDryRunMode;
		bool prevDryRunStrict;
		TraceConfig prevTraceConfig;
		std::map<std::string, NativeMockEntry> prevMocks;
		DryRunGuard(ACompiler &s, const DryRunOptions &opts)
		    : self(s),
		      prevDryRunMode(s.vm.dryRunMode),
		      prevDryRunStrict(s.vm.dryRunStrict),
		      prevTraceConfig(s.vm.traceConfig),
		      prevMocks(s.configuredMocks) {
			self.vm.dryRunMode = true;
			self.vm.dryRunStrict = opts.strict;
			if (opts.includeTrace && !self.vm.traceConfig.enabled) {
				self.vm.traceConfig.enabled = true;
			}
			for (const auto &[k, v] : opts.mocks) {
				self.configuredMocks[k] = v;
			}
		}
		~DryRunGuard() {
			self.vm.dryRunMode = prevDryRunMode;
			self.vm.dryRunStrict = prevDryRunStrict;
			self.vm.traceConfig = prevTraceConfig;
			self.configuredMocks = std::move(prevMocks);
			self.vm.nativeMockEntries.clear();
		}
	};

	DryRunReport report;
	report.mode = "dry_run";
	report.simulated = true;
	{
		DryRunGuard guard(*this, options);
		report.success = compileAndRun(filePath.c_str(), code.c_str());
		report.calls = vm.dryRunCalls;
		report.executionReportJson = getExecutionReportJson();
		report.executionTraceJson = options.includeTrace ? getExecutionTraceJson() : "{}";
		report.diagnosticsJson = getStructuredDiagnosticsJson();
	}
	return report;
}

std::string ACompiler::dryRunJson(const std::string &filePath, const std::string &code,
                                  const std::string &optionsJson) {
	DryRunOptions opts;
	if (!optionsJson.empty()) {
		opts = RIJson::parseDryRunOptions(nlohmann::json::parse(optionsJson));
	}
	return RIJson::dryRunReportToJsonString(dryRun(filePath, code, opts));
}

bool ACompiler::isAvailableClass(const std::string &name) const {
	if (name.empty()) {
		return false;
	}
	return isMapExist(vm.data.classMap, name) || isMapExist(parserContext.classAliasMap, name);
}

bool ACompiler::isAvailableType(const std::string &name) const {
	if (name.empty()) {
		return false;
	}

	std::string_view typeName = name;
	if (typeName.back() == '?') {
		typeName.remove_suffix(1);
	}
	auto genPos = typeName.find('<');
	if (genPos != std::string_view::npos) {
		typeName = typeName.substr(0, genPos);
	}
	auto arrPos = typeName.find('[');
	if (arrPos != std::string_view::npos) {
		typeName = typeName.substr(0, arrPos);
	}
	if (typeName.empty()) {
		return false;
	}

	std::string baseName(typeName);
	if (isAvailableClass(baseName)) {
		return true;
	}

	auto itStr = parserContext.lexerStringMap.find(typeName);
	return itStr != parserContext.lexerStringMap.end() &&
	       isMapExist(parserContext.typealiasMap, itStr->second);
}

bool ACompiler::isAvailableFunction(const std::string &name) const {
	if (name.empty()) {
		return false;
	}

	auto it = vm.data.funcMap.find(name);
	if (it != vm.data.funcMap.end() && !it->second.empty()) {
		return true;
	}

	auto itStr = parserContext.lexerStringMap.find(name);
	if (itStr != parserContext.lexerStringMap.end()) {
		LexerStringId id = itStr->second;
		auto itG = parserContext.globalFunction.find(id);
		if (itG != parserContext.globalFunction.end() && !itG->second.empty()) {
			return true;
		}
		auto itGen = parserContext.genericFunctionMap.find(id);
		if (itGen != parserContext.genericFunctionMap.end() && !itGen->second.empty()) {
			return true;
		}
	}

	for (const auto &lib : builtInLibraries) {
		if (lib && isMapExist(lib->nativeFuncMap, name)) {
			return true;
		}
	}

	return false;
}

bool ACompiler::isAvailableGlobalVariable(const std::string &name) const {
	if (name.empty() || parserContext.mainFunctionId >= parserContext.functionInfo.size()) {
		return false;
	}

	auto itStr = parserContext.lexerStringMap.find(name);
	if (itStr == parserContext.lexerStringMap.end()) {
		return false;
	}

	auto mainInfo = parserContext.functionInfo[parserContext.mainFunctionId];
	if (!mainInfo || mainInfo->scopes.scopes.empty()) {
		return false;
	}

	const auto &fileScope = mainInfo->scopes.scopes.front();
	auto it = fileScope.find(itStr->second);
	return it != fileScope.end() && it->second && it->second->isGlobal;
}


// =========================================================================
// AI Reflection & Incremental Lexer API
// =========================================================================

static std::optional<ClassId> findTargetClassId(const ACompiler &compiler, const std::string &rawTypeName) {
	if (rawTypeName.empty()) return std::nullopt;
	std::string_view typeName = rawTypeName;
	if (typeName.back() == '?') {
		typeName.remove_suffix(1);
	}
	const auto &context = compiler.parserContext;
	auto itExactClass = compiler.vm.data.classMap.find(std::string(typeName));
	if (itExactClass != compiler.vm.data.classMap.end()) {
		return itExactClass->second;
	}
	auto itExactString = context.lexerStringMap.find(typeName);
	if (itExactString != context.lexerStringMap.end()) {
		auto itExactDefault = context.defaultClassMap.find(itExactString->second);
		if (itExactDefault != context.defaultClassMap.end()) {
			return itExactDefault->second;
		}
		auto itExactAlias = context.typealiasMap.find(itExactString->second);
		if (itExactAlias != context.typealiasMap.end() &&
		    itExactAlias->second && itExactAlias->second->classDeclaration &&
		    itExactAlias->second->classDeclaration->classId) {
			return *itExactAlias->second->classDeclaration->classId;
		}
	}
	auto itExactAliasMap = context.classAliasMap.find(typeName);
	if (itExactAliasMap != context.classAliasMap.end()) {
		return itExactAliasMap->second;
	}

	auto genPos = typeName.find('<');
	if (genPos != std::string_view::npos) {
		typeName = typeName.substr(0, genPos);
	}
	auto arrPos = typeName.find('[');
	if (arrPos != std::string_view::npos) {
		typeName = typeName.substr(0, arrPos);
	}
	if (typeName.empty()) return std::nullopt;

	// Tra cứu bảng chuỗi của parserContext
	auto itStr = context.lexerStringMap.find(typeName);
	if (itStr != context.lexerStringMap.end()) {
		LexerStringId id = itStr->second;
		auto itDefault = context.defaultClassMap.find(id);
		if (itDefault != context.defaultClassMap.end()) {
			return itDefault->second;
		}

		auto itAlias = context.typealiasMap.find(id);
		if (itAlias != context.typealiasMap.end() && itAlias->second && itAlias->second->classDeclaration) {
			if (itAlias->second->classDeclaration->classId) {
				return *(itAlias->second->classDeclaration->classId);
			}
		}
	}

	auto itAliasMap = context.classAliasMap.find(typeName);
	if (itAliasMap != context.classAliasMap.end()) {
		return itAliasMap->second;
	}

	auto it = compiler.vm.data.classMap.find(std::string(typeName));
	if (it != compiler.vm.data.classMap.end()) {
		return it->second;
	}

	return std::nullopt;
}

// 1. Phân giải thành viên lớp & kiểu dữ liệu
uint32_t ACompiler::getTypeCount() const {
	return static_cast<uint32_t>(vm.data.classes.size());
}

uint32_t ACompiler::getTypeIdAt(uint32_t index) const {
	if (index >= vm.data.classes.size() || !vm.data.classes[index]) {
		return UINT32_MAX;
	}
	return static_cast<uint32_t>(vm.data.classes[index]->id);
}

const char *ACompiler::getTypeNameById(uint32_t type_id) const {
	if (type_id >= vm.data.classes.size() || !vm.data.classes[type_id]) {
		return "";
	}
	return vm.data.stringArena.get(
	    vm.data.classes[type_id]->nameStringOffset);
}

uint32_t ACompiler::getTypeId(const std::string &type_name) const {
	if (type_name.empty()) {
		return UINT32_MAX;
	}
	auto classIdOpt = findTargetClassId(*this, type_name);
	if (!classIdOpt) {
		return UINT32_MAX;
	}
	ClassId cid = *classIdOpt;
	if (cid < vm.data.classes.size() && vm.data.classes[cid]) {
		return static_cast<uint32_t>(cid);
	}
	return UINT32_MAX;
}

uint32_t ACompiler::getMemberIdByType(uint32_t type_id, const std::string &member_name) const {
	if (type_id == UINT32_MAX || member_name.empty() || type_id >= vm.data.classes.size() || !vm.data.classes[type_id]) {
		return UINT32_MAX;
	}

	auto itStr = parserContext.lexerStringMap.find(member_name);
	if (itStr == parserContext.lexerStringMap.end()) {
		return UINT32_MAX;
	}
	return getMemberIdByTypeId(type_id, itStr->second);
}

uint32_t ACompiler::getMemberIdByTypeId(uint32_t type_id,
                                        LexerStringId name_id) const {
	if (type_id == UINT32_MAX || type_id >= vm.data.classes.size() ||
	    !vm.data.classes[type_id] || name_id >= parserContext.lexerString.size()) {
		return UINT32_MAX;
	}

	ClassId traceClassId = static_cast<ClassId>(type_id);
	SmallVector<ClassId, 8> visitedClasses;
	while (traceClassId < vm.data.classes.size() && vm.data.classes[traceClassId]) {
		if (std::find(visitedClasses.begin(), visitedClasses.end(), traceClassId) !=
		    visitedClasses.end()) {
			break;
		}
		visitedClasses.push_back(traceClassId);
		// 1. Kiểm tra parserContext.classInfo
		if (traceClassId < parserContext.classInfo.size() && parserContext.classInfo[traceClassId]) {
			ClassInfo *cInfo = parserContext.classInfo[traceClassId];
			auto itFunc = cInfo->allFunction.find(name_id);
			if (itFunc != cInfo->allFunction.end() && !itFunc->second.empty()) {
				return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
			}
			auto itGenFunc = cInfo->genericFunctionMap.find(name_id);
			if (itGenFunc != cInfo->genericFunctionMap.end() && !itGenFunc->second.empty()) {
				return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
			}
			auto itStat = cInfo->staticMember.find(name_id);
			if (itStat != cInfo->staticMember.end() && itStat->second) {
				return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
			}
			auto itMem = cInfo->memberMap.find(name_id);
			if (itMem != cInfo->memberMap.end()) {
				return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
			}
		}

		// 2. Tra cứu qua cấu trúc AClass của VM
		AClass *clazz = vm.data.classes[traceClassId];
		auto itFunc = clazz->funcMap.find(parserContext.lexerString[name_id]);
		if (itFunc != clazz->funcMap.end() && !itFunc->second.empty()) {
			return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
		}
		auto itMem = clazz->memberMap.find(parserContext.lexerString[name_id]);
		if (itMem != clazz->memberMap.end()) {
			return static_cast<uint32_t>((traceClassId << 16) | (name_id & 0xFFFF));
		}

		if (clazz->parentId == 0 || clazz->parentId == traceClassId || clazz->parentId >= vm.data.classes.size()) {
			break;
		}
		traceClassId = clazz->parentId;
	}

	return UINT32_MAX;
}

uint32_t ACompiler::getMemberIdAt(uint32_t type_id, uint32_t index) const {
	if (type_id == UINT32_MAX || type_id >= vm.data.classes.size() ||
	    !vm.data.classes[type_id]) {
		return UINT32_MAX;
	}

	for (LexerStringId name_id = 0;
	     name_id < parserContext.lexerString.size(); ++name_id) {
		uint32_t member_id = getMemberIdByTypeId(type_id, name_id);
		if (member_id == UINT32_MAX) {
			continue;
		}
		std::string_view name = parserContext.lexerString[name_id];
		if (!name.empty() && name.front() == '.' && isMemberMethod(member_id)) {
			continue;
		}
		if (index == 0) {
			return member_id;
		}
		--index;
	}
	return UINT32_MAX;
}

uint32_t ACompiler::getMemberId(const std::string &target_type, const std::string &member_name) const {
	if (target_type.empty() || member_name.empty()) {
		return UINT32_MAX;
	}
	uint32_t typeId = getTypeId(target_type);
	if (typeId == UINT32_MAX) {
		return UINT32_MAX;
	}
	return getMemberIdByType(typeId, member_name);
}

bool ACompiler::isAvailableMember(const std::string &target_type, const std::string &member_name) const {
	return getMemberId(target_type, member_name) != UINT32_MAX;
}

bool ACompiler::isMemberMethod(uint32_t member_id) const {
	if (member_id == UINT32_MAX) return false;
	ClassId classId = static_cast<ClassId>((member_id >> 16) & 0xFFFF);
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);

	if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
		auto cInfo = parserContext.classInfo[classId];
		auto it = cInfo->allFunction.find(nameId);
		if (it != cInfo->allFunction.end() && !it->second.empty()) {
			return true;
		}
		auto itGen = cInfo->genericFunctionMap.find(nameId);
		if (itGen != cInfo->genericFunctionMap.end() && !itGen->second.empty()) {
			return true;
		}
	}

	if (classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
		auto it = vm.data.classes[classId]->funcMap.find(parserContext.lexerString[nameId]);
		if (it != vm.data.classes[classId]->funcMap.end() && !it->second.empty()) {
			return true;
		}
	}

	return false;
}

bool ACompiler::isMemberStatic(uint32_t member_id) const {
	if (member_id == UINT32_MAX) return false;
	ClassId classId = static_cast<ClassId>((member_id >> 16) & 0xFFFF);
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);

	if (isMemberMethod(member_id)) {
		FunctionId fid = 0;
		bool foundFid = false;
		if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
			auto it = parserContext.classInfo[classId]->allFunction.find(nameId);
			if (it != parserContext.classInfo[classId]->allFunction.end() && !it->second.empty()) {
				fid = it->second.front();
				foundFid = true;
			}
		}
		if (!foundFid && classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
			auto it = vm.data.classes[classId]->funcMap.find(parserContext.lexerString[nameId]);
			if (it != vm.data.classes[classId]->funcMap.end() && !it->second.empty()) {
				fid = it->second.front();
				foundFid = true;
			}
		}
		if (foundFid && fid < vm.data.functions.size() && vm.data.functions[fid]) {
			return (vm.data.functions[fid]->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0;
		}
		return false;
	}

	if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
		auto it = parserContext.classInfo[classId]->staticMember.find(nameId);
		if (it != parserContext.classInfo[classId]->staticMember.end() && it->second) {
			return true;
		}
	}

	return false;
}

bool ACompiler::isMemberTrailingClosure(uint32_t member_id) const {
	if (member_id == UINT32_MAX || !isMemberMethod(member_id)) {
		return false;
	}
	ClassId classId = static_cast<ClassId>((member_id >> 16) & 0xFFFF);
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);

	// 1. Kiểm tra parserContext.classInfo
	if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
		auto cInfo = parserContext.classInfo[classId];
		auto it = cInfo->allFunction.find(nameId);
		if (it != cInfo->allFunction.end()) {
			for (FunctionId fid : it->second) {
				if (isFunctionTrailingClosure(static_cast<uint32_t>(fid))) {
					return true;
				}
			}
		}
		auto itGen = cInfo->genericFunctionMap.find(nameId);
		if (itGen != cInfo->genericFunctionMap.end()) {
			for (auto node : itGen->second) {
				if (node && node->parameter && !node->parameter->parameters.empty()) {
					auto lastParam = node->parameter->parameters.back();
					if (lastParam && lastParam->classDeclaration) {
						auto cd = lastParam->classDeclaration;
						if (cd->isFunction ||
						    (cd->classId && *cd->classId == DefaultClass::functionClassId) ||
						    cd->baseClassLexerStringId == lexerIdFunction) {
							return true;
						}
					}
				}
			}
		}
	}

	// 2. Tra cứu qua cấu trúc AClass của VM
	if (classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
		auto it = vm.data.classes[classId]->funcMap.find(parserContext.lexerString[nameId]);
		if (it != vm.data.classes[classId]->funcMap.end()) {
			for (FunctionId fid : it->second) {
				if (isFunctionTrailingClosure(static_cast<uint32_t>(fid))) {
					return true;
				}
			}
		}
	}

	return false;
}

const char *ACompiler::getMemberReturnType(uint32_t member_id) const {
	if (member_id == UINT32_MAX) return "";
	ClassId classId = static_cast<ClassId>((member_id >> 16) & 0xFFFF);
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);

	if (isMemberMethod(member_id)) {
		FunctionId fid = 0;
		bool foundFid = false;
		if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
			auto it = parserContext.classInfo[classId]->allFunction.find(nameId);
			if (it != parserContext.classInfo[classId]->allFunction.end() && !it->second.empty()) {
				fid = it->second.front();
				foundFid = true;
			}
		}
		if (!foundFid && classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
			auto it = vm.data.classes[classId]->funcMap.find(parserContext.lexerString[nameId]);
			if (it != vm.data.classes[classId]->funcMap.end() && !it->second.empty()) {
				fid = it->second.front();
				foundFid = true;
			}
		}
		if (foundFid) {
			if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
				Function *fn = vm.data.functions[fid];
				if (fn->returnId != DefaultClass::nullClassId &&
				    fn->returnId < vm.data.classes.size() && vm.data.classes[fn->returnId]) {
					return vm.data.stringArena.get(vm.data.classes[fn->returnId]->nameStringOffset);
				}
			}
			if (fid < parserContext.functionInfo.size() && parserContext.functionInfo[fid] && parserContext.functionInfo[fid]->returnClass) {
				auto retClass = parserContext.functionInfo[fid]->returnClass;
				if (retClass->classId && *retClass->classId < vm.data.classes.size() &&
				    vm.data.classes[*retClass->classId] && !retClass->nullable && retClass->inputClassId.empty()) {
					return vm.data.stringArena.get(vm.data.classes[*retClass->classId]->nameStringOffset);
				}
				std::string name = retClass->getName(
				    const_cast<CompiledProgram &>(vm.data),
				    const_cast<ParserContext &>(parserContext));
				return const_cast<ParserContext &>(parserContext).stringArena.allocate(name);
			}
			return "Void";
		}
		return "";
	}

	if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
		auto cInfo = parserContext.classInfo[classId];
		auto itStat = cInfo->staticMember.find(nameId);
		if (itStat != cInfo->staticMember.end() && itStat->second) {
			DeclarationNode *decl = itStat->second;
			if (decl->classDeclaration) {
				auto declClass = decl->classDeclaration;
				if (declClass->classId && *declClass->classId < vm.data.classes.size() &&
				    vm.data.classes[*declClass->classId] && !declClass->nullable && declClass->inputClassId.empty()) {
					return vm.data.stringArena.get(vm.data.classes[*declClass->classId]->nameStringOffset);
				}
				std::string name = declClass->getName(
				    const_cast<CompiledProgram &>(vm.data),
				    const_cast<ParserContext &>(parserContext));
				return const_cast<ParserContext &>(parserContext).stringArena.allocate(name);
			} else if (decl->classId < vm.data.classes.size() && vm.data.classes[decl->classId]) {
				return vm.data.stringArena.get(vm.data.classes[decl->classId]->nameStringOffset);
			}
		}
		auto itMem = cInfo->memberMap.find(nameId);
		if (itMem != cInfo->memberMap.end()) {
			MemberOffset off = itMem->second;
			if (off < cInfo->member.size() && cInfo->member[off]) {
				DeclarationNode *decl = cInfo->member[off];
				if (decl->classDeclaration) {
					auto declClass = decl->classDeclaration;
					if (declClass->classId && *declClass->classId < vm.data.classes.size() &&
					    vm.data.classes[*declClass->classId] && !declClass->nullable && declClass->inputClassId.empty()) {
						return vm.data.stringArena.get(vm.data.classes[*declClass->classId]->nameStringOffset);
					}
					std::string name = declClass->getName(
					    const_cast<CompiledProgram &>(vm.data),
					    const_cast<ParserContext &>(parserContext));
					return const_cast<ParserContext &>(parserContext).stringArena.allocate(name);
				} else if (decl->classId < vm.data.classes.size() && vm.data.classes[decl->classId]) {
					return vm.data.stringArena.get(vm.data.classes[decl->classId]->nameStringOffset);
				}
			}
		}
	}

	if (classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
		auto clazz = vm.data.classes[classId];
		auto itMem = clazz->memberMap.find(parserContext.lexerString[nameId]);
		if (itMem != clazz->memberMap.end()) {
			MemberOffset off = itMem->second;
			if (clazz->memberIdOffset + off < vm.data.allMemberId.size()) {
				ClassId typeId = vm.data.allMemberId[clazz->memberIdOffset + off];
				if (typeId < vm.data.classes.size() && vm.data.classes[typeId]) {
					return vm.data.stringArena.get(vm.data.classes[typeId]->nameStringOffset);
				}
			}
		}
	}

	return "";
}

const char *ACompiler::getMemberNameById(uint32_t member_id) const {
	if (member_id == UINT32_MAX) {
		return "";
	}
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);
	if (nameId < parserContext.lexerString.size()) {
		return parserContext.lexerString[nameId].data();
	}
	return "";
}

uint32_t ACompiler::getMemberCountByType(uint32_t type_id) const {
	if (type_id == UINT32_MAX || type_id >= vm.data.classes.size() || !vm.data.classes[type_id]) {
		return 0;
	}

	ankerl::unordered_dense::set<std::string_view> seen;
	ClassId traceClassId = static_cast<ClassId>(type_id);
	SmallVector<ClassId, 8> visitedClasses;
	while (traceClassId < vm.data.classes.size() && vm.data.classes[traceClassId]) {
		if (std::find(visitedClasses.begin(), visitedClasses.end(), traceClassId) !=
		    visitedClasses.end()) {
			break;
		}
		visitedClasses.push_back(traceClassId);
		AClass *clazz = vm.data.classes[traceClassId];

		// 1. parserContext.classInfo
		if (traceClassId < parserContext.classInfo.size() && parserContext.classInfo[traceClassId]) {
			ClassInfo *cInfo = parserContext.classInfo[traceClassId];
			for (const auto &pair : cInfo->memberMap) {
				if (pair.first < parserContext.lexerString.size()) {
					seen.insert(parserContext.lexerString[pair.first]);
				}
			}
			for (const auto &pair : cInfo->staticMember) {
				if (pair.first < parserContext.lexerString.size()) {
					seen.insert(parserContext.lexerString[pair.first]);
				}
			}
			for (const auto &pair : cInfo->allFunction) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string_view name = parserContext.lexerString[pair.first];
					if (!name.empty() && name[0] != '.') {
						seen.insert(name);
					}
				}
			}
			for (const auto &pair : cInfo->genericFunctionMap) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string_view name = parserContext.lexerString[pair.first];
					if (!name.empty() && name[0] != '.') {
						seen.insert(name);
					}
				}
			}
		}

		// 2. clazz của VM
		for (const auto &pair : clazz->memberMap) {
			seen.insert(pair.first);
		}
		for (const auto &pair : clazz->funcMap) {
			std::string_view name = pair.first;
			if (!name.empty() && name[0] != '.') {
				seen.insert(name);
			}
		}

		if (clazz->parentId == 0 || clazz->parentId == traceClassId || clazz->parentId >= vm.data.classes.size()) {
			break;
		}
		traceClassId = clazz->parentId;
	}
	return static_cast<uint32_t>(seen.size());
}

int ACompiler::getMemberParamCount(uint32_t member_id) const {
	if (member_id == UINT32_MAX || !isMemberMethod(member_id)) {
		return -1;
	}
	ClassId classId = static_cast<ClassId>((member_id >> 16) & 0xFFFF);
	LexerStringId nameId = static_cast<LexerStringId>(member_id & 0xFFFF);

	FunctionId fid = 0;
	bool foundFid = false;
	if (classId < parserContext.classInfo.size() && parserContext.classInfo[classId]) {
		auto it = parserContext.classInfo[classId]->allFunction.find(nameId);
		if (it != parserContext.classInfo[classId]->allFunction.end() && !it->second.empty()) {
			fid = it->second.front();
			foundFid = true;
		}
	}
	if (!foundFid && classId < vm.data.classes.size() && vm.data.classes[classId] && nameId < parserContext.lexerString.size()) {
		auto it = vm.data.classes[classId]->funcMap.find(parserContext.lexerString[nameId]);
		if (it != vm.data.classes[classId]->funcMap.end() && !it->second.empty()) {
			fid = it->second.front();
			foundFid = true;
		}
	}

	if (!foundFid) {
		return -1;
	}

	Function *fn = (fid < vm.data.functions.size()) ? vm.data.functions[fid] : nullptr;
	FunctionInfo *fInfo = (fid < parserContext.functionInfo.size()) ? parserContext.functionInfo[fid] : nullptr;
	bool isStatic = fn ? ((fn->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0) : false;

	if (isStatic) {
		return fn ? static_cast<int>(fn->argSize) : (fInfo && fInfo->parameter ? static_cast<int>(fInfo->parameter->parameters.size()) : 0);
	} else {
		return fn ? (fn->argSize > 0 ? static_cast<int>(fn->argSize - 1) : 0) : (fInfo && fInfo->parameter && !fInfo->parameter->parameters.empty() ? static_cast<int>(fInfo->parameter->parameters.size() - 1) : 0);
	}
}

std::vector<std::string> ACompiler::getMembersForType(const std::string &target_type) const {
	std::vector<std::string> result;
	if (target_type.empty()) return result;

	auto classIdOpt = findTargetClassId(*this, target_type);
	if (!classIdOpt) return result;

	ankerl::unordered_dense::set<std::string> seen;
	ClassId traceClassId = *classIdOpt;
	SmallVector<ClassId, 8> visitedClasses;
	while (traceClassId < vm.data.classes.size() && vm.data.classes[traceClassId]) {
		if (std::find(visitedClasses.begin(), visitedClasses.end(), traceClassId) !=
		    visitedClasses.end()) {
			break;
		}
		visitedClasses.push_back(traceClassId);
		AClass *clazz = vm.data.classes[traceClassId];

		// 1. parserContext.classInfo
		if (traceClassId < parserContext.classInfo.size() && parserContext.classInfo[traceClassId]) {
			ClassInfo *cInfo = parserContext.classInfo[traceClassId];
			for (const auto &pair : cInfo->memberMap) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string name(parserContext.lexerString[pair.first]);
					if (seen.insert(name).second) {
						result.push_back(name);
					}
				}
			}
			for (const auto &pair : cInfo->staticMember) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string name(parserContext.lexerString[pair.first]);
					if (seen.insert(name).second) {
						result.push_back(name);
					}
				}
			}
			for (const auto &pair : cInfo->allFunction) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string name(parserContext.lexerString[pair.first]);
					if (!name.empty() && name[0] != '.' && seen.insert(name).second) {
						result.push_back(name);
					}
				}
			}
			for (const auto &pair : cInfo->genericFunctionMap) {
				if (pair.first < parserContext.lexerString.size()) {
					std::string name(parserContext.lexerString[pair.first]);
					if (!name.empty() && name[0] != '.' && seen.insert(name).second) {
						result.push_back(name);
					}
				}
			}
		}

		// 2. clazz của VM
		for (const auto &pair : clazz->memberMap) {
			std::string name(pair.first);
			if (seen.insert(name).second) {
				result.push_back(name);
			}
		}
		for (const auto &pair : clazz->funcMap) {
			std::string name(pair.first);
			if (!name.empty() && name[0] != '.' && seen.insert(name).second) {
				result.push_back(name);
			}
		}

		if (clazz->parentId == 0 || clazz->parentId == traceClassId || clazz->parentId >= vm.data.classes.size()) {
			break;
		}
		traceClassId = clazz->parentId;
	}
	return result;
}

// 2. Thuộc tính biến toàn cục & chữ ký hàm
uint32_t ACompiler::getGlobalVariableId(const std::string &var_name) const {
	if (var_name.empty() || parserContext.mainFunctionId >= parserContext.functionInfo.size()) {
		return UINT32_MAX;
	}

	auto itStr = parserContext.lexerStringMap.find(var_name);
	if (itStr == parserContext.lexerStringMap.end()) {
		return UINT32_MAX;
	}

	auto mainInfo = parserContext.functionInfo[parserContext.mainFunctionId];
	if (!mainInfo || mainInfo->scopes.scopes.empty()) {
		return UINT32_MAX;
	}

	const auto &fileScope = mainInfo->scopes.scopes.front();
	auto it = fileScope.find(itStr->second);
	if (it == fileScope.end() || !it->second || !it->second->isGlobal) {
		return UINT32_MAX;
	}

	return static_cast<uint32_t>(itStr->second);
}

bool ACompiler::isGlobalVariableConst(uint32_t var_id) const {
	if (var_id == UINT32_MAX || parserContext.mainFunctionId >= parserContext.functionInfo.size()) {
		return false;
	}

	auto mainInfo = parserContext.functionInfo[parserContext.mainFunctionId];
	if (!mainInfo || mainInfo->scopes.scopes.empty()) {
		return false;
	}

	const auto &fileScope = mainInfo->scopes.scopes.front();
	auto it = fileScope.find(static_cast<LexerStringId>(var_id));
	if (it != fileScope.end() && it->second && it->second->isGlobal) {
		return it->second->isVal;
	}
	return false;
}

const char *ACompiler::getGlobalVariableType(uint32_t var_id) const {
	if (var_id == UINT32_MAX || parserContext.mainFunctionId >= parserContext.functionInfo.size()) {
		return "";
	}

	auto mainInfo = parserContext.functionInfo[parserContext.mainFunctionId];
	if (!mainInfo || mainInfo->scopes.scopes.empty()) {
		return "";
	}

	const auto &fileScope = mainInfo->scopes.scopes.front();
	auto it = fileScope.find(static_cast<LexerStringId>(var_id));
	if (it != fileScope.end() && it->second && it->second->isGlobal) {
		DeclarationNode *decl = it->second;
		if (decl->classDeclaration) {
			auto declClass = decl->classDeclaration;
			if (declClass->classId && *declClass->classId < vm.data.classes.size() &&
			    vm.data.classes[*declClass->classId] && !declClass->nullable && declClass->inputClassId.empty()) {
				return vm.data.stringArena.get(vm.data.classes[*declClass->classId]->nameStringOffset);
			}
			std::string name = declClass->getName(
			    const_cast<CompiledProgram &>(vm.data),
			    const_cast<ParserContext &>(parserContext));
			return const_cast<ParserContext &>(parserContext).stringArena.allocate(name);
		} else if (decl->classId < vm.data.classes.size() && vm.data.classes[decl->classId]) {
			return vm.data.stringArena.get(vm.data.classes[decl->classId]->nameStringOffset);
		}
	}
	return "";
}

uint32_t ACompiler::getFunctionId(const std::string &func_name) const {
	if (func_name.empty()) return UINT32_MAX;

	// 1. Tra cứu parserContext.globalFunction trước
	auto itStr = parserContext.lexerStringMap.find(func_name);
	if (itStr != parserContext.lexerStringMap.end()) {
		LexerStringId id = itStr->second;
		auto itG = parserContext.globalFunction.find(id);
		if (itG != parserContext.globalFunction.end() && !itG->second.empty()) {
			return static_cast<uint32_t>(itG->second.front());
		}
	}

	// 2. Tra cứu vm.data.funcMap
	auto it = vm.data.funcMap.find(func_name);
	if (it != vm.data.funcMap.end() && !it->second.empty()) {
		return static_cast<uint32_t>(it->second.front());
	}

	return UINT32_MAX;
}

uint32_t ACompiler::getFunctionCount() const {
	return static_cast<uint32_t>(parserContext.globalFunction.size());
}

uint32_t ACompiler::getFunctionIdAt(uint32_t index) const {
	if (index >= getFunctionCount()) {
		return UINT32_MAX;
	}

	for (FunctionId fid = 0; fid < vm.data.functions.size(); ++fid) {
		Function *func = vm.data.functions[fid];
		if (!func) {
			continue;
		}
		std::string_view name =
		    vm.data.stringArena.get(func->nameStringOffset);
		auto itName = parserContext.lexerStringMap.find(name);
		if (itName == parserContext.lexerStringMap.end()) {
			continue;
		}
		auto itGlobal = parserContext.globalFunction.find(itName->second);
		if (itGlobal == parserContext.globalFunction.end() ||
		    itGlobal->second.empty() || itGlobal->second.front() != fid) {
			continue;
		}
		if (index == 0) {
			return static_cast<uint32_t>(fid);
		}
		--index;
	}
	return UINT32_MAX;
}

const char *ACompiler::getFunctionNameById(uint32_t func_id) const {
	if (func_id >= vm.data.functions.size() || !vm.data.functions[func_id]) {
		return "";
	}
	Function *func = vm.data.functions[func_id];
	std::string_view name = vm.data.stringArena.get(func->nameStringOffset);
	auto itName = parserContext.lexerStringMap.find(name);
	if (itName == parserContext.lexerStringMap.end()) {
		return "";
	}
	auto itGlobal = parserContext.globalFunction.find(itName->second);
	if (itGlobal == parserContext.globalFunction.end() ||
	    itGlobal->second.empty() || itGlobal->second.front() != func_id) {
		return "";
	}
	return parserContext.lexerString[itName->second].data();
}

int ACompiler::getFunctionParamCountById(uint32_t func_id) const {
	if (func_id == UINT32_MAX) {
		return -1;
	}
	FunctionId fid = static_cast<FunctionId>(func_id);
	if (fid < parserContext.functionInfo.size() &&
	    parserContext.functionInfo[fid] &&
	    parserContext.functionInfo[fid]->parameter) {
		return static_cast<int>(parserContext.functionInfo[fid]->parameter->parameters.size());
	}
	if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
		return static_cast<int>(vm.data.functions[fid]->argSize);
	}
	return -1;
}

int ACompiler::getFunctionParamCount(const std::string &func_name) const {
	uint32_t fid = getFunctionId(func_name);
	return getFunctionParamCountById(fid);
}

const char *ACompiler::getFunctionReturnTypeById(uint32_t func_id) const {
	if (func_id == UINT32_MAX) {
		return "";
	}
	FunctionId fid = static_cast<FunctionId>(func_id);
	if (fid < parserContext.functionInfo.size() &&
	    parserContext.functionInfo[fid] &&
	    parserContext.functionInfo[fid]->returnClass) {
		auto retClass = parserContext.functionInfo[fid]->returnClass;
		if (retClass->classId && *retClass->classId < vm.data.classes.size() &&
		    vm.data.classes[*retClass->classId] && !retClass->nullable && retClass->inputClassId.empty()) {
			return vm.data.stringArena.get(vm.data.classes[*retClass->classId]->nameStringOffset);
		}
		std::string name = retClass->getName(
		    const_cast<CompiledProgram &>(vm.data),
		    const_cast<ParserContext &>(parserContext));
		return const_cast<ParserContext &>(parserContext).stringArena.allocate(name);
	}
	if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
		Function *func = vm.data.functions[fid];
		if (func->returnId < vm.data.classes.size() && vm.data.classes[func->returnId]) {
			return vm.data.stringArena.get(vm.data.classes[func->returnId]->nameStringOffset);
		}
	}
	return "Void";
}

std::string ACompiler::getFunctionReturnType(const std::string &func_name) const {
	uint32_t fid = getFunctionId(func_name);
	if (fid == UINT32_MAX) {
		return "";
	}
	return getFunctionReturnTypeById(fid);
}

bool ACompiler::isFunctionTrailingClosure(uint32_t func_id) const {
	if (func_id == UINT32_MAX) return false;

	FunctionId fid = static_cast<FunctionId>(func_id);

	// 1. Kiểm tra parserContext.functionInfo
	if (fid < parserContext.functionInfo.size() && parserContext.functionInfo[fid]) {
		auto fInfo = parserContext.functionInfo[fid];
		if (fInfo->parameter && !fInfo->parameter->parameters.empty()) {
			auto lastParam = fInfo->parameter->parameters.back();
			if (lastParam && lastParam->classDeclaration) {
				auto cd = lastParam->classDeclaration;
				if (cd->isFunction ||
				    (cd->classId && *cd->classId == DefaultClass::functionClassId) ||
				    cd->baseClassLexerStringId == lexerIdFunction) {
					return true;
				}
			}
		}
	}

	// 2. Kiểm tra vm.data.functions
	if (fid < vm.data.functions.size() && vm.data.functions[fid]) {
		Function *func = vm.data.functions[fid];
		if (func->argSize > 0 && func->args) {
			if (func->args[func->argSize - 1] == DefaultClass::functionClassId) {
				return true;
			}
		}
	}

	return false;
}

bool ACompiler::hasTrailingClosure(const std::string &func_name) const {
	if (func_name.empty()) return false;

	auto itStr = parserContext.lexerStringMap.find(func_name);
	if (itStr != parserContext.lexerStringMap.end()) {
		auto itG = parserContext.globalFunction.find(itStr->second);
		if (itG != parserContext.globalFunction.end()) {
			for (FunctionId fid : itG->second) {
				if (isFunctionTrailingClosure(static_cast<uint32_t>(fid))) return true;
			}
		}
	}
	auto it = vm.data.funcMap.find(func_name);
	if (it != vm.data.funcMap.end()) {
		for (FunctionId fid : it->second) {
			if (isFunctionTrailingClosure(static_cast<uint32_t>(fid))) return true;
		}
	}
	return false;
}

// P7. API phản chiếu metadata đầy đủ
std::vector<LibraryMeta> ACompiler::getLibraries() const {
	return ReflectionEngine::getLibraries<NativeReflectionAdapter>(*this);
}

std::vector<ClassMeta> ACompiler::getClasses() const {
	return ReflectionEngine::getClasses<NativeReflectionAdapter>(*this);
}

std::optional<ClassMeta> ACompiler::getClass(uint32_t classId) const {
	return ReflectionEngine::getClass<NativeReflectionAdapter>(*this, classId);
}

std::vector<FunctionMeta> ACompiler::getFunctions() const {
	return ReflectionEngine::getFunctions<NativeReflectionAdapter>(*this);
}

std::optional<FunctionMeta> ACompiler::getFunction(uint32_t funcId) const {
	return ReflectionEngine::getFunction<NativeReflectionAdapter>(*this, funcId);
}

std::vector<AliasMeta> ACompiler::getAliases() const {
	return ReflectionEngine::getAliases<NativeReflectionAdapter>(*this);
}

std::vector<IntrinsicMeta> ACompiler::getIntrinsicFunctions() const {
	return ReflectionEngine::getIntrinsicFunctions<NativeReflectionAdapter>(*this);
}

std::vector<ScopeFunctionMeta> ACompiler::getScopeFunctions() const {
	return ReflectionEngine::getScopeFunctions<NativeReflectionAdapter>(*this);
}

CheckResult ACompiler::checkScript(const std::string &code) {
	return ReflectionEngine::checkScript<NativeReflectionAdapter>(*this, code, "input.al");
}

CheckResult ACompiler::checkScript(const std::string &code, const std::string &filePath) {
	return ReflectionEngine::checkScript<NativeReflectionAdapter>(*this, code, filePath);
}

PartialCheckResult ACompiler::checkPartialScript(const std::string &code) {
	return ReflectionEngine::checkPartialScript(*this, code, "input.al");
}

PartialCheckResult ACompiler::checkPartialScript(const std::string &code, const std::string &filePath) {
	return ReflectionEngine::checkPartialScript(*this, code, filePath);
}

std::optional<ScriptSymbols> ACompiler::getScriptSymbols(const std::string &code) {
	return ReflectionEngine::getScriptSymbols<NativeReflectionAdapter>(*this, code, "input.al");
}

std::optional<ScriptSymbols> ACompiler::getScriptSymbols(const std::string &code, const std::string &filePath) {
	return ReflectionEngine::getScriptSymbols<NativeReflectionAdapter>(*this, code, filePath);
}

std::optional<TypeMeta> ACompiler::typeOf(const std::string &code, uint32_t line, uint32_t col) {
	return ReflectionEngine::typeOf<NativeReflectionAdapter>(*this, code, line, col);
}

std::vector<VarMeta> ACompiler::scopeAt(const std::string &code, uint32_t line, uint32_t col) {
	return ReflectionEngine::scopeAt<NativeReflectionAdapter>(*this, code, line, col);
}

std::shared_ptr<AnalysisSnapshot> ACompiler::analyze(const std::string &filePath, const std::string &code) {
	auto snap = LanguageIntelligenceEngine::analyze(*this, filePath, code);
	storeAnalysisSnapshot(snap);
	return snap;
}

std::shared_ptr<AnalysisSnapshot> ACompiler::analyzeProject(const std::string &entryPath,
                                                            const std::map<std::string, std::string> &files) {
	auto snap = LanguageIntelligenceEngine::analyzeProject(*this, entryPath, files);
	storeAnalysisSnapshot(snap);
	return snap;
}

std::optional<TypeMeta> ACompiler::getTypeAtPosition(const std::string &file, uint32_t line, uint32_t col) const {
	if (!lastAnalysis || lastAnalysis->disposed) return std::nullopt;
	return lastAnalysis->typeAt(file, line, col);
}

std::optional<SymbolLocation> ACompiler::getDefinitionAtPosition(const std::string &file, uint32_t line, uint32_t col) const {
	if (!lastAnalysis || lastAnalysis->disposed) return std::nullopt;
	return lastAnalysis->definitionAt(file, line, col);
}

std::vector<ReferenceItem> ACompiler::findReferences(const std::string &file, uint32_t line, uint32_t col,
                                                     bool includeDeclaration) const {
	if (!lastAnalysis || lastAnalysis->disposed) return {};
	return lastAnalysis->findReferences(file, line, col, includeDeclaration);
}

PrepareRenameResult ACompiler::prepareRename(const std::string &file, uint32_t line, uint32_t col) const {
	if (!lastAnalysis || lastAnalysis->disposed) {
		PrepareRenameResult res;
		res.reason = "No active analysis snapshot. Call analyze() first.";
		return res;
	}
	return lastAnalysis->prepareRename(file, line, col);
}

RenameResult ACompiler::getRenameEdits(const std::string &file, uint32_t line, uint32_t col,
                                       const std::string &newName) const {
	if (!lastAnalysis || lastAnalysis->disposed) {
		RenameResult res;
		res.reason = "No active analysis snapshot. Call analyze() first.";
		return res;
	}
	return lastAnalysis->getRenameEdits(file, line, col, newName);
}

std::vector<CompletionItem> ACompiler::getCompletions(const std::string &file, uint32_t line, uint32_t col) const {
	if (!lastAnalysis || lastAnalysis->disposed) return {};
	return lastAnalysis->getCompletions(file, line, col);
}

SignatureHelpResult ACompiler::getSignatureHelp(const std::string &file, uint32_t line, uint32_t col) const {
	if (!lastAnalysis || lastAnalysis->disposed) return {};
	return lastAnalysis->getSignatureHelp(file, line, col);
}

#ifdef __PYBIND11__
py::object ACompiler::getLibrariesPy() const {
	return ReflectionEngine::getLibraries<PyReflectionAdapter>(*this);
}

py::object ACompiler::getClassesPy() const {
	return ReflectionEngine::getClasses<PyReflectionAdapter>(*this);
}

py::object ACompiler::getClassPy(uint32_t classId) const {
	return ReflectionEngine::getClass<PyReflectionAdapter>(*this, classId);
}

py::object ACompiler::getFunctionsPy() const {
	return ReflectionEngine::getFunctions<PyReflectionAdapter>(*this);
}

py::object ACompiler::getFunctionPy(uint32_t funcId) const {
	return ReflectionEngine::getFunction<PyReflectionAdapter>(*this, funcId);
}

py::object ACompiler::getAliasesPy() const {
	return ReflectionEngine::getAliases<PyReflectionAdapter>(*this);
}

py::object ACompiler::getIntrinsicFunctionsPy() const {
	return ReflectionEngine::getIntrinsicFunctions<PyReflectionAdapter>(*this);
}

py::object ACompiler::getScopeFunctionsPy() const {
	return ReflectionEngine::getScopeFunctions<PyReflectionAdapter>(*this);
}

// Phần kiểm tra không đụng đối tượng Python nên nhả GIL cho luồng khác chạy
py::dict ACompiler::checkScriptPy(const std::string &code) {
	auto &context = parserContext;
	auto &compile = vm.data;
	bool ok = false;
	std::vector<Diagnostic> diagnostics;
	{
		py::gil_scoped_release release;
		diagnostics = ReflectionEngine::collectDiagnostics(*this, code, "input.al", ok);
	}
	py::list items;
	for (const auto &d : diagnostics) {
		PyReflectionAdapter::appendList(items, PyReflectionAdapter::makeDiagnostic(
			d.file, d.line, d.col, d.endLine, d.endCol, d.severity, d.code, d.message, d));
	}
	return PyReflectionAdapter::makeCheckResult(ok, std::move(items));
}

py::dict ACompiler::checkPartialScriptPy(const std::string &code) {
	PartialCheckResult result;
	{
		py::gil_scoped_release release;
		result = ReflectionEngine::checkPartialScript(*this, code);
	}
	py::list diagnostics;
	for (const auto &d : result.diagnostics) {
		py::dict item = PyReflectionAdapter::makeDiagnostic(d.file, d.line, d.col, d.endLine, d.endCol,
		                                                    d.severity, d.code, d.message, d);
		item["provisional"] = d.provisional;
		diagnostics.append(std::move(item));
	}
	py::list openBlocks;
	for (const auto &b : result.openBlocks) {
		py::dict item;
		item["line"] = b.line;
		item["col"] = b.col;
		openBlocks.append(std::move(item));
	}
	py::list closedBlocks;
	for (const auto &b : result.closedBlocks) {
		py::dict item;
		item["line"] = b.line;
		item["endLine"] = b.endLine;
		closedBlocks.append(std::move(item));
	}
	py::dict out;
	out["state"] = result.state;
	out["reason"] = result.reason;
	out["ok"] = result.ok;
	out["diagnostics"] = std::move(diagnostics);
	out["openBlocks"] = std::move(openBlocks);
	out["closedBlocks"] = std::move(closedBlocks);
	return out;
}

// Phân tích code rồi hỏi tại một vị trí trong cùng một lần gọi. Giữ GIL vì analyze
// đổi hướng cout/cerr của cả tiến trình.
py::list ACompiler::getCompletionsPy(const std::string &code, uint32_t line, uint32_t col) {
	analyze("input.al", code);
	py::list out;
	for (const auto &item : getCompletions("input.al", line, col)) {
		py::dict d;
		d["label"] = item.label;
		d["kind"] = item.kind;
		d["detail"] = item.detail;
		d["documentation"] = item.documentation;
		d["insertText"] = item.insertText;
		d["isStatic"] = item.isStatic;
		d["isVal"] = item.isVal;
		out.append(std::move(d));
	}
	return out;
}

py::dict ACompiler::getSignatureHelpPy(const std::string &code, uint32_t line, uint32_t col) {
	analyze("input.al", code);
	SignatureHelpResult help = getSignatureHelp("input.al", line, col);
	py::list signatures;
	for (const auto &signature : help.signatures) {
		py::list parameters;
		for (const auto &parameter : signature.parameters) {
			py::dict p;
			p["label"] = parameter.label;
			p["type"] = parameter.type;
			p["hasDefault"] = parameter.hasDefault;
			parameters.append(std::move(p));
		}
		py::dict s;
		s["label"] = signature.label;
		s["documentation"] = signature.documentation;
		s["returnType"] = signature.returnType;
		s["parameters"] = std::move(parameters);
		signatures.append(std::move(s));
	}
	py::dict out;
	out["signatures"] = std::move(signatures);
	out["activeSignature"] = help.activeSignature;
	out["activeParameter"] = help.activeParameter;
	return out;
}

py::object ACompiler::getScriptSymbolsPy(const std::string &code) {
	return ReflectionEngine::getScriptSymbols<PyReflectionAdapter>(*this, code);
}

py::object ACompiler::typeOfPy(const std::string &code, uint32_t line, uint32_t col) {
	return ReflectionEngine::typeOf<PyReflectionAdapter>(*this, code, line, col);
}

py::list ACompiler::scopeAtPy(const std::string &code, uint32_t line, uint32_t col) {
	return ReflectionEngine::scopeAt<PyReflectionAdapter>(*this, code, line, col);
}
#endif

} // namespace Autolang

#endif