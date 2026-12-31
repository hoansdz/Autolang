#ifndef AUTOLANG_SCRIPT_ANALYSIS_HPP
#define AUTOLANG_SCRIPT_ANALYSIS_HPP

#include "frontend/reflection/ReflectionMeta.hpp"
#include "shared/NativeMetadata.hpp"
#include <algorithm>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <third_party/nlohmann/json.hpp>
#include <vector>

namespace Autolang {

struct CallGraphEdge {
	std::string callerId;       // e.g. ".main" or "func:..."
	std::string calleeId;       // empty if unresolved/dynamic
	std::string calleeName;     // display name (e.g. "Order.get")
	std::string rawNativeName;  // @native("...") name if known
	std::string library;        // library path (e.g. "business/order")
	bool isNative = false;
	bool isHostNative = false;
	bool isConstructor = false;
	bool isStatic = false;
	bool isBuiltin = false;
	bool isDynamic = false;
	bool isUnresolved = false;
	SourceRange location;
};

struct CallGraphNode {
	std::string id;
	std::string name;
	std::string qualifiedName;
	std::string library;
	bool isNative = false;
	bool isHostNative = false;
	bool isConstructor = false;
	bool isStatic = false;
	bool isBuiltin = false;
	bool isEntryPoint = false;
};

struct FunctionDependencyInfo {
	std::string name;
	std::string library;
	bool isNative = false;
	bool isHostNative = false;
	bool isConstructor = false;
	bool isStatic = false;
	bool isDirect = false;
	bool isReachable = false;
	uint32_t callSites = 0;
	std::vector<SourceRange> locations;
	std::string rawNativeName;
	std::string funcName;
};

struct DependencyReport {
	std::vector<std::string> importedLibraries;
	std::vector<std::string> libraries;
	std::vector<std::string> unusedImports;
	std::vector<std::string> classes;
	std::vector<FunctionDependencyInfo> functions;
	std::vector<std::string> directDependencies;
	std::vector<std::string> transitiveDependencies;
	std::vector<std::string> unreachableFunctions;
	std::vector<std::string> unresolvedDependencies;
	std::vector<std::string> dynamicCalls;
	bool complete = true;
};

struct FunctionCapabilityInfo {
	std::string name;
	std::vector<std::string> capabilities;
	bool unknown = false;
};

struct CapabilityManifest {
	std::vector<std::string> requiredCapabilities;
	std::vector<std::string> unknownCapabilities;
	bool complete = true;
	std::vector<FunctionCapabilityInfo> functions;
};

struct SideEffectDetail {
	std::string function;
	std::vector<SideEffect> effects;
	std::vector<SourceRange> locations;
};

struct SideEffectReport {
	std::vector<SideEffect> effects;
	bool readsData = false;
	bool writesData = false;
	bool deletesData = false;
	bool readsFile = false;
	bool writesFile = false;
	bool makesNetworkRequest = false;
	bool sendsMessage = false;
	bool hasExternalCall = false;
	bool isTimeDependent = false;
	bool isRandom = false;
	bool hasUnknownEffects = false;
	bool complete = true;
	std::vector<SideEffectDetail> details;
};

namespace ScriptAnalysis {

inline nlohmann::json sourceRangeToJson(const SourceRange &r) {
	return {
	    {"file", r.file},
	    {"line", r.line},
	    {"column", r.col > 0 ? r.col : 1},
	    {"endLine", r.endLine > 0 ? r.endLine : r.line},
	    {"endColumn", r.endCol > 0 ? r.endCol : (r.col + 1)}
	};
}

template <typename Snapshot>
inline DependencyReport computeDependencies(const Snapshot &snap) {
	DependencyReport rep;
	std::set<std::string> importedSet(snap.importedLibraries.begin(), snap.importedLibraries.end());
	rep.importedLibraries.assign(importedSet.begin(), importedSet.end());

	std::set<std::string> usedLibSet;
	std::set<std::string> usedClassSet(snap.usedClasses.begin(), snap.usedClasses.end());
	std::set<std::string> unresolvedSet;
	std::set<std::string> dynamicSet;

	// Build adjacency map from call graph edges (callerId -> edge indices)
	std::map<std::string, std::vector<size_t>> adj;
	for (size_t i = 0; i < snap.callGraphEdges.size(); ++i) {
		adj[snap.callGraphEdges[i].callerId].push_back(i);
	}

	// BFS from .main to distinguish direct (hop 1) vs transitive (hop >= 2) reachable calls
	std::map<std::string, int> minDepth;
	std::queue<std::string> q;
	minDepth[".main"] = 0;
	q.push(".main");

	std::map<std::string, FunctionDependencyInfo> fnMap;
	std::set<std::string> reachableNodeIds;
	reachableNodeIds.insert(".main");

	while (!q.empty()) {
		std::string cur = q.front();
		q.pop();
		int curDepth = minDepth[cur];
		auto it = adj.find(cur);
		if (it == adj.end()) continue;
		for (size_t ei : it->second) {
			const auto &edge = snap.callGraphEdges[ei];
			if (edge.isDynamic) {
				rep.complete = false;
				dynamicSet.insert(edge.calleeName.empty() ? "<dynamic>" : edge.calleeName);
				continue;
			}
			if (edge.isUnresolved) {
				rep.complete = false;
				unresolvedSet.insert(edge.calleeName.empty() ? "<unresolved>" : edge.calleeName);
				continue;
			}

			std::string key = edge.calleeName;
			auto &info = fnMap[key];
			info.name = edge.calleeName;
			info.library = edge.library;
			info.isNative = info.isNative || edge.isNative;
			info.isHostNative = info.isHostNative || edge.isHostNative;
			info.isConstructor = info.isConstructor || edge.isConstructor;
			info.isStatic = info.isStatic || edge.isStatic;
			info.isReachable = true;
			if (curDepth == 0) info.isDirect = true;
			if (info.rawNativeName.empty()) info.rawNativeName = edge.rawNativeName;
			auto dot = edge.calleeName.find_last_of('.');
			info.funcName = (dot != std::string::npos) ? edge.calleeName.substr(dot + 1) : edge.calleeName;
			++info.callSites;
			if (edge.location.line > 0) {
				info.locations.push_back(edge.location);
			}
			if (!edge.library.empty()) {
				usedLibSet.insert(edge.library);
			}
			if (!edge.calleeId.empty() && reachableNodeIds.insert(edge.calleeId).second) {
				minDepth[edge.calleeId] = curDepth + 1;
				q.push(edge.calleeId);
			}
		}
	}

	// Track script-defined functions that were never reached from .main
	for (const auto &node : snap.callGraphNodes) {
		if (!node.isBuiltin && !node.isNative && !node.isEntryPoint &&
		    reachableNodeIds.find(node.id) == reachableNodeIds.end()) {
			rep.unreachableFunctions.push_back(node.qualifiedName.empty() ? node.name : node.qualifiedName);
		}
	}
	std::sort(rep.unreachableFunctions.begin(), rep.unreachableFunctions.end());

	// Also mark unused imports
	for (const auto &imp : rep.importedLibraries) {
		if (usedLibSet.find(imp) == usedLibSet.end()) {
			rep.unusedImports.push_back(imp);
		}
	}

	if (!snap.ok) {
		rep.complete = false;
	}

	rep.libraries.assign(usedLibSet.begin(), usedLibSet.end());
	rep.classes.assign(usedClassSet.begin(), usedClassSet.end());
	rep.unresolvedDependencies.assign(unresolvedSet.begin(), unresolvedSet.end());
	rep.dynamicCalls.assign(dynamicSet.begin(), dynamicSet.end());

	for (auto &[name, info] : fnMap) {
		if (info.isDirect) {
			rep.directDependencies.push_back(name);
		} else {
			rep.transitiveDependencies.push_back(name);
		}
		rep.functions.push_back(std::move(info));
	}
	return rep;
}

template <typename Snapshot>
inline CapabilityManifest computeCapabilities(const Snapshot &snap,
                                              const NativeMetadataRegistry &registry) {
	DependencyReport deps = computeDependencies(snap);
	CapabilityManifest manifest;
	manifest.complete = deps.complete;

	std::set<std::string> reqCaps;
	std::set<std::string> unknownSet;

	for (const auto &fn : deps.functions) {
		if (!fn.isNative) continue;
		auto meta = registry.resolveMerged(fn.name, fn.rawNativeName, fn.funcName, fn.library);
		if (!meta.has_value() || !meta->hasCapabilitiesDeclared) {
			if (fn.isHostNative || fn.library != "stdlib") {
				unknownSet.insert(fn.name);
				manifest.complete = false;
				FunctionCapabilityInfo fci;
				fci.name = fn.name;
				fci.unknown = true;
				manifest.functions.push_back(std::move(fci));
			}
			continue;
		}
		if (!meta->capabilities.empty()) {
			FunctionCapabilityInfo fci;
			fci.name = fn.name;
			fci.capabilities = meta->capabilities;
			for (const auto &c : meta->capabilities) {
				reqCaps.insert(c);
			}
			manifest.functions.push_back(std::move(fci));
		}
	}

	manifest.requiredCapabilities.assign(reqCaps.begin(), reqCaps.end());
	manifest.unknownCapabilities.assign(unknownSet.begin(), unknownSet.end());
	return manifest;
}

template <typename Snapshot>
inline SideEffectReport computeSideEffects(const Snapshot &snap,
                                           const NativeMetadataRegistry &registry) {
	DependencyReport deps = computeDependencies(snap);
	SideEffectReport rep;
	rep.complete = deps.complete;

	// Build fixed-point effect propagation over call graph (handles recursion & mutual recursion safely)
	std::map<std::string, std::set<SideEffect>> nodeEffects;
	std::map<std::string, std::vector<SourceRange>> nodeLocations;
	std::map<std::string, std::string> nodeDisplayNames;

	for (const auto &node : snap.callGraphNodes) {
		nodeDisplayNames[node.id] = node.qualifiedName.empty() ? node.name : node.qualifiedName;
	}

	// Seed direct effects from edges into native/unresolved/dynamic targets
	for (const auto &edge : snap.callGraphEdges) {
		if (edge.isDynamic || edge.isUnresolved) {
			nodeEffects[edge.callerId].insert(SideEffect::Unknown);
			rep.hasUnknownEffects = true;
			rep.complete = false;
			if (edge.location.line > 0) {
				nodeLocations[edge.callerId].push_back(edge.location);
			}
			continue;
		}
		if (edge.isNative) {
			auto dot = edge.calleeName.find_last_of('.');
			std::string fnOnly = (dot != std::string::npos) ? edge.calleeName.substr(dot + 1) : edge.calleeName;
			auto meta = registry.resolveMerged(edge.calleeName, edge.rawNativeName, fnOnly, edge.library);
			if (!meta.has_value() || !meta->hasEffectsDeclared || meta->effects.empty()) {
				nodeEffects[edge.calleeId].insert(SideEffect::Unknown);
				rep.hasUnknownEffects = true;
				rep.complete = false;
			} else {
				for (SideEffect eff : meta->effects) {
					nodeEffects[edge.calleeId].insert(eff);
					if (eff == SideEffect::Unknown) {
						rep.hasUnknownEffects = true;
						rep.complete = false;
					}
				}
			}
			if (edge.location.line > 0) {
				nodeLocations[edge.calleeId].push_back(edge.location);
			}
		}
	}

	// Fixed-point propagation through script-defined functions
	bool changed = true;
	int iterations = 0;
	const int maxIterations = static_cast<int>(snap.callGraphNodes.size()) + 16;
	while (changed && iterations < maxIterations) {
		changed = false;
		++iterations;
		for (const auto &edge : snap.callGraphEdges) {
			if (edge.calleeId.empty()) continue;
			auto itCallee = nodeEffects.find(edge.calleeId);
			if (itCallee == nodeEffects.end()) continue;
			auto &callerSet = nodeEffects[edge.callerId];
			for (SideEffect eff : itCallee->second) {
				if (eff == SideEffect::Pure) continue;
				if (callerSet.insert(eff).second) {
					changed = true;
				}
			}
		}
	}

	// Summarize reachable effects from .main
	std::set<SideEffect> allEffects;
	auto itMain = nodeEffects.find(".main");
	if (itMain != nodeEffects.end()) {
		for (SideEffect eff : itMain->second) {
			allEffects.insert(eff);
		}
	}
	if (allEffects.size() > 1) {
		allEffects.erase(SideEffect::Pure);
	}
	if (!snap.ok || !deps.unresolvedDependencies.empty() || !deps.dynamicCalls.empty()) {
		allEffects.insert(SideEffect::Unknown);
		rep.hasUnknownEffects = true;
		rep.complete = false;
	}

	for (SideEffect eff : allEffects) {
		rep.effects.push_back(eff);
		switch (eff) {
			case SideEffect::ReadData: rep.readsData = true; break;
			case SideEffect::WriteData: rep.writesData = true; break;
			case SideEffect::DeleteData: rep.deletesData = true; break;
			case SideEffect::ReadFile: rep.readsFile = true; break;
			case SideEffect::WriteFile: rep.writesFile = true; break;
			case SideEffect::NetworkRequest: rep.makesNetworkRequest = true; break;
			case SideEffect::SendMessage: rep.sendsMessage = true; break;
			case SideEffect::ExternalCall: rep.hasExternalCall = true; break;
			case SideEffect::TimeDependent: rep.isTimeDependent = true; break;
			case SideEffect::Random: rep.isRandom = true; break;
			case SideEffect::Unknown: rep.hasUnknownEffects = true; break;
			case SideEffect::Pure: break;
		}
	}

	// Details for reachable native functions with non-pure effects
	for (const auto &fn : deps.functions) {
		if (!fn.isNative) continue;
		auto meta = registry.resolveMerged(fn.name, fn.rawNativeName, fn.funcName, fn.library);
		SideEffectDetail detail;
		detail.function = fn.name;
		detail.locations = fn.locations;
		if (!meta.has_value() || !meta->hasEffectsDeclared || meta->effects.empty()) {
			detail.effects = {SideEffect::Unknown};
			rep.details.push_back(std::move(detail));
		} else if (!meta->isPure()) {
			detail.effects = meta->effects;
			rep.details.push_back(std::move(detail));
		}
	}
	return rep;
}

inline nlohmann::json dependencyReportToJson(const DependencyReport &rep) {
	nlohmann::json fns = nlohmann::json::array();
	for (const auto &f : rep.functions) {
		nlohmann::json locs = nlohmann::json::array();
		for (const auto &l : f.locations) locs.push_back(sourceRangeToJson(l));
		fns.push_back({
		    {"name", f.name},
		    {"library", f.library},
		    {"native", f.isNative},
		    {"hostNative", f.isHostNative},
		    {"constructor", f.isConstructor},
		    {"static", f.isStatic},
		    {"direct", f.isDirect},
		    {"callSites", f.callSites},
		    {"locations", std::move(locs)}
		});
	}
	return {
	    {"importedLibraries", rep.importedLibraries},
	    {"libraries", rep.libraries},
	    {"unusedImports", rep.unusedImports},
	    {"classes", rep.classes},
	    {"functions", std::move(fns)},
	    {"directDependencies", rep.directDependencies},
	    {"transitiveDependencies", rep.transitiveDependencies},
	    {"unreachableFunctions", rep.unreachableFunctions},
	    {"unresolvedDependencies", rep.unresolvedDependencies},
	    {"dynamicCalls", rep.dynamicCalls},
	    {"complete", rep.complete}
	};
}

inline nlohmann::json capabilityManifestToJson(const CapabilityManifest &m) {
	nlohmann::json fns = nlohmann::json::array();
	for (const auto &f : m.functions) {
		fns.push_back({
		    {"name", f.name},
		    {"capabilities", f.capabilities},
		    {"unknown", f.unknown}
		});
	}
	return {
	    {"requiredCapabilities", m.requiredCapabilities},
	    {"unknownCapabilities", m.unknownCapabilities},
	    {"complete", m.complete},
	    {"functions", std::move(fns)}
	};
}

inline nlohmann::json sideEffectReportToJson(const SideEffectReport &r) {
	nlohmann::json effs = nlohmann::json::array();
	for (SideEffect e : r.effects) effs.push_back(sideEffectToString(e));

	nlohmann::json details = nlohmann::json::array();
	for (const auto &d : r.details) {
		nlohmann::json de = nlohmann::json::array();
		for (SideEffect e : d.effects) de.push_back(sideEffectToString(e));
		nlohmann::json locs = nlohmann::json::array();
		for (const auto &l : d.locations) locs.push_back(sourceRangeToJson(l));
		details.push_back({
		    {"function", d.function},
		    {"effects", std::move(de)},
		    {"locations", std::move(locs)}
		});
	}
	return {
	    {"effects", std::move(effs)},
	    {"readsData", r.readsData},
	    {"writesData", r.writesData},
	    {"deletesData", r.deletesData},
	    {"readsFile", r.readsFile},
	    {"writesFile", r.writesFile},
	    {"makesNetworkRequest", r.makesNetworkRequest},
	    {"sendsMessage", r.sendsMessage},
	    {"hasExternalCall", r.hasExternalCall},
	    {"isTimeDependent", r.isTimeDependent},
	    {"isRandom", r.isRandom},
	    {"hasUnknownEffects", r.hasUnknownEffects},
	    {"complete", r.complete},
	    {"details", std::move(details)}
	};
}

} // namespace ScriptAnalysis
} // namespace Autolang

#endif
