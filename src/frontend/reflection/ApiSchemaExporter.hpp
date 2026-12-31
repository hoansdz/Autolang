#ifndef AUTOLANG_API_SCHEMA_EXPORTER_HPP
#define AUTOLANG_API_SCHEMA_EXPORTER_HPP

#include "frontend/ACompiler.hpp"
#include "frontend/reflection/ReflectionEngine.hpp"
#include "frontend/reflection/ReflectionMeta.hpp"
#include "shared/FunctionFlags.hpp"
#include "third_party/ankerl/unordered_dense.h"
#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {
namespace ApiSchemaExporter {

inline bool isInternalName(const std::string &name) noexcept {
	return name.empty() || name[0] == '.';
}

inline bool isFunctionHidden(const ACompiler &compiler, uint32_t fid,
                             const std::string &name,
                             bool includePrivate) noexcept {
	if (isInternalName(name)) {
		return true;
	}
	if (fid < compiler.vm.data.functions.size() && compiler.vm.data.functions[fid]) {
		const uint32_t flags = compiler.vm.data.functions[fid]->functionFlags;
		if (flags & FunctionFlags::FUNC_SKIP_LOAD) {
			return true;
		}
		if (!includePrivate &&
		    ((flags & FunctionFlags::FUNC_PRIVATE) ||
		     (flags & FunctionFlags::FUNC_PROTECTED))) {
			return true;
		}
	}
	return false;
}

inline bool isPropertyPrivate(const ACompiler &compiler, uint32_t classId,
                              const std::string &propName,
                              bool isStatic) noexcept {
	if (classId >= compiler.parserContext.classInfo.size() ||
	    !compiler.parserContext.classInfo[classId]) {
		return false;
	}
	const ClassInfo *cInfo = compiler.parserContext.classInfo[classId];
	if (isStatic) {
		for (const auto &[nameId, decl] : cInfo->staticMember) {
			if (!decl) continue;
			std::string n = !decl->name.empty()
			                    ? std::string(decl->name)
			                    : (nameId < compiler.parserContext.lexerString.size()
			                           ? std::string(compiler.parserContext.lexerString[nameId])
			                           : std::string());
			auto dotPos = n.find_last_of('.');
			if (dotPos != std::string::npos) n = n.substr(dotPos + 1);
			if (n == propName) {
				return decl->accessModifier == Lexer::TokenType::PRIVATE ||
				       decl->accessModifier == Lexer::TokenType::PROTECTED;
			}
		}
		return false;
	}
	for (const auto *decl : cInfo->member) {
		if (!decl) continue;
		std::string n = !decl->name.empty()
		                    ? std::string(decl->name)
		                    : (decl->baseName < compiler.parserContext.lexerString.size()
		                           ? std::string(compiler.parserContext.lexerString[decl->baseName])
		                           : std::string());
		auto dotPos = n.find_last_of('.');
		if (dotPos != std::string::npos) n = n.substr(dotPos + 1);
		if (n == propName) {
			return decl->accessModifier == Lexer::TokenType::PRIVATE ||
			       decl->accessModifier == Lexer::TokenType::PROTECTED;
		}
	}
	return false;
}

inline bool isConstructorFunction(const ACompiler &compiler, uint32_t fid,
                                  const std::string &className,
                                  const std::string &funcName) noexcept {
	if (fid < compiler.vm.data.functions.size() && compiler.vm.data.functions[fid]) {
		const uint32_t flags = compiler.vm.data.functions[fid]->functionFlags;
		if ((flags & FunctionFlags::FUNC_IS_CONSTRUCTOR) ||
		    (flags & FunctionFlags::FUNC_IS_DATA_CONSTRUCTOR)) {
			return true;
		}
	}
	return !className.empty() && funcName == className;
}

inline std::string formatTypeRef(const TypeMeta &t, bool compact = false) {
	std::string out = t.name.empty() ? "Any" : t.name;
	if (!t.inputs.empty()) {
		out += '<';
		for (size_t i = 0; i < t.inputs.size(); ++i) {
			if (i > 0) out += compact ? "," : ", ";
			out += formatTypeRef(t.inputs[i], compact);
		}
		out += '>';
	}
	if (t.nullable) {
		out += '?';
	}
	return out;
}

inline std::string formatMethodSignature(const FunctionMeta &f,
                                         bool compact = false,
                                         bool includeReturn = true) {
	std::string out;
	if (f.isStatic) {
		out += compact ? "static " : "static ";
	}
	out += f.name;
	if (!f.generics.empty()) {
		out += '<';
		for (size_t i = 0; i < f.generics.size(); ++i) {
			if (i > 0) out += compact ? "," : ", ";
			out += f.generics[i].name;
		}
		out += '>';
	}
	out += '(';
	for (size_t i = 0; i < f.params.size(); ++i) {
		if (i > 0) out += compact ? "," : ", ";
		const auto &p = f.params[i];
		out += p.name;
		out += compact ? ":" : ": ";
		out += formatTypeRef(p.type, compact);
		if (p.hasDefault) {
			out += compact ? "=..." : " = ...";
		}
	}
	out += ')';
	if (includeReturn) {
		out += compact ? ":" : ": ";
		out += formatTypeRef(f.returnType, compact);
	}
	return out;
}

struct FilteredLibrary {
	std::string name;
	std::string importPath;
	bool autoImport = false;
	bool isStandardLibrary = false;
	bool isNativeLibrary = false;
	std::vector<ClassMeta> classes;
	std::vector<FunctionMeta> functions;
};

inline bool matchesFilterList(const std::vector<std::string> &filter,
                              const std::string &value) {
	if (filter.empty()) return true;
	for (const auto &item : filter) {
		if (item == value) return true;
	}
	return false;
}

inline bool isStandardLibPath(const ACompiler &compiler,
                              const std::string &path) {
	auto it = compiler.builtInLibrariesMap.find(path);
	if (it == compiler.builtInLibrariesMap.end()) return false;
	if (it->second < compiler.standardLibraryCount) return true;
	const auto &lib = compiler.builtInLibraries[it->second];
	return lib && (lib->flags & LibraryFlags::IS_STANDARD_LIB) != 0;
}

inline bool isCheckOnlyLib(const ACompiler &compiler,
                           const std::string &path) {
	auto it = compiler.builtInLibrariesMap.find(path);
	if (it == compiler.builtInLibrariesMap.end()) return false;
	const auto &lib = compiler.builtInLibraries[it->second];
	return lib && (lib->flags & LibraryFlags::CHECK_ONLY) != 0;
}

inline bool shouldIncludeLibrary(const ACompiler &compiler,
                                 const std::string &libPath,
                                 const ApiSchemaOptions &options) {
	if (!matchesFilterList(options.libraries, libPath)) {
		return false;
	}
	if (libPath == "stdlib") {
		return options.includeBuiltins;
	}
	bool isStd = isStandardLibPath(compiler, libPath);
	if (isStd) {
		return options.includeStandardLibrary;
	}
	return options.includeNativeLibraries;
}

inline std::vector<FilteredLibrary> collectSchema(const ACompiler &compiler,
                                                  const ApiSchemaOptions &options) {
	if (!compiler.loadedBuiltIn) {
		const_cast<ACompiler &>(compiler).loadBuiltInFunctions();
	}

	std::map<std::string, FilteredLibrary> libsByName;
	auto libs = ReflectionEngine::getLibraries<NativeReflectionAdapter>(compiler);
	for (const auto &l : libs) {
		if (!shouldIncludeLibrary(compiler, l.name, options)) {
			continue;
		}
		// Never expose internal or disabled libraries.
		auto it = compiler.builtInLibrariesMap.find(l.name);
		if (it == compiler.builtInLibrariesMap.end()) {
			continue;
		}
		const auto &libData = compiler.builtInLibraries[it->second];
		if (!libData) continue;

		FilteredLibrary fl;
		fl.name = l.name;
		fl.importPath = l.name;
		fl.autoImport = l.autoImport;
		fl.isStandardLibrary = isStandardLibPath(compiler, l.name);
		fl.isNativeLibrary = !fl.isStandardLibrary && !libData->nativeFuncMap.empty();
		libsByName.emplace(fl.name, std::move(fl));
	}

	auto sortFuncList = [](std::vector<FunctionMeta> &list) {
		std::sort(list.begin(), list.end(),
		          [](const FunctionMeta &a, const FunctionMeta &b) {
			          if (a.name != b.name) return a.name < b.name;
			          if (a.isStatic != b.isStatic) return a.isStatic > b.isStatic;
			          if (a.params.size() != b.params.size())
				          return a.params.size() < b.params.size();
			          for (size_t i = 0; i < a.params.size(); ++i) {
				          std::string ta = formatTypeRef(a.params[i].type, true);
				          std::string tb = formatTypeRef(b.params[i].type, true);
				          if (ta != tb) return ta < tb;
			          }
			          return a.id < b.id;
		          });
	};

	auto allClasses = ReflectionEngine::getClasses<NativeReflectionAdapter>(compiler);
	for (auto &cls : allClasses) {
		if (isInternalName(cls.name)) continue;
		if (!matchesFilterList(options.classes, cls.name)) continue;
		std::string libKey = cls.library.empty() ? "stdlib" : cls.library;
		auto itLib = libsByName.find(libKey);
		if (itLib == libsByName.end()) continue;

		// Filter properties
		if (!options.includePrivate) {
			std::vector<VarMeta> pubProps;
			pubProps.reserve(cls.properties.size());
			for (auto &p : cls.properties) {
				if (isInternalName(p.name)) continue;
				if (isPropertyPrivate(compiler, cls.classId, p.name, p.isStatic)) {
					continue;
				}
				pubProps.push_back(std::move(p));
			}
			cls.properties = std::move(pubProps);
		}
		std::sort(cls.properties.begin(), cls.properties.end(),
		          [](const VarMeta &a, const VarMeta &b) {
			          if (a.isStatic != b.isStatic) return a.isStatic > b.isStatic;
			          return a.name < b.name;
		          });

		// Filter methods & constructors
		ankerl::unordered_dense::map<std::string, std::vector<FunctionMeta>> pubFuncs;
		for (auto &[fname, overloads] : cls.functions) {
			if (isInternalName(fname)) continue;
			std::vector<FunctionMeta> kept;
			for (auto &fn : overloads) {
				if (isFunctionHidden(compiler, fn.id, fn.name, options.includePrivate)) {
					continue;
				}
				if (!options.includeDocumentation) {
					fn.description.clear();
				}
				kept.push_back(std::move(fn));
			}
			if (!kept.empty()) {
				sortFuncList(kept);
				pubFuncs.emplace(fname, std::move(kept));
			}
		}
		cls.functions = std::move(pubFuncs);
		std::sort(cls.enumEntries.begin(), cls.enumEntries.end());
		if (!options.includeDocumentation) {
			cls.description.clear();
		}
		itLib->second.classes.push_back(std::move(cls));
	}

	auto allFunctions = ReflectionEngine::getFunctions<NativeReflectionAdapter>(compiler);
	for (auto &fn : allFunctions) {
		if (fn.ownerClassId.has_value()) continue;
		if (isFunctionHidden(compiler, fn.id, fn.name, options.includePrivate)) {
			continue;
		}
		std::string libKey = fn.library.empty() ? "stdlib" : fn.library;
		auto itLib = libsByName.find(libKey);
		if (itLib == libsByName.end()) continue;
		if (!options.classes.empty()) continue;
		if (!options.includeDocumentation) {
			fn.description.clear();
		}
		itLib->second.functions.push_back(std::move(fn));
	}

	std::vector<FilteredLibrary> result;
	result.reserve(libsByName.size());
	for (auto &[name, lib] : libsByName) {
		std::sort(lib.classes.begin(), lib.classes.end(),
		          [](const ClassMeta &a, const ClassMeta &b) {
			          return a.name < b.name;
		          });
		sortFuncList(lib.functions);
		if (!lib.classes.empty() || !lib.functions.empty() ||
		    !options.libraries.empty()) {
			result.push_back(std::move(lib));
		}
	}
	return result;
}

inline nlohmann::json typeMetaSchemaJson(const TypeMeta &t) {
	nlohmann::json j;
	j["name"] = t.name.empty() ? "Any" : t.name;
	j["nullable"] = t.nullable;
	if (t.isGeneric || !t.inputs.empty()) {
		j["isGeneric"] = true;
		nlohmann::json args = nlohmann::json::array();
		for (const auto &in : t.inputs) {
			args.push_back(typeMetaSchemaJson(in));
		}
		j["typeArguments"] = std::move(args);
	}
	return j;
}

inline nlohmann::json functionSchemaJson(const FunctionMeta &f,
                                         bool includeDocs) {
	nlohmann::json j;
	j["name"] = f.name;
	j["static"] = f.isStatic;
	j["signature"] = formatMethodSignature(f, false, true);
	if (!f.generics.empty()) {
		nlohmann::json gens = nlohmann::json::array();
		for (const auto &g : f.generics) {
			nlohmann::json gj;
			gj["name"] = g.name;
			gj["mustBeExtends"] = g.mustBeExtends;
			gens.push_back(std::move(gj));
		}
		j["generics"] = std::move(gens);
	}
	nlohmann::json params = nlohmann::json::array();
	for (const auto &p : f.params) {
		nlohmann::json pj;
		pj["name"] = p.name;
		pj["type"] = formatTypeRef(p.type, false);
		pj["typeDetail"] = typeMetaSchemaJson(p.type);
		pj["nullable"] = p.type.nullable;
		if (p.hasDefault) {
			pj["hasDefault"] = true;
		}
		params.push_back(std::move(pj));
	}
	j["parameters"] = std::move(params);
	j["returnType"] = typeMetaSchemaJson(f.returnType);
	if (f.hasTrailingClosure) {
		j["hasTrailingClosure"] = true;
	}
	if (includeDocs && !f.description.empty()) {
		j["documentation"] = f.description;
	}
	return j;
}

inline std::string exportJson(const ACompiler &compiler,
                              const ApiSchemaOptions &options) {
	auto libs = collectSchema(compiler, options);
	nlohmann::json root;
	root["schemaVersion"] = 1;
	nlohmann::json libsJson = nlohmann::json::array();

	for (const auto &lib : libs) {
		nlohmann::json lj;
		lj["name"] = lib.name;
		lj["importPath"] = lib.importPath;
		lj["autoImport"] = lib.autoImport;

		nlohmann::json classesJson = nlohmann::json::array();
		for (const auto &cls : lib.classes) {
			nlohmann::json cj;
			cj["name"] = cls.name;
			if (!cls.generics.empty()) {
				nlohmann::json gens = nlohmann::json::array();
				for (const auto &g : cls.generics) {
					nlohmann::json gj;
					gj["name"] = g.name;
					gj["mustBeExtends"] = g.mustBeExtends;
					gens.push_back(std::move(gj));
				}
				cj["generics"] = std::move(gens);
			}
			if (options.includeDocumentation && !cls.description.empty()) {
				cj["documentation"] = cls.description;
			}
			if (!cls.enumEntries.empty()) {
				cj["enumEntries"] = cls.enumEntries;
			}

			nlohmann::json ctors = nlohmann::json::array();
			nlohmann::json methods = nlohmann::json::array();
			// Sort map keys deterministically
			std::vector<std::string> methodNames;
			methodNames.reserve(cls.functions.size());
			for (const auto &[mname, _] : cls.functions) {
				methodNames.push_back(mname);
			}
			std::sort(methodNames.begin(), methodNames.end());

			for (const auto &mname : methodNames) {
				auto itOverloads = cls.functions.find(mname);
				if (itOverloads == cls.functions.end()) continue;
				for (const auto &fn : itOverloads->second) {
					std::string qName = (!fn.name.empty() && fn.name.rfind(cls.name + ".", 0) == 0)
					                        ? fn.name
					                        : (cls.name + "." + fn.name);
					std::string rawNative;
					bool isHostNative = false;
					if (fn.id < compiler.vm.data.functions.size() && compiler.vm.data.functions[fn.id]) {
						Function *rawFn = compiler.vm.data.functions[fn.id];
						isHostNative = (rawFn->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE) != 0;
						if (rawFn->nativeNameStringOffset != 0) {
							const char *p = compiler.vm.data.stringArena.get(rawFn->nativeNameStringOffset);
							if (p) rawNative = p;
						}
					}
					auto meta = compiler.nativeMetadataRegistry.resolveMerged(qName, rawNative, fn.name, lib.name);
					if (compiler.vm.capabilityPolicy.enabled) {
						std::string missing;
						if (compiler.vm.capabilityPolicy.check(meta ? &*meta : nullptr, isHostNative, missing) != ErrorCode::None) {
							continue;
						}
					}
					nlohmann::json fj = functionSchemaJson(fn, options.includeDocumentation);
					if (meta.has_value()) {
						if (!meta->capabilities.empty()) fj["capabilities"] = meta->capabilities;
						if (!meta->effects.empty()) {
							nlohmann::json effs = nlohmann::json::array();
							for (SideEffect e : meta->effects) effs.push_back(sideEffectToString(e));
							fj["effects"] = std::move(effs);
						}
					}
					if (isConstructorFunction(compiler, fn.id, cls.name, fn.name)) {
						ctors.push_back(std::move(fj));
					} else {
						methods.push_back(std::move(fj));
					}
				}
			}
			if (!ctors.empty()) {
				cj["constructors"] = std::move(ctors);
			}
			cj["methods"] = std::move(methods);

			nlohmann::json props = nlohmann::json::array();
			for (const auto &p : cls.properties) {
				nlohmann::json pj;
				pj["name"] = p.name;
				pj["type"] = formatTypeRef(p.type, false);
				pj["typeDetail"] = typeMetaSchemaJson(p.type);
				pj["nullable"] = p.type.nullable;
				pj["static"] = p.isStatic;
				pj["readonly"] = p.isVal;
				props.push_back(std::move(pj));
			}
			cj["properties"] = std::move(props);
			classesJson.push_back(std::move(cj));
		}
		lj["classes"] = std::move(classesJson);

		nlohmann::json funcsJson = nlohmann::json::array();
		for (const auto &fn : lib.functions) {
			std::string rawNative;
			bool isHostNative = false;
			if (fn.id < compiler.vm.data.functions.size() && compiler.vm.data.functions[fn.id]) {
				Function *rawFn = compiler.vm.data.functions[fn.id];
				isHostNative = (rawFn->functionFlags & FunctionFlags::FUNC_IS_HOST_NATIVE) != 0;
				if (rawFn->nativeNameStringOffset != 0) {
					const char *p = compiler.vm.data.stringArena.get(rawFn->nativeNameStringOffset);
					if (p) rawNative = p;
				}
			}
			auto meta = compiler.nativeMetadataRegistry.resolveMerged(fn.name, rawNative, fn.name, lib.name);
			if (compiler.vm.capabilityPolicy.enabled) {
				std::string missing;
				if (compiler.vm.capabilityPolicy.check(meta ? &*meta : nullptr, isHostNative, missing) != ErrorCode::None) {
					continue;
				}
			}
			nlohmann::json fj = functionSchemaJson(fn, options.includeDocumentation);
			if (meta.has_value()) {
				if (!meta->capabilities.empty()) fj["capabilities"] = meta->capabilities;
				if (!meta->effects.empty()) {
					nlohmann::json effs = nlohmann::json::array();
					for (SideEffect e : meta->effects) effs.push_back(sideEffectToString(e));
					fj["effects"] = std::move(effs);
				}
			}
			funcsJson.push_back(std::move(fj));
		}
		lj["functions"] = std::move(funcsJson);
		libsJson.push_back(std::move(lj));
	}

	root["libraries"] = std::move(libsJson);
	return root.dump(2);
}

inline std::string exportMarkdown(const ACompiler &compiler,
                                  const ApiSchemaOptions &options) {
	auto libs = collectSchema(compiler, options);
	std::ostringstream out;
	bool firstLib = true;
	for (const auto &lib : libs) {
		if (!firstLib) out << "\n";
		firstLib = false;
		out << "# " << lib.name << "\n\n";
		out << "Import: " << lib.importPath << "\n";

		if (!lib.functions.empty()) {
			out << "\n## Functions\n\n";
			for (const auto &fn : lib.functions) {
				out << "- " << formatMethodSignature(fn, false, true);
				if (options.includeDocumentation && !fn.description.empty()) {
					out << " — " << fn.description;
				}
				out << "\n";
			}
		}

		for (const auto &cls : lib.classes) {
			out << "\n## " << cls.name;
			if (!cls.generics.empty()) {
				out << "<";
				for (size_t i = 0; i < cls.generics.size(); ++i) {
					if (i > 0) out << ", ";
					out << cls.generics[i].name;
				}
				out << ">";
			}
			out << "\n";
			if (options.includeDocumentation && !cls.description.empty()) {
				out << "\n" << cls.description << "\n";
			}
			if (!cls.enumEntries.empty()) {
				out << "\n### Enum entries\n\n";
				for (const auto &e : cls.enumEntries) {
					out << "- " << e << "\n";
				}
			}

			std::vector<std::string> methodNames;
			methodNames.reserve(cls.functions.size());
			for (const auto &[mname, _] : cls.functions) {
				methodNames.push_back(mname);
			}
			std::sort(methodNames.begin(), methodNames.end());

			std::vector<const FunctionMeta *> ctors;
			std::vector<const FunctionMeta *> staticMethods;
			std::vector<const FunctionMeta *> instanceMethods;
			for (const auto &mname : methodNames) {
				auto it = cls.functions.find(mname);
				if (it == cls.functions.end()) continue;
				for (const auto &fn : it->second) {
					if (isConstructorFunction(compiler, fn.id, cls.name, fn.name)) {
						ctors.push_back(&fn);
					} else if (fn.isStatic) {
						staticMethods.push_back(&fn);
					} else {
						instanceMethods.push_back(&fn);
					}
				}
			}

			auto writeFnSection = [&](const char *title,
			                          const std::vector<const FunctionMeta *> &list,
			                          bool includeReturn) {
				if (list.empty()) return;
				out << "\n### " << title << "\n\n";
				for (const auto *fn : list) {
					FunctionMeta copy = *fn;
					copy.isStatic = false; // section heading already states static
					out << "- " << formatMethodSignature(copy, false, includeReturn);
					if (options.includeDocumentation && !fn->description.empty()) {
						out << " — " << fn->description;
					}
					out << "\n";
				}
			};
			writeFnSection("Constructors", ctors, false);
			writeFnSection("Static methods", staticMethods, true);
			writeFnSection("Methods", instanceMethods, true);

			if (!cls.properties.empty()) {
				out << "\n### Properties\n\n";
				for (const auto &p : cls.properties) {
					out << "- ";
					if (p.isStatic) out << "static ";
					out << p.name << ": " << formatTypeRef(p.type, false) << "\n";
				}
			}
		}
	}
	return out.str();
}

inline std::string exportCompact(const ACompiler &compiler,
                                 const ApiSchemaOptions &options) {
	auto libs = collectSchema(compiler, options);
	std::ostringstream out;
	bool firstLib = true;
	for (const auto &lib : libs) {
		if (!firstLib) out << "\n";
		firstLib = false;
		out << lib.importPath << "\n";
		for (const auto &fn : lib.functions) {
			out << formatMethodSignature(fn, true, true) << "\n";
		}
		for (const auto &cls : lib.classes) {
			out << cls.name;
			if (!cls.generics.empty()) {
				out << "<";
				for (size_t i = 0; i < cls.generics.size(); ++i) {
					if (i > 0) out << ",";
					out << cls.generics[i].name;
				}
				out << ">";
			}
			out << ":\n";
			for (const auto &e : cls.enumEntries) {
				out << "  enum " << e << "\n";
			}
			std::vector<std::string> methodNames;
			methodNames.reserve(cls.functions.size());
			for (const auto &[mname, _] : cls.functions) {
				methodNames.push_back(mname);
			}
			std::sort(methodNames.begin(), methodNames.end());
			for (const auto &mname : methodNames) {
				auto it = cls.functions.find(mname);
				if (it == cls.functions.end()) continue;
				for (const auto &fn : it->second) {
					bool isCtor = isConstructorFunction(compiler, fn.id, cls.name, fn.name);
					out << "  " << formatMethodSignature(fn, true, !isCtor) << "\n";
				}
			}
			for (const auto &p : cls.properties) {
				out << "  ";
				if (p.isStatic) out << "static ";
				out << p.name << ":" << formatTypeRef(p.type, true) << "\n";
			}
		}
	}
	return out.str();
}

inline std::string exportSchema(const ACompiler &compiler,
                                const ApiSchemaOptions &options) {
	switch (options.format) {
		case ApiSchemaFormat::Json:
			return exportJson(compiler, options);
		case ApiSchemaFormat::Markdown:
			return exportMarkdown(compiler, options);
		case ApiSchemaFormat::Compact:
			return exportCompact(compiler, options);
	}
	return exportJson(compiler, options);
}

inline ApiSchemaOptions parseOptionsJson(const nlohmann::json &j) {
	ApiSchemaOptions opts;
	if (!j.is_object()) return opts;
	if (j.contains("format") && j["format"].is_string()) {
		std::string fmt = j["format"].get<std::string>();
		if (fmt == "markdown" || fmt == "md") {
			opts.format = ApiSchemaFormat::Markdown;
		} else if (fmt == "compact" || fmt == "text") {
			opts.format = ApiSchemaFormat::Compact;
		} else {
			opts.format = ApiSchemaFormat::Json;
		}
	}
	if (j.contains("includeBuiltins") && j["includeBuiltins"].is_boolean()) {
		opts.includeBuiltins = j["includeBuiltins"].get<bool>();
	}
	if (j.contains("includeStandardLibrary") && j["includeStandardLibrary"].is_boolean()) {
		opts.includeStandardLibrary = j["includeStandardLibrary"].get<bool>();
	}
	if (j.contains("includeNativeLibraries") && j["includeNativeLibraries"].is_boolean()) {
		opts.includeNativeLibraries = j["includeNativeLibraries"].get<bool>();
	}
	if (j.contains("includeDocumentation") && j["includeDocumentation"].is_boolean()) {
		opts.includeDocumentation = j["includeDocumentation"].get<bool>();
	}
	if (j.contains("includePrivate") && j["includePrivate"].is_boolean()) {
		opts.includePrivate = j["includePrivate"].get<bool>();
	}
	if (j.contains("libraries") && j["libraries"].is_array()) {
		for (const auto &item : j["libraries"]) {
			if (item.is_string()) opts.libraries.push_back(item.get<std::string>());
		}
	}
	if (j.contains("classes") && j["classes"].is_array()) {
		for (const auto &item : j["classes"]) {
			if (item.is_string()) opts.classes.push_back(item.get<std::string>());
		}
	}
	return opts;
}

} // namespace ApiSchemaExporter
} // namespace Autolang

#endif
