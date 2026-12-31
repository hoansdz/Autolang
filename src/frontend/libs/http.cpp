#ifndef LIB_HTTP_CPP
#define LIB_HTTP_CPP
#ifndef NO_INCLUDE_LIBS_HTTP

#include "backend/libs/map.hpp"
#include "frontend/ACompiler.hpp"
#include "shared/DefaultOperator.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#include <emscripten/fetch.h>
#define FETCH_IMPLEMENTATION_EMSCRIPTEN
#else
#include <curl/curl.h>
#define FETCH_IMPLEMENTATION_LIBCURL
#endif

namespace Autolang {
class ACompiler;

namespace Libs {
namespace http {

constexpr size_t MAX_URL_LENGTH = 512;
constexpr size_t MAX_RESPONSE_BODY_BYTES = 5 * 1024 * 1024;
constexpr const char *BLOCKED_DOMAIN_MESSAGE = "SecurityError: Domain not allowed.";
constexpr const char *BLOCKED_URL_MESSAGE = "SecurityError: Blocked URL";

enum class HttpMethod : uint8_t {
	Get,
	Post,
	Put,
	Delete,
};

struct HttpRequestOptions {
	const char *url = "";
	HttpMethod method = HttpMethod::Get;
	const std::string *body = nullptr;
	long timeoutMs = 10000;
};

struct HttpResultData {
	int statusCode = 0;
	std::string effectiveUrl;
	std::string headers;
	std::string body;
};

inline const char *methodToString(HttpMethod method) {
	switch (method) {
		case HttpMethod::Get:
			return "GET";
		case HttpMethod::Post:
			return "POST";
		case HttpMethod::Put:
			return "PUT";
		case HttpMethod::Delete:
			return "DELETE";
	}
	return "GET";
}

inline long normalizeTimeoutMs(int64_t timeoutMs) {
	return timeoutMs < 0 ? 0L : static_cast<long>(timeoutMs);
}

inline std::string extractDomainFast(const std::string &url) {
	size_t start = url.find("://");
	start = (start != std::string::npos) ? start + 3 : 0;
	size_t end = url.find('/', start);
	if (end == std::string::npos)
		end = url.length();
	size_t at = url.find('@', start);
	if (at != std::string::npos && at < end)
		start = at + 1;
	std::string domain = url.substr(start, end - start);
	size_t port = domain.find(':');
	if (port != std::string::npos)
		domain = domain.substr(0, port);
	return domain;
}

inline bool checkUrlSecurity(const char *url, ANotifier &notifier) {
	if (!url)
		return false;
	std::string urlStr(url);
	if (urlStr.empty() || urlStr.length() > MAX_URL_LENGTH)
		return false;
	if (notifier.vm->allowedDomainsRegex == nullptr)
		return true;
	std::string targetDomain = extractDomainFast(urlStr);
	if (targetDomain.empty())
		return false;
	return std::regex_match(targetDomain, *(notifier.vm->allowedDomainsRegex));
}

inline AObject *createHeadersMap(ANotifier &notifier, ClassId mapClassId,
                                 const std::string &rawHeaders) {
	AObject *newMap = Autolang::Libs::map::constructor(
	    notifier, mapClassId, DefaultClass::stringClassId);
	auto hashMapData =
	    static_cast<Autolang::Libs::map::AHashMap *>(newMap->data->data);
	auto map =
	    static_cast<Autolang::Libs::map::StringHashMap *>(hashMapData->data);

	std::istringstream stream(rawHeaders);
	std::string line;
	while (std::getline(stream, line)) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.empty() || line.find("HTTP/") == 0)
			continue;

		size_t colon = line.find(':');
		if (colon != std::string::npos) {
			std::string key = line.substr(0, colon);
			size_t valStart = colon + 1;
			while (valStart < line.length() && line[valStart] == ' ')
				valStart++;
			std::string val = line.substr(valStart);

			std::transform(key.begin(), key.end(), key.begin(),
			               [](unsigned char ch) {
				               return static_cast<char>(std::tolower(ch));
			               });
			AObject *keyObj = notifier.createString(key);
			AObject *valObj = notifier.createString(val);

			(*map)[keyObj] = valObj;
			keyObj->retain();
			valObj->retain();
		}
	}
	return newMap;
}

inline AObject *createHttpResponse(ANotifier &notifier, ClassId resClassId,
                                   ClassId mapClassId,
                                   const HttpResultData &result) {
	auto clazz = notifier.vm->data.classes[resClassId];
	AObject *resObj =
	    notifier.createMemberObject(resClassId, clazz->memberMap.size());

	auto member0 = notifier.createInt(result.statusCode);
	member0->retain();
	resObj->member->data[0] = member0;

	auto member1 =
	    notifier.createBool(result.statusCode >= 200 && result.statusCode < 300);
	member1->retain();
	resObj->member->data[1] = member1;

	auto member2 = notifier.createString(result.effectiveUrl);
	member2->retain();
	resObj->member->data[2] = member2;

	auto member3 = createHeadersMap(notifier, mapClassId, result.headers);
	member3->retain();
	resObj->member->data[3] = member3;

	auto member4 = notifier.createString(result.body);
	member4->retain();
	resObj->member->data[4] = member4;

	return resObj;
}

inline AObject *createHttpErrorResponse(ANotifier &notifier, ClassId resClassId,
                                        ClassId mapClassId, const char *url,
                                        int statusCode,
                                        const std::string &message) {
	HttpResultData result;
	result.statusCode = statusCode;
	result.effectiveUrl = url ? url : "";
	result.body = message;
	return createHttpResponse(notifier, resClassId, mapClassId, result);
}

#ifdef FETCH_IMPLEMENTATION_LIBCURL
struct CurlEasyDeleter {
	void operator()(CURL *handle) const {
		if (handle)
			curl_easy_cleanup(handle);
	}
};

struct CurlMultiDeleter {
	void operator()(CURLM *handle) const {
		if (handle)
			curl_multi_cleanup(handle);
	}
};

using CurlEasyHandle = std::unique_ptr<CURL, CurlEasyDeleter>;
using CurlMultiHandle = std::unique_ptr<CURLM, CurlMultiDeleter>;

static size_t WriteCallback(void *contents, size_t size, size_t nmemb,
                            void *userp) {
	size_t totalSize = size * nmemb;
	std::string *str = static_cast<std::string *>(userp);
	if (str->size() + totalSize > MAX_RESPONSE_BODY_BYTES)
		return 0;
	str->append(static_cast<char *>(contents), totalSize);
	return totalSize;
}

inline void configureCurl(CURL *curl, const HttpRequestOptions &options,
                          HttpResultData &result) {
	curl_easy_setopt(curl, CURLOPT_URL, options.url);
	switch (options.method) {
		case HttpMethod::Get:
			break;
		case HttpMethod::Post:
			curl_easy_setopt(curl, CURLOPT_POST, 1L);
			break;
		case HttpMethod::Put:
			curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
			break;
		case HttpMethod::Delete:
			curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
			break;
	}
	if (options.body != nullptr) {
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, options.body->c_str());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
		                 static_cast<long>(options.body->size()));
	}
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, options.timeoutMs);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, options.timeoutMs);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.body);
	curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, WriteCallback);
	curl_easy_setopt(curl, CURLOPT_HEADERDATA, &result.headers);
}

inline void finalizeCurlResult(CURL *curl, CURLcode res,
                               HttpResultData &result) {
	long httpCode = 0;
	char *urlPtr = nullptr;
	curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &urlPtr);
	if (urlPtr)
		result.effectiveUrl = urlPtr;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
	result.statusCode = static_cast<int>(httpCode);

	if (res != CURLE_OK && result.statusCode == 0) {
		result.statusCode = 500;
		result.body = curl_easy_strerror(res);
	}
}
#endif

#ifdef FETCH_IMPLEMENTATION_EMSCRIPTEN
struct FetchContext {
	bool done = false;
	emscripten_fetch_t *fetch = nullptr;
};

static void on_fetch_complete(emscripten_fetch_t *fetch) {
	if (fetch->userData) {
		auto *ctx = static_cast<FetchContext *>(fetch->userData);
		ctx->fetch = fetch;
		ctx->done = true;
	}
}

inline void initFetchAttr(emscripten_fetch_attr_t &attr,
                          const HttpRequestOptions &options,
                          FetchContext &ctx) {
	emscripten_fetch_attr_init(&attr);
	std::strcpy(attr.requestMethod, methodToString(options.method));
	attr.timeoutMSecs = options.timeoutMs;
	attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
	if (options.body != nullptr) {
		attr.requestData = options.body->c_str();
		attr.requestDataSize = options.body->size();
	}
	attr.onsuccess = on_fetch_complete;
	attr.onerror = on_fetch_complete;
	attr.userData = &ctx;
}

inline void finalizeEmscriptenResult(emscripten_fetch_t *fetch,
                                     const char *fallbackUrl,
                                     HttpResultData &result) {
	if (!fetch) {
		result.statusCode = 500;
		result.effectiveUrl = fallbackUrl ? fallbackUrl : "";
		result.body = "Network error: Empty fetch handle";
		return;
	}

	result.statusCode = fetch->status == 0 ? 500 : fetch->status;
	result.effectiveUrl = fetch->url ? fetch->url : (fallbackUrl ? fallbackUrl : "");
	if (fetch->data && fetch->numBytes > 0) {
		result.body.assign(fetch->data, static_cast<size_t>(fetch->numBytes));
	}

	size_t headerLen = emscripten_fetch_get_response_headers_length(fetch);
	if (headerLen > 0) {
		std::vector<char> headerBuf(headerLen);
		emscripten_fetch_get_response_headers(fetch, headerBuf.data(),
		                                      headerLen);
		result.headers.assign(headerBuf.data());
	}
	emscripten_fetch_close(fetch);
}
#endif

inline HttpResultData executeRequest(ANotifier &notifier,
                                     const HttpRequestOptions &options) {
	HttpResultData result;
	result.effectiveUrl = options.url ? options.url : "";

	if (!checkUrlSecurity(options.url, notifier)) {
		result.statusCode = 403;
		result.body = BLOCKED_DOMAIN_MESSAGE;
		return result;
	}

#ifdef FETCH_IMPLEMENTATION_LIBCURL
	CurlEasyHandle curl(curl_easy_init());
	if (!curl) {
		result.statusCode = 500;
		result.body = "Failed to initialize HTTP client";
		return result;
	}
	configureCurl(curl.get(), options, result);
	CURLcode res = curl_easy_perform(curl.get());
	finalizeCurlResult(curl.get(), res, result);
#elif defined(FETCH_IMPLEMENTATION_EMSCRIPTEN)
	FetchContext ctx;
	emscripten_fetch_attr_t attr;
	initFetchAttr(attr, options, ctx);
	emscripten_fetch(&attr, options.url);
	while (!ctx.done) {
		emscripten_sleep(10);
	}
	finalizeEmscriptenResult(ctx.fetch, options.url, result);
#endif
	return result;
}

inline AObject *executeSingleRequest(ANotifier &notifier,
                                     const HttpRequestOptions &options,
                                     ClassId resClassId, ClassId mapClassId) {
	HttpResultData result = executeRequest(notifier, options);
	return createHttpResponse(notifier, resClassId, mapClassId, result);
}

AObject *get(NativeFuncInData) {
	HttpRequestOptions options;
	options.url = args[0]->str->data;
	options.method = HttpMethod::Get;
	options.timeoutMs = normalizeTimeoutMs(args[1]->i);
	return executeSingleRequest(notifier, options, args[2]->i, args[3]->i);
}

AObject *post(NativeFuncInData) {
	const std::string body(args[1]->str->data);
	HttpRequestOptions options;
	options.url = args[0]->str->data;
	options.method = HttpMethod::Post;
	options.body = &body;
	options.timeoutMs = normalizeTimeoutMs(args[2]->i);
	return executeSingleRequest(notifier, options, args[3]->i, args[4]->i);
}

AObject *http_put(NativeFuncInData) {
	const std::string body(args[1]->str->data);
	HttpRequestOptions options;
	options.url = args[0]->str->data;
	options.method = HttpMethod::Put;
	options.body = &body;
	options.timeoutMs = normalizeTimeoutMs(args[2]->i);
	return executeSingleRequest(notifier, options, args[3]->i, args[4]->i);
}

AObject *http_delete(NativeFuncInData) {
	HttpRequestOptions options;
	options.url = args[0]->str->data;
	options.method = HttpMethod::Delete;
	options.timeoutMs = normalizeTimeoutMs(args[1]->i);
	return executeSingleRequest(notifier, options, args[2]->i, args[3]->i);
}

AObject *get_all(NativeFuncInData) {
	AObject *arrayObj = args[0];
	ClassId arrayClassId = args[1]->i;
	long timeoutMs = normalizeTimeoutMs(args[2]->i);
	ClassId resClassId = args[3]->i;
	ClassId mapClassId = args[4]->i;

	size_t urlCount = notifier.getArraySize(arrayObj);
	auto newArr = notifier.createArray(arrayClassId);
	if (urlCount == 0)
		return newArr;

	std::vector<HttpResultData> results(urlCount);

#ifdef FETCH_IMPLEMENTATION_LIBCURL
	CurlMultiHandle multiHandle(curl_multi_init());
	std::vector<CurlEasyHandle> easyHandles(urlCount);
	std::vector<bool> attached(urlCount, false);
	std::vector<CURLcode> curlCodes(urlCount, CURLE_OK);

	for (size_t i = 0; i < urlCount; ++i) {
		const char *url = arrayObj->array->objData[i]->str->data;
		results[i].effectiveUrl = url ? url : "";

		if (!checkUrlSecurity(url, notifier)) {
			results[i].statusCode = 403;
			results[i].body = BLOCKED_URL_MESSAGE;
			continue;
		}
		if (!multiHandle) {
			results[i].statusCode = 500;
			results[i].body = "Failed to initialize multi HTTP client";
			continue;
		}

		CurlEasyHandle easy(curl_easy_init());
		if (!easy) {
			results[i].statusCode = 500;
			results[i].body = "Failed to initialize HTTP client";
			continue;
		}

		HttpRequestOptions options;
		options.url = url;
		options.method = HttpMethod::Get;
		options.timeoutMs = timeoutMs;
		configureCurl(easy.get(), options, results[i]);
		curl_easy_setopt(easy.get(), CURLOPT_PRIVATE,
		                 reinterpret_cast<void *>(static_cast<uintptr_t>(i)));

		if (curl_multi_add_handle(multiHandle.get(), easy.get()) == CURLM_OK) {
			attached[i] = true;
			easyHandles[i] = std::move(easy);
		} else {
			results[i].statusCode = 500;
			results[i].body = "Failed to add HTTP request handle";
		}
	}

	if (multiHandle) {
		int stillRunning = 0;
		do {
			CURLMcode mc = curl_multi_perform(multiHandle.get(), &stillRunning);
			if (mc == CURLM_OK && stillRunning) {
				curl_multi_poll(multiHandle.get(), nullptr, 0, 1000, nullptr);
			}
		} while (stillRunning);

		int msgsLeft = 0;
		while (CURLMsg *msg = curl_multi_info_read(multiHandle.get(), &msgsLeft)) {
			if (msg->msg == CURLMSG_DONE) {
				uintptr_t index = 0;
				curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE,
				                  reinterpret_cast<char **>(&index));
				if (index < urlCount) {
					curlCodes[index] = msg->data.result;
				}
			}
		}

		for (size_t i = 0; i < urlCount; ++i) {
			if (!attached[i] || !easyHandles[i])
				continue;
			finalizeCurlResult(easyHandles[i].get(), curlCodes[i], results[i]);
			if (results[i].statusCode == 0) {
				results[i].statusCode = 500;
			}
			curl_multi_remove_handle(multiHandle.get(), easyHandles[i].get());
			attached[i] = false;
		}
	}

#elif defined(FETCH_IMPLEMENTATION_EMSCRIPTEN)
	std::vector<FetchContext> contexts(urlCount);

	for (size_t i = 0; i < urlCount; ++i) {
		const char *url = arrayObj->array->objData[i]->str->data;
		results[i].effectiveUrl = url ? url : "";

		if (!checkUrlSecurity(url, notifier)) {
			results[i].statusCode = 403;
			results[i].body = BLOCKED_URL_MESSAGE;
			contexts[i].done = true;
			continue;
		}

		HttpRequestOptions options;
		options.url = url;
		options.method = HttpMethod::Get;
		options.timeoutMs = timeoutMs;
		emscripten_fetch_attr_t attr;
		initFetchAttr(attr, options, contexts[i]);
		emscripten_fetch(&attr, url);
	}

	bool allDone = false;
	while (!allDone) {
		allDone = true;
		for (size_t i = 0; i < urlCount; ++i) {
			if (!contexts[i].done) {
				allDone = false;
				break;
			}
		}
		if (!allDone)
			emscripten_sleep(10);
	}

	for (size_t i = 0; i < urlCount; ++i) {
		if (results[i].statusCode == 403)
			continue;
		finalizeEmscriptenResult(contexts[i].fetch,
		                         arrayObj->array->objData[i]->str->data,
		                         results[i]);
	}
#endif

	for (size_t i = 0; i < urlCount; ++i) {
		AObject *resObj =
		    createHttpResponse(notifier, resClassId, mapClassId, results[i]);
		notifier.arrayAdd(newArr, resObj);
	}
	return newArr;
}

void init(ACompiler &compiler) {
	compiler.registerBuiltInLibrary("std/http", R"###(
@no_constructor
@no_extends
class HttpResponse {
    lateinit val status: Int
    lateinit val ok: Bool
    lateinit val url: String
    lateinit val headers: Map<String, String>
    lateinit val body: String

    fun text(): String = this.body
    fun statusCode(): Int = this.status
    fun isSuccess(): Bool = this.ok
    fun isOk(): Bool = this.ok
}

@no_constructor
@no_extends
class Http {
    @native("http_get")
    private static fun _get(url: String, timeoutMs: Int, resClassId: Int, mapClassId: Int): HttpResponse

    @native("http_post")
    private static fun _post(url: String, body: String, timeoutMs: Int, resClassId: Int, mapClassId: Int): HttpResponse

    @native("http_put")
    private static fun _put(url: String, body: String, timeoutMs: Int, resClassId: Int, mapClassId: Int): HttpResponse

    @native("http_delete")
    private static fun _delete(url: String, timeoutMs: Int, resClassId: Int, mapClassId: Int): HttpResponse

    @native("http_get_all")
    private static fun _getAll(urls: Array<String>, arrayClassId: Int, timeoutMs: Int, resClassId: Int, mapClassId: Int): Array<HttpResponse>
    
    static fun get(url: String, timeoutMs: Int = 10000): HttpResponse = 
        _get(url, timeoutMs, getClassId(HttpResponse), getClassId(Map<String, String>))

    static fun post(url: String, body: String, timeoutMs: Int = 10000): HttpResponse = 
        _post(url, body, timeoutMs, getClassId(HttpResponse), getClassId(Map<String, String>))

    static fun put(url: String, body: String, timeoutMs: Int = 10000): HttpResponse = 
        _put(url, body, timeoutMs, getClassId(HttpResponse), getClassId(Map<String, String>))

    static fun delete(url: String, timeoutMs: Int = 10000): HttpResponse = 
        _delete(url, timeoutMs, getClassId(HttpResponse), getClassId(Map<String, String>))

    static fun getAll(urls: Array<String>, timeoutMs: Int = 10000): Array<HttpResponse> = 
        _getAll(urls, getClassId(Array<HttpResponse>), timeoutMs, getClassId(HttpResponse), getClassId(Map<String, String>))
}
        )###",
	                                LibraryConfig(false, true, true),
	                                ANativeMap({
	                                    {"http_get", &http::get},
	                                    {"http_post", &http::post},
	                                    {"http_put", &http::http_put},
	                                    {"http_delete", &http::http_delete},
	                                    {"http_get_all", &http::get_all},
	                                }));
}

} // namespace http
} // namespace Libs
} // namespace Autolang
#endif // !NO_INCLUDE_LIBS_HTTP
#endif
