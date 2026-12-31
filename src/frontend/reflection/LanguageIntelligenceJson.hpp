#ifndef LANGUAGE_INTELLIGENCE_JSON_HPP
#define LANGUAGE_INTELLIGENCE_JSON_HPP

#include "LanguageIntelligence.hpp"
#include "ReflectionMeta.hpp"
#include <third_party/nlohmann/json.hpp>

namespace Autolang {
namespace LIJson {

inline nlohmann::json sourceRangeToJson(const SourceRange &r) {
	return {
		{"file", r.file},
		{"line", r.line},
		{"col", r.col},
		{"endLine", r.endLine},
		{"endCol", r.endCol}
	};
}

inline nlohmann::json diagnosticToJson(const Diagnostic &d) {
	ErrorCode ec = mapLegacyCodeToErrorCode(d.code, d.message);
	std::string stdCode = d.errorCode.empty() ? errorCodeToString(ec) : d.errorCode;
	std::string cat = d.category.empty() ? diagnosticCategoryToString(errorCodeCategory(ec)) : d.category;
	std::string phase = d.phase.empty() ? diagnosticPhaseToString(inferDiagnosticPhase(ec)) : d.phase;
	return {
		{"file", d.file},
		{"line", d.line},
		{"col", d.col},
		{"endLine", d.endLine},
		{"endCol", d.endCol},
		{"code", d.code},
		{"errorCode", stdCode},
		{"category", cat},
		{"phase", phase},
		{"message", d.message},
		{"severity", d.severity},
		{"suggestions", d.suggestions},
		{"expectedType", d.expectedType},
		{"actualType", d.actualType}
	};
}

inline nlohmann::json typeMetaToJson(const TypeMeta &t) {
	nlohmann::json j;
	j["name"] = t.name;
	j["nullable"] = t.nullable;
	j["isGeneric"] = t.isGeneric;
	if (t.classId.has_value()) j["classId"] = *t.classId;
	else j["classId"] = nullptr;
	nlohmann::json inputs = nlohmann::json::array();
	for (const auto &in : t.inputs) inputs.push_back(typeMetaToJson(in));
	j["inputs"] = inputs;
	return j;
}

inline nlohmann::json varMetaToJson(const VarMeta &v) {
	nlohmann::json j;
	if (!v.id.empty()) j["id"] = v.id;
	j["name"] = v.name;
	if (!v.kind.empty()) j["kind"] = v.kind;
	if (!v.module.empty()) j["module"] = v.module;
	if (!v.parentId.empty()) j["parentId"] = v.parentId;
	j["type"] = typeMetaToJson(v.type);
	j["isStatic"] = v.isStatic;
	j["isVal"] = v.isVal;
	j["isLateinit"] = v.isLateinit;
	j["hasDefault"] = v.hasDefault;
	if (v.range.has_value()) j["range"] = sourceRangeToJson(*v.range);
	if (v.selectionRange.has_value()) j["selectionRange"] = sourceRangeToJson(*v.selectionRange);
	return j;
}

inline nlohmann::json genericMetaToJson(const GenericMeta &g) {
	nlohmann::json j;
	j["name"] = g.name;
	j["mustBeExtends"] = g.mustBeExtends;
	if (g.extendClassId.has_value()) j["extendClassId"] = *g.extendClassId;
	else j["extendClassId"] = nullptr;
	return j;
}

inline nlohmann::json functionMetaToJson(const FunctionMeta &f) {
	nlohmann::json j;
	j["id"] = f.id;
	if (!f.symbolId.empty()) j["symbolId"] = f.symbolId;
	j["name"] = f.name;
	if (!f.kind.empty()) j["kind"] = f.kind;
	j["library"] = f.library;
	if (!f.module.empty()) j["module"] = f.module;
	if (!f.parentId.empty()) j["parentId"] = f.parentId;
	if (f.ownerClassId.has_value()) j["ownerClassId"] = *f.ownerClassId;
	else j["ownerClassId"] = nullptr;
	j["isStatic"] = f.isStatic;
	j["hasTrailingClosure"] = f.hasTrailingClosure;
	j["isInfix"] = f.isInfix;
	j["infixPrecedence"] = f.infixPrecedence;
	j["description"] = f.description;
	j["returnType"] = typeMetaToJson(f.returnType);
	nlohmann::json params = nlohmann::json::array();
	for (const auto &p : f.params) params.push_back(varMetaToJson(p));
	j["params"] = params;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : f.generics) generics.push_back(genericMetaToJson(g));
	j["generics"] = generics;
	if (f.range.has_value()) j["range"] = sourceRangeToJson(*f.range);
	if (f.selectionRange.has_value()) j["selectionRange"] = sourceRangeToJson(*f.selectionRange);
	return j;
}

inline nlohmann::json classMetaToJson(const ClassMeta &c) {
	nlohmann::json j;
	j["classId"] = c.classId;
	if (!c.symbolId.empty()) j["symbolId"] = c.symbolId;
	j["name"] = c.name;
	if (!c.kind.empty()) j["kind"] = c.kind;
	j["library"] = c.library;
	if (!c.module.empty()) j["module"] = c.module;
	j["description"] = c.description;
	nlohmann::json generics = nlohmann::json::array();
	for (const auto &g : c.generics) generics.push_back(genericMetaToJson(g));
	j["generics"] = generics;
	nlohmann::json props = nlohmann::json::array();
	for (const auto &p : c.properties) props.push_back(varMetaToJson(p));
	j["properties"] = props;
	nlohmann::json funcs = nlohmann::json::object();
	for (const auto &[name, overloads] : c.functions) {
		nlohmann::json arr = nlohmann::json::array();
		for (const auto &f : overloads) arr.push_back(functionMetaToJson(f));
		funcs[name] = arr;
	}
	j["functions"] = funcs;
	j["enumEntries"] = c.enumEntries;
	if (c.range.has_value()) j["range"] = sourceRangeToJson(*c.range);
	if (c.selectionRange.has_value()) j["selectionRange"] = sourceRangeToJson(*c.selectionRange);
	return j;
}

inline nlohmann::json symbolLocationToJson(const SymbolLocation &s) {
	nlohmann::json j;
	j["symbolId"] = s.symbolId;
	j["name"] = s.name;
	j["kind"] = s.kind;
	j["module"] = s.module;
	if (!s.type.empty()) j["type"] = s.type;
	if (!s.signature.empty()) j["signature"] = s.signature;
	if (!s.description.empty()) j["description"] = s.description;
	j["isBuiltin"] = s.isBuiltin;
	if (s.range.has_value()) j["range"] = sourceRangeToJson(*s.range);
	if (s.selectionRange.has_value()) j["selectionRange"] = sourceRangeToJson(*s.selectionRange);
	return j;
}

inline nlohmann::json referenceToJson(const ReferenceItem &ref) {
	return {
		{"symbolId", ref.symbolId},
		{"range", sourceRangeToJson(ref.range)},
		{"kind", ref.kind}
	};
}

inline nlohmann::json prepareRenameToJson(const PrepareRenameResult &r) {
	nlohmann::json j;
	j["canRename"] = r.canRename;
	if (!r.placeholder.empty()) j["placeholder"] = r.placeholder;
	if (r.range.has_value()) j["range"] = sourceRangeToJson(*r.range);
	if (!r.reason.empty()) j["reason"] = r.reason;
	return j;
}

inline nlohmann::json renameResultToJson(const RenameResult &r) {
	nlohmann::json j;
	j["ok"] = r.ok;
	nlohmann::json edits = nlohmann::json::array();
	for (const auto &e : r.edits) {
		edits.push_back({
			{"range", sourceRangeToJson(e.range)},
			{"newText", e.newText}
		});
	}
	j["edits"] = edits;
	if (!r.reason.empty()) j["reason"] = r.reason;
	return j;
}

inline nlohmann::json completionItemToJson(const CompletionItem &ci) {
	nlohmann::json j;
	j["label"] = ci.label;
	j["kind"] = ci.kind;
	if (!ci.detail.empty()) j["detail"] = ci.detail;
	if (!ci.documentation.empty()) j["documentation"] = ci.documentation;
	j["insertText"] = ci.insertText;
	j["isStatic"] = ci.isStatic;
	j["isVal"] = ci.isVal;
	return j;
}

inline nlohmann::json signatureHelpToJson(const SignatureHelpResult &sh) {
	nlohmann::json j;
	nlohmann::json sigs = nlohmann::json::array();
	for (const auto &s : sh.signatures) {
		nlohmann::json sj;
		sj["label"] = s.label;
		if (!s.documentation.empty()) sj["documentation"] = s.documentation;
		sj["returnType"] = s.returnType;
		nlohmann::json params = nlohmann::json::array();
		for (const auto &p : s.parameters) {
			params.push_back({
				{"label", p.label},
				{"type", p.type},
				{"hasDefault", p.hasDefault}
			});
		}
		sj["parameters"] = params;
		sigs.push_back(std::move(sj));
	}
	j["signatures"] = sigs;
	j["activeSignature"] = sh.activeSignature;
	j["activeParameter"] = sh.activeParameter;
	return j;
}

inline nlohmann::json analysisSummaryToJson(const AnalysisSnapshot &snap) {
	nlohmann::json j;
	j["id"] = snap.id;
	j["ok"] = snap.ok;
	j["file"] = snap.filePath;
	nlohmann::json diags = nlohmann::json::array();
	for (const auto &d : snap.diagnostics) diags.push_back(diagnosticToJson(d));
	j["diagnostics"] = diags;
	nlohmann::json classes = nlohmann::json::array();
	for (const auto &c : snap.symbols.classes) classes.push_back(classMetaToJson(c));
	nlohmann::json funcs = nlohmann::json::array();
	for (const auto &f : snap.symbols.functions) funcs.push_back(functionMetaToJson(f));
	nlohmann::json globals = nlohmann::json::array();
	for (const auto &g : snap.symbols.globals) globals.push_back(varMetaToJson(g));
	j["symbols"] = {
		{"classes", classes},
		{"functions", funcs},
		{"globals", globals}
	};
	return j;
}

} // namespace LIJson
} // namespace Autolang

#endif
