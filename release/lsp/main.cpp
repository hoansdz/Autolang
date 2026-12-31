#include <Autolang.hpp>
#include "frontend/reflection/LanguageIntelligence.hpp"
#include "tooling/CodeActions.hpp"
#include "tooling/Formatter.hpp"
#include "tooling/Linter.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <third_party/nlohmann/json.hpp>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

using json = nlohmann::json;

struct OpenDocument {
	std::string uri;
	std::string path;
	std::string text;
	int version = 0;
};

// Converts file:// URI to a local filesystem path suitable for AutoLang analysis.
std::string uriToPath(const std::string &uri) {
	if (uri.rfind("file:///", 0) == 0) {
		std::string rest = uri.substr(8);
#ifndef _WIN32
		rest = "/" + rest;
#endif
		// Decode %20 and common percent-encoded characters.
		std::string decoded;
		decoded.reserve(rest.size());
		for (size_t i = 0; i < rest.size(); ++i) {
			if (rest[i] == '%' && i + 2 < rest.size()) {
				unsigned int hex = 0;
				if (std::sscanf(rest.substr(i + 1, 2).c_str(), "%2x", &hex) == 1) {
					decoded.push_back(static_cast<char>(hex));
					i += 2;
					continue;
				}
			}
			decoded.push_back(rest[i]);
		}
		return decoded;
	}
	return uri;
}

std::string pathToUri(const std::string &path) {
	if (path.rfind("file://", 0) == 0) return path;
	std::string norm = path;
	std::replace(norm.begin(), norm.end(), '\\', '/');
	if (!norm.empty() && norm[0] == '/') return "file://" + norm;
	return "file:///" + norm;
}

std::string getLineText(const std::string &text, uint32_t line1Based) {
	if (line1Based == 0) return "";
	uint32_t cur = 1;
	size_t start = 0;
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '\n') {
			if (cur == line1Based) {
				size_t len = (i > start && text[i - 1] == '\r') ? (i - start - 1) : (i - start);
				return text.substr(start, len);
			}
			++cur;
			start = i + 1;
		}
	}
	if (cur == line1Based && start <= text.size()) {
		return text.substr(start);
	}
	return "";
}

// Converts LSP 0-based UTF-16 code unit offset to AutoLang 1-based Unicode code point column.
uint32_t utf16ColToCodePointCol(const std::string &lineText, uint32_t utf16Col) {
	uint32_t units = 0;
	uint32_t cpCol = 1;
	size_t i = 0;
	while (i < lineText.size() && units < utf16Col) {
		unsigned char c = static_cast<unsigned char>(lineText[i]);
		if (c < 0x80) {
			++units;
			++i;
		} else if ((c & 0xE0) == 0xC0) {
			++units;
			i += 2;
		} else if ((c & 0xF0) == 0xE0) {
			++units;
			i += 3;
		} else if ((c & 0xF8) == 0xF0) {
			units += 2; // surrogate pair
			i += 4;
		} else {
			++units;
			++i;
		}
		++cpCol;
	}
	return cpCol;
}

// Converts AutoLang 1-based Unicode code point column to LSP 0-based UTF-16 code unit offset.
uint32_t codePointColToUtf16Col(const std::string &lineText, uint32_t cpCol1Based) {
	uint32_t target = cpCol1Based > 0 ? cpCol1Based - 1 : 0;
	uint32_t cp = 0;
	uint32_t units = 0;
	size_t i = 0;
	while (i < lineText.size() && cp < target) {
		unsigned char c = static_cast<unsigned char>(lineText[i]);
		if (c < 0x80) {
			++units;
			++i;
		} else if ((c & 0xE0) == 0xC0) {
			++units;
			i += 2;
		} else if ((c & 0xF0) == 0xE0) {
			++units;
			i += 3;
		} else if ((c & 0xF8) == 0xF0) {
			units += 2;
			i += 4;
		} else {
			++units;
			++i;
		}
		++cp;
	}
	return units;
}

json toLspRange(const std::string &source, const Autolang::SourceRange &r) {
	uint32_t sl = r.line > 0 ? r.line : 1;
	uint32_t el = r.endLine > 0 ? r.endLine : sl;
	std::string sLine = getLineText(source, sl);
	std::string eLine = getLineText(source, el);
	uint32_t sc = codePointColToUtf16Col(sLine, r.col > 0 ? r.col : 1);
	uint32_t ec = codePointColToUtf16Col(eLine, r.endCol > 0 ? r.endCol : (r.col > 0 ? r.col + 1 : 1));
	return {
		{"start", {{"line", sl - 1}, {"character", sc}}},
		{"end", {{"line", el - 1}, {"character", ec}}}
	};
}

int toLspSeverity(const std::string &sev) {
	if (sev == "error") return 1;
	if (sev == "warning") return 2;
	if (sev == "info" || sev == "information") return 3;
	return 4; // hint
}

int toLspCompletionKind(const std::string &kind) {
	if (kind == "method") return 2;
	if (kind == "function") return 3;
	if (kind == "variable") return 6;
	if (kind == "class") return 7;
	if (kind == "property") return 10;
	if (kind == "enum") return 13;
	if (kind == "keyword") return 14;
	if (kind == "enum_member") return 20;
	return 1;
}

int toLspSymbolKind(const std::string &kind) {
	if (kind == "class") return 5;
	if (kind == "method") return 6;
	if (kind == "property") return 7;
	if (kind == "enum") return 10;
	if (kind == "function") return 12;
	if (kind == "variable" || kind == "global" || kind == "local" || kind == "parameter") return 13;
	if (kind == "constant") return 14;
	return 13;
}

void sendMessage(const json &msg) {
	std::string payload = msg.dump();
	std::ostringstream hdr;
	hdr << "Content-Length: " << payload.size() << "\r\n\r\n" << payload;
	std::string frame = hdr.str();
	std::fwrite(frame.data(), 1, frame.size(), stdout);
	std::fflush(stdout);
}

bool readMessage(json &outMsg) {
	std::string line;
	size_t contentLength = 0;
	while (std::getline(std::cin, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.empty()) break;
		const std::string prefix = "Content-Length:";
		if (line.rfind(prefix, 0) == 0) {
			std::string numStr = line.substr(prefix.size());
			contentLength = static_cast<size_t>(std::strtoull(numStr.c_str(), nullptr, 10));
		}
	}
	if (std::cin.eof() && contentLength == 0) return false;
	if (contentLength == 0) return false;
	std::string body(contentLength, '\0');
	std::cin.read(body.data(), static_cast<std::streamsize>(contentLength));
	if (static_cast<size_t>(std::cin.gcount()) < contentLength) return false;
	try {
		outMsg = json::parse(body);
		return true;
	} catch (...) {
		return false;
	}
}

class LspServer {
  public:
	Autolang::ACompiler compiler;
	std::map<std::string, OpenDocument> documents;
	std::map<std::string, std::shared_ptr<Autolang::AnalysisSnapshot>> docSnapshots;
	bool shutdownRequested = false;

	LspServer() {
		compiler.setShowWarnings(true);
	}

	void publishDiagnostics(const OpenDocument &doc) {
		// Suppress stderr while analyzing so protocol stdout stays pristine.
		auto snap = compiler.analyze(doc.path, doc.text);
		json diags = json::array();
		if (snap) {
			for (const auto &d : snap->diagnostics) {
				Autolang::SourceRange r{doc.path, d.line, d.col, d.endLine, d.endCol};
				diags.push_back({
					{"range", toLspRange(doc.text, r)},
					{"severity", toLspSeverity(d.severity)},
					{"code", d.errorCode.empty() ? d.code : d.errorCode},
					{"source", "autolang"},
					{"message", d.message}
				});
			}
			auto lints = Autolang::Tooling::lintSnapshot(*snap);
			for (const auto &ld : lints) {
				diags.push_back({
					{"range", toLspRange(doc.text, ld.range)},
					{"severity", toLspSeverity(ld.severity)},
					{"code", ld.ruleCode},
					{"source", "autolang-lint"},
					{"message", ld.message}
				});
			}
			// Keep snapshot alive for subsequent LSP queries (completion, hover, definition, etc.).
			docSnapshots[doc.uri] = snap;
		}
		sendMessage({
			{"jsonrpc", "2.0"},
			{"method", "textDocument/publishDiagnostics"},
			{"params", {
				{"uri", doc.uri},
				{"version", doc.version},
				{"diagnostics", std::move(diags)}
			}}
		});
	}

	bool ensureAnalyzed(const OpenDocument &doc) {
		auto it = docSnapshots.find(doc.uri);
		if (it != docSnapshots.end() && it->second && !it->second->disposed &&
		    it->second->source == doc.text) {
			compiler.lastAnalysis = it->second;
			return true;
		}
		if (compiler.lastAnalysis && !compiler.lastAnalysis->disposed &&
		    Autolang::AnalysisSnapshot::fileMatches(compiler.lastAnalysis->filePath, doc.path) &&
		    compiler.lastAnalysis->source == doc.text) {
			docSnapshots[doc.uri] = compiler.lastAnalysis;
			return true;
		}
		auto snap = compiler.analyze(doc.path, doc.text);
		if (snap) docSnapshots[doc.uri] = snap;
		return snap != nullptr;
	}

	void sendResponse(const json &id, const json &result) {
		sendMessage({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
	}

	void sendError(const json &id, int code, const std::string &message) {
		sendMessage({
			{"jsonrpc", "2.0"},
			{"id", id},
			{"error", {{"code", code}, {"message", message}}}
		});
	}

	void handle(const json &msg) {
		std::string method = msg.value("method", "");
		bool hasId = msg.contains("id");
		json id = hasId ? msg["id"] : json(nullptr);
		json params = msg.contains("params") && msg["params"].is_object() ? msg["params"] : json::object();

		if (method == "initialize") {
			json caps = {
				{"textDocumentSync", 1}, // Full sync
				{"completionProvider", {{"triggerCharacters", json::array({".", "?", ":"})}}},
				{"hoverProvider", true},
				{"signatureHelpProvider", {{"triggerCharacters", json::array({"(", ","})}}},
				{"definitionProvider", true},
				{"referencesProvider", true},
				{"renameProvider", {{"prepareProvider", true}}},
				{"documentSymbolProvider", true},
				{"documentFormattingProvider", true},
				{"documentRangeFormattingProvider", true},
				{"codeActionProvider", true}
			};
			sendResponse(id, {
				{"capabilities", caps},
				{"serverInfo", {{"name", "autolang-lsp"}, {"version", "0.1.0"}}}
			});
			return;
		}

		if (method == "initialized" || method == "$/cancelRequest") {
			return;
		}

		if (method == "shutdown") {
			shutdownRequested = true;
			for (auto &[_, s] : docSnapshots) {
				if (s) s->dispose();
			}
			docSnapshots.clear();
			compiler.disposeAnalysis(0);
			sendResponse(id, nullptr);
			return;
		}

		if (method == "exit") {
			std::exit(shutdownRequested ? 0 : 1);
		}

		if (method == "textDocument/didOpen") {
			const auto &td = params["textDocument"];
			OpenDocument doc;
			doc.uri = td.value("uri", "");
			doc.path = uriToPath(doc.uri);
			doc.text = td.value("text", "");
			doc.version = td.value("version", 0);
			documents[doc.uri] = doc;
			publishDiagnostics(doc);
			return;
		}

		if (method == "textDocument/didChange") {
			const auto &td = params["textDocument"];
			std::string uri = td.value("uri", "");
			auto it = documents.find(uri);
			if (it != documents.end()) {
				it->second.version = td.value("version", it->second.version);
				if (params.contains("contentChanges") && params["contentChanges"].is_array() &&
				    !params["contentChanges"].empty()) {
					it->second.text = params["contentChanges"].back().value("text", it->second.text);
				}
				publishDiagnostics(it->second);
			}
			return;
		}

		if (method == "textDocument/didClose") {
			std::string uri = params["textDocument"].value("uri", "");
			documents.erase(uri);
			auto sIt = docSnapshots.find(uri);
			if (sIt != docSnapshots.end()) {
				if (sIt->second) sIt->second->dispose();
				docSnapshots.erase(sIt);
			}
			compiler.disposeAnalysis(0);
			sendMessage({
				{"jsonrpc", "2.0"},
				{"method", "textDocument/publishDiagnostics"},
				{"params", {{"uri", uri}, {"diagnostics", json::array()}}}
			});
			return;
		}

		// Request handlers requiring an open document
		if (!params.contains("textDocument")) {
			if (hasId) sendResponse(id, nullptr);
			return;
		}
		std::string uri = params["textDocument"].value("uri", "");
		auto docIt = documents.find(uri);
		if (docIt == documents.end()) {
			if (hasId) sendResponse(id, nullptr);
			return;
		}
		const auto &doc = docIt->second;

		auto extractPos = [&](uint32_t &line1, uint32_t &col1) {
			const auto &pos = params["position"];
			uint32_t l0 = pos.value("line", 0U);
			uint32_t c0 = pos.value("character", 0U);
			line1 = l0 + 1;
			col1 = utf16ColToCodePointCol(getLineText(doc.text, line1), c0);
		};

		if (method == "textDocument/completion") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			ensureAnalyzed(doc);
			auto items = compiler.getCompletions(doc.path, line, col);
			json arr = json::array();
			for (const auto &it : items) {
				arr.push_back({
					{"label", it.label},
					{"kind", toLspCompletionKind(it.kind)},
					{"detail", it.detail},
					{"documentation", it.documentation},
					{"insertText", it.insertText.empty() ? it.label : it.insertText}
				});
			}
			sendResponse(id, arr);
			return;
		}

		if (method == "textDocument/hover") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			ensureAnalyzed(doc);
			auto t = compiler.getTypeAtPosition(doc.path, line, col);
			if (!t.has_value()) {
				sendResponse(id, nullptr);
				return;
			}
			std::string typeStr = Autolang::formatTypeMeta(*t);
			sendResponse(id, {
				{"contents", {{"kind", "markdown"}, {"value", "```autolang\n" + typeStr + "\n```"}}}
			});
			return;
		}

		if (method == "textDocument/signatureHelp") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			ensureAnalyzed(doc);
			auto help = compiler.getSignatureHelp(doc.path, line, col);
			json sigs = json::array();
			for (const auto &s : help.signatures) {
				json ps = json::array();
				for (const auto &p : s.parameters) {
					ps.push_back({{"label", p.label}});
				}
				sigs.push_back({
					{"label", s.label},
					{"documentation", s.documentation},
					{"parameters", std::move(ps)}
				});
			}
			sendResponse(id, {
				{"signatures", std::move(sigs)},
				{"activeSignature", help.activeSignature},
				{"activeParameter", help.activeParameter}
			});
			return;
		}

		if (method == "textDocument/definition") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			ensureAnalyzed(doc);
			auto def = compiler.getDefinitionAtPosition(doc.path, line, col);
			if (!def.has_value() || !def->selectionRange.has_value()) {
				sendResponse(id, nullptr);
				return;
			}
			sendResponse(id, {
				{"uri", pathToUri(def->selectionRange->file.empty() ? doc.path : def->selectionRange->file)},
				{"range", toLspRange(doc.text, *def->selectionRange)}
			});
			return;
		}

		if (method == "textDocument/references") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			bool includeDecl = params.contains("context") &&
			                   params["context"].value("includeDeclaration", true);
			ensureAnalyzed(doc);
			auto refs = compiler.findReferences(doc.path, line, col, includeDecl);
			json arr = json::array();
			for (const auto &r : refs) {
				arr.push_back({
					{"uri", pathToUri(r.range.file.empty() ? doc.path : r.range.file)},
					{"range", toLspRange(doc.text, r.range)}
				});
			}
			sendResponse(id, arr);
			return;
		}

		if (method == "textDocument/prepareRename") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			ensureAnalyzed(doc);
			auto prep = compiler.prepareRename(doc.path, line, col);
			if (!prep.canRename || !prep.range.has_value()) {
				sendResponse(id, nullptr);
				return;
			}
			sendResponse(id, {
				{"range", toLspRange(doc.text, *prep.range)},
				{"placeholder", prep.placeholder}
			});
			return;
		}

		if (method == "textDocument/rename") {
			uint32_t line = 1, col = 1;
			extractPos(line, col);
			std::string newName = params.value("newName", "");
			ensureAnalyzed(doc);
			auto res = compiler.getRenameEdits(doc.path, line, col, newName);
			if (!res.ok) {
				sendError(id, -32602, res.reason.empty() ? "Rename failed" : res.reason);
				return;
			}
			json changes = json::object();
			for (const auto &e : res.edits) {
				std::string eUri = pathToUri(e.range.file.empty() ? doc.path : e.range.file);
				if (!changes.contains(eUri)) changes[eUri] = json::array();
				changes[eUri].push_back({
					{"range", toLspRange(doc.text, e.range)},
					{"newText", e.newText}
				});
			}
			sendResponse(id, {{"changes", std::move(changes)}});
			return;
		}

		if (method == "textDocument/documentSymbol") {
			ensureAnalyzed(doc);
			json arr = json::array();
			if (compiler.lastAnalysis && !compiler.lastAnalysis->disposed) {
				for (const auto &c : compiler.lastAnalysis->symbols.classes) {
					if (!c.range.has_value()) continue;
					auto sr = c.selectionRange.value_or(*c.range);
					arr.push_back({
						{"name", c.name},
						{"kind", toLspSymbolKind(c.kind.empty() ? "class" : c.kind)},
						{"range", toLspRange(doc.text, *c.range)},
						{"selectionRange", toLspRange(doc.text, sr)}
					});
				}
				for (const auto &f : compiler.lastAnalysis->symbols.functions) {
					if (!f.range.has_value()) continue;
					auto sr = f.selectionRange.value_or(*f.range);
					arr.push_back({
						{"name", f.name},
						{"kind", toLspSymbolKind(f.kind.empty() ? "function" : f.kind)},
						{"range", toLspRange(doc.text, *f.range)},
						{"selectionRange", toLspRange(doc.text, sr)}
					});
				}
				for (const auto &g : compiler.lastAnalysis->symbols.globals) {
					if (!g.range.has_value()) continue;
					auto sr = g.selectionRange.value_or(*g.range);
					arr.push_back({
						{"name", g.name},
						{"kind", toLspSymbolKind(g.kind.empty() ? "variable" : g.kind)},
						{"range", toLspRange(doc.text, *g.range)},
						{"selectionRange", toLspRange(doc.text, sr)}
					});
				}
			}
			sendResponse(id, arr);
			return;
		}

		if (method == "textDocument/formatting") {
			Autolang::Tooling::FormatOptions opts;
			if (params.contains("options") && params["options"].is_object()) {
				opts.indentSize = params["options"].value("tabSize", 4U);
				opts.useTabs = !params["options"].value("insertSpaces", true);
			}
			auto fmt = Autolang::Tooling::formatSource(doc.text, opts);
			if (!fmt.changed) {
				sendResponse(id, json::array());
				return;
			}
			uint32_t totalLines = static_cast<uint32_t>(std::count(doc.text.begin(), doc.text.end(), '\n')) + 1;
			sendResponse(id, json::array({
				{
					{"range", {
						{"start", {{"line", 0}, {"character", 0}}},
						{"end", {{"line", totalLines}, {"character", 0}}}
					}},
					{"newText", fmt.formatted}
				}
			}));
			return;
		}

		if (method == "textDocument/rangeFormatting") {
			Autolang::Tooling::FormatOptions opts;
			if (params.contains("options") && params["options"].is_object()) {
				opts.indentSize = params["options"].value("tabSize", 4U);
				opts.useTabs = !params["options"].value("insertSpaces", true);
			}
			uint32_t sLine = params["range"]["start"].value("line", 0U) + 1;
			uint32_t eLine = params["range"]["end"].value("line", 0U) + 1;
			auto fmt = Autolang::Tooling::formatRange(doc.text, sLine, eLine, opts);
			if (!fmt.changed) {
				sendResponse(id, json::array());
				return;
			}
			uint32_t totalLines = static_cast<uint32_t>(std::count(doc.text.begin(), doc.text.end(), '\n')) + 1;
			sendResponse(id, json::array({
				{
					{"range", {
						{"start", {{"line", 0}, {"character", 0}}},
						{"end", {{"line", totalLines}, {"character", 0}}}
					}},
					{"newText", fmt.formatted}
				}
			}));
			return;
		}

		if (method == "textDocument/codeAction") {
			ensureAnalyzed(doc);
			uint32_t sLine = 0, eLine = 0;
			if (params.contains("range")) {
				sLine = params["range"]["start"].value("line", 0U) + 1;
				eLine = params["range"]["end"].value("line", 0U) + 1;
			}
			json arr = json::array();
			if (compiler.lastAnalysis && !compiler.lastAnalysis->disposed) {
				auto actions = Autolang::Tooling::getCodeActionsForSnapshot(*compiler.lastAnalysis, sLine, eLine);
				for (const auto &a : actions) {
					json changes = json::object();
					for (const auto &e : a.edits) {
						std::string eUri = pathToUri(e.file.empty() ? doc.path : e.file);
						if (!changes.contains(eUri)) changes[eUri] = json::array();
						changes[eUri].push_back({
							{"range", toLspRange(doc.text, e.range)},
							{"newText", e.newText}
						});
					}
					arr.push_back({
						{"title", a.title},
						{"kind", a.kind},
						{"edit", {{"changes", std::move(changes)}}}
					});
				}
			}
			sendResponse(id, arr);
			return;
		}

		if (hasId) {
			sendError(id, -32601, "Method not found: " + method);
		}
	}
};

} // namespace

int main() {
#ifdef _WIN32
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	// Keep stdout strictly reserved for JSON-RPC frames.
	LspServer server;
	json msg;
	while (readMessage(msg)) {
		server.handle(msg);
	}
	return 0;
}
