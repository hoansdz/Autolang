#include "frontend/ProgramHandle.hpp"
#include "backend/vm/ANotifier.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/lexer/Lexer.hpp"
#include "frontend/parser/BaselineState.hpp"
#include "frontend/parser/Debugger.hpp"
#include "frontend/parser/ParserContext.hpp"
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "frontend/reflection/ScriptAnalysis.hpp"
#include "frontend/reflection/StructuredDiagnostics.hpp"
#include "shared/ClassFlags.hpp"
#include "shared/FunctionFlags.hpp"
#include "shared/RuntimeIntelligenceJson.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>

namespace Autolang {

namespace {

bool isValidIdentifier(std::string_view name) {
	if (name.empty()) return false;
	auto isStart = [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
	};
	auto isBody = [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
		       (c >= '0' && c <= '9') || c == '_';
	};
	if (!isStart(static_cast<unsigned char>(name[0]))) return false;
	for (size_t i = 1; i < name.size(); ++i) {
		if (!isBody(static_cast<unsigned char>(name[i]))) return false;
	}
	return true;
}

std::string resolveTypeDisplayName(CompiledProgram &program,
                                   ParserContext &pCtx,
                                   ClassDeclaration *cd,
                                   ClassId fallbackClassId,
                                   bool fallbackNullable) {
	if (cd) {
		return cd->getName(program, pCtx);
	}
	if (fallbackClassId < program.classes.size() && program.classes[fallbackClassId]) {
		std::string name = program.classes[fallbackClassId]->getName(program);
		if (fallbackNullable) name.push_back('?');
		return name;
	}
	return "Void";
}

bool valueMatchesClass(CompiledProgram &program, const RuntimeValue &val,
                       ClassId expectedClassId, bool nullable) {
	if (val.kind == RuntimeValueKind::Null) {
		return nullable || expectedClassId == DefaultClass::nullClassId ||
		       expectedClassId == DefaultClass::anyClassId ||
		       expectedClassId == DefaultClass::jsonClassId;
	}
	if (val.kind == RuntimeValueKind::Void) return false;
	switch (expectedClassId) {
		case DefaultClass::intClassId: return val.kind == RuntimeValueKind::Int;
		case DefaultClass::floatClassId:
			return val.kind == RuntimeValueKind::Float || val.kind == RuntimeValueKind::Int;
		case DefaultClass::boolClassId: return val.kind == RuntimeValueKind::Bool;
		case DefaultClass::charClassId:
			return val.kind == RuntimeValueKind::Char ||
			       (val.kind == RuntimeValueKind::String && val.stringVal.size() == 1);
		case DefaultClass::stringClassId: return val.kind == RuntimeValueKind::String;
		case DefaultClass::bytesClassId: return val.kind == RuntimeValueKind::Bytes;
		case DefaultClass::jsonClassId:
			return val.kind == RuntimeValueKind::Json || val.kind == RuntimeValueKind::Int ||
			       val.kind == RuntimeValueKind::Float || val.kind == RuntimeValueKind::Bool ||
			       val.kind == RuntimeValueKind::String;
		case DefaultClass::anyClassId: return true;
		default: break;
	}
	if (expectedClassId >= program.classes.size() || !program.classes[expectedClassId]) {
		return false;
	}
	auto *clazz = program.classes[expectedClassId];
	if (clazz->classFlags & ClassFlags::CLASS_IS_ENUM) {
		return val.kind == RuntimeValueKind::Enum || val.kind == RuntimeValueKind::String;
	}
	switch (clazz->genericBaseClassId) {
		case DefaultClass::arrayClassId: return val.kind == RuntimeValueKind::Array;
		case DefaultClass::setClassId:
			return val.kind == RuntimeValueKind::Set || val.kind == RuntimeValueKind::Array;
		case DefaultClass::mapClassId:
			return val.kind == RuntimeValueKind::Map || val.kind == RuntimeValueKind::Object;
		default:
			return val.kind == RuntimeValueKind::Object || val.kind == RuntimeValueKind::Map;
	}
}

void buildFailResult(ProgramExecutionResult &res, ErrorCode code,
                     TerminationReason reason, const std::string &message) {
	res.success = false;
	res.value = RuntimeValue::makeVoid();
	res.errorCode = errorCodeToString(code);
	res.errorMessage = message;
	res.report.success = false;
	res.report.terminationReason = reason;
	res.report.errorCode = res.errorCode;
	res.report.errorMessage = message;
}

void buildFailValueResult(ProgramValueResult &res, ErrorCode code,
                          const std::string &message) {
	res.success = false;
	res.value = RuntimeValue::makeVoid();
	res.errorCodeEnum = code;
	res.errorCode = errorCodeToString(code);
	res.errorMessage = message;
}

bool isFatalBatchTermination(TerminationReason reason) noexcept {
	switch (reason) {
		case TerminationReason::Cancelled:
		case TerminationReason::ExecutionTimeout:
		case TerminationReason::OpcodeLimitExceeded:
		case TerminationReason::MemoryLimitExceeded:
		case TerminationReason::CapabilityDenied:
		case TerminationReason::NativeCallLimitExceeded:
		case TerminationReason::InternalError:
			return true;
		default:
			return false;
	}
}

size_t estimateRuntimeValueBytes(const RuntimeValue &v, uint32_t depth = 0) {
	if (depth > 32) return 32;
	size_t total = 24;
	switch (v.kind) {
		case RuntimeValueKind::String:
		case RuntimeValueKind::Enum:
			return total + v.stringVal.size();
		case RuntimeValueKind::Bytes:
			return total + v.bytesVal.size();
		case RuntimeValueKind::Array:
		case RuntimeValueKind::Set:
			for (const auto &el : v.arrayVal) {
				total += estimateRuntimeValueBytes(el, depth + 1);
			}
			return total;
		case RuntimeValueKind::Map:
			for (const auto &[k, val] : v.mapVal) {
				total += estimateRuntimeValueBytes(k, depth + 1) +
				         estimateRuntimeValueBytes(val, depth + 1);
			}
			return total;
		case RuntimeValueKind::Object:
			total += v.typeName.size();
			for (const auto &[k, val] : v.objectVal) {
				total += k.size() + estimateRuntimeValueBytes(val, depth + 1);
			}
			return total;
		case RuntimeValueKind::Json:
			return total + 64;
		default:
			return total;
	}
}

ProgramFunctionInfo buildFunctionInfo(CompiledProgram &program,
                                      ParserContext &pCtx,
                                      Function *func,
                                      FunctionId fid,
                                      bool hostCallable) {
	ProgramFunctionInfo info;
	info.id = fid;
	info.isNative = (func->functionFlags & FunctionFlags::FUNC_IS_NATIVE) != 0;
	info.isStatic = (func->functionFlags & FunctionFlags::FUNC_IS_STATIC) != 0;
	info.isHostCallable = hostCallable;
	const char *namePtr = program.stringArena.get(func->nameStringOffset);
	info.name = namePtr ? std::string(namePtr) : std::string{};
	info.qualifiedName = info.name;

	const FunctionInfo *fInfo =
	    (fid < pCtx.functionInfo.size()) ? pCtx.functionInfo[fid] : nullptr;
	if (fInfo && fInfo->clazz) {
		std::string clsName = fInfo->clazz->getName(program);
		if (!clsName.empty() && info.qualifiedName.rfind(clsName + ".", 0) != 0) {
			info.qualifiedName = clsName + "." + info.name;
		}
	}

	info.returnClassId = func->returnId;
	info.returnNullable = (func->functionFlags & FunctionFlags::FUNC_RETURN_NULLABLE) != 0;
	info.returnTypeName = resolveTypeDisplayName(
	    program, pCtx,
	    (fInfo ? fInfo->returnClass : nullptr),
	    func->returnId, info.returnNullable);

	const uint32_t paramCount = func->argSize;
	info.params.reserve(paramCount);
	for (uint32_t i = 0; i < paramCount; ++i) {
		ProgramParamInfo pi;
		pi.classId = (func->args && i < paramCount) ? func->args[i] : DefaultClass::anyClassId;
		if (fInfo && fInfo->parameter && i < fInfo->parameter->parameters.size() &&
		    fInfo->parameter->parameters[i]) {
			const auto *p = fInfo->parameter->parameters[i];
			pi.name = std::string(p->name);
			pi.nullable = p->nullable;
			pi.hasDefault = (i >= fInfo->parameter->defaultValuePos);
			pi.typeName = resolveTypeDisplayName(
			    program, pCtx, p->classDeclaration, pi.classId, pi.nullable);
		} else {
			pi.name = "arg" + std::to_string(i);
			pi.nullable = false;
			pi.hasDefault = false;
			pi.typeName = resolveTypeDisplayName(program, pCtx, nullptr, pi.classId, false);
		}
		info.params.push_back(std::move(pi));
	}
	return info;
}

} // namespace

size_t ProgramSnapshot::estimatedBytes() const {
	size_t total = sizeof(*this);
	total += baselineMainBytecodes.size();
	total += baselineMainOpcodeLines.size() * sizeof(OpcodeLine);
	total += deltaBytecodes.size();
	total += deltaOpcodeLines.size() * sizeof(OpcodeLine);
	total += mainFunctionOpcodeLines.size() * sizeof(MainOpcodeLine);
	total += deltaMemberId.size() * sizeof(uint32_t);
	total += deltaMemberNullable.size() / 8 + 8;
	total += deltaGenericType.size() * sizeof(uint32_t);
	total += deltaGenericTypeNullable.size() / 8 + 8;
	for (const auto &s : ownedStrings) {
		total += sizeof(std::string) + (s ? s->capacity() : 0);
	}
	for (const auto &f : deltaFunctions) {
		total += sizeof(f) + f.name.size() + f.description.size() +
		         f.nativeName.size() + f.path.size() +
		         f.args.size() * sizeof(ClassId) + f.shortName.size();
	}
	for (const auto &c : deltaClasses) {
		total += sizeof(c) + c.name.size() +
		         c.vtable.size() * sizeof(FunctionId) +
		         c.memberMap.size() * 32 + c.funcMap.size() * 40 +
		         c.enumEntries.size() * 24;
	}
	for (const auto &k : deltaConsts) {
		total += sizeof(k) + k.strVal.size();
	}
	total += exportedFunctions.size() * sizeof(ProgramFunctionInfo);
	return total;
}

// =========================================================================
// Typed Input Compile-time Injection
// =========================================================================

bool ACompiler::injectPendingInputs() {
	lastCompiledInputs.clear();
	lastInputError.clear();
	if (pendingInputs.empty()) {
		return true;
	}

	auto &context = parserContext;
	auto &compile = vm.data;
	auto *mainFuncInfo = context.getMainFunctionInfo(in_data);
	if (!mainFuncInfo) {
		lastInputError = "Internal error: missing main function info for input injection";
		context.hasError = true;
		return false;
	}
	if (mainFuncInfo->scopes.scopes.empty()) {
		mainFuncInfo->scopes.scopes.emplace_back();
	}
	auto &fileScope = mainFuncInfo->scopes.scopes.front();

	// Save parser cursor & token state while parsing each input type expression.
	auto savedTokens = context.tokens;
	auto savedMode = context.mode;
	auto savedTokenPos = context.currentTokenPos;
	auto savedCursor = parserCursor;
	auto savedFuncId = context.currentFunctionId;
	auto savedClassId = context.currentClassId;
	auto savedMainLexer = context.mainLexerContext;

	std::unordered_set<std::string> seenNames;
	std::vector<std::pair<DeclarationNode *, ProgramInputDecl>> createdDecls;
	createdDecls.reserve(pendingInputs.size());

	auto restoreParserState = [&]() {
		context.tokens = std::move(savedTokens);
		context.mode = savedMode;
		context.currentTokenPos = savedTokenPos;
		parserCursor = savedCursor;
		context.currentFunctionId = savedFuncId;
		context.currentClassId = savedClassId;
		context.mainLexerContext = savedMainLexer;
	};

	auto failInput = [&](ErrorCode code, const std::string &msg) -> bool {
		restoreParserState();
		lastInputError = msg;
		context.hasError = true;
		context.lastErrorMessage = msg;
		Diagnostic d;
		d.file = mainSource ? mainSource->path : "main.atl";
		d.line = 1;
		d.col = 1;
		d.endLine = 1;
		d.endCol = 1;
		d.severity = "error";
		d.code = errorCodeToLegacyCode(code);
		d.errorCode = errorCodeToString(code);
		d.message = msg;
		context.diagnostics.push_back(std::move(d));
		return false;
	};

	for (const auto &inp : pendingInputs) {
		if (!isValidIdentifier(inp.name)) {
			return failInput(ErrorCode::InputValidationError,
			                 "Invalid input identifier name: '" + inp.name + "'");
		}
		if (!seenNames.insert(inp.name).second) {
			return failInput(ErrorCode::InputValidationError,
			                 "Duplicate input name: '" + inp.name + "'");
		}
		if (inp.typeExpr.empty()) {
			return failInput(ErrorCode::InputValidationError,
			                 "Empty type expression for input '" + inp.name + "'");
		}

		// Verify input name is not a reserved keyword using AutoLang's own lexer.
		{
			auto nameLib = std::make_unique<LibraryData>("__input_name__", 0);
			nameLib->rawData = inp.name;
			std::vector<Offset> impOff;
			lexerData(in_data, *this, nameLib.get(), &impOff);
			if (nameLib->lexerContext.hasError ||
			    nameLib->lexerContext.tokens.size() < 2 ||
			    nameLib->lexerContext.tokens[0].type != Lexer::TokenType::IDENTIFIER) {
				return failInput(ErrorCode::InputValidationError,
				                 "Input name '" + inp.name + "' is a reserved keyword or invalid identifier");
			}
		}

		LexerStringId nameId = context.createLexerStringIfNotExists(inp.name);
		if (fileScope.find(nameId) != fileScope.end()) {
			return failInput(ErrorCode::InputValidationError,
			                 "Input name '" + inp.name + "' conflicts with an existing global variable");
		}
		if (context.globalFunction.find(nameId) != context.globalFunction.end() ||
		    context.genericFunctionMap.find(nameId) != context.genericFunctionMap.end()) {
			return failInput(ErrorCode::InputValidationError,
			                 "Input name '" + inp.name + "' conflicts with an existing function");
		}
		if (context.defaultClassMap.find(nameId) != context.defaultClassMap.end() ||
		    compile.classMap.find(inp.name) != compile.classMap.end()) {
			return failInput(ErrorCode::InputValidationError,
			                 "Input name '" + inp.name + "' conflicts with an existing class");
		}

		// Parse type expression using AutoLang's own lexer and loadClassDeclaration().
		// Prefix ":" so nextTokenSameLine() advances from index 0 to the first type token.
		auto typeLib = std::make_unique<LibraryData>("__input_type__", 0);
		typeLib->rawData = ":" + inp.typeExpr;
		std::vector<Offset> impOff;
		lexerData(in_data, *this, typeLib.get(), &impOff);
		if (typeLib->lexerContext.hasError || typeLib->lexerContext.tokens.size() < 2) {
			return failInput(ErrorCode::InputValidationError,
			                 "Invalid type expression '" + inp.typeExpr + "' for input '" + inp.name + "'");
		}
		// Strip trailing END_OF_FILE / END_IMPORT tokens produced by lexerData.
		while (!typeLib->lexerContext.tokens.empty() &&
		       (typeLib->lexerContext.tokens.back().type == Lexer::TokenType::END_OF_FILE ||
		        typeLib->lexerContext.tokens.back().type == Lexer::TokenType::END_IMPORT)) {
			typeLib->lexerContext.tokens.pop_back();
		}
		if (typeLib->lexerContext.tokens.size() < 2) {
			return failInput(ErrorCode::InputValidationError,
			                 "Invalid type expression '" + inp.typeExpr + "' for input '" + inp.name + "'");
		}
		context.mode = typeLib.get();
		context.tokens = typeLib->lexerContext.tokens;
		context.mainLexerContext = &typeLib->lexerContext;
		parserCursor = {};
		size_t pos = 0;
		ClassDeclaration *classDecl = nullptr;
		try {
			classDecl = loadClassDeclaration(in_data, pos, 1, false, false);
		} catch (const ParserError &err) {
			return failInput(ErrorCode::InputValidationError,
			                 "Invalid type '" + inp.typeExpr + "' for input '" + inp.name +
			                     "': " + err.message);
		}
		if (!classDecl) {
			return failInput(ErrorCode::InputValidationError,
			                 "Unable to parse type '" + inp.typeExpr + "' for input '" + inp.name + "'");
		}
		// Reject trailing garbage after the type expression.
		for (size_t k = pos + 1; k < context.tokens.size(); ++k) {
			if (context.tokens[k].type != Lexer::TokenType::END_OF_FILE &&
			    context.tokens[k].type != Lexer::TokenType::END_IMPORT) {
				return failInput(ErrorCode::InputValidationError,
				                 "Unexpected trailing token '" +
				                     context.tokens[k].toString(context) +
				                     "' in type expression '" + inp.typeExpr +
				                     "' for input '" + inp.name + "'");
			}
		}

		classDecl->mode = mainSource ? mainSource : savedMode;
		// Register in allClassDeclarations so concrete/generic types resolve cleanly.
		context.allClassDeclarations.push_back(classDecl);
		try {
			classDecl->load<true>(in_data);
		} catch (const ParserError &err) {
			return failInput(ErrorCode::InputValidationError,
			                 "Unknown or invalid type '" + inp.typeExpr +
			                     "' for input '" + inp.name + "': " + err.message);
		}

		ClassId resolvedCid = classDecl->classId.value_or(DefaultClass::anyClassId);
		if (resolvedCid == DefaultClass::voidClassId) {
			return failInput(ErrorCode::InputValidationError,
			                 "Input '" + inp.name + "' cannot have type 'Void'");
		}

		std::string_view stableName = context.lexerString[nameId];
		uint32_t slotId = mainFuncInfo->declaration++;
		auto *decl = context.declarationNodePool.push(
		    1, std::nullopt, nameId, stableName, classDecl,
		    /*isVal=*/true, /*isGlobal=*/true, /*nullable=*/classDecl->nullable);
		decl->id = slotId;
		decl->mode = mainSource ? mainSource : savedMode;
		decl->hasInitialValue = true;
		decl->isLateInit = false;
		decl->declaredNullable = classDecl->nullable;
		decl->mustInferenceNullable = false;
		decl->classId = resolvedCid;
		decl->loaded = true;

		fileScope[nameId] = decl;
		createdDecls.emplace_back(decl, inp);
	}

	restoreParserState();

	lastCompiledInputs.reserve(createdDecls.size());
	for (const auto &[decl, inp] : createdDecls) {
		ProgramInputDescriptor desc;
		desc.name = inp.name;
		desc.typeName = resolveTypeDisplayName(
		    compile, context, decl->classDeclaration, decl->classId, decl->nullable);
		desc.classId = decl->classDeclaration && decl->classDeclaration->classId
		                   ? *decl->classDeclaration->classId
		                   : decl->classId;
		desc.slotId = decl->id;
		desc.nullable = decl->nullable;
		desc.required = inp.defaultValue.has_value() ? false : inp.required;
		desc.defaultValue = inp.defaultValue;
		lastCompiledInputs.push_back(std::move(desc));
	}
	return true;
}

// =========================================================================
// Snapshot Capture & Activation (Delta above CompilerBaseline)
// =========================================================================

void ACompiler::captureProgramSnapshot(ProgramHandle &program) {
	auto &snap = program.snapshot;
	snap = ProgramSnapshot{};

	const bool useBaseline = (baseline && baseline->valid);
	snap.hasBaseline = useBaseline;
	snap.baseClasses = useBaseline ? baseline->classesCount : 0;
	snap.baseFunctions = useBaseline ? baseline->functionsCount : 0;
	snap.baseConstPool = useBaseline ? baseline->constPoolCount : 0;
	snap.baseBytecodes = useBaseline ? baseline->allBytecodesCount : 0;
	snap.baseOpcodeLines = useBaseline ? baseline->allOpcodeLinesCount : 0;
	snap.baseMemberId = useBaseline ? baseline->allMemberIdCount : 0;
	snap.baseMemberNullable = useBaseline ? baseline->allMemberNullableCount : 0;
	snap.baseGenericType = useBaseline ? baseline->allGenericTypeCount : 0;
	snap.baseGenericTypeNullable = useBaseline ? baseline->allGenericTypeNullableCount : 0;

	if (useBaseline) {
		snap.baselineMainBytecodes = baseline->mainBytecodes;
		snap.baselineMainOpcodeLines = baseline->mainOpcodeLines;
	}

	snap.mainFunctionId = vm.data.mainFunctionId;
	if (vm.data.mainFunctionId < vm.data.functions.size() &&
	    vm.data.functions[vm.data.mainFunctionId]) {
		auto *mainFn = vm.data.functions[vm.data.mainFunctionId];
		if (vm.data.mainFunctionId < parserContext.functionInfo.size() &&
		    parserContext.functionInfo[vm.data.mainFunctionId]) {
			mainFn->maxDeclaration = std::max(
			    mainFn->maxDeclaration,
			    parserContext.functionInfo[vm.data.mainFunctionId]->declaration);
		}
		for (const auto &inp : program.inputs) {
			if (inp.slotId + 1 > mainFn->maxDeclaration) {
				mainFn->maxDeclaration = inp.slotId + 1;
			}
		}
		snap.mainMaxDeclaration = mainFn->maxDeclaration;
		snap.mainBytecodeOffset = mainFn->bytecodes.offset;
		snap.mainBytecodeSize = mainFn->bytecodes.size;
		snap.mainOpcodeIndex = mainFn->opcodeIndex;
		snap.mainOpcodeLineCount = mainFn->opcodeLineCount;
		snap.mainPath = program.sourcePath;
		if (!snap.baselineMainBytecodes.empty() &&
		    snap.mainBytecodeSize >= snap.baselineMainBytecodes.size() &&
		    snap.mainBytecodeOffset + snap.baselineMainBytecodes.size() <= vm.data.allBytecodes.size()) {
			snap.matchesBaselineMain =
			    (std::memcmp(vm.data.allBytecodes.data() + snap.mainBytecodeOffset,
			                 snap.baselineMainBytecodes.data(),
			                 snap.baselineMainBytecodes.size()) == 0);
		}
	}

	// Copy delta slices above baseline
	if (snap.baseBytecodes <= vm.data.allBytecodes.size()) {
		snap.deltaBytecodes.assign(vm.data.allBytecodes.begin() + snap.baseBytecodes,
		                           vm.data.allBytecodes.end());
	}
	if (snap.baseOpcodeLines <= vm.data.allOpcodeLines.size()) {
		snap.deltaOpcodeLines.assign(vm.data.allOpcodeLines.begin() + snap.baseOpcodeLines,
		                             vm.data.allOpcodeLines.end());
	}
	snap.mainFunctionOpcodeLines.clear();
	snap.mainFunctionOpcodeLines.reserve(vm.data.allMainFunctionOpcodeLines.size());
	for (const auto &line : vm.data.allMainFunctionOpcodeLines) {
		auto s = std::make_unique<std::string>(line.path ? line.path : "");
		const char *p = s->c_str();
		snap.ownedStrings.push_back(std::move(s));
		snap.mainFunctionOpcodeLines.emplace_back(line.line, line.opcodeIndex, p);
	}
	if (snap.baseMemberId <= vm.data.allMemberId.size()) {
		snap.deltaMemberId.assign(vm.data.allMemberId.begin() + snap.baseMemberId,
		                          vm.data.allMemberId.end());
	}
	if (snap.baseMemberNullable <= vm.data.allMemberNullable.size()) {
		snap.deltaMemberNullable.assign(
		    vm.data.allMemberNullable.begin() + snap.baseMemberNullable,
		    vm.data.allMemberNullable.end());
	}
	if (snap.baseGenericType <= vm.data.allGenericType.size()) {
		snap.deltaGenericType.assign(
		    vm.data.allGenericType.begin() + snap.baseGenericType,
		    vm.data.allGenericType.end());
	}
	if (snap.baseGenericTypeNullable <= vm.data.allGenericTypeNullable.size()) {
		snap.deltaGenericTypeNullable.assign(
		    vm.data.allGenericTypeNullable.begin() + snap.baseGenericTypeNullable,
		    vm.data.allGenericTypeNullable.end());
	}

	// Copy delta functions
	snap.deltaFunctions.reserve(vm.data.functions.size() - snap.baseFunctions);
	for (size_t fid = snap.baseFunctions; fid < vm.data.functions.size(); ++fid) {
		Function *fn = vm.data.functions[fid];
		if (!fn) continue;
		ProgramSnapshot::FunctionRecord rec;
		rec.id = fn->id;
		const char *np = vm.data.stringArena.get(fn->nameStringOffset);
		rec.name = np ? std::string(np) : std::string{};
		if (fn->descriptionStringOffset != 0) {
			const char *dp = vm.data.stringArena.get(fn->descriptionStringOffset);
			if (dp) rec.description = dp;
		}
		if (fn->nativeNameStringOffset != 0) {
			const char *rnp = vm.data.stringArena.get(fn->nativeNameStringOffset);
			if (rnp) rec.nativeName = rnp;
		}
		rec.path = fn->path ? std::string(fn->path) : std::string{};
		rec.argSize = fn->argSize;
		rec.opcodeIndex = fn->opcodeIndex;
		rec.opcodeLineCount = fn->opcodeLineCount;
		rec.returnId = fn->returnId;
		rec.functionFlags = fn->functionFlags;
		rec.maxDeclaration = fn->maxDeclaration;
		if (fn->args && fn->argSize > 0) {
			rec.args.assign(fn->args, fn->args + fn->argSize);
		}
		if (fn->functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
			rec.nativePtr = fn->native;
		} else {
			rec.bytecodes = fn->bytecodes;
		}
		if (fid < parserContext.functionInfo.size() && parserContext.functionInfo[fid] &&
		    parserContext.functionInfo[fid]->clazz) {
			rec.ownerClassId = parserContext.functionInfo[fid]->clazz->id;
		}
		snap.deltaFunctions.push_back(std::move(rec));
	}

	// Copy delta classes
	snap.deltaClasses.reserve(vm.data.classes.size() - snap.baseClasses);
	for (size_t cid = snap.baseClasses; cid < vm.data.classes.size(); ++cid) {
		AClass *cls = vm.data.classes[cid];
		if (!cls) continue;
		ProgramSnapshot::ClassRecord rec;
		rec.id = cls->id;
		const char *np = vm.data.stringArena.get(cls->nameStringOffset);
		rec.name = np ? std::string(np) : std::string{};
		rec.classFlags = cls->classFlags;
		rec.parentId = cls->parentId;
		rec.genericBaseClassId = cls->genericBaseClassId;
		rec.genericType = cls->genericType;
		rec.memberIdOffset = cls->memberIdOffset;
		rec.vtable = cls->vtable;
		rec.inheritanceMaxClassId = cls->inheritance.getSize() * 64;
		cls->inheritance.forEachSetBit([&](uint32_t bitIdx) {
			rec.inheritedClassIds.push_back(bitIdx);
		});
		for (const auto &[k, v] : cls->memberMap) {
			rec.memberMap.emplace_back(std::string(k), v);
		}
		for (const auto &[k, v] : cls->funcMap) {
			rec.funcMap.emplace_back(std::string(k), v);
		}
		for (const auto &[k, v] : cls->enumEntries) {
			rec.enumEntries.emplace_back(std::string(k), v);
		}
		snap.deltaClasses.push_back(std::move(rec));
	}

	// Copy delta constants
	snap.deltaConsts.reserve(vm.data.constPool.size() - snap.baseConstPool);
	for (size_t ci = snap.baseConstPool; ci < vm.data.constPool.size(); ++ci) {
		AObject *obj = vm.data.constPool[ci];
		ProgramSnapshot::ConstRecord rec;
		if (!obj || obj->type == DefaultClass::nullClassId) {
			rec.kind = 0;
		} else if (obj == DefaultClass::trueObject) {
			rec.kind = 1;
		} else if (obj == DefaultClass::falseObject) {
			rec.kind = 2;
		} else if (obj->type == DefaultClass::intClassId) {
			rec.kind = 3;
			rec.intVal = obj->i;
		} else if (obj->type == DefaultClass::floatClassId) {
			rec.kind = 4;
			rec.floatVal = obj->f;
		} else if (obj->type == DefaultClass::charClassId) {
			rec.kind = 5;
			rec.charVal = static_cast<uint32_t>(obj->chr);
		} else if (obj->type == DefaultClass::stringClassId) {
			rec.kind = 6;
			if (obj->str && obj->str->data) {
				rec.strVal.assign(obj->str->data, obj->str->size);
			}
		} else {
			rec.kind = 7;
			rec.classId = obj->type;
		}
		snap.deltaConsts.push_back(std::move(rec));
	}

	// Save baseline mutations so switching back to this program restores overrides/extensions.
	if (useBaseline) {
		const auto &u = baseline->undo;
		for (const auto &sv : u.savedClassVtables) {
			if (sv.cid < vm.data.classes.size() && vm.data.classes[sv.cid]) {
				snap.baselineVtablePatches.push_back({sv.cid, vm.data.classes[sv.cid]->vtable});
			}
		}
		for (const auto &sf : u.savedFuncVirtuals) {
			if (sf.fid < vm.data.functions.size() && vm.data.functions[sf.fid]) {
				snap.baselineFuncVirtualPatches.push_back(
				    {sf.fid, vm.data.functions[sf.fid]->functionFlags});
			}
		}
		std::unordered_set<uint64_t> seenClassFunc;
		for (const auto &[cid, nameView] : u.touchedClassFuncMap) {
			if (cid >= vm.data.classes.size() || !vm.data.classes[cid]) continue;
			uint64_t key = (static_cast<uint64_t>(cid) << 32) ^
			               std::hash<std::string_view>{}(nameView);
			if (!seenClassFunc.insert(key).second) continue;
			auto it = vm.data.classes[cid]->funcMap.find(nameView);
			if (it == vm.data.classes[cid]->funcMap.end()) continue;
			ProgramSnapshot::BaselineClassFuncPatch patch;
			patch.cid = cid;
			patch.name.assign(nameView);
			for (FunctionId fid : it->second) {
				if (fid >= snap.baseFunctions) patch.addedIds.push_back(fid);
			}
			if (!patch.addedIds.empty()) {
				snap.baselineClassFuncPatches.push_back(std::move(patch));
			}
		}
		std::unordered_set<std::string> seenFuncKeys;
		for (const auto &k : u.touchedFuncMapKeys) {
			if (!seenFuncKeys.insert(k).second) continue;
			auto it = vm.data.funcMap.find(k);
			if (it == vm.data.funcMap.end()) continue;
			std::vector<FunctionId> added;
			for (FunctionId fid : it->second) {
				if (fid >= snap.baseFunctions) added.push_back(fid);
			}
			if (!added.empty()) {
				snap.funcMapAdditions.emplace_back(k, std::move(added));
			}
		}
		std::unordered_set<std::string> seenClassKeys;
		for (const auto &k : u.addedClassMapKeys) {
			if (!seenClassKeys.insert(k).second) continue;
			auto it = vm.data.classMap.find(k);
			if (it != vm.data.classMap.end() && it->second >= snap.baseClasses) {
				snap.classMapAdditions.emplace_back(k, it->second);
			}
		}
	}

	// Capture exported global functions for HostCall & introspection (no AST lifetime needed).
	program.exportedByName.clear();
	program.exportedById.clear();
	for (const auto &[nameId, fids] : parserContext.globalFunction) {
		if (nameId >= parserContext.lexerString.size()) continue;
		for (FunctionId fid : fids) {
			if (fid >= vm.data.functions.size() || !vm.data.functions[fid]) continue;
			Function *fn = vm.data.functions[fid];
			// Export user functions and host-callable global functions
			bool callable = isHostCallable(fn);
			if (!callable) continue;
			ProgramFunctionInfo info = buildFunctionInfo(vm.data, parserContext, fn, fid, true);
			if (fid >= snap.baseFunctions || !info.isNative) {
				snap.exportedFunctions.push_back(info);
			}
			program.exportedById[fid] = info;
			program.exportedByName[info.name].push_back(fid);
		}
	}
	// Prefer user-defined functions over baseline/stdlib overloads with the same name.
	for (auto &[name, fids] : program.exportedByName) {
		std::stable_sort(fids.begin(), fids.end(), [&](FunctionId a, FunctionId b) {
			const bool aUser = (a >= snap.baseFunctions);
			const bool bUser = (b >= snap.baseFunctions);
			if (aUser != bUser) return aUser;
			return a < b;
		});
	}

	// Determine output type if entryPoint is specified (prefer 0-arg user overload).
	program.outputType = "Void";
	if (!program.entryPoint.empty()) {
		auto it = program.exportedByName.find(program.entryPoint);
		if (it != program.exportedByName.end() && !it->second.empty()) {
			FunctionId chosen = it->second.front();
			for (FunctionId fid : it->second) {
				auto itCandidate = program.exportedById.find(fid);
				if (itCandidate != program.exportedById.end() && itCandidate->second.params.empty()) {
					chosen = fid;
					break;
				}
			}
			auto itInfo = program.exportedById.find(chosen);
			if (itInfo != program.exportedById.end()) {
				program.outputType = itInfo->second.returnTypeName;
			}
		}
	}
}

bool ACompiler::activateProgram(ProgramHandle &program, std::string &outError) {
	if (activeProgramId == program.id) {
		++program.counters.snapshotSkipCount;
		return true;
	}

	auto &snap = program.snapshot;
	if (!snap.hasBaseline || !baseline || !baseline->valid ||
	    program.stampedBaselineId != baselineId) {
		outError = "Program snapshot requires an active matching compiler baseline";
		return false;
	}

	// Release any previous active program state cleanly and rollback to baseline.
	releaseProgram();
	rollbackToBaseline();
	auto &u = baseline->undo;
	u.active = true;
	vm.data.undoLog = &u;
	parserContext.undoLog = &u;

	// Restore main function metadata
	if (snap.mainFunctionId < vm.data.functions.size() &&
	    vm.data.functions[snap.mainFunctionId]) {
		auto *mainFn = vm.data.functions[snap.mainFunctionId];
		mainFn->maxDeclaration = snap.mainMaxDeclaration;
		mainFn->bytecodes.offset = snap.mainBytecodeOffset;
		mainFn->bytecodes.size = snap.mainBytecodeSize;
		mainFn->opcodeIndex = snap.mainOpcodeIndex;
		mainFn->opcodeLineCount = snap.mainOpcodeLineCount;
		mainFn->path = snap.mainPath.c_str();
		vm.data.main = mainFn;
	}

	// Restore delta bytecodes & tables
	vm.data.allBytecodes.insert(vm.data.allBytecodes.end(),
	                            snap.deltaBytecodes.begin(),
	                            snap.deltaBytecodes.end());
	vm.data.allOpcodeLines.insert(vm.data.allOpcodeLines.end(),
	                              snap.deltaOpcodeLines.begin(),
	                              snap.deltaOpcodeLines.end());
	vm.data.allMainFunctionOpcodeLines = snap.mainFunctionOpcodeLines;
	vm.data.allMemberId.insert(vm.data.allMemberId.end(),
	                           snap.deltaMemberId.begin(),
	                           snap.deltaMemberId.end());
	vm.data.allMemberNullable.insert(vm.data.allMemberNullable.end(),
	                                 snap.deltaMemberNullable.begin(),
	                                 snap.deltaMemberNullable.end());
	vm.data.allGenericType.insert(vm.data.allGenericType.end(),
	                              snap.deltaGenericType.begin(),
	                              snap.deltaGenericType.end());
	vm.data.allGenericTypeNullable.insert(vm.data.allGenericTypeNullable.end(),
	                                      snap.deltaGenericTypeNullable.begin(),
	                                      snap.deltaGenericTypeNullable.end());

	// Restore delta classes
	for (const auto &rec : snap.deltaClasses) {
		AClass *cls = vm.data.classAllocator.push();
		cls->id = rec.id;
		cls->nameStringOffset = vm.data.stringArena.push_back(rec.name);
		cls->classFlags = rec.classFlags;
		cls->parentId = rec.parentId;
		cls->genericBaseClassId = rec.genericBaseClassId;
		cls->genericType = rec.genericType;
		cls->memberIdOffset = rec.memberIdOffset;
		cls->vtable = rec.vtable;
		if (rec.inheritanceMaxClassId > 0) {
			cls->inheritance.resize(rec.inheritanceMaxClassId);
			for (uint32_t bitIdx : rec.inheritedClassIds) {
				cls->inheritance.set(bitIdx);
			}
		}
		cls->memberMap.clear();
		for (const auto &[k, v] : rec.memberMap) {
			cls->memberMap[vm.data.stringArena.allocateView(k)] = v;
		}
		cls->funcMap.clear();
		for (const auto &[k, v] : rec.funcMap) {
			cls->funcMap[vm.data.stringArena.allocateView(k)] = v;
		}
		cls->enumEntries.clear();
		for (const auto &[k, v] : rec.enumEntries) {
			cls->enumEntries.emplace_back(vm.data.stringArena.allocateView(k), v);
		}
		if (vm.data.classes.size() <= rec.id) vm.data.classes.resize(rec.id + 1, nullptr);
		vm.data.classes[rec.id] = cls;
	}

	// Restore delta functions
	for (const auto &rec : snap.deltaFunctions) {
		Function *fn = vm.data.functionAllocator.push();
		fn->id = rec.id;
		fn->nameStringOffset = vm.data.stringArena.push_back(rec.name);
		fn->descriptionStringOffset =
		    rec.description.empty() ? 0 : vm.data.stringArena.push_back(rec.description);
		fn->nativeNameStringOffset =
		    rec.nativeName.empty() ? 0 : vm.data.stringArena.push_back(rec.nativeName);
		fn->path = rec.path.empty() ? "" : vm.data.stringArena.allocate(rec.path);
		fn->argSize = rec.argSize;
		fn->opcodeIndex = rec.opcodeIndex;
		fn->opcodeLineCount = rec.opcodeLineCount;
		fn->returnId = rec.returnId;
		fn->functionFlags = rec.functionFlags;
		fn->maxDeclaration = rec.maxDeclaration;
		fn->nativeLimitId = UINT32_MAX;
		fn->nativeMetaId = UINT32_MAX;
		fn->nativeMockId = UINT32_MAX;
		if (!rec.args.empty()) {
			fn->args = new ClassId[rec.args.size()];
			std::memcpy(fn->args, rec.args.data(), rec.args.size() * sizeof(ClassId));
		} else {
			fn->args = nullptr;
		}
		if (rec.functionFlags & FunctionFlags::FUNC_IS_NATIVE) {
			fn->native = rec.nativePtr;
		} else {
			fn->bytecodes = rec.bytecodes;
		}
		if (vm.data.functions.size() <= rec.id) vm.data.functions.resize(rec.id + 1, nullptr);
		vm.data.functions[rec.id] = fn;
	}

	// Restore delta constants
	for (const auto &rec : snap.deltaConsts) {
		AObject *obj = nullptr;
		switch (rec.kind) {
			case 0: obj = DefaultClass::nullObject; break;
			case 1: obj = DefaultClass::trueObject; break;
			case 2: obj = DefaultClass::falseObject; break;
			case 3:
				obj = vm.data.constObjectAllocator.push(rec.intVal);
				obj->refCount = DefaultClass::refCountForGlobal;
				obj->flags = AObject::Flags::OBJ_IS_CONST;
				break;
			case 4:
				obj = vm.data.constObjectAllocator.push(rec.floatVal);
				obj->refCount = DefaultClass::refCountForGlobal;
				obj->flags = AObject::Flags::OBJ_IS_CONST;
				break;
			case 5:
				obj = vm.data.constObjectAllocator.push(DefaultClass::charClassId);
				obj->chr = static_cast<AChar>(rec.charVal);
				obj->refCount = DefaultClass::refCountForGlobal;
				obj->flags = AObject::Flags::OBJ_IS_CONST;
				break;
			case 6: {
				char *arenaData = vm.data.stringArena.allocate(rec.strVal);
				AString *s = new AString(arenaData, rec.strVal.size());
				s->setRef(true);
				obj = vm.data.constObjectAllocator.push(s);
				obj->refCount = DefaultClass::refCountForGlobal;
				obj->flags = AObject::Flags::OBJ_IS_CONST;
				u.addedConstStringKeys.push_back(s);
				break;
			}
			case 7:
				obj = vm.data.constObjectAllocator.push(rec.classId);
				obj->refCount = DefaultClass::refCountForGlobal;
				obj->flags = AObject::Flags::OBJ_IS_CONST | AObject::Flags::OBJ_IS_NO_DATA;
				break;
		}
		vm.data.constPool.push_back(obj);
	}

	// Restore baseline class/function mutations (recorded in undo log so next rollback cleans them!)
	for (const auto &p : snap.baselineVtablePatches) {
		if (p.cid < vm.data.classes.size() && vm.data.classes[p.cid]) {
			u.recordClassVtableSave(p.cid, vm.data.classes[p.cid]->vtable);
			vm.data.classes[p.cid]->vtable = p.vtable;
		}
	}
	for (const auto &p : snap.baselineFuncVirtualPatches) {
		if (p.fid < vm.data.functions.size() && vm.data.functions[p.fid]) {
			auto *fn = vm.data.functions[p.fid];
			u.recordFuncVirtualSave(p.fid, fn->functionFlags, 0, false);
			fn->functionFlags = p.flags;
		}
	}
	for (const auto &p : snap.baselineClassFuncPatches) {
		if (p.cid < vm.data.classes.size() && vm.data.classes[p.cid]) {
			std::string_view sv = vm.data.stringArena.allocateView(p.name);
			u.recordClassFuncMapTouch(p.cid, sv);
			auto &vec = vm.data.classes[p.cid]->funcMap[sv];
			vec.insert(vec.end(), p.addedIds.begin(), p.addedIds.end());
		}
	}
	for (const auto &[k, added] : snap.funcMapAdditions) {
		u.recordFuncMapTouch(k);
		auto &vec = vm.data.funcMap[k];
		vec.insert(vec.end(), added.begin(), added.end());
	}
	for (const auto &[k, cid] : snap.classMapAdditions) {
		if (vm.data.classMap.find(k) == vm.data.classMap.end()) {
			u.recordClassMapAdd(k);
		}
		vm.data.classMap[k] = cid;
	}

	activeProgramId = program.id;
	state = CompilerState::CT_BYTECODE_READY;
	shouldRefresh = true;
	invalidateNativeBindingIndex();
	++program.counters.snapshotRestoreCount;
	return true;
}

// =========================================================================
// Public Compilation API
// =========================================================================

std::shared_ptr<ProgramHandle> ACompiler::compileProgram(
    const std::string &source,
    const ProgramCompileOptions &options,
    const std::string &path,
    const ANativeMap &nativeFuncMap) {
	requireIdle("compileProgram");

	auto program = std::make_shared<ProgramHandle>();
	program->id = nextProgramId++;
	program->sourcePath = path;
	program->entryPoint = options.entryPoint;
	program->strictInputs = options.strictInputs;
	program->compilerState = aliveState;
	program->stampedCompilerGen = getCompilerGeneration();
	program->stampedLibraryGen = getLibraryGeneration();

	pendingInputs = options.inputs;
	strictPendingInputs = options.strictInputs;
	lastCompiledInputs.clear();
	lastInputError.clear();
	struct PendingReset {
		std::vector<ProgramInputDecl> &p;
		~PendingReset() { p.clear(); }
	} resetGuard{pendingInputs};

	LibraryConfig cfg;
	cfg.allowLateinitKeyword = options.allowLateinitKeyword;
	cfg.allowNonNullAssertion = options.allowNonNullAssertion;

	bool ok = compile(path.c_str(), source.c_str(), cfg, nativeFuncMap);
	if (!ok) {
		program->disposed = true;
		return nullptr;
	}

	program->stampedCompilerGen = getCompilerGeneration();
	program->stampedLibraryGen = getLibraryGeneration();
	program->stampedBaselineId = baselineId;
	program->inputs = lastCompiledInputs;
	for (size_t i = 0; i < program->inputs.size(); ++i) {
		program->inputIndexByName[program->inputs[i].name] = i;
	}
	program->counters.lexCount = 1;
	program->counters.parseCount = 1;
	program->counters.codegenCount = 1;

	captureProgramSnapshot(*program);
	activeProgramId = program->id;
	invalidateNativeBindingIndex();

	// Collect imported library list from current compilation state
	for (const auto &[libPath, _] : parserContext.importMap) {
		if (libPath != path) program->importedLibraries.push_back(libPath);
	}
	std::sort(program->importedLibraries.begin(), program->importedLibraries.end());

	return program;
}

std::shared_ptr<ProgramHandle> ACompiler::compileProgramFile(
    const std::string &path,
    const ProgramCompileOptions &options,
    const ANativeMap &nativeFuncMap) {
	requireIdle("compileProgramFile");
	auto program = std::make_shared<ProgramHandle>();
	program->id = nextProgramId++;
	program->sourcePath = path;
	program->entryPoint = options.entryPoint;
	program->strictInputs = options.strictInputs;
	program->compilerState = aliveState;

	pendingInputs = options.inputs;
	strictPendingInputs = options.strictInputs;
	lastCompiledInputs.clear();
	lastInputError.clear();
	struct PendingReset {
		std::vector<ProgramInputDecl> &p;
		~PendingReset() { p.clear(); }
	} resetGuard{pendingInputs};

	LibraryConfig cfg;
	cfg.allowLateinitKeyword = options.allowLateinitKeyword;
	cfg.allowNonNullAssertion = options.allowNonNullAssertion;

	if (!compile(path.c_str(), cfg, nativeFuncMap)) {
		program->disposed = true;
		return nullptr;
	}

	program->stampedCompilerGen = getCompilerGeneration();
	program->stampedLibraryGen = getLibraryGeneration();
	program->stampedBaselineId = baselineId;
	program->inputs = lastCompiledInputs;
	for (size_t i = 0; i < program->inputs.size(); ++i) {
		program->inputIndexByName[program->inputs[i].name] = i;
	}
	program->counters.lexCount = 1;
	program->counters.parseCount = 1;
	program->counters.codegenCount = 1;

	captureProgramSnapshot(*program);
	activeProgramId = program->id;
	invalidateNativeBindingIndex();
	return program;
}

void ACompiler::resetExecutionStateForProgram() {
	if (exceptionMessage) {
		delete[] exceptionMessage;
		exceptionMessage = nullptr;
	}
	lastExceptionInfo = std::nullopt;
	discardProgram();
	vm.data.main = vm.data.functions[vm.data.mainFunctionId];
	vm.resetExecutionMetrics();
	vm.initGlobalVariables();
	vm.state = VMState::RUNNING;
	vm.resetLimits();
}

// =========================================================================
// Unified Execution Engine for ProgramHandle (run / call / callById / dryRun)
// =========================================================================

ProgramExecutionResult ACompiler::executeActiveProgram(
    ProgramHandle &program,
    const std::map<std::string, RuntimeValue> *inputValues,
    const ProgramExecutionOptions &options,
    Function *directEntryFunc,
    const std::vector<RuntimeValue> *directArgs,
    const std::map<std::string, RuntimeValue> *directNamedArgs,
    bool skipUserTopLevel) {
	ProgramExecutionResult res;

	// 1. Validate program & compiler lifetime + generations
	std::string validErr;
	ErrorCode validCode = program.checkValidity(validErr);
	if (validCode != ErrorCode::None) {
		buildFailResult(res, validCode, TerminationReason::InternalError, validErr);
		return res;
	}

	requireIdle("execute compiled program");

	// 2. Activate program snapshot (no-op fast path if already active)
	std::string activateErr;
	if (!activateProgram(program, activateErr)) {
		buildFailResult(res, ErrorCode::ProgramInvalidated,
		                TerminationReason::InternalError, activateErr);
		return res;
	}

	// 3. Apply execution-scoped options with strict host-ceiling precedence.
	// Fast path: skip saving/copying maps & sets when caller passes no runtime overrides.
	struct ExecOptionsGuard {
		ACompiler &self;
		bool active = false;
		uint32_t prevOpcode = 0;
		size_t prevMaxMem = 0;
		uint32_t prevTimeout = 0;
		NativeCallLimitConfig prevNativeLimits;
		TraceConfig prevTrace;
		CapabilityPolicy prevCap;
		std::shared_ptr<std::atomic<bool>> prevCancel;
		std::map<std::string, NativeMockEntry> prevMocks;
		bool mocksModified = false;
		bool limitsModified = false;
		bool traceModified = false;
		bool capModified = false;
		bool cancelModified = false;

		ExecOptionsGuard(ACompiler &s, const ProgramExecutionOptions &opts) : self(s) {
			if (!opts.hasRuntimeOverrides()) return;
			active = true;
			if (opts.limits.has_value()) {
				limitsModified = true;
				prevOpcode =
#ifdef AUTOLANG_LIMIT_OPCODE
				    s.vm.limitOpcodeCount;
#else
				    UINT32_MAX;
#endif
				prevMaxMem = s.vm.getMaxManagedMemory();
				prevTimeout = s.vm.getExecutionTimeoutMs();
				prevNativeLimits = s.vm.nativeCallLimitConfig;

				const auto &l = *opts.limits;
#ifdef AUTOLANG_LIMIT_OPCODE
				if (l.maxOpcodeCount.has_value()) {
					// Execution options may tighten, never relax a configured ceiling.
					uint32_t effective = (prevOpcode == UINT32_MAX)
					                         ? *l.maxOpcodeCount
					                         : std::min(prevOpcode, *l.maxOpcodeCount);
					self.vm.limitOpcodeCount = effective;
				}
#endif
				if (l.maxMemoryBytes.has_value()) {
					size_t effective = (prevMaxMem == SIZE_MAX || prevMaxMem == 0)
					                       ? *l.maxMemoryBytes
					                       : std::min(prevMaxMem, *l.maxMemoryBytes);
					self.vm.setMaxManagedMemory(effective);
				}
				if (l.executionTimeoutMs.has_value()) {
					uint32_t effective = (prevTimeout == 0)
					                         ? *l.executionTimeoutMs
					                         : (*l.executionTimeoutMs == 0
					                                ? prevTimeout
					                                : std::min(prevTimeout, *l.executionTimeoutMs));
					self.vm.setExecutionTimeoutMs(effective);
				}
				if (l.maxNativeCalls.has_value()) {
					uint64_t effective = prevNativeLimits.maxNativeCalls.has_value()
					                         ? std::min(*prevNativeLimits.maxNativeCalls, *l.maxNativeCalls)
					                         : *l.maxNativeCalls;
					self.vm.nativeCallLimitConfig.maxNativeCalls = effective;
				}
				for (const auto &[fn, lim] : l.nativeFunctionLimits) {
					auto it = self.vm.nativeCallLimitConfig.nativeFunctionLimits.find(fn);
					if (it == self.vm.nativeCallLimitConfig.nativeFunctionLimits.end()) {
						self.vm.nativeCallLimitConfig.nativeFunctionLimits[fn] = lim;
					} else {
						it->second = std::min(it->second, lim);
					}
				}
			}
			if (opts.trace.has_value()) {
				traceModified = true;
				prevTrace = s.vm.traceConfig;
				self.vm.traceConfig = *opts.trace;
			}
			if (opts.capabilityPolicy.has_value()) {
				capModified = true;
				prevCap = s.vm.capabilityPolicy;
				if (prevCap.enabled) {
					// Intersection only: execution options cannot grant revoked capabilities.
					CapabilityPolicy merged;
					merged.enabled = true;
					merged.strict = prevCap.strict || opts.capabilityPolicy->strict;
					for (const auto &cap : prevCap.allowedCapabilities) {
						if (!opts.capabilityPolicy->enabled ||
						    opts.capabilityPolicy->hasCapability(cap)) {
							merged.allow(cap);
						}
					}
					self.vm.capabilityPolicy = std::move(merged);
				} else {
					self.vm.capabilityPolicy = *opts.capabilityPolicy;
				}
			}
			if (opts.cancelToken.valid()) {
				cancelModified = true;
				prevCancel = s.vm.cancelFlag;
				self.vm.setCancelFlag(opts.cancelToken.raw());
			}
			if (!opts.mocks.empty()) {
				prevMocks = self.configuredMocks;
				mocksModified = true;
				for (const auto &[k, v] : opts.mocks) {
					self.configuredMocks[k] = v;
				}
			}
		}

		~ExecOptionsGuard() {
			if (!active) return;
			if (limitsModified) {
#ifdef AUTOLANG_LIMIT_OPCODE
				self.vm.limitOpcodeCount = prevOpcode;
#endif
				self.vm.setMaxManagedMemory(prevMaxMem);
				self.vm.setExecutionTimeoutMs(prevTimeout);
				self.vm.nativeCallLimitConfig = std::move(prevNativeLimits);
			}
			if (traceModified) {
				self.vm.traceConfig = std::move(prevTrace);
			}
			if (capModified) {
				self.vm.capabilityPolicy = std::move(prevCap);
			}
			if (cancelModified) {
				self.vm.setCancelFlag(std::move(prevCancel));
			}
			if (mocksModified) {
				self.configuredMocks = std::move(prevMocks);
			}
		}
	};

	const bool valueOnly = (options.resultMode == ExecutionResultMode::ValueOnly);
	ExecOptionsGuard optGuard(*this, options);
	const RuntimeValueConvertOptions convOpts = options.valueOptions.value_or(RuntimeValueConvertOptions{});

	// 4. Reset execution state cleanly
	resetExecutionStateForProgram();

	// 5. Fast-bind metadata, mocks & limits using NativeBindingIndex
	bindNativeMetadataAndMocks(nullptr);
	std::string limitError = bindAndValidateNativeLimits();
	if (!limitError.empty()) {
		buildFailResult(res, ErrorCode::NativeNotFound, TerminationReason::InternalError, limitError);
		discardProgram();
		return res;
	}

	// 6. Validate and inject typed runtime inputs BEFORE the first instruction
	if (!skipUserTopLevel && (!program.inputs.empty() || (inputValues && !inputValues->empty()))) {
		if (inputValues && program.strictInputs) {
			for (const auto &[k, _] : *inputValues) {
				if (program.inputIndexByName.find(k) == program.inputIndexByName.end()) {
					buildFailResult(res, ErrorCode::InputValidationError,
					                TerminationReason::RuntimeError,
					                "Unknown input '" + k + "'");
					discardProgram();
					return res;
				}
			}
		}

		// Ensure slot 0 frame has clean exception state
		vm.callFrames.index = 0;
		vm.callFrames.objects[0].exception = nullptr;
		// Temporary frame so notifier.throwException works safely during conversion
		// Temporary frame so notifier.throwException works safely during conversion
		auto *tempFrame = vm.callFrames.push();
		tempFrame->func = vm.data.main;
		tempFrame->exception = nullptr;
		tempFrame->fromStackAllocator = 0;
		tempFrame->startStackCount = 0;
		tempFrame->handlerIndex = 0;
		vm.notifier->callFrame = tempFrame;

		bool inputOk = true;
		ErrorCode inputErrCode = ErrorCode::InputValidationError;
		std::string inputErrMsg;

		for (const auto &desc : program.inputs) {
			const RuntimeValue *valPtr = nullptr;
			if (inputValues) {
				auto it = inputValues->find(desc.name);
				if (it != inputValues->end()) {
					valPtr = &it->second;
				}
			}
			if (!valPtr) {
				if (desc.defaultValue.has_value()) {
					valPtr = &(*desc.defaultValue);
				} else if (desc.required) {
					inputOk = false;
					inputErrCode = ErrorCode::InputMissing;
					inputErrMsg = "Missing required input '" + desc.name + "'";
					break;
				} else {
					if (desc.slotId < vm.data.main->maxDeclaration) {
						vm.setGlobalVariables(desc.slotId, DefaultClass::nullObject);
					}
					continue;
				}
			}

			AObject *converted = RuntimeValueConv::runtimeValueToAObject(
			    *vm.notifier, *valPtr, desc.classId, desc.nullable,
			    desc.name, 0, convOpts);
			if (tempFrame->exception || !converted) {
				inputOk = false;
				inputErrCode = (vm.terminationErrorCode != ErrorCode::None)
				                   ? vm.terminationErrorCode
				                   : ErrorCode::InputTypeMismatch;
				if (tempFrame->exception && tempFrame->exception->member &&
				    tempFrame->exception->member->data &&
				    tempFrame->exception->member->data[0] &&
				    tempFrame->exception->member->data[0]->str) {
					auto *s = tempFrame->exception->member->data[0]->str;
					inputErrMsg.assign(s->data, s->size);
				} else {
					inputErrMsg = "Invalid value for input '" + desc.name + "'";
				}
				break;
			}
			converted->retain();
			if (desc.slotId < vm.data.main->maxDeclaration) {
				vm.setGlobalVariables(desc.slotId, converted);
			} else {
				vm.data.manager.release(converted);
			}
		}

		vm.callFrames.pop();
		vm.notifier->callFrame = nullptr;
		if (!inputOk) {
			buildFailResult(res, inputErrCode, TerminationReason::RuntimeError, inputErrMsg);
			res.diagnosticsJson = getStructuredDiagnosticsJson();
			discardProgram();
			return res;
		}
		if (!vm.data.main || vm.data.main->maxDeclaration == 0) {
			buildFailResult(res, ErrorCode::InternalError, TerminationReason::InternalError,
			                "Invalid main function state after input injection");
			discardProgram();
			return res;
		}
	}

	// 7. Capture output into isolated buffer per run
	std::stringstream captured;
	std::streambuf *oldCerr = nullptr;
	if (options.captureOutput) {
		oldCerr = std::cerr.rdbuf(captured.rdbuf());
	}
	struct CerrGuard {
		std::streambuf *saved;
		~CerrGuard() {
			if (saved) std::cerr.rdbuf(saved);
		}
	} cerrGuard{oldCerr};

	// Resolve entry point if requested for run()
	Function *entryToCall = directEntryFunc;
	std::string entryName = options.entryPoint.has_value() ? *options.entryPoint : program.entryPoint;
	if (!skipUserTopLevel && !entryToCall && !entryName.empty()) {
		auto itIds = program.exportedByName.find(entryName);
		if (itIds != program.exportedByName.end() && !itIds->second.empty()) {
			FunctionId fid = itIds->second.front();
			for (FunctionId cand : itIds->second) {
				auto itCand = program.exportedById.find(cand);
				if (itCand != program.exportedById.end() && itCand->second.params.empty()) {
					fid = cand;
					break;
				}
			}
			if (fid < vm.data.functions.size()) {
				entryToCall = vm.data.functions[fid];
			}
		}
	}

	auto execStart = (!valueOnly || vm.collectDetailedMetrics)
	                     ? std::chrono::steady_clock::now()
	                     : std::chrono::steady_clock::time_point{};
	bool ranOk = true;
	RuntimeValue returnValue = RuntimeValue::makeVoid();
	std::string convertErr;

	try {
		ExecutionScope scope(*this);

		if (skipUserTopLevel) {
			// Run only baseline static initializers (e.g. PI, E, Int.MIN/MAX_VALUE)
			if (program.snapshot.matchesBaselineMain) {
				const size_t baseLen = program.snapshot.baselineMainBytecodes.size();
				const Bytecodes savedBc = vm.data.main->bytecodes;
				vm.data.main->bytecodes.size = static_cast<uint32_t>(baseLen);
				vm.run();
				vm.data.main->bytecodes = savedBc;
			}
		} else {
			// Normal full program execution (.main)
			vm.run();
		}

		// Capture main exception if any
		if (vm.callFrames.objects[0].exception || vm.state == VMState::ERR) {
			ranOk = false;
		}

		// Invoke entry function if requested (either program.call() or run() with entryPoint)
		if (ranOk && entryToCall) {
			const auto itInfo = program.exportedById.find(entryToCall->id);
			const ProgramFunctionInfo *fnInfo =
			    (itInfo != program.exportedById.end()) ? &itInfo->second : nullptr;

			// Assemble ordered argument vector (handling named args if provided)
			std::vector<RuntimeValue> orderedArgs;
			const std::vector<RuntimeValue> *argsToUse = directArgs;
			if (directNamedArgs && fnInfo) {
				orderedArgs.resize(fnInfo->params.size());
				std::vector<bool> provided(fnInfo->params.size(), false);
				for (const auto &[argName, argVal] : *directNamedArgs) {
					bool found = false;
					for (size_t pi = 0; pi < fnInfo->params.size(); ++pi) {
						if (fnInfo->params[pi].name == argName) {
							orderedArgs[pi] = argVal;
							provided[pi] = true;
							found = true;
							break;
						}
					}
					if (!found) {
						ranOk = false;
						buildFailResult(res, ErrorCode::InputValidationError,
						                TerminationReason::RuntimeError,
						                "Unknown named argument '" + argName + "' for function '" +
						                    fnInfo->name + "'");
						break;
					}
				}
				if (ranOk) {
					for (size_t pi = 0; pi < fnInfo->params.size(); ++pi) {
						if (!provided[pi]) {
							ranOk = false;
							buildFailResult(res, ErrorCode::InputMissing,
							                TerminationReason::RuntimeError,
							                "Missing required argument '" + fnInfo->params[pi].name +
							                    "' for function '" + fnInfo->name + "'");
							break;
						}
					}
				}
				argsToUse = &orderedArgs;
			}

			if (ranOk) {
				const uint32_t argCount = argsToUse ? static_cast<uint32_t>(argsToUse->size()) : 0;
				const bool prevKeep = host.keepAliveAfterRun;
				host.keepAliveAfterRun = true;
				host.alive = true;
				// Note: invokeFromHost checks host.depth; temporarily adjust inside nested scope.
				auto callFrameBase = vm.callFrames.push();
				static Function dummyHost;
				callFrameBase->func = &dummyHost;
				callFrameBase->i = 0;
				callFrameBase->exception = nullptr;
				callFrameBase->fromStackAllocator = static_cast<uint32_t>(vm.stackAllocator.getTop());
				callFrameBase->startStackCount = vm.stack.getSize();
				callFrameBase->handlerIndex = static_cast<uint32_t>(vm.data.allHandlers.size());
				vm.notifier->callFrame = callFrameBase;
				vm.state = VMState::RUNNING;

				const uint32_t baseStack = vm.stack.getSize();
				bool argsOk = true;
				std::string argErr;
				ErrorCode argErrCode = ErrorCode::InputTypeMismatch;

				if (argCount != entryToCall->argSize) {
					argsOk = false;
					argErrCode = ErrorCode::ArgumentCountMismatch;
					argErr = "Function '" + entryToCall->getName(vm.data) + "' expects " +
					         std::to_string(entryToCall->argSize) + " argument(s), got " +
					         std::to_string(argCount);
				} else {
					for (uint32_t ai = 0; ai < argCount; ++ai) {
						ClassId expectedCid = entryToCall->args[ai];
						bool paramNullable = (fnInfo && ai < fnInfo->params.size())
						                         ? fnInfo->params[ai].nullable
						                         : false;
						std::string label = (fnInfo && ai < fnInfo->params.size())
						                        ? fnInfo->params[ai].name
						                        : ("arg" + std::to_string(ai));
						AObject *obj = RuntimeValueConv::runtimeValueToAObject(
						    *vm.notifier, (*argsToUse)[ai], expectedCid, paramNullable,
						    label, 0, convOpts);
						if (callFrameBase->exception || !obj) {
							argsOk = false;
							argErrCode = (vm.terminationErrorCode != ErrorCode::None)
							                 ? vm.terminationErrorCode
							                 : ErrorCode::InputTypeMismatch;
							if (callFrameBase->exception && callFrameBase->exception->member &&
							    callFrameBase->exception->member->data &&
							    callFrameBase->exception->member->data[0] &&
							    callFrameBase->exception->member->data[0]->str) {
								auto *s = callFrameBase->exception->member->data[0]->str;
								argErr.assign(s->data, s->size);
							} else {
								argErr = "Invalid argument '" + label + "'";
							}
							break;
						}
						obj->retain();
						vm.stack.push(obj);
					}
				}

				if (argsOk) {
					vm.callFunction(entryToCall);
					vm.notifier->callFrame = callFrameBase;
					if (callFrameBase->exception || vm.state == VMState::ERR) {
						ranOk = false;
						res.exception = vm.getExceptionInfo(vm.callFrames.getSize() - 1);
						if (res.exception) {
							res.errorMessage = res.exception->message;
						}
						if (vm.terminationErrorCode != ErrorCode::None) {
							res.errorCode = errorCodeToString(vm.terminationErrorCode);
						} else {
							res.errorCode = errorCodeToString(ErrorCode::RuntimeError);
						}
					} else if (entryToCall->returnId != DefaultClass::voidClassId &&
					           vm.stack.getSize() > baseStack) {
						AObject *retObj = vm.stack.pop();
						returnValue = RuntimeValueConv::aobjectToRuntimeValue(
						    *vm.notifier, retObj, convertErr, convOpts);
						vm.data.manager.release(retObj);
						if (!convertErr.empty()) {
							ranOk = false;
							res.errorCode = errorCodeToString(ErrorCode::RuntimeError);
							res.errorMessage = convertErr;
						}
					} else {
						returnValue = RuntimeValue::makeVoid();
					}
				} else {
					ranOk = false;
					res.errorCode = errorCodeToString(argErrCode);
					res.errorMessage = argErr;
					while (vm.stack.getSize() > baseStack) {
						vm.data.manager.release(vm.stack.pop());
					}
				}

				vm.callFrames.pop();
				vm.notifier->callFrame = nullptr;
				host.keepAliveAfterRun = prevKeep;
				host.alive = false;
			}
		}
	} catch (const std::exception &e) {
		ranOk = false;
		res.errorCode = errorCodeToString(ErrorCode::InternalError);
		res.errorMessage = e.what();
		if (vm.terminationReason == TerminationReason::NotStarted) {
			vm.terminationReason = TerminationReason::InternalError;
			vm.terminationErrorCode = ErrorCode::InternalError;
			vm.terminationMessage = e.what();
		}
	}

	double execMs = 0.0;
	if (!valueOnly || vm.collectDetailedMetrics) {
		auto execEnd = std::chrono::steady_clock::now();
		execMs = std::chrono::duration<double, std::milli>(execEnd - execStart).count();
	}

	// Capture top-level exception if any
	if (!ranOk && !res.exception.has_value() && vm.callFrames.objects[0].exception) {
		res.exception = vm.getExceptionInfo();
		if (res.exception) {
			lastExceptionInfo = res.exception;
			auto &msg = res.exception->message;
			if (exceptionMessage) delete[] exceptionMessage;
			char *str = new char[msg.size() + 1];
			std::memcpy(str, msg.c_str(), msg.size() + 1);
			exceptionMessage = str;
			if (res.errorMessage.empty()) res.errorMessage = msg;
		}
	}

	if (ranOk) {
		vm.state = VMState::HALTED;
		exceptionMessage = nullptr;
		lastExceptionInfo = std::nullopt;
	}
	if (!valueOnly) {
		lastReportStale = false;
		captureExecutionReport(execMs, false);
		res.report = lastExecutionReport;
		res.report.success = ranOk;
		if (!ranOk && res.report.terminationReason == TerminationReason::Completed) {
			res.report.terminationReason = TerminationReason::RuntimeError;
		}
		if (!res.errorCode.empty()) {
			res.report.errorCode = res.errorCode;
		} else if (res.report.errorCode.has_value()) {
			res.errorCode = *res.report.errorCode;
		}
		if (!res.errorMessage.empty()) {
			res.report.errorMessage = res.errorMessage;
		} else if (res.report.errorMessage.has_value()) {
			res.errorMessage = *res.report.errorMessage;
		}
		res.diagnosticsJson = getStructuredDiagnosticsJson();
		res.executionTraceJson = vm.traceConfig.enabled ? getExecutionTraceJson() : "{}";
	} else {
		// In ValueOnly mode: skip expensive report/diagnostics/trace JSON serialization.
		// Record accurate minimal state in lastExecutionReport so stale reports never leak.
		lastReportStale = true;
		lastExecutionReport = ExecutionReport{};
		lastExecutionReport.success = ranOk;
		lastExecutionReport.executionTimeMs = execMs;
		lastExecutionReport.totalTimeMs = execMs;
		lastExecutionReport.terminationReason =
		    ranOk ? TerminationReason::Completed
		          : (vm.terminationReason != TerminationReason::NotStarted
		                 ? vm.terminationReason
		                 : TerminationReason::RuntimeError);
		if (!ranOk) {
			if (res.errorCode.empty()) {
				res.errorCode = (vm.terminationErrorCode != ErrorCode::None)
				                    ? errorCodeToString(vm.terminationErrorCode)
				                    : errorCodeToString(ErrorCode::RuntimeError);
			}
			if (res.errorMessage.empty() && !vm.terminationMessage.empty()) {
				res.errorMessage = vm.terminationMessage;
			}
			lastExecutionReport.errorCode = res.errorCode;
			lastExecutionReport.errorMessage = res.errorMessage;
			res.diagnosticsJson = getStructuredDiagnosticsJson();
		} else {
			res.diagnosticsJson.clear();
		}
		res.executionTraceJson.clear();
	}

	res.success = ranOk;
	res.value = ranOk ? std::move(returnValue) : RuntimeValue::makeVoid();
	res.output = options.captureOutput ? captured.str() : std::string{};

	// Full isolation cleanup after every execution (output is already host-owned RuntimeValue).
	discardProgram();
	if (vm.cancelFlag == defaultCancelToken.raw() && defaultCancelToken.isCancelled()) {
		defaultCancelToken.reset();
	}
	return res;
}

// =========================================================================
// Fast Value-only & Scalar Execution Paths (Zero JSON / Report Overhead)
// =========================================================================

ProgramValueResult ACompiler::executeActiveProgramValue(
    ProgramHandle &program,
    const std::map<std::string, RuntimeValue> *inputValues,
    const ProgramExecutionOptions &options,
    Function *directEntryFunc,
    const std::vector<RuntimeValue> *directArgs,
    const std::map<std::string, RuntimeValue> *directNamedArgs,
    bool skipUserTopLevel) {
	ProgramExecutionOptions fastOpts = options;
	fastOpts.resultMode = ExecutionResultMode::ValueOnly;
	if (!options.captureOutput) {
		fastOpts.captureOutput = false;
	}
	auto full = executeActiveProgram(program, inputValues, fastOpts, directEntryFunc,
	                                 directArgs, directNamedArgs, skipUserTopLevel);
	ProgramValueResult out;
	out.success = full.success;
	out.value = std::move(full.value);
	out.errorCode = std::move(full.errorCode);
	out.errorMessage = std::move(full.errorMessage);
	out.exception = std::move(full.exception);
	if (!out.success && !out.errorCode.empty()) {
		out.errorCodeEnum = (vm.terminationErrorCode != ErrorCode::None)
		                        ? vm.terminationErrorCode
		                        : ErrorCode::RuntimeError;
	}
	return out;
}

ProgramValueResult ACompiler::executeActiveProgramFastScalar(
    ProgramHandle &program,
    Function *directEntryFunc,
    uint32_t argCount,
    const int64_t *intArgs,
    const double *floatArgs,
    const uint8_t *argIsFloat) {
	ProgramValueResult out;
	std::string validErr;
	ErrorCode validCode = program.checkValidity(validErr);
	if (validCode != ErrorCode::None) {
		buildFailValueResult(out, validCode, validErr);
		return out;
	}
	if (!directEntryFunc) {
		buildFailValueResult(out, ErrorCode::FunctionNotFound, "Target function is unavailable");
		return out;
	}
	requireIdle("execute compiled program");

	std::string actErr;
	if (!activateProgram(program, actErr)) {
		buildFailValueResult(out, ErrorCode::ProgramInvalidated, actErr);
		return out;
	}
	if (argCount != directEntryFunc->argSize) {
		buildFailValueResult(out, ErrorCode::ArgumentCountMismatch,
		                     "Function '" + directEntryFunc->getName(vm.data) + "' expects " +
		                         std::to_string(directEntryFunc->argSize) + " argument(s), got " +
		                         std::to_string(argCount));
		return out;
	}

	resetExecutionStateForProgram();
	bindNativeMetadataAndMocks(nullptr);
	std::string limitError = bindAndValidateNativeLimits();
	if (!limitError.empty()) {
		buildFailValueResult(out, ErrorCode::NativeNotFound, limitError);
		discardProgram();
		return out;
	}

	bool ranOk = true;
	RuntimeValue retVal = RuntimeValue::makeVoid();
	try {
		ExecutionScope scope(*this);
		if (program.snapshot.matchesBaselineMain) {
			const size_t baseLen = program.snapshot.baselineMainBytecodes.size();
			const Bytecodes savedBc = vm.data.main->bytecodes;
			vm.data.main->bytecodes.size = static_cast<uint32_t>(baseLen);
			vm.run();
			vm.data.main->bytecodes = savedBc;
		}
		if (vm.callFrames.objects[0].exception || vm.state == VMState::ERR) {
			ranOk = false;
		} else {
			const bool prevKeep = host.keepAliveAfterRun;
			host.keepAliveAfterRun = true;
			host.alive = true;
			auto callFrameBase = vm.callFrames.push();
			static Function dummyHost;
			callFrameBase->func = &dummyHost;
			callFrameBase->i = 0;
			callFrameBase->exception = nullptr;
			callFrameBase->fromStackAllocator = static_cast<uint32_t>(vm.stackAllocator.getTop());
			callFrameBase->startStackCount = vm.stack.getSize();
			callFrameBase->handlerIndex = static_cast<uint32_t>(vm.data.allHandlers.size());
			vm.notifier->callFrame = callFrameBase;
			vm.state = VMState::RUNNING;
			const uint32_t baseStack = vm.stack.getSize();

			bool argsOk = true;
			for (uint32_t ai = 0; ai < argCount; ++ai) {
				ClassId expectedCid = directEntryFunc->args[ai];
				AObject *obj = nullptr;
				if (expectedCid == DefaultClass::intClassId) {
					if (argIsFloat && argIsFloat[ai]) {
						argsOk = false;
						buildFailValueResult(out, ErrorCode::InputTypeMismatch,
						                     "Expected Int for argument " + std::to_string(ai));
						break;
					}
					obj = vm.notifier->createInt(intArgs ? intArgs[ai] : 0);
				} else if (expectedCid == DefaultClass::floatClassId) {
					double fv = (argIsFloat && argIsFloat[ai])
					                ? (floatArgs ? floatArgs[ai] : 0.0)
					                : static_cast<double>(intArgs ? intArgs[ai] : 0);
					obj = vm.notifier->createFloat(fv);
				} else if (expectedCid == DefaultClass::boolClassId) {
					if (argIsFloat && argIsFloat[ai]) {
						argsOk = false;
						buildFailValueResult(out, ErrorCode::InputTypeMismatch,
						                     "Expected Bool for argument " + std::to_string(ai));
						break;
					}
					obj = vm.notifier->createBool(intArgs && intArgs[ai] != 0);
				} else {
					argsOk = false;
					buildFailValueResult(out, ErrorCode::InputTypeMismatch,
					                     "Scalar fast path does not support argument type at index " +
					                         std::to_string(ai));
					break;
				}
				obj->retain();
				vm.stack.push(obj);
			}

			if (argsOk) {
				vm.callFunction(directEntryFunc);
				vm.notifier->callFrame = callFrameBase;
				if (callFrameBase->exception || vm.state == VMState::ERR) {
					ranOk = false;
					out.exception = vm.getExceptionInfo(vm.callFrames.getSize() - 1);
					if (out.exception) out.errorMessage = out.exception->message;
					out.errorCodeEnum = (vm.terminationErrorCode != ErrorCode::None)
					                        ? vm.terminationErrorCode
					                        : ErrorCode::RuntimeError;
					out.errorCode = errorCodeToString(out.errorCodeEnum);
				} else if (directEntryFunc->returnId != DefaultClass::voidClassId &&
				           vm.stack.getSize() > baseStack) {
					AObject *retObj = vm.stack.pop();
					std::string convErr;
					retVal = RuntimeValueConv::aobjectToRuntimeValue(*vm.notifier, retObj, convErr);
					vm.data.manager.release(retObj);
					if (!convErr.empty()) {
						ranOk = false;
						buildFailValueResult(out, ErrorCode::RuntimeError, convErr);
					}
				}
			} else {
				ranOk = false;
				while (vm.stack.getSize() > baseStack) {
					vm.data.manager.release(vm.stack.pop());
				}
			}

			vm.callFrames.pop();
			vm.notifier->callFrame = nullptr;
			host.keepAliveAfterRun = prevKeep;
			host.alive = false;
		}
	} catch (const std::exception &e) {
		ranOk = false;
		buildFailValueResult(out, ErrorCode::InternalError, e.what());
	}

	if (!ranOk && out.errorCode.empty()) {
		if (vm.callFrames.objects[0].exception) {
			out.exception = vm.getExceptionInfo();
			if (out.exception) out.errorMessage = out.exception->message;
		}
		out.errorCodeEnum = (vm.terminationErrorCode != ErrorCode::None)
		                        ? vm.terminationErrorCode
		                        : ErrorCode::RuntimeError;
		out.errorCode = errorCodeToString(out.errorCodeEnum);
		if (out.errorMessage.empty() && !vm.terminationMessage.empty()) {
			out.errorMessage = vm.terminationMessage;
		}
	}

	lastReportStale = true;
	lastExecutionReport = ExecutionReport{};
	lastExecutionReport.success = ranOk;
	lastExecutionReport.terminationReason =
	    ranOk ? TerminationReason::Completed
	          : (vm.terminationReason != TerminationReason::NotStarted
	                 ? vm.terminationReason
	                 : TerminationReason::RuntimeError);
	if (!ranOk) {
		lastExecutionReport.errorCode = out.errorCode;
		lastExecutionReport.errorMessage = out.errorMessage;
	} else {
		vm.state = VMState::HALTED;
	}

	out.success = ranOk;
	out.value = ranOk ? std::move(retVal) : RuntimeValue::makeVoid();
	discardProgram();
	if (vm.cancelFlag == defaultCancelToken.raw() && defaultCancelToken.isCancelled()) {
		defaultCancelToken.reset();
	}
	return out;
}

// =========================================================================
// Real Native Batch Execution Core (Single Activation & Cumulative Budgets)
// =========================================================================

BatchExecutionResult ACompiler::executeBatchCore(
    ProgramHandle &program,
    const std::vector<std::map<std::string, RuntimeValue>> *inputsBatch,
    Function *directEntryFunc,
    const std::vector<std::vector<RuntimeValue>> *argsBatch,
    const std::vector<std::map<std::string, RuntimeValue>> *namedArgsBatch,
    const BatchExecutionOptions &options,
    bool skipUserTopLevel) {
	BatchExecutionResult batch;
	const size_t total = inputsBatch ? inputsBatch->size()
	                                 : (argsBatch ? argsBatch->size()
	                                              : (namedArgsBatch ? namedArgsBatch->size() : 0));
	batch.summary.totalCount = total;

	std::string validErr;
	ErrorCode validCode = program.checkValidity(validErr);
	if (validCode != ErrorCode::None) {
		batch.summary.success = false;
		batch.summary.terminationReason = TerminationReason::InternalError;
		batch.summary.errorCode = errorCodeToString(validCode);
		batch.summary.errorMessage = validErr;
		batch.summary.skippedCount = total;
		return batch;
	}

	if (total > options.maxItems) {
		batch.summary.success = false;
		batch.summary.terminationReason = TerminationReason::InternalError;
		batch.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
		batch.summary.errorMessage =
		    "Batch size (" + std::to_string(total) + ") exceeds maxItems (" +
		    std::to_string(options.maxItems) + ")";
		batch.summary.skippedCount = total;
		return batch;
	}

	if (total == 0) {
		batch.summary.success = true;
		batch.summary.terminationReason = TerminationReason::Completed;
		return batch;
	}

	if (options.cancelToken.valid() && options.cancelToken.isCancelled()) {
		batch.summary.success = false;
		batch.summary.cancelled = true;
		batch.summary.cancelledCount = total;
		batch.summary.terminationReason = TerminationReason::Cancelled;
		batch.summary.errorCode = errorCodeToString(ErrorCode::Cancelled);
		batch.summary.errorMessage = "Batch execution cancelled before start";
		batch.results.resize(total);
		for (size_t i = 0; i < total; ++i) {
			batch.results[i].index = i;
			batch.results[i].cancelled = true;
			batch.results[i].errorCode = batch.summary.errorCode;
			batch.results[i].errorMessage = batch.summary.errorMessage;
		}
		return batch;
	}

	requireIdle("execute batch");
	std::string actErr;
	if (!activateProgram(program, actErr)) {
		batch.summary.success = false;
		batch.summary.terminationReason = TerminationReason::InternalError;
		batch.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		batch.summary.errorMessage = actErr;
		batch.summary.skippedCount = total;
		return batch;
	}

	// Pre-validate all items when requested (zero side effects if any item is invalid).
	if (options.validateAllBeforeRun && inputsBatch) {
		for (size_t i = 0; i < total; ++i) {
			const auto &inp = (*inputsBatch)[i];
			if (program.strictInputs) {
				for (const auto &[k, _] : inp) {
					if (program.inputIndexByName.find(k) == program.inputIndexByName.end()) {
						batch.summary.success = false;
						batch.summary.failedCount = 1;
						batch.summary.skippedCount = total - 1;
						batch.summary.terminationReason = TerminationReason::RuntimeError;
						batch.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
						batch.summary.errorMessage = "Item " + std::to_string(i) + ": unknown input '" + k + "'";
						return batch;
					}
				}
			}
			for (const auto &desc : program.inputs) {
				auto it = inp.find(desc.name);
				if (it == inp.end()) {
					if (desc.required && !desc.defaultValue.has_value()) {
						batch.summary.success = false;
						batch.summary.failedCount = 1;
						batch.summary.skippedCount = total - 1;
						batch.summary.terminationReason = TerminationReason::RuntimeError;
						batch.summary.errorCode = errorCodeToString(ErrorCode::InputMissing);
						batch.summary.errorMessage =
						    "Item " + std::to_string(i) + ": missing required input '" + desc.name + "'";
						return batch;
					}
				} else if (!valueMatchesClass(vm.data, it->second, desc.classId, desc.nullable)) {
					batch.summary.success = false;
					batch.summary.failedCount = 1;
					batch.summary.skippedCount = total - 1;
					batch.summary.terminationReason = TerminationReason::RuntimeError;
					batch.summary.errorCode = errorCodeToString(ErrorCode::InputTypeMismatch);
					batch.summary.errorMessage =
					    "Item " + std::to_string(i) + ": invalid type for input '" + desc.name + "'";
					return batch;
				}
			}
		}
	}

	// Host-ceiling guard applied ONCE for the entire batch.
	const uint32_t hostOpcodeCeiling =
#ifdef AUTOLANG_LIMIT_OPCODE
	    vm.limitOpcodeCount;
#else
	    UINT32_MAX;
#endif
	const size_t hostMaxMem = vm.getMaxManagedMemory();
	const uint32_t hostTimeoutMs = vm.getExecutionTimeoutMs();
	const NativeCallLimitConfig prevNativeLimits = vm.nativeCallLimitConfig;
	const TraceConfig prevTrace = vm.traceConfig;
	const CapabilityPolicy prevCap = vm.capabilityPolicy;
	const std::shared_ptr<std::atomic<bool>> prevCancel = vm.cancelFlag;
	std::map<std::string, NativeMockEntry> prevMocks;
	const bool mocksModified = !options.mocks.empty();
	if (mocksModified) {
		prevMocks = configuredMocks;
		for (const auto &[k, v] : options.mocks) {
			configuredMocks[k] = v;
		}
	}

	struct BatchGuard {
		ACompiler &self;
		uint32_t prevOpcode;
		size_t prevMem;
		uint32_t prevTimeout;
		NativeCallLimitConfig prevNative;
		TraceConfig prevTr;
		CapabilityPolicy prevC;
		std::shared_ptr<std::atomic<bool>> prevCan;
		std::map<std::string, NativeMockEntry> prevM;
		bool restoreMocks;
		~BatchGuard() {
#ifdef AUTOLANG_LIMIT_OPCODE
			self.vm.limitOpcodeCount = prevOpcode;
#endif
			self.vm.setMaxManagedMemory(prevMem);
			self.vm.setExecutionTimeoutMs(prevTimeout);
			self.vm.nativeCallLimitConfig = std::move(prevNative);
			self.vm.traceConfig = std::move(prevTr);
			self.vm.capabilityPolicy = std::move(prevC);
			self.vm.setCancelFlag(std::move(prevCan));
			if (restoreMocks) self.configuredMocks = std::move(prevM);
		}
	} batchGuard{*this, hostOpcodeCeiling, hostMaxMem, hostTimeoutMs,
	             prevNativeLimits, prevTrace, prevCap, prevCancel, std::move(prevMocks), mocksModified};

	// Merge per-item ceilings (tighten only, never relax host limits).
	uint32_t perItemOpcode = hostOpcodeCeiling;
	uint32_t perItemTimeout = hostTimeoutMs;
	std::optional<uint64_t> batchNativeCeiling = prevNativeLimits.maxNativeCalls;
	if (options.limits.has_value()) {
		const auto &l = *options.limits;
#ifdef AUTOLANG_LIMIT_OPCODE
		if (l.maxOpcodeCount.has_value()) {
			perItemOpcode = (perItemOpcode == UINT32_MAX)
			                    ? *l.maxOpcodeCount
			                    : std::min(perItemOpcode, *l.maxOpcodeCount);
		}
#endif
		if (l.maxMemoryBytes.has_value()) {
			size_t effMem = (hostMaxMem == SIZE_MAX || hostMaxMem == 0)
			                    ? *l.maxMemoryBytes
			                    : std::min(hostMaxMem, *l.maxMemoryBytes);
			vm.setMaxManagedMemory(effMem);
		}
		if (l.executionTimeoutMs.has_value() && *l.executionTimeoutMs > 0) {
			perItemTimeout = (perItemTimeout == 0)
			                     ? *l.executionTimeoutMs
			                     : std::min(perItemTimeout, *l.executionTimeoutMs);
		}
		if (l.maxNativeCalls.has_value()) {
			batchNativeCeiling = batchNativeCeiling.has_value()
			                         ? std::min(*batchNativeCeiling, *l.maxNativeCalls)
			                         : *l.maxNativeCalls;
		}
		for (const auto &[fn, lim] : l.nativeFunctionLimits) {
			auto it = vm.nativeCallLimitConfig.nativeFunctionLimits.find(fn);
			if (it == vm.nativeCallLimitConfig.nativeFunctionLimits.end()) {
				vm.nativeCallLimitConfig.nativeFunctionLimits[fn] = lim;
			} else {
				it->second = std::min(it->second, lim);
			}
		}
	}
	if (options.totalNativeCallBudget > 0) {
		batchNativeCeiling = batchNativeCeiling.has_value()
		                         ? std::min(*batchNativeCeiling, options.totalNativeCallBudget)
		                         : options.totalNativeCallBudget;
	}
	if (options.trace.has_value()) {
		vm.traceConfig = *options.trace;
	}
	if (options.capabilityPolicy.has_value()) {
		if (prevCap.enabled) {
			CapabilityPolicy merged;
			merged.enabled = true;
			merged.strict = prevCap.strict || options.capabilityPolicy->strict;
			for (const auto &cap : prevCap.allowedCapabilities) {
				if (!options.capabilityPolicy->enabled ||
				    options.capabilityPolicy->hasCapability(cap)) {
					merged.allow(cap);
				}
			}
			vm.capabilityPolicy = std::move(merged);
		} else {
			vm.capabilityPolicy = *options.capabilityPolicy;
		}
	}
	if (options.cancelToken.valid()) {
		vm.setCancelFlag(options.cancelToken.raw());
	}

	// Bind native metadata, mocks & limits ONCE before the batch loop!
	bindNativeMetadataAndMocks(nullptr);
	std::string limitError = bindAndValidateNativeLimits();
	if (!limitError.empty()) {
		batch.summary.success = false;
		batch.summary.terminationReason = TerminationReason::InternalError;
		batch.summary.errorCode = errorCodeToString(ErrorCode::NativeNotFound);
		batch.summary.errorMessage = limitError;
		batch.summary.skippedCount = total;
		return batch;
	}

	const bool wantFullReport = (options.resultMode == ExecutionResultMode::Full);
	const bool wantOutput = options.captureOutput;
	const RuntimeValueConvertOptions convOpts = options.valueOptions.value_or(RuntimeValueConvertOptions{});

	// Resolve entry function once for runBatch with entryPoint.
	Function *entryToCall = directEntryFunc;
	std::string entryName = options.entryPoint.has_value() ? *options.entryPoint : program.entryPoint;
	if (!skipUserTopLevel && !entryToCall && !entryName.empty()) {
		auto itIds = program.exportedByName.find(entryName);
		if (itIds != program.exportedByName.end() && !itIds->second.empty()) {
			FunctionId fid = itIds->second.front();
			for (FunctionId cand : itIds->second) {
				auto itCand = program.exportedById.find(cand);
				if (itCand != program.exportedById.end() && itCand->second.params.empty()) {
					fid = cand;
					break;
				}
			}
			if (fid < vm.data.functions.size()) {
				entryToCall = vm.data.functions[fid];
			}
		}
	}

	const ProgramFunctionInfo *fnInfo = nullptr;
	if (entryToCall) {
		auto itInfo = program.exportedById.find(entryToCall->id);
		if (itInfo != program.exportedById.end()) {
			fnInfo = &itInfo->second;
		}
	}

	batch.results.resize(total);
	++program.counters.batchExecutionCount;
	const auto batchStart = std::chrono::steady_clock::now();
	const bool hasTotalDeadline = (options.totalTimeoutMs > 0);
	const auto totalDeadline = hasTotalDeadline
	                               ? (batchStart + std::chrono::milliseconds(options.totalTimeoutMs))
	                               : std::chrono::steady_clock::time_point{};
	const bool hasTotalOpcodeBudget = (options.totalOpcodeBudget > 0);
	uint64_t remainingBatchOpcodes = options.totalOpcodeBudget;
	std::optional<uint64_t> remainingNativeCalls = batchNativeCeiling;
	size_t retainedResultBytes = 0;

	bool stopped = false;
	bool stopCancelled = false;
	TerminationReason stopReason = TerminationReason::Completed;
	std::string stopCode;
	std::string stopMsg;

	for (size_t i = 0; i < total; ++i) {
		auto &item = batch.results[i];
		item.index = i;

		if (stopped) {
			if (stopCancelled) {
				item.cancelled = true;
				++batch.summary.cancelledCount;
			} else {
				item.skipped = true;
				++batch.summary.skippedCount;
			}
			continue;
		}

		// Cooperative cancellation check before each item
		if (vm.isCancellationRequested()) {
			stopped = true;
			stopCancelled = true;
			stopReason = TerminationReason::Cancelled;
			stopCode = errorCodeToString(ErrorCode::Cancelled);
			stopMsg = "Batch execution cancelled";
			item.cancelled = true;
			item.errorCode = stopCode;
			item.errorMessage = stopMsg;
			++batch.summary.cancelledCount;
			continue;
		}

		// Total batch deadline check
		uint32_t itemTimeout = perItemTimeout;
		if (hasTotalDeadline) {
			auto now = std::chrono::steady_clock::now();
			if (now >= totalDeadline) {
				stopped = true;
				stopReason = TerminationReason::ExecutionTimeout;
				stopCode = errorCodeToString(ErrorCode::LimitTimeout);
				stopMsg = "Batch execution exceeded total timeout";
				item.skipped = true;
				item.errorCode = stopCode;
				item.errorMessage = stopMsg;
				++batch.summary.skippedCount;
				continue;
			}
			auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(totalDeadline - now).count();
			uint32_t remU32 = static_cast<uint32_t>(std::max<int64_t>(1, remMs));
			itemTimeout = (itemTimeout == 0) ? remU32 : std::min(itemTimeout, remU32);
		}
		vm.setExecutionTimeoutMs(itemTimeout);

#ifdef AUTOLANG_LIMIT_OPCODE
		uint32_t itemOpcode = perItemOpcode;
		if (hasTotalOpcodeBudget) {
			if (remainingBatchOpcodes == 0) {
				stopped = true;
				stopReason = TerminationReason::OpcodeLimitExceeded;
				stopCode = errorCodeToString(ErrorCode::LimitOpcode);
				stopMsg = "Batch execution exceeded total opcode budget";
				item.skipped = true;
				item.errorCode = stopCode;
				item.errorMessage = stopMsg;
				++batch.summary.skippedCount;
				continue;
			}
			uint32_t remOp = (remainingBatchOpcodes > static_cast<uint64_t>(UINT32_MAX - 1))
			                     ? (UINT32_MAX - 1)
			                     : static_cast<uint32_t>(remainingBatchOpcodes);
			itemOpcode = (itemOpcode == UINT32_MAX) ? remOp : std::min(itemOpcode, remOp);
		}
		vm.limitOpcodeCount = itemOpcode;
#endif

		if (remainingNativeCalls.has_value()) {
			vm.nativeCallLimitConfig.maxNativeCalls = *remainingNativeCalls;
		}

		// Reset per-item execution state (strict isolation of globals, stack, registers, exceptions)
		resetExecutionStateForProgram();

		// Validate & inject typed inputs for runBatch
		const std::map<std::string, RuntimeValue> *inputValues =
		    inputsBatch ? &(*inputsBatch)[i] : nullptr;
		if (!skipUserTopLevel && (!program.inputs.empty() || (inputValues && !inputValues->empty()))) {
			if (inputValues && program.strictInputs) {
				bool unknownFound = false;
				std::string unknownName;
				for (const auto &[k, _] : *inputValues) {
					if (program.inputIndexByName.find(k) == program.inputIndexByName.end()) {
						unknownFound = true;
						unknownName = k;
						break;
					}
				}
				if (unknownFound) {
					item.success = false;
					item.errorCode = errorCodeToString(ErrorCode::InputValidationError);
					item.errorMessage = "Unknown input '" + unknownName + "'";
					++batch.summary.completedCount;
					++batch.summary.failedCount;
					discardProgram();
					if (!options.continueOnError) {
						stopped = true;
						stopReason = TerminationReason::RuntimeError;
						stopCode = item.errorCode;
						stopMsg = item.errorMessage;
					}
					continue;
				}
			}
			vm.callFrames.index = 0;
			vm.callFrames.objects[0].exception = nullptr;
			auto *tempFrame = vm.callFrames.push();
			tempFrame->func = vm.data.main;
			tempFrame->exception = nullptr;
			tempFrame->fromStackAllocator = 0;
			tempFrame->startStackCount = 0;
			tempFrame->handlerIndex = 0;
			vm.notifier->callFrame = tempFrame;

			bool inputOk = true;
			ErrorCode inputErrCode = ErrorCode::InputValidationError;
			std::string inputErrMsg;
			for (const auto &desc : program.inputs) {
				const RuntimeValue *valPtr = nullptr;
				if (inputValues) {
					auto it = inputValues->find(desc.name);
					if (it != inputValues->end()) valPtr = &it->second;
				}
				if (!valPtr) {
					if (desc.defaultValue.has_value()) {
						valPtr = &(*desc.defaultValue);
					} else if (desc.required) {
						inputOk = false;
						inputErrCode = ErrorCode::InputMissing;
						inputErrMsg = "Missing required input '" + desc.name + "'";
						break;
					} else {
						if (desc.slotId < vm.data.main->maxDeclaration) {
							vm.setGlobalVariables(desc.slotId, DefaultClass::nullObject);
						}
						continue;
					}
				}
				AObject *converted = RuntimeValueConv::runtimeValueToAObject(
				    *vm.notifier, *valPtr, desc.classId, desc.nullable, desc.name, 0, convOpts);
				if (tempFrame->exception || !converted) {
					inputOk = false;
					inputErrCode = (vm.terminationErrorCode != ErrorCode::None)
					                   ? vm.terminationErrorCode
					                   : ErrorCode::InputTypeMismatch;
					if (tempFrame->exception && tempFrame->exception->member &&
					    tempFrame->exception->member->data &&
					    tempFrame->exception->member->data[0] &&
					    tempFrame->exception->member->data[0]->str) {
						auto *s = tempFrame->exception->member->data[0]->str;
						inputErrMsg.assign(s->data, s->size);
					} else {
						inputErrMsg = "Invalid value for input '" + desc.name + "'";
					}
					break;
				}
				converted->retain();
				if (desc.slotId < vm.data.main->maxDeclaration) {
					vm.setGlobalVariables(desc.slotId, converted);
				} else {
					vm.data.manager.release(converted);
				}
			}
			vm.callFrames.pop();
			vm.notifier->callFrame = nullptr;
			if (!inputOk) {
				item.success = false;
				item.errorCode = errorCodeToString(inputErrCode);
				item.errorMessage = inputErrMsg;
				++batch.summary.completedCount;
				++batch.summary.failedCount;
				discardProgram();
				if (!options.continueOnError) {
					stopped = true;
					stopReason = TerminationReason::RuntimeError;
					stopCode = item.errorCode;
					stopMsg = item.errorMessage;
				}
				continue;
			}
		}

		// Optional output capture per item
		std::stringstream captured;
		std::streambuf *oldCerr = wantOutput ? std::cerr.rdbuf(captured.rdbuf()) : nullptr;
		struct ItemCerrGuard {
			std::streambuf *saved;
			~ItemCerrGuard() {
				if (saved) std::cerr.rdbuf(saved);
			}
		} cerrGuard{oldCerr};

		auto itemStart = wantFullReport ? std::chrono::steady_clock::now()
		                                : std::chrono::steady_clock::time_point{};
		bool ranOk = true;
		RuntimeValue returnValue = RuntimeValue::makeVoid();
		try {
			ExecutionScope scope(*this);
			if (skipUserTopLevel) {
				if (program.snapshot.matchesBaselineMain) {
					const size_t baseLen = program.snapshot.baselineMainBytecodes.size();
					const Bytecodes savedBc = vm.data.main->bytecodes;
					vm.data.main->bytecodes.size = static_cast<uint32_t>(baseLen);
					vm.run();
					vm.data.main->bytecodes = savedBc;
				}
			} else {
				vm.run();
			}

			if (vm.callFrames.objects[0].exception || vm.state == VMState::ERR) {
				ranOk = false;
			}

			if (ranOk && entryToCall) {
				std::vector<RuntimeValue> orderedArgs;
				const std::vector<RuntimeValue> *argsToUse = argsBatch ? &(*argsBatch)[i] : nullptr;
				if (namedArgsBatch && fnInfo) {
					const auto &named = (*namedArgsBatch)[i];
					orderedArgs.resize(fnInfo->params.size());
					std::vector<bool> provided(fnInfo->params.size(), false);
					for (const auto &[argName, argVal] : named) {
						bool found = false;
						for (size_t pi = 0; pi < fnInfo->params.size(); ++pi) {
							if (fnInfo->params[pi].name == argName) {
								orderedArgs[pi] = argVal;
								provided[pi] = true;
								found = true;
								break;
							}
						}
						if (!found) {
							ranOk = false;
							item.errorCode = errorCodeToString(ErrorCode::InputValidationError);
							item.errorMessage = "Unknown named argument '" + argName + "'";
							break;
						}
					}
					if (ranOk) {
						for (size_t pi = 0; pi < fnInfo->params.size(); ++pi) {
							if (!provided[pi]) {
								ranOk = false;
								item.errorCode = errorCodeToString(ErrorCode::InputMissing);
								item.errorMessage = "Missing required argument '" + fnInfo->params[pi].name + "'";
								break;
							}
						}
					}
					argsToUse = &orderedArgs;
				}

				if (ranOk) {
					const uint32_t argCount = argsToUse ? static_cast<uint32_t>(argsToUse->size()) : 0;
					const bool prevKeep = host.keepAliveAfterRun;
					host.keepAliveAfterRun = true;
					host.alive = true;
					auto callFrameBase = vm.callFrames.push();
					static Function dummyHost;
					callFrameBase->func = &dummyHost;
					callFrameBase->i = 0;
					callFrameBase->exception = nullptr;
					callFrameBase->fromStackAllocator = static_cast<uint32_t>(vm.stackAllocator.getTop());
					callFrameBase->startStackCount = vm.stack.getSize();
					callFrameBase->handlerIndex = static_cast<uint32_t>(vm.data.allHandlers.size());
					vm.notifier->callFrame = callFrameBase;
					vm.state = VMState::RUNNING;
					const uint32_t baseStack = vm.stack.getSize();

					bool argsOk = true;
					if (argCount != entryToCall->argSize) {
						argsOk = false;
						item.errorCode = errorCodeToString(ErrorCode::ArgumentCountMismatch);
						item.errorMessage = "Function expects " + std::to_string(entryToCall->argSize) +
						                    " argument(s), got " + std::to_string(argCount);
					} else {
						for (uint32_t ai = 0; ai < argCount; ++ai) {
							ClassId expectedCid = entryToCall->args[ai];
							bool paramNullable = (fnInfo && ai < fnInfo->params.size())
							                         ? fnInfo->params[ai].nullable
							                         : false;
							std::string label = (fnInfo && ai < fnInfo->params.size())
							                        ? fnInfo->params[ai].name
							                        : ("arg" + std::to_string(ai));
							AObject *obj = RuntimeValueConv::runtimeValueToAObject(
							    *vm.notifier, (*argsToUse)[ai], expectedCid, paramNullable,
							    label, 0, convOpts);
							if (callFrameBase->exception || !obj) {
								argsOk = false;
								ErrorCode ec = (vm.terminationErrorCode != ErrorCode::None)
								                   ? vm.terminationErrorCode
								                   : ErrorCode::InputTypeMismatch;
								item.errorCode = errorCodeToString(ec);
								if (callFrameBase->exception && callFrameBase->exception->member &&
								    callFrameBase->exception->member->data &&
								    callFrameBase->exception->member->data[0] &&
								    callFrameBase->exception->member->data[0]->str) {
									auto *s = callFrameBase->exception->member->data[0]->str;
									item.errorMessage.assign(s->data, s->size);
								} else {
									item.errorMessage = "Invalid argument '" + label + "'";
								}
								break;
							}
							obj->retain();
							vm.stack.push(obj);
						}
					}

					if (argsOk) {
						vm.callFunction(entryToCall);
						vm.notifier->callFrame = callFrameBase;
						if (callFrameBase->exception || vm.state == VMState::ERR) {
							ranOk = false;
							item.exception = vm.getExceptionInfo(vm.callFrames.getSize() - 1);
							if (item.exception) item.errorMessage = item.exception->message;
							ErrorCode ec = (vm.terminationErrorCode != ErrorCode::None)
							                   ? vm.terminationErrorCode
							                   : ErrorCode::RuntimeError;
							item.errorCode = errorCodeToString(ec);
						} else if (entryToCall->returnId != DefaultClass::voidClassId &&
						           vm.stack.getSize() > baseStack) {
							AObject *retObj = vm.stack.pop();
							std::string convErr;
							returnValue = RuntimeValueConv::aobjectToRuntimeValue(
							    *vm.notifier, retObj, convErr, convOpts);
							vm.data.manager.release(retObj);
							if (!convErr.empty()) {
								ranOk = false;
								item.errorCode = errorCodeToString(ErrorCode::RuntimeError);
								item.errorMessage = convErr;
							}
						}
					} else {
						ranOk = false;
						while (vm.stack.getSize() > baseStack) {
							vm.data.manager.release(vm.stack.pop());
						}
					}

					vm.callFrames.pop();
					vm.notifier->callFrame = nullptr;
					host.keepAliveAfterRun = prevKeep;
					host.alive = false;
				}
			}
		} catch (const std::exception &e) {
			ranOk = false;
			item.errorCode = errorCodeToString(ErrorCode::InternalError);
			item.errorMessage = e.what();
			if (vm.terminationReason == TerminationReason::NotStarted) {
				vm.terminationReason = TerminationReason::InternalError;
				vm.terminationErrorCode = ErrorCode::InternalError;
				vm.terminationMessage = e.what();
			}
		}

		// Accumulate real resource usage across items
		const uint64_t itemOps = vm.getExecutedOpcodes();
		batch.summary.totalExecutedOpcodes += itemOps;
		batch.summary.totalNativeCalls += vm.nativeCallCount;
		batch.summary.rejectedNativeCalls += vm.rejectedNativeCallCount;
		batch.summary.peakManagedMemoryBytes = std::max(
		    batch.summary.peakManagedMemoryBytes,
		    vm.data.manager.areaAllocator.peakManagedMemory);
		if (hasTotalOpcodeBudget) {
			remainingBatchOpcodes =
			    (itemOps >= remainingBatchOpcodes) ? 0 : (remainingBatchOpcodes - itemOps);
		}
		if (remainingNativeCalls.has_value()) {
			remainingNativeCalls = (vm.nativeCallCount >= *remainingNativeCalls)
			                           ? 0
			                           : (*remainingNativeCalls - vm.nativeCallCount);
		}

		if (!ranOk && !item.exception.has_value() && vm.callFrames.objects[0].exception) {
			item.exception = vm.getExceptionInfo();
			if (item.exception && item.errorMessage.empty()) {
				item.errorMessage = item.exception->message;
			}
		}

		if (wantFullReport) {
			double itemMs = std::chrono::duration<double, std::milli>(
			                    std::chrono::steady_clock::now() - itemStart)
			                    .count();
			if (ranOk) {
				vm.state = VMState::HALTED;
				exceptionMessage = nullptr;
				lastExceptionInfo = std::nullopt;
			}
			captureExecutionReport(itemMs, false);
			item.report = lastExecutionReport;
			item.report->success = ranOk;
		} else if (ranOk) {
			vm.state = VMState::HALTED;
		}

		TerminationReason itemTerm =
		    ranOk ? TerminationReason::Completed
		          : (vm.terminationReason != TerminationReason::NotStarted
		                 ? vm.terminationReason
		                 : TerminationReason::RuntimeError);

		item.success = ranOk;
		++batch.summary.completedCount;
		++program.counters.batchItemCount;
		if (ranOk) {
			item.value = std::move(returnValue);
			if (wantOutput) item.output = captured.str();
			++batch.summary.successCount;
			retainedResultBytes += estimateRuntimeValueBytes(item.value) + item.output.size();
		} else {
			if (item.errorCode.empty()) {
				ErrorCode ec = (vm.terminationErrorCode != ErrorCode::None)
				                   ? vm.terminationErrorCode
				                   : ErrorCode::RuntimeError;
				item.errorCode = errorCodeToString(ec);
			}
			if (item.errorMessage.empty() && !vm.terminationMessage.empty()) {
				item.errorMessage = vm.terminationMessage;
			}
			if (itemTerm == TerminationReason::Cancelled) {
				item.cancelled = true;
				++batch.summary.cancelledCount;
			} else {
				++batch.summary.failedCount;
			}
		}

		discardProgram();

		// Enforce retained result memory limit
		if (options.maxResultBytes > 0 && retainedResultBytes > options.maxResultBytes) {
			stopped = true;
			batch.summary.truncated = true;
			stopReason = TerminationReason::MemoryLimitExceeded;
			stopCode = errorCodeToString(ErrorCode::MemoryLimitExceeded);
			stopMsg = "Batch retained result memory exceeded maxResultBytes";
		} else if (!ranOk) {
			// Fatal terminations ALWAYS stop the batch, even when continueOnError is true.
			if (isFatalBatchTermination(itemTerm)) {
				stopped = true;
				stopCancelled = (itemTerm == TerminationReason::Cancelled);
				stopReason = itemTerm;
				stopCode = item.errorCode;
				stopMsg = item.errorMessage;
			} else if (!options.continueOnError) {
				stopped = true;
				stopReason = itemTerm;
				stopCode = item.errorCode;
				stopMsg = item.errorMessage;
			}
		}
	}

	const auto batchEnd = std::chrono::steady_clock::now();
	batch.summary.totalExecutionTimeMs =
	    std::chrono::duration<double, std::milli>(batchEnd - batchStart).count();
	batch.summary.cancelled = (batch.summary.cancelledCount > 0) || stopCancelled;
	batch.summary.success = (batch.summary.failedCount == 0 &&
	                         batch.summary.skippedCount == 0 &&
	                         batch.summary.cancelledCount == 0 &&
	                         !batch.summary.truncated);
	if (!batch.summary.success) {
		batch.summary.terminationReason =
		    (stopReason != TerminationReason::Completed) ? stopReason : TerminationReason::RuntimeError;
		batch.summary.errorCode = stopCode;
		batch.summary.errorMessage = stopMsg;
	} else {
		batch.summary.terminationReason = TerminationReason::Completed;
	}
	if (vm.cancelFlag == defaultCancelToken.raw() && defaultCancelToken.isCancelled()) {
		defaultCancelToken.reset();
	}
	lastReportStale = !wantFullReport;
	return batch;
}

// =========================================================================
// Numeric Columnar Batch Core (Contiguous Typed Arrays, Zero RuntimeValue)
// =========================================================================

NumericBatchResult ACompiler::executeNumericBatchCore(
    ProgramHandle &program,
    const std::vector<NumericColumnInput> &columns,
    Function *directEntryFunc,
    const BatchExecutionOptions &options,
    bool skipUserTopLevel) {
	NumericBatchResult out;

	std::string validErr;
	ErrorCode validCode = program.checkValidity(validErr);
	if (validCode != ErrorCode::None) {
		out.summary.success = false;
		out.summary.terminationReason = TerminationReason::InternalError;
		out.summary.errorCode = errorCodeToString(validCode);
		out.summary.errorMessage = validErr;
		return out;
	}

	if (columns.empty()) {
		out.summary.success = true;
		out.summary.terminationReason = TerminationReason::Completed;
		return out;
	}

	const size_t total = columns[0].length;
	out.summary.totalCount = total;
	for (const auto &col : columns) {
		if (col.length != total) {
			out.summary.success = false;
			out.summary.terminationReason = TerminationReason::RuntimeError;
			out.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
			out.summary.errorMessage = "Numeric column length mismatch for '" + col.name + "'";
			return out;
		}
		bool validPtr = (col.length == 0) ||
		                (col.kind == NumericColumnKind::Float64 && col.f64Data != nullptr) ||
		                (col.kind == NumericColumnKind::Int32 && col.i32Data != nullptr) ||
		                (col.kind == NumericColumnKind::Int64 && col.i64Data != nullptr) ||
		                (col.kind == NumericColumnKind::Bool && col.boolData != nullptr);
		if (!validPtr) {
			out.summary.success = false;
			out.summary.terminationReason = TerminationReason::RuntimeError;
			out.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
			out.summary.errorMessage = "Null column buffer for '" + col.name + "'";
			return out;
		}
	}
	if (total > options.maxItems) {
		out.summary.success = false;
		out.summary.terminationReason = TerminationReason::InternalError;
		out.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
		out.summary.errorMessage =
		    "Batch size (" + std::to_string(total) + ") exceeds maxItems (" +
		    std::to_string(options.maxItems) + ")";
		return out;
	}
	if (total == 0) {
		out.summary.success = true;
		out.summary.terminationReason = TerminationReason::Completed;
		return out;
	}

	requireIdle("execute numeric batch");
	std::string actErr;
	if (!activateProgram(program, actErr)) {
		out.summary.success = false;
		out.summary.terminationReason = TerminationReason::InternalError;
		out.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		out.summary.errorMessage = actErr;
		return out;
	}

	// Validate columns against program inputs or function parameters
	struct BoundCol {
		size_t colIdx = 0;
		uint32_t slotId = 0;
		ClassId classId = 0;
		NumericColumnKind kind = NumericColumnKind::Float64;
	};
	std::vector<BoundCol> boundCols;
	boundCols.reserve(columns.size());

	if (directEntryFunc) {
		if (columns.size() != directEntryFunc->argSize) {
			out.summary.success = false;
			out.summary.terminationReason = TerminationReason::RuntimeError;
			out.summary.errorCode = errorCodeToString(ErrorCode::ArgumentCountMismatch);
			out.summary.errorMessage = "Function expects " + std::to_string(directEntryFunc->argSize) +
			                           " column(s), got " + std::to_string(columns.size());
			return out;
		}
		for (size_t ci = 0; ci < columns.size(); ++ci) {
			ClassId expected = directEntryFunc->args[ci];
			NumericColumnKind k = columns[ci].kind;
			bool ok = (expected == DefaultClass::floatClassId &&
			           (k == NumericColumnKind::Float64 || k == NumericColumnKind::Int32 ||
			            k == NumericColumnKind::Int64)) ||
			          (expected == DefaultClass::intClassId &&
			           (k == NumericColumnKind::Int32 || k == NumericColumnKind::Int64)) ||
			          (expected == DefaultClass::boolClassId && k == NumericColumnKind::Bool);
			if (!ok) {
				out.summary.success = false;
				out.summary.terminationReason = TerminationReason::RuntimeError;
				out.summary.errorCode = errorCodeToString(ErrorCode::InputTypeMismatch);
				out.summary.errorMessage = "Column type mismatch at argument " + std::to_string(ci);
				return out;
			}
			boundCols.push_back({ci, static_cast<uint32_t>(ci), expected, k});
		}
	} else {
		if (program.strictInputs) {
			for (const auto &col : columns) {
				if (program.inputIndexByName.find(col.name) == program.inputIndexByName.end()) {
					out.summary.success = false;
					out.summary.terminationReason = TerminationReason::RuntimeError;
					out.summary.errorCode = errorCodeToString(ErrorCode::InputValidationError);
					out.summary.errorMessage = "Unknown input column '" + col.name + "'";
					return out;
				}
			}
		}
		for (const auto &desc : program.inputs) {
			bool found = false;
			for (size_t ci = 0; ci < columns.size(); ++ci) {
				if (columns[ci].name == desc.name) {
					found = true;
					NumericColumnKind k = columns[ci].kind;
					bool ok = (desc.classId == DefaultClass::floatClassId &&
					           (k == NumericColumnKind::Float64 || k == NumericColumnKind::Int32 ||
					            k == NumericColumnKind::Int64)) ||
					          (desc.classId == DefaultClass::intClassId &&
					           (k == NumericColumnKind::Int32 || k == NumericColumnKind::Int64)) ||
					          (desc.classId == DefaultClass::boolClassId && k == NumericColumnKind::Bool);
					if (!ok) {
						out.summary.success = false;
						out.summary.terminationReason = TerminationReason::RuntimeError;
						out.summary.errorCode = errorCodeToString(ErrorCode::InputTypeMismatch);
						out.summary.errorMessage = "Column type mismatch for input '" + desc.name + "'";
						return out;
					}
					boundCols.push_back({ci, desc.slotId, desc.classId, k});
					break;
				}
			}
			if (!found && desc.required && !desc.defaultValue.has_value()) {
				out.summary.success = false;
				out.summary.terminationReason = TerminationReason::RuntimeError;
				out.summary.errorCode = errorCodeToString(ErrorCode::InputMissing);
				out.summary.errorMessage = "Missing required input column '" + desc.name + "'";
				return out;
			}
		}
	}

	Function *entryToCall = directEntryFunc;
	std::string entryName = options.entryPoint.has_value() ? *options.entryPoint : program.entryPoint;
	if (!skipUserTopLevel && !entryToCall && !entryName.empty()) {
		auto itIds = program.exportedByName.find(entryName);
		if (itIds != program.exportedByName.end() && !itIds->second.empty()) {
			FunctionId fid = itIds->second.front();
			if (fid < vm.data.functions.size()) entryToCall = vm.data.functions[fid];
		}
	}

	// Host-ceiling guard once
	const uint32_t hostOpcodeCeiling =
#ifdef AUTOLANG_LIMIT_OPCODE
	    vm.limitOpcodeCount;
#else
	    UINT32_MAX;
#endif
	const uint32_t hostTimeoutMs = vm.getExecutionTimeoutMs();
	const auto prevCancel = vm.cancelFlag;
	const auto prevCap = vm.capabilityPolicy;
	const auto prevNativeLimits = vm.nativeCallLimitConfig;
	struct NumGuard {
		ACompiler &self;
		uint32_t prevOp;
		uint32_t prevTo;
		std::shared_ptr<std::atomic<bool>> prevCan;
		CapabilityPolicy prevCapPol;
		NativeCallLimitConfig prevNat;
		~NumGuard() {
#ifdef AUTOLANG_LIMIT_OPCODE
			self.vm.limitOpcodeCount = prevOp;
#endif
			self.vm.setExecutionTimeoutMs(prevTo);
			self.vm.setCancelFlag(std::move(prevCan));
			self.vm.capabilityPolicy = std::move(prevCapPol);
			self.vm.nativeCallLimitConfig = std::move(prevNat);
		}
	} guard{*this, hostOpcodeCeiling, hostTimeoutMs, prevCancel, prevCap, prevNativeLimits};

	if (options.cancelToken.valid()) vm.setCancelFlag(options.cancelToken.raw());
	if (options.capabilityPolicy.has_value()) {
		if (prevCap.enabled) {
			CapabilityPolicy merged;
			merged.enabled = true;
			merged.strict = prevCap.strict || options.capabilityPolicy->strict;
			for (const auto &cap : prevCap.allowedCapabilities) {
				if (!options.capabilityPolicy->enabled ||
				    options.capabilityPolicy->hasCapability(cap)) {
					merged.allow(cap);
				}
			}
			vm.capabilityPolicy = std::move(merged);
		} else {
			vm.capabilityPolicy = *options.capabilityPolicy;
		}
	}

	bindNativeMetadataAndMocks(nullptr);
	std::string limitError = bindAndValidateNativeLimits();
	if (!limitError.empty()) {
		out.summary.success = false;
		out.summary.terminationReason = TerminationReason::InternalError;
		out.summary.errorCode = errorCodeToString(ErrorCode::NativeNotFound);
		out.summary.errorMessage = limitError;
		return out;
	}

	out.statuses.assign(total, 2); // default skipped
	out.valueKinds.assign(total, 0);
	out.f64Values.assign(total, 0.0);
	out.i64Values.assign(total, 0);

	++program.counters.batchExecutionCount;
	const auto batchStart = std::chrono::steady_clock::now();
	const bool hasTotalDeadline = (options.totalTimeoutMs > 0);
	const auto totalDeadline = hasTotalDeadline
	                               ? (batchStart + std::chrono::milliseconds(options.totalTimeoutMs))
	                               : std::chrono::steady_clock::time_point{};
	uint64_t remainingBatchOpcodes = options.totalOpcodeBudget;
	const bool hasTotalOpcodeBudget = (options.totalOpcodeBudget > 0);
	const uint32_t perItemOpcode =
#ifdef AUTOLANG_LIMIT_OPCODE
	    (options.limits && options.limits->maxOpcodeCount.has_value())
	        ? ((hostOpcodeCeiling == UINT32_MAX) ? *options.limits->maxOpcodeCount
	                                             : std::min(hostOpcodeCeiling, *options.limits->maxOpcodeCount))
	        : hostOpcodeCeiling;
#else
	    UINT32_MAX;
#endif
	const uint32_t perItemTimeout =
	    (options.limits && options.limits->executionTimeoutMs.has_value() &&
	     *options.limits->executionTimeoutMs > 0)
	        ? ((hostTimeoutMs == 0) ? *options.limits->executionTimeoutMs
	                                : std::min(hostTimeoutMs, *options.limits->executionTimeoutMs))
	        : hostTimeoutMs;

	auto makeColObj = [&](const BoundCol &bc, size_t idx) -> AObject * {
		const auto &col = columns[bc.colIdx];
		if (bc.classId == DefaultClass::floatClassId) {
			double v = (bc.kind == NumericColumnKind::Float64)
			               ? col.f64Data[idx]
			               : (bc.kind == NumericColumnKind::Int32
			                      ? static_cast<double>(col.i32Data[idx])
			                      : static_cast<double>(col.i64Data[idx]));
			return vm.notifier->createFloat(v);
		}
		if (bc.classId == DefaultClass::intClassId) {
			int64_t v = (bc.kind == NumericColumnKind::Int32)
			                ? static_cast<int64_t>(col.i32Data[idx])
			                : col.i64Data[idx];
			return vm.notifier->createInt(v);
		}
		return vm.notifier->createBool(col.boolData[idx] != 0);
	};

	bool stopped = false;
	TerminationReason stopReason = TerminationReason::Completed;
	std::string stopCode;
	std::string stopMsg;

	for (size_t i = 0; i < total; ++i) {
		if (stopped) {
			if (stopReason == TerminationReason::Cancelled) {
				out.statuses[i] = 3;
				++out.summary.cancelledCount;
			} else {
				out.statuses[i] = 2;
				++out.summary.skippedCount;
			}
			continue;
		}
		if (vm.isCancellationRequested()) {
			stopped = true;
			stopReason = TerminationReason::Cancelled;
			stopCode = errorCodeToString(ErrorCode::Cancelled);
			stopMsg = "Batch execution cancelled";
			out.statuses[i] = 3;
			++out.summary.cancelledCount;
			continue;
		}
		if (hasTotalDeadline) {
			auto now = std::chrono::steady_clock::now();
			if (now >= totalDeadline) {
				stopped = true;
				stopReason = TerminationReason::ExecutionTimeout;
				stopCode = errorCodeToString(ErrorCode::LimitTimeout);
				stopMsg = "Batch execution exceeded total timeout";
				out.statuses[i] = 2;
				++out.summary.skippedCount;
				continue;
			}
			auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(totalDeadline - now).count();
			uint32_t remU32 = static_cast<uint32_t>(std::max<int64_t>(1, remMs));
			vm.setExecutionTimeoutMs((perItemTimeout == 0) ? remU32 : std::min(perItemTimeout, remU32));
		} else {
			vm.setExecutionTimeoutMs(perItemTimeout);
		}
#ifdef AUTOLANG_LIMIT_OPCODE
		if (hasTotalOpcodeBudget) {
			if (remainingBatchOpcodes == 0) {
				stopped = true;
				stopReason = TerminationReason::OpcodeLimitExceeded;
				stopCode = errorCodeToString(ErrorCode::LimitOpcode);
				stopMsg = "Batch execution exceeded total opcode budget";
				out.statuses[i] = 2;
				++out.summary.skippedCount;
				continue;
			}
			uint32_t remOp = (remainingBatchOpcodes > static_cast<uint64_t>(UINT32_MAX - 1))
			                     ? (UINT32_MAX - 1)
			                     : static_cast<uint32_t>(remainingBatchOpcodes);
			vm.limitOpcodeCount = (perItemOpcode == UINT32_MAX) ? remOp : std::min(perItemOpcode, remOp);
		} else {
			vm.limitOpcodeCount = perItemOpcode;
		}
#endif

		resetExecutionStateForProgram();

		// Inject column inputs for runBatchColumns
		if (!directEntryFunc) {
			for (const auto &bc : boundCols) {
				AObject *obj = makeColObj(bc, i);
				obj->retain();
				if (bc.slotId < vm.data.main->maxDeclaration) {
					vm.setGlobalVariables(bc.slotId, obj);
				} else {
					vm.data.manager.release(obj);
				}
			}
		}

		bool ranOk = true;
		try {
			ExecutionScope scope(*this);
			if (skipUserTopLevel) {
				if (program.snapshot.matchesBaselineMain) {
					const size_t baseLen = program.snapshot.baselineMainBytecodes.size();
					const Bytecodes savedBc = vm.data.main->bytecodes;
					vm.data.main->bytecodes.size = static_cast<uint32_t>(baseLen);
					vm.run();
					vm.data.main->bytecodes = savedBc;
				}
			} else {
				vm.run();
			}
			if (vm.callFrames.objects[0].exception || vm.state == VMState::ERR) {
				ranOk = false;
			} else if (entryToCall) {
				const bool prevKeep = host.keepAliveAfterRun;
				host.keepAliveAfterRun = true;
				host.alive = true;
				auto callFrameBase = vm.callFrames.push();
				static Function dummyHost;
				callFrameBase->func = &dummyHost;
				callFrameBase->i = 0;
				callFrameBase->exception = nullptr;
				callFrameBase->fromStackAllocator = static_cast<uint32_t>(vm.stackAllocator.getTop());
				callFrameBase->startStackCount = vm.stack.getSize();
				callFrameBase->handlerIndex = static_cast<uint32_t>(vm.data.allHandlers.size());
				vm.notifier->callFrame = callFrameBase;
				vm.state = VMState::RUNNING;
				const uint32_t baseStack = vm.stack.getSize();

				if (directEntryFunc) {
					for (const auto &bc : boundCols) {
						AObject *obj = makeColObj(bc, i);
						obj->retain();
						vm.stack.push(obj);
					}
				}
				vm.callFunction(entryToCall);
				vm.notifier->callFrame = callFrameBase;
				if (callFrameBase->exception || vm.state == VMState::ERR) {
					ranOk = false;
				} else if (entryToCall->returnId != DefaultClass::voidClassId &&
				           vm.stack.getSize() > baseStack) {
					AObject *retObj = vm.stack.pop();
					if (!retObj || retObj->type == DefaultClass::nullClassId) {
						out.valueKinds[i] = 1; // null
					} else if (retObj->type == DefaultClass::intClassId) {
						out.valueKinds[i] = 2; // int64
						out.i64Values[i] = retObj->i;
						out.f64Values[i] = static_cast<double>(retObj->i);
					} else if (retObj->type == DefaultClass::floatClassId) {
						out.valueKinds[i] = 3; // float64
						out.f64Values[i] = retObj->f;
					} else if (retObj->type == DefaultClass::boolClassId) {
						out.valueKinds[i] = 4; // bool
						out.i64Values[i] = retObj->b ? 1 : 0;
						out.f64Values[i] = retObj->b ? 1.0 : 0.0;
					} else {
						ranOk = false;
						out.errors.push_back({i, errorCodeToString(ErrorCode::RuntimeError),
						                      "Numeric batch return value is not a scalar primitive"});
					}
					vm.data.manager.release(retObj);
				}
				vm.callFrames.pop();
				vm.notifier->callFrame = nullptr;
				host.keepAliveAfterRun = prevKeep;
				host.alive = false;
			}
		} catch (const std::exception &e) {
			ranOk = false;
			out.errors.push_back({i, errorCodeToString(ErrorCode::InternalError), e.what()});
		}

		const uint64_t itemOps = vm.getExecutedOpcodes();
		out.summary.totalExecutedOpcodes += itemOps;
		out.summary.totalNativeCalls += vm.nativeCallCount;
		out.summary.rejectedNativeCalls += vm.rejectedNativeCallCount;
		out.summary.peakManagedMemoryBytes = std::max(
		    out.summary.peakManagedMemoryBytes,
		    vm.data.manager.areaAllocator.peakManagedMemory);
		if (hasTotalOpcodeBudget) {
			remainingBatchOpcodes =
			    (itemOps >= remainingBatchOpcodes) ? 0 : (remainingBatchOpcodes - itemOps);
		}

		++out.summary.completedCount;
		++program.counters.batchItemCount;
		if (ranOk) {
			out.statuses[i] = 0;
			++out.summary.successCount;
			vm.state = VMState::HALTED;
		} else {
			TerminationReason itemTerm =
			    (vm.terminationReason != TerminationReason::NotStarted)
			        ? vm.terminationReason
			        : TerminationReason::RuntimeError;
			ErrorCode ec = (vm.terminationErrorCode != ErrorCode::None)
			                   ? vm.terminationErrorCode
			                   : ErrorCode::RuntimeError;
			std::string eCode = errorCodeToString(ec);
			std::string eMsg = vm.terminationMessage;
			if (eMsg.empty() && vm.callFrames.objects[0].exception) {
				auto info = vm.getExceptionInfo();
				if (info) eMsg = info->message;
			}
			if (out.errors.empty() || out.errors.back().index != i) {
				out.errors.push_back({i, eCode, eMsg});
			}
			if (itemTerm == TerminationReason::Cancelled) {
				out.statuses[i] = 3;
				++out.summary.cancelledCount;
			} else {
				out.statuses[i] = 1;
				++out.summary.failedCount;
			}
			if (isFatalBatchTermination(itemTerm) || !options.continueOnError) {
				stopped = true;
				stopReason = itemTerm;
				stopCode = eCode;
				stopMsg = eMsg;
			}
		}
		discardProgram();
	}

	out.summary.totalExecutionTimeMs =
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - batchStart).count();
	out.summary.cancelled = (out.summary.cancelledCount > 0) || (stopReason == TerminationReason::Cancelled);
	out.summary.success = (out.summary.failedCount == 0 &&
	                       out.summary.skippedCount == 0 &&
	                       out.summary.cancelledCount == 0);
	out.summary.terminationReason = out.summary.success ? TerminationReason::Completed : stopReason;
	if (!out.summary.success) {
		out.summary.errorCode = stopCode;
		out.summary.errorMessage = stopMsg;
	}
	if (vm.cancelFlag == defaultCancelToken.raw() && defaultCancelToken.isCancelled()) {
		defaultCancelToken.reset();
	}
	lastReportStale = true;
	return out;
}

// =========================================================================
// ProgramHandle & ProgramFunctionHandle methods
// =========================================================================

ErrorCode ProgramHandle::checkValidity(std::string &outMessage) const {
	if (disposed) {
		outMessage = "Compiled program has been disposed";
		return ErrorCode::ProgramDisposed;
	}
	if (!compilerState || !compilerState->alive.load(std::memory_order_acquire) ||
	    !compilerState->compiler) {
		outMessage = "Owning compiler has been disposed";
		return ErrorCode::CompilerDisposed;
	}
	if (stampedLibraryGen != compilerState->libraryGeneration) {
		outMessage = "Native library bindings changed since this program was compiled";
		return ErrorCode::ProgramBindingMismatch;
	}
	if (stampedCompilerGen != compilerState->compilerGeneration) {
		outMessage = "Compiler configuration or baseline changed since this program was compiled";
		return ErrorCode::ProgramInvalidated;
	}
	return ErrorCode::None;
}

bool ProgramHandle::isValid() const noexcept {
	std::string dummy;
	return checkValidity(dummy) == ErrorCode::None;
}

ProgramExecutionResult ProgramHandle::run(
    const std::map<std::string, RuntimeValue> &inputValues,
    const ProgramExecutionOptions &options) {
	++counters.runCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}
	return compilerState->compiler->executeActiveProgram(
	    *this, &inputValues, options, nullptr, nullptr, nullptr, false);
}

ProgramExecutionResult ProgramHandle::call(
    const std::string &funcName,
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}

	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::FunctionNotFound,
		                TerminationReason::RuntimeError,
		                "Function '" + funcName + "' not found in compiled program");
		return res;
	}

	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::ProgramInvalidated,
		                TerminationReason::InternalError, actErr);
		return res;
	}

	// Resolve overload by arg count first, then by exact type match if multiple share arg count.
	std::vector<FunctionId> arityMatches;
	for (FunctionId fid : it->second) {
		auto itInfo = exportedById.find(fid);
		if (itInfo != exportedById.end() && itInfo->second.params.size() == args.size()) {
			arityMatches.push_back(fid);
		}
	}
	if (arityMatches.empty()) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::ArgumentCountMismatch,
		                TerminationReason::RuntimeError,
		                "No overload of function '" + funcName + "' accepts " +
		                    std::to_string(args.size()) + " argument(s)");
		return res;
	}

	FunctionId chosenId = arityMatches.front();
	if (arityMatches.size() > 1) {
		std::vector<FunctionId> typeMatches;
		for (FunctionId fid : arityMatches) {
			const auto &info = exportedById.at(fid);
			bool match = true;
			for (size_t i = 0; i < args.size(); ++i) {
				if (!valueMatchesClass(comp->vm.data, args[i], info.params[i].classId,
				                       info.params[i].nullable)) {
					match = false;
					break;
				}
			}
			if (match) typeMatches.push_back(fid);
		}
		if (typeMatches.size() == 1) {
			chosenId = typeMatches.front();
		} else {
			ProgramExecutionResult res;
			buildFailResult(res, ErrorCode::OverloadNotFound,
			                TerminationReason::RuntimeError,
			                "Ambiguous overload for function '" + funcName + "' with " +
			                    std::to_string(args.size()) + " argument(s)");
			return res;
		}
	}

	if (chosenId >= comp->vm.data.functions.size() || !comp->vm.data.functions[chosenId]) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::FunctionNotFound,
		                TerminationReason::RuntimeError,
		                "Resolved function id " + std::to_string(chosenId) + " is unavailable");
		return res;
	}

	return comp->executeActiveProgram(
	    *this, nullptr, options, comp->vm.data.functions[chosenId], &args, nullptr, true);
}

ProgramExecutionResult ProgramHandle::callNamed(
    const std::string &funcName,
    const std::map<std::string, RuntimeValue> &namedArgs,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}

	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::FunctionNotFound,
		                TerminationReason::RuntimeError,
		                "Function '" + funcName + "' not found in compiled program");
		return res;
	}
	FunctionId chosenId = UINT32_MAX;
	for (FunctionId fid : it->second) {
		const auto &info = exportedById.at(fid);
		if (info.params.size() == namedArgs.size()) {
			bool allFound = true;
			for (const auto &[k, _] : namedArgs) {
				bool exists = false;
				for (const auto &p : info.params) {
					if (p.name == k) { exists = true; break; }
				}
				if (!exists) { allFound = false; break; }
			}
			if (allFound) { chosenId = fid; break; }
		}
	}
	if (chosenId == UINT32_MAX) {
		chosenId = it->second.front();
	}

	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::ProgramInvalidated,
		                TerminationReason::InternalError, actErr);
		return res;
	}
	return comp->executeActiveProgram(
	    *this, nullptr, options, comp->vm.data.functions[chosenId], nullptr, &namedArgs, true);
}

ProgramExecutionResult ProgramHandle::callById(
    FunctionId functionId,
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}
	if (exportedById.find(functionId) == exportedById.end()) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::FunctionNotFound,
		                TerminationReason::RuntimeError,
		                "Function id " + std::to_string(functionId) + " is not exported");
		return res;
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::ProgramInvalidated,
		                TerminationReason::InternalError, actErr);
		return res;
	}
	if (functionId >= comp->vm.data.functions.size() || !comp->vm.data.functions[functionId]) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::FunctionNotFound,
		                TerminationReason::RuntimeError,
		                "Function id " + std::to_string(functionId) + " is unavailable");
		return res;
	}
	return comp->executeActiveProgram(
	    *this, nullptr, options, comp->vm.data.functions[functionId], &args, nullptr, true);
}

std::shared_ptr<ProgramFunctionHandle> ProgramHandle::getFunction(
    const std::string &funcName,
    std::optional<uint32_t> argCount) {
	if (!isValid()) return nullptr;
	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) return nullptr;
	for (FunctionId fid : it->second) {
		auto itInfo = exportedById.find(fid);
		if (itInfo == exportedById.end()) continue;
		if (!argCount.has_value() || itInfo->second.params.size() == *argCount) {
			return std::make_shared<ProgramFunctionHandle>(shared_from_this(), itInfo->second);
		}
	}
	return nullptr;
}

std::shared_ptr<ProgramFunctionHandle> ProgramHandle::getFunctionById(FunctionId functionId) {
	if (!isValid()) return nullptr;
	auto itInfo = exportedById.find(functionId);
	if (itInfo == exportedById.end()) return nullptr;
	return std::make_shared<ProgramFunctionHandle>(shared_from_this(), itInfo->second);
}

ProgramDryRunResult ProgramHandle::dryRun(
    const std::map<std::string, RuntimeValue> &inputValues,
    const ProgramDryRunOptions &options) {
	ProgramDryRunResult dr;
	dr.mode = "dry_run";
	dr.simulated = true;

	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		dr.success = false;
		dr.errorCode = errorCodeToString(code);
		dr.errorMessage = err;
		dr.report.success = false;
		dr.report.terminationReason = TerminationReason::InternalError;
		dr.report.errorCode = dr.errorCode;
		dr.report.errorMessage = err;
		return dr;
	}

	ACompiler *comp = compilerState->compiler;
	struct DryRunModeGuard {
		ACompiler &self;
		bool prevMode;
		bool prevStrict;
		DryRunModeGuard(ACompiler &s, bool strict)
		    : self(s), prevMode(s.vm.dryRunMode), prevStrict(s.vm.dryRunStrict) {
			self.vm.dryRunMode = true;
			self.vm.dryRunStrict = strict;
		}
		~DryRunModeGuard() {
			self.vm.dryRunMode = prevMode;
			self.vm.dryRunStrict = prevStrict;
		}
	} modeGuard(*comp, options.strict);

	ProgramExecutionOptions execOpts;
	execOpts.limits = options.limits;
	execOpts.capabilityPolicy = options.capabilityPolicy;
	execOpts.mocks = options.mocks;
	execOpts.cancelToken = options.cancelToken;
	execOpts.entryPoint = options.entryPoint;
	if (options.includeTrace) {
		TraceConfig tc = comp->getTraceConfig();
		tc.enabled = true;
		execOpts.trace = tc;
	}

	auto res = run(inputValues, execOpts);
	dr.success = res.success;
	dr.value = std::move(res.value);
	dr.output = std::move(res.output);
	dr.calls = comp->vm.dryRunCalls;
	dr.report = std::move(res.report);
	dr.executionTraceJson = std::move(res.executionTraceJson);
	dr.diagnosticsJson = std::move(res.diagnosticsJson);
	dr.errorCode = std::move(res.errorCode);
	dr.errorMessage = std::move(res.errorMessage);
	return dr;
}

ProgramIntrospection ProgramHandle::introspect() const {
	ProgramIntrospection info;
	info.programId = id;
	info.sourcePath = sourcePath;
	info.entryPoint = entryPoint;
	std::string reason;
	ErrorCode code = checkValidity(reason);
	info.valid = (code == ErrorCode::None);
	info.invalidReason = reason;
	info.inputs = inputs;
	info.outputType = outputType;
	info.exportedFunctions = snapshot.exportedFunctions;
	info.importedLibraries = importedLibraries;
	info.requiredCapabilities = requiredCapabilities;
	info.sideEffects = sideEffects;
	info.bytecodeSize = snapshot.deltaBytecodes.size();
	info.snapshotBytes = snapshot.estimatedBytes();
	info.functionCount = snapshot.deltaFunctions.size();
	info.classCount = snapshot.deltaClasses.size();
	return info;
}

void ProgramHandle::dispose() noexcept {
	if (disposed) return;
	disposed = true;
	if (compilerState && compilerState->alive.load(std::memory_order_acquire) &&
	    compilerState->compiler && compilerState->compiler->activeProgramId == id) {
		compilerState->compiler->activeProgramId = 0;
		compilerState->compiler->invalidateNativeBindingIndex();
	}
	snapshot = ProgramSnapshot{};
	inputs.clear();
	inputIndexByName.clear();
	exportedByName.clear();
	exportedById.clear();
	compilerState.reset();
}

ProgramHandle::~ProgramHandle() {
	dispose();
}

// ProgramFunctionHandle

ProgramFunctionHandle::ProgramFunctionHandle(std::shared_ptr<ProgramHandle> program,
                                             ProgramFunctionInfo info)
    : program_(program), info_(std::move(info)) {
	if (program) {
		stampedCompilerGen_ = program->stampedCompilerGen;
		stampedLibraryGen_ = program->stampedLibraryGen;
	}
}

ErrorCode ProgramFunctionHandle::checkValidity(std::string &outMessage) const {
	if (disposed_) {
		outMessage = "Function handle has been disposed";
		return ErrorCode::ProgramDisposed;
	}
	auto prog = program_.lock();
	if (!prog) {
		outMessage = "Owning compiled program has been destroyed";
		return ErrorCode::ProgramDisposed;
	}
	return prog->checkValidity(outMessage);
}

bool ProgramFunctionHandle::isValid() const noexcept {
	std::string dummy;
	return checkValidity(dummy) == ErrorCode::None;
}

ProgramExecutionResult ProgramFunctionHandle::call(
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	// Direct dispatch by pre-resolved FunctionId — zero name lookup or overload resolution!
	return prog->callById(info_.id, args, options);
}

ProgramExecutionResult ProgramFunctionHandle::callNamed(
    const std::map<std::string, RuntimeValue> &namedArgs,
    const ProgramExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramExecutionResult res;
		buildFailResult(res, code, TerminationReason::InternalError, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		ProgramExecutionResult res;
		buildFailResult(res, ErrorCode::ProgramInvalidated,
		                TerminationReason::InternalError, actErr);
		return res;
	}
	return comp->executeActiveProgram(
	    *prog, nullptr, options, comp->vm.data.functions[info_.id], nullptr, &namedArgs, true);
}

// =========================================================================
// ProgramHandle & ProgramFunctionHandle Fast Value & Batch Public Methods
// =========================================================================

ProgramValueResult ProgramHandle::runValue(
    const std::map<std::string, RuntimeValue> &inputValues,
    const ProgramExecutionOptions &options) {
	++counters.runCount;
	++counters.valueOnlyCallCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	return compilerState->compiler->executeActiveProgramValue(
	    *this, &inputValues, options, nullptr, nullptr, nullptr, false);
}

ProgramValueResult ProgramHandle::callValue(
    const std::string &funcName,
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	++counters.valueOnlyCallCount;
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::FunctionNotFound,
		                     "Function '" + funcName + "' not found in compiled program");
		return res;
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	std::vector<FunctionId> arityMatches;
	for (FunctionId fid : it->second) {
		auto itInfo = exportedById.find(fid);
		if (itInfo != exportedById.end() && itInfo->second.params.size() == args.size()) {
			arityMatches.push_back(fid);
		}
	}
	if (arityMatches.empty()) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ArgumentCountMismatch,
		                     "No overload of function '" + funcName + "' accepts " +
		                         std::to_string(args.size()) + " argument(s)");
		return res;
	}
	FunctionId chosenId = arityMatches.front();
	if (arityMatches.size() > 1) {
		std::vector<FunctionId> typeMatches;
		for (FunctionId fid : arityMatches) {
			const auto &info = exportedById.at(fid);
			bool match = true;
			for (size_t i = 0; i < args.size(); ++i) {
				if (!valueMatchesClass(comp->vm.data, args[i], info.params[i].classId,
				                       info.params[i].nullable)) {
					match = false;
					break;
				}
			}
			if (match) typeMatches.push_back(fid);
		}
		if (typeMatches.size() == 1) {
			chosenId = typeMatches.front();
		} else {
			ProgramValueResult res;
			buildFailValueResult(res, ErrorCode::OverloadNotFound,
			                     "Ambiguous overload for function '" + funcName + "' with " +
			                         std::to_string(args.size()) + " argument(s)");
			return res;
		}
	}
	return comp->executeActiveProgramValue(
	    *this, nullptr, options, comp->vm.data.functions[chosenId], &args, nullptr, true);
}

ProgramValueResult ProgramHandle::callNamedValue(
    const std::string &funcName,
    const std::map<std::string, RuntimeValue> &namedArgs,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	++counters.valueOnlyCallCount;
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::FunctionNotFound,
		                     "Function '" + funcName + "' not found in compiled program");
		return res;
	}
	FunctionId chosenId = it->second.front();
	for (FunctionId fid : it->second) {
		const auto &info = exportedById.at(fid);
		if (info.params.size() == namedArgs.size()) {
			bool allFound = true;
			for (const auto &[k, _] : namedArgs) {
				bool exists = false;
				for (const auto &p : info.params) {
					if (p.name == k) { exists = true; break; }
				}
				if (!exists) { allFound = false; break; }
			}
			if (allFound) { chosenId = fid; break; }
		}
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	return comp->executeActiveProgramValue(
	    *this, nullptr, options, comp->vm.data.functions[chosenId], nullptr, &namedArgs, true);
}

ProgramValueResult ProgramHandle::callByIdValue(
    FunctionId functionId,
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) {
	++counters.callCount;
	++counters.valueOnlyCallCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	if (exportedById.find(functionId) == exportedById.end()) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::FunctionNotFound,
		                     "Function id " + std::to_string(functionId) + " is not exported");
		return res;
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	return comp->executeActiveProgramValue(
	    *this, nullptr, options, comp->vm.data.functions[functionId], &args, nullptr, true);
}

BatchExecutionResult ProgramHandle::runBatch(
    const std::vector<std::map<std::string, RuntimeValue>> &inputsBatch,
    const BatchExecutionOptions &options) {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = inputsBatch.size();
		res.summary.skippedCount = inputsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	return compilerState->compiler->executeBatchCore(
	    *this, &inputsBatch, nullptr, nullptr, nullptr, options, false);
}

BatchExecutionResult ProgramHandle::callBatch(
    const std::string &funcName,
    const std::vector<std::vector<RuntimeValue>> &argsBatch,
    const BatchExecutionOptions &options) {
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::RuntimeError;
		res.summary.errorCode = errorCodeToString(ErrorCode::FunctionNotFound);
		res.summary.errorMessage = "Function '" + funcName + "' not found in compiled program";
		return res;
	}
	FunctionId chosenId = it->second.front();
	if (!argsBatch.empty()) {
		const auto &first = argsBatch.front();
		std::vector<FunctionId> arityMatches;
		for (FunctionId fid : it->second) {
			auto itInfo = exportedById.find(fid);
			if (itInfo != exportedById.end() && itInfo->second.params.size() == first.size()) {
				arityMatches.push_back(fid);
			}
		}
		if (!arityMatches.empty()) chosenId = arityMatches.front();
	}
	return callByIdBatch(chosenId, argsBatch, options);
}

BatchExecutionResult ProgramHandle::callNamedBatch(
    const std::string &funcName,
    const std::vector<std::map<std::string, RuntimeValue>> &namedArgsBatch,
    const BatchExecutionOptions &options) {
	++counters.functionNameLookupCount;
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = namedArgsBatch.size();
		res.summary.skippedCount = namedArgsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	auto it = exportedByName.find(funcName);
	if (it == exportedByName.end() || it->second.empty()) {
		BatchExecutionResult res;
		res.summary.totalCount = namedArgsBatch.size();
		res.summary.skippedCount = namedArgsBatch.size();
		res.summary.terminationReason = TerminationReason::RuntimeError;
		res.summary.errorCode = errorCodeToString(ErrorCode::FunctionNotFound);
		res.summary.errorMessage = "Function '" + funcName + "' not found in compiled program";
		return res;
	}
	FunctionId chosenId = it->second.front();
	if (!namedArgsBatch.empty()) {
		const auto &first = namedArgsBatch.front();
		for (FunctionId fid : it->second) {
			const auto &info = exportedById.at(fid);
			if (info.params.size() == first.size()) {
				bool allFound = true;
				for (const auto &[k, _] : first) {
					bool exists = false;
					for (const auto &p : info.params) {
						if (p.name == k) { exists = true; break; }
					}
					if (!exists) { allFound = false; break; }
				}
				if (allFound) { chosenId = fid; break; }
			}
		}
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		BatchExecutionResult res;
		res.summary.totalCount = namedArgsBatch.size();
		res.summary.skippedCount = namedArgsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		res.summary.errorMessage = actErr;
		return res;
	}
	return comp->executeBatchCore(
	    *this, nullptr, comp->vm.data.functions[chosenId], nullptr, &namedArgsBatch, options, true);
}

BatchExecutionResult ProgramHandle::callByIdBatch(
    FunctionId functionId,
    const std::vector<std::vector<RuntimeValue>> &argsBatch,
    const BatchExecutionOptions &options) {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	if (exportedById.find(functionId) == exportedById.end()) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::RuntimeError;
		res.summary.errorCode = errorCodeToString(ErrorCode::FunctionNotFound);
		res.summary.errorMessage = "Function id " + std::to_string(functionId) + " is not exported";
		return res;
	}
	ACompiler *comp = compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*this, actErr)) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		res.summary.errorMessage = actErr;
		return res;
	}
	return comp->executeBatchCore(
	    *this, nullptr, comp->vm.data.functions[functionId], &argsBatch, nullptr, options, true);
}

NumericBatchResult ProgramHandle::runBatchColumns(
    const std::vector<NumericColumnInput> &columns,
    const BatchExecutionOptions &options) {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		NumericBatchResult res;
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	return compilerState->compiler->executeNumericBatchCore(
	    *this, columns, nullptr, options, false);
}

ProgramValueResult ProgramFunctionHandle::callValue(
    const std::vector<RuntimeValue> &args,
    const ProgramExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	return prog->callByIdValue(info_.id, args, options);
}

ProgramValueResult ProgramFunctionHandle::callNamedValue(
    const std::map<std::string, RuntimeValue> &namedArgs,
    const ProgramExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	++prog->counters.valueOnlyCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	return comp->executeActiveProgramValue(
	    *prog, nullptr, options, comp->vm.data.functions[info_.id], nullptr, &namedArgs, true);
}

BatchExecutionResult ProgramFunctionHandle::callBatch(
    const std::vector<std::vector<RuntimeValue>> &argsBatch,
    const BatchExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = argsBatch.size();
		res.summary.skippedCount = argsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	return prog->callByIdBatch(info_.id, argsBatch, options);
}

BatchExecutionResult ProgramFunctionHandle::callNamedBatch(
    const std::vector<std::map<std::string, RuntimeValue>> &namedArgsBatch,
    const BatchExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		BatchExecutionResult res;
		res.summary.totalCount = namedArgsBatch.size();
		res.summary.skippedCount = namedArgsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		BatchExecutionResult res;
		res.summary.totalCount = namedArgsBatch.size();
		res.summary.skippedCount = namedArgsBatch.size();
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		res.summary.errorMessage = actErr;
		return res;
	}
	return comp->executeBatchCore(
	    *prog, nullptr, comp->vm.data.functions[info_.id], nullptr, &namedArgsBatch, options, true);
}

NumericBatchResult ProgramFunctionHandle::callBatchColumns(
    const std::vector<NumericColumnInput> &columns,
    const BatchExecutionOptions &options) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		NumericBatchResult res;
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(code);
		res.summary.errorMessage = err;
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		NumericBatchResult res;
		res.summary.terminationReason = TerminationReason::InternalError;
		res.summary.errorCode = errorCodeToString(ErrorCode::ProgramInvalidated);
		res.summary.errorMessage = actErr;
		return res;
	}
	return comp->executeNumericBatchCore(
	    *prog, columns, comp->vm.data.functions[info_.id], options, true);
}

ProgramValueResult ProgramFunctionHandle::callFastFloat2(double a, double b, bool secondIsInt) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	++prog->counters.valueOnlyCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	int64_t iArgs[2] = {0, secondIsInt ? static_cast<int64_t>(b) : 0};
	double fArgs[2] = {a, b};
	uint8_t isF[2] = {1, static_cast<uint8_t>(secondIsInt ? 0 : 1)};
	return comp->executeActiveProgramFastScalar(
	    *prog, comp->vm.data.functions[info_.id], 2, iArgs, fArgs, isF);
}

ProgramValueResult ProgramFunctionHandle::callFastInt2(int64_t a, int64_t b) const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	++prog->counters.valueOnlyCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	int64_t iArgs[2] = {a, b};
	uint8_t isF[2] = {0, 0};
	return comp->executeActiveProgramFastScalar(
	    *prog, comp->vm.data.functions[info_.id], 2, iArgs, nullptr, isF);
}

ProgramValueResult ProgramFunctionHandle::callFast0() const {
	std::string err;
	ErrorCode code = checkValidity(err);
	if (code != ErrorCode::None) {
		ProgramValueResult res;
		buildFailValueResult(res, code, err);
		return res;
	}
	auto prog = program_.lock();
	++prog->counters.functionHandleCallCount;
	++prog->counters.valueOnlyCallCount;
	ACompiler *comp = prog->compilerState->compiler;
	std::string actErr;
	if (!comp->activateProgram(*prog, actErr)) {
		ProgramValueResult res;
		buildFailValueResult(res, ErrorCode::ProgramInvalidated, actErr);
		return res;
	}
	return comp->executeActiveProgramFastScalar(
	    *prog, comp->vm.data.functions[info_.id], 0, nullptr, nullptr, nullptr);
}

void ProgramFunctionHandle::dispose() noexcept {
	disposed_ = true;
	program_.reset();
}

} // namespace Autolang
