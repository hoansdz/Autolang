#ifndef PARSER_CONTEXT_CPP
#define PARSER_CONTEXT_CPP

#include "frontend/parser/ParserContext.hpp"
#include "frontend/ACompiler.hpp"
#include "frontend/parser/Debugger.hpp"

namespace Autolang {

void ParserContext::init(CompiledProgram &compile) {
	static ConstValueNode constValues[3] = {
	    ConstValueNode(0, DefaultClass::nullObject, 0),
	    ConstValueNode(0, DefaultClass::trueObject, 1),
	    ConstValueNode(0, DefaultClass::falseObject, 2)};
	gotoFunction(compile.mainFunctionId);
	mainFunctionId = compile.mainFunctionId;

	lexerString.emplace_back("super");
	lexerString.emplace_back("Int");
	lexerString.emplace_back("Float");
	lexerString.emplace_back("Bool");
	lexerString.emplace_back("Null");
	lexerString.emplace_back("Void");
	lexerString.emplace_back("null");
	lexerString.emplace_back("true");
	lexerString.emplace_back("false");
	lexerString.emplace_back("__FILE__");
	lexerString.emplace_back("__LINE__");
	lexerString.emplace_back("__FUNC__");
	lexerString.emplace_back("__CLASS__");
	lexerString.emplace_back("getClassId");
	lexerString.emplace_back("Array");
	lexerString.emplace_back("Set");
	lexerString.emplace_back("Map");
	lexerString.emplace_back("[]");
	lexerString.emplace_back("get");
	lexerString.emplace_back("set");
	lexerString.emplace_back("contains");
	lexerString.emplace_back("this");
	lexerString.emplace_back("Function");
	lexerString.emplace_back("toString");
	lexerString.emplace_back("arrayOf");
	lexerString.emplace_back("listOf");
	lexerString.emplace_back("mutableListOf");
	lexerString.emplace_back("arrayListOf");
	lexerString.emplace_back("emptyArray");
	lexerString.emplace_back("emptyList");
	lexerString.emplace_back("intArrayOf");
	lexerString.emplace_back("floatArrayOf");
	lexerString.emplace_back("doubleArrayOf");
	lexerString.emplace_back("booleanArrayOf");
	lexerString.emplace_back("stringArrayOf");
	lexerString.emplace_back("longArrayOf");
	lexerString.emplace_back("byteArrayOf");
	lexerString.emplace_back("setOf");
	lexerString.emplace_back("mutableSetOf");
	lexerString.emplace_back("hashSetOf");
	lexerString.emplace_back("linkedSetOf");
	lexerString.emplace_back("emptySet");
	lexerString.emplace_back("mapOf");
	lexerString.emplace_back("mutableMapOf");
	lexerString.emplace_back("hashMapOf");
	lexerString.emplace_back("linkedMapOf");
	lexerString.emplace_back("emptyMap");
	lexerString.emplace_back("Pair");
	lexerString.emplace_back("pairOf");
	lexerString.emplace_back("plus");
	lexerString.emplace_back("minus");
	lexerString.emplace_back("times");
	lexerString.emplace_back("div");
	lexerString.emplace_back("rem");
	lexerString.emplace_back("run");
	lexerString.emplace_back("let");
	lexerString.emplace_back("also");
	lexerString.emplace_back("takeIf");
	lexerString.emplace_back("takeUnless");
	lexerString.emplace_back("apply");
	lexerString.emplace_back("with");
	lexerString.emplace_back("data");
	lexerString.emplace_back("it");
	lexerString.emplace_back("_");
	lexerString.emplace_back("compareTo");
	lexerString.emplace_back("unaryMinus");
	lexerString.emplace_back("unaryPlus");
	lexerString.emplace_back("not");
	lexerString.emplace_back("listOfNotNull");
	lexerString.emplace_back("arrayOfNotNull");
	lexerString.emplace_back("mutableListOfNotNull");
	lexerString.emplace_back("setOfNotNull");
	lexerString.emplace_back("mutableSetOfNotNull");
	lexerString.emplace_back("Char");
	lexerString.emplace_back("key");
	lexerString.emplace_back("value");
	lexerString.emplace_back("entry");
	lexerString.emplace_back("step");
	lexerString.emplace_back("downTo");
	lexerString.emplace_back("isNullOrEmpty");
	lexerString.emplace_back("isNullOrBlank");
	lexerString.emplace_back("isNotNullOrEmpty");
	lexerString.emplace_back("isNotNullOrBlank");
	lexerString.emplace_back("Unit");
	/*
	lexerString.emplace_back("unaryPlus");
	lexerString.emplace_back("unaryMinus");
	lexerString.emplace_back("not");
	lexerString.emplace_back("inc");
	lexerString.emplace_back("dec");
	lexerString.emplace_back("plus");
	lexerString.emplace_back("minus");
	lexerString.emplace_back("times");
	lexerString.emplace_back("div");
	lexerString.emplace_back("rem");
	lexerString.emplace_back("rangeTo");
	lexerString.emplace_back("rangeUntil");
	lexerString.emplace_back("plusAssign");
	lexerString.emplace_back("minusAssign");
	lexerString.emplace_back("timesAssign");
	lexerString.emplace_back("divAssign");
	lexerString.emplace_back("remAssign");
	lexerString.emplace_back("equals");
	lexerString.emplace_back("compareTo");
	lexerString.emplace_back("iterator");
	lexerString.emplace_back("hasNext");
	lexerString.emplace_back("next");
	lexerString.emplace_back("getValue");
	lexerString.emplace_back("setValue");
	lexerString.emplace_back("provideDelegate");
	lexerString.emplace_back("and");
	lexerString.emplace_back("or");
	lexerString.emplace_back("xor");
	*/

	lexerStringMap["super"] = lexerIdsuper;
	lexerStringMap["Int"] = lexerIdInt;
	lexerStringMap["Float"] = lexerIdFloat;
	lexerStringMap["Bool"] = lexerIdBool;
	lexerStringMap["Null"] = lexerIdNull;
	lexerStringMap["Void"] = lexerIdVoid;
	lexerStringMap["Unit"] = lexerIdUnit;
	lexerStringMap["Function"] = lexerIdFunction;
	lexerStringMap["null"] = lexerIdnull;
	lexerStringMap["true"] = lexerIdtrue;
	lexerStringMap["false"] = lexerIdfalse;
	lexerStringMap["__FILE__"] = lexerId__FILE__;
	lexerStringMap["__LINE__"] = lexerId__LINE__;
	lexerStringMap["__FUNC__"] = lexerId__FUNC__;
	lexerStringMap["__CLASS__"] = lexerId__CLASS__;
	lexerStringMap["getClassId"] = lexerIdgetClassId;
	lexerStringMap["Array"] = lexerIdArray;
	lexerStringMap["Set"] = lexerIdSet;
	lexerStringMap["Map"] = lexerIdMap;
	lexerStringMap["[]"] = lexerIdLRBRACKET;
	lexerStringMap["get"] = lexerIdget;
	lexerStringMap["set"] = lexerIdset;
	lexerStringMap["contains"] = lexerIdcontains;
	lexerStringMap["this"] = lexerIdthis;
	lexerStringMap["toString"] = lexerIdtoString;
	lexerStringMap["arrayOf"] = lexerIdarrayOf;
	lexerStringMap["listOf"] = lexerIdlistOf;
	lexerStringMap["mutableListOf"] = lexerIdmutableListOf;
	lexerStringMap["arrayListOf"] = lexerIdarrayListOf;
	lexerStringMap["emptyArray"] = lexerIdemptyArray;
	lexerStringMap["emptyList"] = lexerIdemptyList;
	lexerStringMap["intArrayOf"] = lexerIdintArrayOf;
	lexerStringMap["floatArrayOf"] = lexerIdfloatArrayOf;
	lexerStringMap["doubleArrayOf"] = lexerIddoubleArrayOf;
	lexerStringMap["booleanArrayOf"] = lexerIdbooleanArrayOf;
	lexerStringMap["stringArrayOf"] = lexerIdstringArrayOf;
	lexerStringMap["longArrayOf"] = lexerIdlongArrayOf;
	lexerStringMap["byteArrayOf"] = lexerIdbyteArrayOf;
	lexerStringMap["setOf"] = lexerIdsetOf;
	lexerStringMap["mutableSetOf"] = lexerIdmutableSetOf;
	lexerStringMap["hashSetOf"] = lexerIdhashSetOf;
	lexerStringMap["linkedSetOf"] = lexerIdlinkedSetOf;
	lexerStringMap["emptySet"] = lexerIdemptySet;
	lexerStringMap["mapOf"] = lexerIdmapOf;
	lexerStringMap["mutableMapOf"] = lexerIdmutableMapOf;
	lexerStringMap["hashMapOf"] = lexerIdhashMapOf;
	lexerStringMap["linkedMapOf"] = lexerIdlinkedMapOf;
	lexerStringMap["emptyMap"] = lexerIdemptyMap;
	lexerStringMap["Pair"] = lexerIdPair;
	lexerStringMap["pairOf"] = lexerIdpairOf;
	lexerStringMap["plus"] = lexerIdplus;
	lexerStringMap["minus"] = lexerIdminus;
	lexerStringMap["times"] = lexerIdtimes;
	lexerStringMap["div"] = lexerIddiv;
	lexerStringMap["rem"] = lexerIdrem;
	lexerStringMap["run"] = lexerIdrun;
	lexerStringMap["let"] = lexerIdlet;
	lexerStringMap["also"] = lexerIdalso;
	lexerStringMap["takeIf"] = lexerIdtakeIf;
	lexerStringMap["takeUnless"] = lexerIdtakeUnless;
	lexerStringMap["apply"] = lexerIdapply;
	lexerStringMap["with"] = lexerIdwith;
	lexerStringMap["data"] = lexerIddata;
	lexerStringMap["it"] = lexerIdit;
	lexerStringMap["_"] = lexerIdunderscore;
	lexerStringMap["compareTo"] = lexerIdcompareTo;
	lexerStringMap["unaryMinus"] = lexerIdunaryMinus;
	lexerStringMap["unaryPlus"] = lexerIdunaryPlus;
	lexerStringMap["not"] = lexerIdnot;
	lexerStringMap["listOfNotNull"] = lexerIdlistOfNotNull;
	lexerStringMap["arrayOfNotNull"] = lexerIdarrayOfNotNull;
	lexerStringMap["mutableListOfNotNull"] = lexerIdmutableListOfNotNull;
	lexerStringMap["setOfNotNull"] = lexerIdsetOfNotNull;
	lexerStringMap["mutableSetOfNotNull"] = lexerIdmutableSetOfNotNull;
	lexerStringMap["Char"] = lexerIdChar;
	lexerStringMap["key"] = lexerIdkey;
	lexerStringMap["value"] = lexerIdvalue;
	lexerStringMap["entry"] = lexerIdentry;
	lexerStringMap["step"] = lexerIdstep;
	lexerStringMap["downTo"] = lexerIddownTo;
	lexerStringMap["isNullOrEmpty"] = lexerIdisNullOrEmpty;
	lexerStringMap["isNullOrBlank"] = lexerIdisNullOrBlank;
	lexerStringMap["isNotNullOrEmpty"] = lexerIdisNotNullOrEmpty;
	lexerStringMap["isNotNullOrBlank"] = lexerIdisNotNullOrBlank;
	/*
	lexerStringMap["unaryPlus"] = lexerIdunaryPlus;
	lexerStringMap["unaryMinus"] = lexerIdunaryMinus;
	lexerStringMap["not"] = lexerIdnot;
	lexerStringMap["inc"] = lexerIdinc;
	lexerStringMap["dec"] = lexerIddec;
	lexerStringMap["plus"] = lexerIdplus;
	lexerStringMap["minus"] = lexerIdminus;
	lexerStringMap["times"] = lexerIdtimes;
	lexerStringMap["div"] = lexerIddiv;
	lexerStringMap["rem"] = lexerIdrem;
	lexerStringMap["rangeTo"] = lexerIdrangeTo;
	lexerStringMap["rangeUntil"] = lexerIdrangeUntil;
	lexerStringMap["plusAssign"] = lexerIdplusAssign;
	lexerStringMap["minusAssign"] = lexerIdminusAssign;
	lexerStringMap["timesAssign"] = lexerIdtimesAssign;
	lexerStringMap["divAssign"] = lexerIddivAssign;
	lexerStringMap["remAssign"] = lexerIdremAssign;
	lexerStringMap["equals"] = lexerIdequals;
	lexerStringMap["compareTo"] = lexerIdcompareTo;
	lexerStringMap["iterator"] = lexerIditerator;
	lexerStringMap["hasNext"] = lexerIdhasNext;
	lexerStringMap["next"] = lexerIdnext;
	lexerStringMap["getValue"] = lexerIdgetValue;
	lexerStringMap["setValue"] = lexerIdsetValue;
	lexerStringMap["provideDelegate"] = lexerIdprovideDelegate;
	lexerStringMap["and"] = lexerIdand;
	lexerStringMap["or"] = lexerIdor;
	lexerStringMap["xor"] = lexerIdxor;
	*/

	constValue[lexerIdnull] = &constValues[0];
	constValue[lexerIdtrue] = &constValues[1];
	constValue[lexerIdfalse] = &constValues[2];

	closureScopes.reserve(4);

	{
		using namespace Autolang::DefaultClass;
		using TT = Autolang::Lexer::TokenType;
		binaryOpResultType = {
		    // int, float, bool, char
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::EQEQ), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::NOTEQ), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::LT), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::GT), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::LTE), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::GTE), boolClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::MINUS), intClassId},
		    {makeTuple(charClassId, charClassId, (uint8_t)TT::PLUS), stringClassId},
		    {makeTuple(charClassId, intClassId, (uint8_t)TT::PLUS), charClassId},
		    {makeTuple(charClassId, intClassId, (uint8_t)TT::MINUS), charClassId},
		    {makeTuple(intClassId, charClassId, (uint8_t)TT::PLUS), charClassId},
		    {makeTuple(charClassId, stringClassId, (uint8_t)TT::PLUS), stringClassId},
		    {makeTuple(stringClassId, charClassId, (uint8_t)TT::PLUS), stringClassId},

		    {makeTuple(intClassId, intClassId, (uint8_t)TT::PLUS), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::MINUS), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::STAR), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::SLASH), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::PERCENT),
		     intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::AND), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::OR), intClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::LT), boolClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::GT), boolClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::LTE), boolClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::GTE), boolClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::EQEQ), boolClassId},
		    {makeTuple(intClassId, intClassId, (uint8_t)TT::NOTEQ),
		     boolClassId},

		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::PLUS),
		     floatClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::MINUS),
		     floatClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::STAR),
		     floatClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::SLASH),
		     floatClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::PERCENT),
		     floatClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::LT), boolClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::GT), boolClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::LTE),
		     boolClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::GTE),
		     boolClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::EQEQ),
		     boolClassId},
		    {makeTuple(floatClassId, intClassId, (uint8_t)TT::NOTEQ),
		     boolClassId},

		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::PLUS),
		     floatClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::MINUS),
		     floatClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::STAR),
		     floatClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::SLASH),
		     floatClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::PERCENT),
		     floatClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::LT),
		     boolClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::GT),
		     boolClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::LTE),
		     boolClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::GTE),
		     boolClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::EQEQ),
		     boolClassId},
		    {makeTuple(floatClassId, floatClassId, (uint8_t)TT::NOTEQ),
		     boolClassId},

		    {makeTuple(boolClassId, intClassId, (uint8_t)TT::PLUS), intClassId},
		    {makeTuple(boolClassId, intClassId, (uint8_t)TT::MINUS),
		     intClassId},
		    {makeTuple(boolClassId, intClassId, (uint8_t)TT::STAR), intClassId},
		    {makeTuple(boolClassId, intClassId, (uint8_t)TT::SLASH),
		     intClassId},
		    {makeTuple(boolClassId, intClassId, (uint8_t)TT::PERCENT),
		     intClassId},

		    {makeTuple(boolClassId, floatClassId, (uint8_t)TT::PLUS),
		     floatClassId},
		    {makeTuple(boolClassId, floatClassId, (uint8_t)TT::MINUS),
		     floatClassId},
		    {makeTuple(boolClassId, floatClassId, (uint8_t)TT::STAR),
		     floatClassId},
		    {makeTuple(boolClassId, floatClassId, (uint8_t)TT::SLASH),
		     floatClassId},
		    {makeTuple(boolClassId, floatClassId, (uint8_t)TT::PERCENT),
		     floatClassId},

		    // string + int/float
		    {makeTuple(stringClassId, intClassId, (uint8_t)TT::PLUS),
		     stringClassId},
		    {makeTuple(stringClassId, floatClassId, (uint8_t)TT::PLUS),
		     stringClassId},
		    {makeTuple(stringClassId, boolClassId, (uint8_t)TT::PLUS),
		     stringClassId},
		    {makeTuple(stringClassId, nullClassId, (uint8_t)TT::PLUS),
		     stringClassId},
		    {makeTuple(stringClassId, stringClassId, (uint8_t)TT::PLUS),
		     stringClassId},

		    // string * int, int * string
		    {makeTuple(stringClassId, intClassId, (uint8_t)TT::STAR),
		     stringClassId},
		    {makeTuple(intClassId, stringClassId, (uint8_t)TT::STAR),
		     stringClassId},

		    {makeTuple(stringClassId, stringClassId, (uint8_t)TT::EQEQ),
		     boolClassId},
		    {makeTuple(stringClassId, stringClassId, (uint8_t)TT::NOTEQ),
		     boolClassId},

		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::PLUS),
		     intClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::MINUS),
		     intClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::STAR),
		     intClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::SLASH),
		     intClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::AND_AND),
		     boolClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::OR_OR),
		     boolClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::EQEQ),
		     boolClassId},
		    {makeTuple(boolClassId, boolClassId, (uint8_t)TT::NOTEQ),
		     boolClassId},

		};
	}

	operatorTable = {{Lexer::TokenType::PLUS, OP_PLUS},
	                 {Lexer::TokenType::MINUS, OP_MINUS},
	                 {Lexer::TokenType::STAR, OP_MUL},
	                 {Lexer::TokenType::SLASH, OP_DIV},
	                 {Lexer::TokenType::PERCENT, OP_MOD},

	                 {Lexer::TokenType::PLUS_EQUAL, OP_PLUS_EQ},
	                 {Lexer::TokenType::MINUS_EQUAL, OP_MINUS_EQ},
	                 {Lexer::TokenType::STAR_EQUAL, OP_MUL_EQ},
	                 {Lexer::TokenType::SLASH_EQUAL, OP_DIV_EQ},
	                 {Lexer::TokenType::PERCENT_EQUAL, OP_MOD_EQ},

	                 {Lexer::TokenType::AND, OP_BIT_AND},
	                 {Lexer::TokenType::OR, OP_BIT_OR},

	                 {Lexer::TokenType::AND_AND, OP_AND_AND},
	                 {Lexer::TokenType::OR_OR, OP_OR_OR},

	                 {Lexer::TokenType::NOTEQEQ, OP_NOT_EQ_POINTER},
	                 {Lexer::TokenType::EQEQEQ, OP_EQ_POINTER},

	                 {Lexer::TokenType::NOTEQ, OP_NOT_EQ},
	                 {Lexer::TokenType::EQEQ, OP_EQEQ},

	                 {Lexer::TokenType::LT, OP_LESS},
	                 {Lexer::TokenType::GT, OP_GREATER},
	                 {Lexer::TokenType::GTE, OP_GREATER_EQ},
	                 {Lexer::TokenType::LTE, OP_LESS_EQ}};

	stdLexerStringMark = markLexerStrings();
}

void ParserContext::refresh(CompiledProgram &compile) {
	diagnostics.clear();
	deferredMissingReturnErrors.clear();
	nullReassigned.clear();
	onlyMissingReturnErrors = false;
	gotoFunction(compile.mainFunctionId);
	mainFunctionId = compile.mainFunctionId;

	loadingLibs.clear();
	tokens.clear();
	importMap.clear();

	for (auto &funcInfo : functionInfo) {
		funcInfo->body.refresh();
	}

	// for (auto *node : staticNode) {
	// 	ExprNode::deleteNode(node);
	// }
	
	staticNode.clear();
	allClassDeclarations.clear();

	mustInferenceFunctionType.clear();

	newFunctions.refresh();
	newClasses.refresh();
	newDefaultClassesMap.clear();
	newGenericClassesMap.clear();
	typealiasMap.clear();
	classAliasMap.clear();

	hasError = false;
	canBreakContinue = false;
	loopHasBreak = false;
	justFindStatic = false;
	justFindStaticMember = false;
	allowTrailingClosure = true;
	isInGeneric = false;
	vtablesBuilt = false;

	typealiasDepth = 0;
	typealiasTraceIndex = 0;
	typealiasStackTrace.clear();
	resolvingGenericSuperBases.clear();

	closureCount = 0;
	currentClosureNode = nullptr;
	closureScopes.clear();
	continuePos = 0;
	breakPos = 0;
	tryScopes.clear();
	loopTryScope = 0;
	jumpIfNullNode = nullptr;
	mustReturnValueNode = nullptr;
	newPositionOfStaticDeclaration = nullptr;
	preloadGenericData = nullptr;

	defaultValueParameter.clear();

	parameterPool.destroy();
	functionInfoAllocator.destroy();
	classInfoAllocator.destroy();
	functionInfo.clear();
	globalFunction.clear();
	genericFunctionMap.clear();
	defaultClassMap.clear();
	classInfo.clear();

	createConstructorPool.destroy();
	ifPool.destroy();
	whilePool.destroy();
	tryCatchPool.destroy();
	skipNodePool.destroy();
	genericDataPool.destroy();

	declarationNodePool.refresh();
	returnPool.destroy();
	setValuePool.destroy();

	genericDeclarationNodePool.destroy();
	typealiasPool.destroy();
	throwPool.destroy();
	binaryNodePool.destroy();
	castPool.destroy();
	runtimeCastPool.destroy();
	varPool.destroy();
	getPropPool.destroy();
	unknowNodePool.destroy();
	optionalAccessNodePool.destroy();
	nullCoalescingPool.destroy();
	blockNodePool.destroy();
	callNodePool.destroy();
	classAccessPool.destroy();
	constValuePool.destroy();
	unaryNodePool.destroy();
	forPool.destroy();
	rangeNode.destroy();
	createArrayPool.destroy();
	createClosurePool.destroy();
	createSetPool.destroy();
	createMapPool.destroy();
	pairPool.destroy();
	destructurePool.destroy();
	whenNodePool.destroy();
	functionAccessPool.destroy();
	classDeclarationAllocator.destroy();
	genericCallers.clear();
	checkValidateExtends.clear();
	allClosureNode.clear();

	currentClassId = std::nullopt;

	constIntMap.clear();
	constCharMap.clear();
	constFloatMap.clear();
	for (auto [str, _] : constStringMap) {
		delete str;
	}
	constStringMap.clear();
	lastErrorMessage.clear();
	rewindLexerStrings(stdLexerStringMark);
}

static std::string escapeJsonString(const std::string& str) {
	std::string result;
	for (unsigned char c : str) {
		if (c == '"') result += "\\\"";
		else if (c == '\\') result += "\\\\";
		else if (c == '\b') result += "\\b";
		else if (c == '\f') result += "\\f";
		else if (c == '\n') result += "\\n";
		else if (c == '\r') result += "\\r";
		else if (c == '\t') result += "\\t";
		else if (c < 0x20) {
			static const char hex[] = "0123456789abcdef";
			result += "\\u00";
			result += hex[(c >> 4) & 0xF];
			result += hex[c & 0xF];
		}
		else result += static_cast<char>(c);
	}
	return result;
}

void ParserContext::logError(uint32_t line, const std::string &message, const std::string &providedHint,
                             uint32_t col, uint32_t endLine, uint32_t endCol, const std::string &code,
                             const DiagnosticDetails &details) {
	std::string msg = message;
	std::string hint = providedHint;
	if (hint.empty()) {
		size_t hintPos = msg.find("\nHint: ");
		if (hintPos != std::string::npos) {
			hint = msg.substr(hintPos + 7);
			msg = msg.substr(0, hintPos);
		}
	}

	std::string errCode = code.empty() ? classifyErrorCode(msg) : code;
	ErrorCode stdCode = mapLegacyCodeToErrorCode(errCode, msg);
	uint32_t eLine = (endLine == 0) ? line : endLine;
	uint32_t sCol = col ? col : 1;
	uint32_t eCol = (endCol == 0) ? (sCol + 1) : endCol;

	Diagnostic d;
	if (mode && mode->path != "input.al") {
		d.file = mode->path;
	} else {
		d.file = "";
	}
	d.line = line;
	d.col = sCol;
	d.endLine = eLine;
	d.endCol = eCol;
	d.code = errCode;
	d.errorCode = errorCodeToString(stdCode);
	d.category = diagnosticCategoryToString(errorCodeCategory(stdCode));
	d.phase = diagnosticPhaseToString(inferDiagnosticPhase(stdCode));
	d.message = msg;
	d.severity = "error";
	static_cast<DiagnosticDetails &>(d) = details;
	diagnostics.push_back(std::move(d));

	if (!suppressErrorOutput && outputJsonDiagnostics) {
		std::cout << "{\n";
		std::cout << "  \"status\": \"failed\",\n";
		std::cout << "  \"error\": {\n";
		std::cout << "    \"type\": \"ParserError\",\n";
		std::cout << "    \"file\": \"" << escapeJsonString(mode ? mode->path : "") << "\",\n";
		std::cout << "    \"line\": " << line << ",\n";
		std::cout << "    \"col\": " << sCol << ",\n";
		std::cout << "    \"endLine\": " << eLine << ",\n";
		std::cout << "    \"endCol\": " << eCol << ",\n";
		std::cout << "    \"code\": \"" << escapeJsonString(errCode) << "\",\n";
		std::cout << "    \"severity\": \"error\",\n";
		std::cout << "    \"message\": \"" << escapeJsonString(msg) << "\",\n";
		std::cout << "    \"hint\": \"" << escapeJsonString(hint) << "\"\n";
		std::cout << "  }\n";
		std::cout << "}\n";
	}

	std::string mes =
	    (mode ? mode->path : "") + ":" + std::to_string(line) + ": " + message;
	lastErrorMessage = mes;
	if (onError) {
		(*onError)(mes);
	} else if (!suppressErrorOutput && !outputJsonDiagnostics) {
		std::cerr << mes << std::endl;
	}
}

void ParserContext::logError(const Lexer::LexerError &err) {
	logError(err.line, err.message, err.hint, err.col, err.endLine, err.endCol, err.code, err.details);
}

void ParserContext::warning(uint32_t line, const std::string &message) {
	Diagnostic d;
	if (mode && mode->path != "input.al") {
		d.file = mode->path;
	} else {
		d.file = "";
	}
	d.line = line;
	d.col = 1;
	d.endLine = line;
	d.endCol = 2;
	d.code = "WARNING";
	d.errorCode = errorCodeToString(ErrorCode::Warning);
	d.category = diagnosticCategoryToString(DiagnosticCategory::None);
	d.phase = diagnosticPhaseToString(DiagnosticPhase::Compile);
	d.message = message;
	d.severity = "warning";
	diagnostics.push_back(std::move(d));

	if (suppressErrorOutput) {
		return;
	}
	if (onWarning) {
		std::string mes =
		    mode->path + ":" + std::to_string(line) + ": " + message;
		(*onWarning)(mes);
		return;
	}
	if (showWarnings) {
		std::cerr << mode->path << ":" << line << ": Warning " << message
		          << std::endl;
	}
}

HasClassIdNode *ParserContext::findDeclaration(in_func, uint32_t line,
                                               LexerStringId nameId,
                                               bool inGlobal) {
	const auto &name = context.lexerString[nameId];
	if (context.currentClosureNode) {
		for (int i = context.closureScopes.size(); i-- > 0;) {
			auto closure = context.closureScopes[i];
			auto node = closure->scopes.findDeclaration(in_data, line, nameId,
			                                            justFindStatic);
			if (!node) {
				continue;
			}

			for (int j = i + 1; j < context.closureScopes.size(); ++j) {
				auto closure_ = context.closureScopes[j];
				closure_->parameter->parameters.insert(
				    closure_->parameter->parameters.begin(), node->declaration);
				closure_->scopes[0][nameId] = node->declaration;
				auto objNode = context.varPool.push(line, node->declaration, false, false);
				objNode->classId = node->classId;
				objNode->classDeclaration = node->declaration->classDeclaration;
				closure_->objects.insert(closure_->objects.begin(), objNode);
			}
			if (!node->declaration->isGlobal && !node->declaration->isVal) {
				node->declaration->isCapturedByClosure = true;
			}
			return node;
		}
	}
	if (currentFunctionId != mainFunctionId || (currentClosureNode && inGlobal && !currentClassId)) {
		auto funcInfo = getCurrentFunctionInfo(in_data);
		AccessNode *node =
		    funcInfo->findDeclaration(in_data, line, nameId, justFindStatic);
		if (node) {
			if (context.currentClosureNode &&
			    (!node->declaration->isGlobal || node->declaration->isLoopBinding)) {
				for (auto closure : context.closureScopes) {
					closure->parameter->parameters.insert(
					    closure->parameter->parameters.begin(),
					    node->declaration);
					closure->scopes[0][nameId] = node->declaration;
					auto objNode = context.varPool.push(line, node->declaration, false, false);
					objNode->classId = node->classId;
					objNode->classDeclaration = node->declaration->classDeclaration;
					closure->objects.insert(closure->objects.begin(), objNode);
				}
				if (!node->declaration->isVal) {
					node->declaration->isCapturedByClosure = true;
				}
				return node;
			}
			return node;
		}
	}
	if (!inGlobal || currentClassId) {
		return nullptr;
	}
	auto node =
	    getMainFunctionInfo(in_data)->findDeclaration(in_data, line, nameId);
	if (node == nullptr)
		return nullptr;
	if (justFindStatic)
		goto isNotStatic;
	// if (currentClassId) {
	// 	auto func = getCurrentFunction(in_data);
	// 	node = getCurrentClassInfo(in_data)->findDeclaration(
	// 	    in_data, line, nameId, justFindStatic);
	// 	// Static in function is VarNode, NonStatic is GetPropNode
	// 	if ((func->functionFlags & FunctionFlags::FUNC_IS_STATIC) && node &&
	// 	    node->kind == NodeType::GET_PROP)
	// 		goto isNotStatic;
	// 	if (node)
	// 		return node;
	// }

	return node;
isNotStatic:;
	throw ParserError(
	    line,
	    std::string(name) +
	        " is not static", "Non-static members require an instance to "
	        "be accessed");
}

void ParserContext::pushScope(in_func) {
	if (context.currentClosureNode) {
		context.currentClosureNode->scopes.emplace_back();
		return;
	}
	getCurrentFunctionInfo(in_data)->scopes.emplace_back();
}

void ParserContext::popScope(in_func) {
	if (context.currentClosureNode) {
		// The slots are not reused: optimizing the body may still add variables
		context.currentClosureNode->scopes.pop();
		return;
	}
	// Static initializers run before the file body. Reusing a file block's
	// slots for a later static would let the loop overwrite that static.
	if (currentFunctionId == mainFunctionId) {
		getMainFunctionInfo(in_data)->scopes.pop();
		return;
	}
	getCurrentFunctionInfo(in_data)->popBackScope();
}

DeclarationNode *ParserContext::makeDeclarationNode(
    in_func, uint32_t line, LexerStringId baseName, std::string_view name,
    ClassDeclaration *classDeclaration, bool isVal, bool isGlobal,
    bool nullable, bool addToScope, bool loadId,
    uint32_t col, uint32_t endLine, uint32_t endCol) {
	std::string_view storedName;
	if (baseName < context.lexerString.size() && name == context.lexerString[baseName]) {
		storedName = context.lexerString[baseName];
	} else {
		storedName = context.stringArena.allocateView(name);
	}
	if (context.currentClosureNode) {
		if (isGlobal) {
			throw ParserError(
			    line, col, endLine ? endLine : line, endCol ? endCol : (col ? col + 1 : 2),
			    "Error: Static declarations are not allowed inside "
			    "closures\nNote: Move the declaration to an outer scope", ""
			    "Move static/global declarations out of closure body");
		}
		if (addToScope) {
			auto &scope = context.currentClosureNode->scopes.back();
			auto it = scope.find(baseName);
			if (it != scope.end()) {
				throw ParserError(
				    line, col, endLine ? endLine : line, endCol ? endCol : (col ? col + 1 : 2),
				    std::string("Redefinition of variable '") + std::string(context.lexerString[baseName]) +
				        "'. Previous definition here: " +
				        it->second->mode->path + ":" +
				        std::to_string(it->second->line) +
				        "", "Use a different variable name or remove "
				        "duplicate declaration");
			}
		}
		DeclarationNode *node = declarationNodePool.push(
		    line, context.currentClassId, baseName, storedName, classDeclaration,
		    isVal, isGlobal, nullable);
		node->col = col;
		node->endLine = endLine;
		node->endCol = endCol;
		context.currentClosureNode->newDeclaration.push_back(node);
		node->classId = Autolang::DefaultClass::nullClassId;
		node->id = loadId ? context.currentClosureNode->declarationCount++ : 0;
		if (context.currentClassId && !context.preloadGenericData) {
			auto classInfo = context.classInfo[*context.currentClassId];
			classInfo->allDeclarationNode.push_back(node);
		}
		// funcInfo->declarationNodes.push_back(node);
		if (loadId) {
			size_t newSize = context.currentClosureNode->declarationCount;
			if (newSize > context.currentClosureNode->maxDeclaration)
				context.currentClosureNode->maxDeclaration = newSize;
			if (addToScope) {
				auto &scope = context.currentClosureNode->scopes.back();
				scope[node->baseName] = node;
			}
		}
		return node;
	}
	auto func =
	    isGlobal ? getMainFunction(in_data) : getCurrentFunction(in_data);
	auto funcInfo = isGlobal ? getMainFunctionInfo(in_data)
	                         : getCurrentFunctionInfo(in_data);
	if (addToScope) {
		auto &scope = funcInfo->scopes.back();
		auto it = scope.find(baseName);
		if (it != scope.end()) {
			throw ParserError(
			    line, col, endLine ? endLine : line, endCol ? endCol : (col ? col + 1 : 2),
			    std::string("Redefinition of variable '") + std::string(context.lexerString[baseName]) +
			        "'. Previous definition here: " + it->second->mode->path +
			        ":" + std::to_string(it->second->line) +
			        "", "Use a different variable name or remove duplicate "
			        "declaration");
		}
	}
	DeclarationNode *node =
	    declarationNodePool.push(line, context.currentClassId, baseName, storedName,
	                             classDeclaration, isVal, isGlobal, nullable);
	node->col = col;
	node->endLine = endLine;
	node->endCol = endCol;
	node->classId = Autolang::DefaultClass::nullClassId;
	node->id = loadId ? funcInfo->declaration++ : 0;
	if (context.currentClassId && !context.preloadGenericData &&
	    (!funcInfo || !funcInfo->genericData)) {
		auto classInfo = context.classInfo[*context.currentClassId];
		classInfo->allDeclarationNode.push_back(node);
	}
	// funcInfo->declarationNodes.push_back(node);
	if (loadId) {
		size_t newSize = funcInfo->declaration;
		if (newSize > func->maxDeclaration)
			func->maxDeclaration = newSize;
		if (addToScope) {
			auto &scope = funcInfo->scopes.back();
			scope[node->baseName] = node;
		}
	}
	return node;
}

ParserContext::~ParserContext() {
	if (onError) {
		delete onError;
	}
	if (onWarning) {
		delete onWarning;
	}
	// for (auto* node : staticNode) { //Deleted
	// 	ExprNode::deleteNode(node);
	// }
}

} // namespace Autolang

#endif