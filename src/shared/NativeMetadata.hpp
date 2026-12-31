#ifndef AUTOLANG_NATIVE_METADATA_HPP
#define AUTOLANG_NATIVE_METADATA_HPP

#include "shared/ErrorCodes.hpp"
#include "third_party/ankerl/unordered_dense.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Autolang {

enum class SideEffect : uint8_t {
	Pure = 0,
	ReadData,
	WriteData,
	DeleteData,
	ReadFile,
	WriteFile,
	NetworkRequest,
	SendMessage,
	ExternalCall,
	TimeDependent,
	Random,
	Unknown
};

inline const char *sideEffectToString(SideEffect e) noexcept {
	switch (e) {
		case SideEffect::Pure: return "pure";
		case SideEffect::ReadData: return "read_data";
		case SideEffect::WriteData: return "write_data";
		case SideEffect::DeleteData: return "delete_data";
		case SideEffect::ReadFile: return "read_file";
		case SideEffect::WriteFile: return "write_file";
		case SideEffect::NetworkRequest: return "network_request";
		case SideEffect::SendMessage: return "send_message";
		case SideEffect::ExternalCall: return "external_call";
		case SideEffect::TimeDependent: return "time_dependent";
		case SideEffect::Random: return "random";
		case SideEffect::Unknown: return "unknown";
	}
	return "unknown";
}

inline std::optional<SideEffect> parseSideEffect(std::string_view s) noexcept {
	if (s == "pure") return SideEffect::Pure;
	if (s == "read_data" || s == "readData") return SideEffect::ReadData;
	if (s == "write_data" || s == "writeData") return SideEffect::WriteData;
	if (s == "delete_data" || s == "deleteData") return SideEffect::DeleteData;
	if (s == "read_file" || s == "readFile") return SideEffect::ReadFile;
	if (s == "write_file" || s == "writeFile") return SideEffect::WriteFile;
	if (s == "network_request" || s == "networkRequest") return SideEffect::NetworkRequest;
	if (s == "send_message" || s == "sendMessage") return SideEffect::SendMessage;
	if (s == "external_call" || s == "externalCall") return SideEffect::ExternalCall;
	if (s == "time_dependent" || s == "timeDependent") return SideEffect::TimeDependent;
	if (s == "random") return SideEffect::Random;
	if (s == "unknown") return SideEffect::Unknown;
	return std::nullopt;
}

inline bool isSideEffectSafeForDryRun(SideEffect e) noexcept {
	switch (e) {
		case SideEffect::Pure:
		case SideEffect::TimeDependent:
		case SideEffect::Random:
			return false; // Only Pure is directly safe without mock in strict dry run
		default:
			return false;
	}
}

struct NativeFunctionMetadata {
	std::string name;
	std::string library;
	std::vector<std::string> capabilities;
	std::vector<SideEffect> effects;
	bool hasCapabilitiesDeclared = false;
	bool hasEffectsDeclared = false;
	bool sensitive = false;
	std::vector<uint32_t> sensitiveParamIndices;
	bool sensitiveReturn = false;
	bool mockable = true;
	std::string description;

	bool isPure() const noexcept {
		return hasEffectsDeclared && effects.size() == 1 && effects[0] == SideEffect::Pure;
	}

	bool isSafeInStrictDryRun() const noexcept {
		return isPure();
	}

	bool isParamSensitive(uint32_t idx) const noexcept {
		if (sensitive) return true;
		for (uint32_t si : sensitiveParamIndices) {
			if (si == idx) return true;
		}
		return false;
	}

	void mergeFrom(const NativeFunctionMetadata &other) {
		if (!other.library.empty() && library.empty()) {
			library = other.library;
		}
		if (other.hasCapabilitiesDeclared) {
			hasCapabilitiesDeclared = true;
			for (const auto &c : other.capabilities) {
				if (std::find(capabilities.begin(), capabilities.end(), c) == capabilities.end()) {
					capabilities.push_back(c);
				}
			}
			std::sort(capabilities.begin(), capabilities.end());
		}
		if (other.hasEffectsDeclared) {
			hasEffectsDeclared = true;
			for (SideEffect eff : other.effects) {
				if (std::find(effects.begin(), effects.end(), eff) == effects.end()) {
					effects.push_back(eff);
				}
			}
			if (effects.size() > 1) {
				effects.erase(std::remove(effects.begin(), effects.end(), SideEffect::Pure),
				              effects.end());
			}
			std::sort(effects.begin(), effects.end());
		}
		if (other.sensitive) sensitive = true;
		if (other.sensitiveReturn) sensitiveReturn = true;
		for (uint32_t si : other.sensitiveParamIndices) {
			if (std::find(sensitiveParamIndices.begin(), sensitiveParamIndices.end(), si) ==
			    sensitiveParamIndices.end()) {
				sensitiveParamIndices.push_back(si);
			}
		}
		if (!other.mockable) mockable = false;
		if (!other.description.empty() && description.empty()) {
			description = other.description;
		}
	}
};

struct CapabilityPolicy {
	bool enabled = false;
	// When true, native functions without declared capability metadata fail closed.
	bool strict = false;
	std::set<std::string> allowedCapabilities;

	void allow(const std::string &cap) {
		allowedCapabilities.insert(cap);
	}

	void clear() {
		enabled = false;
		strict = false;
		allowedCapabilities.clear();
	}

	bool hasCapability(const std::string &cap) const noexcept {
		return allowedCapabilities.find(cap) != allowedCapabilities.end();
	}

	// Returns ErrorCode::None if allowed, CapabilityUnknown or CapabilityDenied otherwise.
	ErrorCode check(const NativeFunctionMetadata *meta, bool isHostNative,
	                std::string &outMissingCapability) const {
		outMissingCapability.clear();
		if (!enabled) {
			return ErrorCode::None;
		}
		if (!meta || !meta->hasCapabilitiesDeclared) {
			if (strict && isHostNative) {
				outMissingCapability = "<unknown>";
				return ErrorCode::CapabilityUnknown;
			}
			return ErrorCode::None;
		}
		for (const auto &cap : meta->capabilities) {
			if (!hasCapability(cap)) {
				outMissingCapability = cap;
				return ErrorCode::CapabilityDenied;
			}
		}
		return ErrorCode::None;
	}
};

class NativeMetadataRegistry {
  public:
	ankerl::unordered_dense::map<std::string, NativeFunctionMetadata> functionMeta;
	ankerl::unordered_dense::map<std::string, NativeFunctionMetadata> libraryMeta;
	uint64_t version = 1;

	void registerFunctionMetadata(const std::string &name,
	                              const NativeFunctionMetadata &meta) {
		auto &entry = functionMeta[name];
		entry.name = name;
		entry.mergeFrom(meta);
		++version;
	}

	void registerLibraryMetadata(const std::string &libraryPath,
	                             const NativeFunctionMetadata &meta) {
		auto &entry = libraryMeta[libraryPath];
		entry.library = libraryPath;
		entry.mergeFrom(meta);
		++version;
	}

	void clear() {
		functionMeta.clear();
		libraryMeta.clear();
		++version;
	}

	const NativeFunctionMetadata *findFunction(const std::string &qualifiedName,
	                                           const std::string &rawNativeName = "",
	                                           const std::string &funcName = "",
	                                           const std::string &libPath = "") const {
		if (!qualifiedName.empty()) {
			auto it = functionMeta.find(qualifiedName);
			if (it != functionMeta.end()) return &it->second;
		}
		if (!libPath.empty() && !qualifiedName.empty()) {
			auto it = functionMeta.find(libPath + "." + qualifiedName);
			if (it != functionMeta.end()) return &it->second;
		}
		if (!libPath.empty() && !funcName.empty()) {
			auto it = functionMeta.find(libPath + "." + funcName);
			if (it != functionMeta.end()) return &it->second;
		}
		if (!rawNativeName.empty()) {
			auto it = functionMeta.find(rawNativeName);
			if (it != functionMeta.end()) return &it->second;
		}
		if (!funcName.empty()) {
			auto it = functionMeta.find(funcName);
			if (it != functionMeta.end()) return &it->second;
		}
		if (!libPath.empty()) {
			auto it = libraryMeta.find(libPath);
			if (it != libraryMeta.end()) return &it->second;
		}
		return nullptr;
	}

	// Builds merged metadata (library defaults + function-specific overrides)
	std::optional<NativeFunctionMetadata> resolveMerged(const std::string &qualifiedName,
	                                                    const std::string &rawNativeName,
	                                                    const std::string &funcName,
	                                                    const std::string &libPath) const {
		NativeFunctionMetadata merged;
		bool found = false;
		if (!libPath.empty()) {
			auto itLib = libraryMeta.find(libPath);
			if (itLib != libraryMeta.end()) {
				merged.mergeFrom(itLib->second);
				found = true;
			}
		}
		auto applyKey = [&](const std::string &key) {
			if (key.empty()) return;
			auto it = functionMeta.find(key);
			if (it != functionMeta.end()) {
				merged.mergeFrom(it->second);
				if (merged.name.empty()) merged.name = key;
				found = true;
			}
		};
		applyKey(funcName);
		applyKey(rawNativeName);
		applyKey(qualifiedName);
		if (!libPath.empty() && !funcName.empty()) {
			applyKey(libPath + "." + funcName);
		}
		if (!libPath.empty() && !qualifiedName.empty()) {
			applyKey(libPath + "." + qualifiedName);
		}
		if (!found) return std::nullopt;
		return merged;
	}

	void initStandardLibraryDefaults() {
		static const NativeMetadataRegistry defaults = []() {
			NativeMetadataRegistry r;
			auto regLibPure = [&](const char *lib) {
				NativeFunctionMetadata m;
				m.library = lib;
				m.hasEffectsDeclared = true;
				m.effects = {SideEffect::Pure};
				m.hasCapabilitiesDeclared = true;
				r.registerLibraryMetadata(lib, m);
			};
			regLibPure("std/math");
			regLibPure("std/json");
			regLibPure("std/regex");
			regLibPure("std/bytes");
			regLibPure("stdlib");

			// std/file: read/write/delete depending on method name
			{
				NativeFunctionMetadata readMeta;
				readMeta.library = "std/file";
				readMeta.hasCapabilitiesDeclared = true;
				readMeta.capabilities = {"filesystem.read"};
				readMeta.hasEffectsDeclared = true;
				readMeta.effects = {SideEffect::ReadFile};
				for (const char *fn : {"File.read", "File.readText", "File.readBytes",
				                       "File.readLines", "File.exists", "File.isFile",
				                       "File.isDir", "File.size", "File.list",
				                       "File.listDir", "File.stat"}) {
					r.registerFunctionMetadata(fn, readMeta);
				}
				NativeFunctionMetadata writeMeta;
				writeMeta.library = "std/file";
				writeMeta.hasCapabilitiesDeclared = true;
				writeMeta.capabilities = {"filesystem.write"};
				writeMeta.hasEffectsDeclared = true;
				writeMeta.effects = {SideEffect::WriteFile};
				for (const char *fn : {"File.write", "File.writeText", "File.writeBytes",
				                       "File.append", "File.appendText", "File.mkdir",
				                       "File.mkdirs", "File.createFile", "File.copy",
				                       "File.move", "File.rename"}) {
					r.registerFunctionMetadata(fn, writeMeta);
				}
				NativeFunctionMetadata delMeta;
				delMeta.library = "std/file";
				delMeta.hasCapabilitiesDeclared = true;
				delMeta.capabilities = {"filesystem.delete"};
				delMeta.hasEffectsDeclared = true;
				delMeta.effects = {SideEffect::WriteFile, SideEffect::DeleteData};
				for (const char *fn : {"File.delete", "File.deleteDir", "File.remove"}) {
					r.registerFunctionMetadata(fn, delMeta);
				}
			}

			// std/http: network request + external call
			{
				NativeFunctionMetadata httpMeta;
				httpMeta.library = "std/http";
				httpMeta.hasCapabilitiesDeclared = true;
				httpMeta.capabilities = {"network.http"};
				httpMeta.hasEffectsDeclared = true;
				httpMeta.effects = {SideEffect::NetworkRequest, SideEffect::ExternalCall};
				r.registerLibraryMetadata("std/http", httpMeta);
			}

			// std/date & time: time-dependent
			{
				NativeFunctionMetadata timeMeta;
				timeMeta.library = "std/date";
				timeMeta.hasCapabilitiesDeclared = true;
				timeMeta.hasEffectsDeclared = true;
				timeMeta.effects = {SideEffect::TimeDependent};
				for (const char *fn : {"Date.now", "DateTime.now", "Time.now", "Time.nowMs",
				                       "Time.nowNs", "currentTimeMillis", "sleep"}) {
					r.registerFunctionMetadata(fn, timeMeta);
				}
				NativeFunctionMetadata sleepMeta;
				sleepMeta.library = "std/time";
				sleepMeta.hasCapabilitiesDeclared = true;
				sleepMeta.hasEffectsDeclared = true;
				sleepMeta.effects = {SideEffect::TimeDependent, SideEffect::ExternalCall};
				r.registerFunctionMetadata("Time.sleep", sleepMeta);
			}

			// Random operations in Math
			{
				NativeFunctionMetadata randMeta;
				randMeta.library = "std/math";
				randMeta.hasCapabilitiesDeclared = true;
				randMeta.hasEffectsDeclared = true;
				randMeta.effects = {SideEffect::Random};
				r.registerFunctionMetadata("Math.random", randMeta);
				r.registerFunctionMetadata("Math.randomInt", randMeta);
			}
			return r;
		}();
		functionMeta = defaults.functionMeta;
		libraryMeta = defaults.libraryMeta;
		++version;
	}
};

} // namespace Autolang

#endif
