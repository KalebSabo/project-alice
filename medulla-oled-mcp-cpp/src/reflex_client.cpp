/*
 * reflex_client.cpp
 *
 * Implements ReflexClient using libcurl's "easy" interface to send synchronous
 * HTTP GET and POST requests to the Reflex SSD1306 OLED controller.
 */
#include "reflex_client.hpp"

#include <curl/curl.h>

#include <memory>
#include <utility>

namespace medulla {

namespace {

/*
 * libcurl write callback: called one or more times as response bytes arrive
 * from the server. `ptr` points to `size * nmemb` bytes, and `userdata`
 * points to our `std::string response_body` buffer. Returns the number of
 * bytes handled (returning anything different tells libcurl to abort).
 */
size_t write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t total = size * nmemb;
    auto* out = static_cast<std::string*>(userdata);
    out->append(ptr, total);
    return total;
}

/*
 * Custom deleter for `CURL*` handles used with `std::unique_ptr`.
 * Automatically calls `curl_easy_cleanup` when the handle goes out of scope,
 * preventing resource leaks even on early returns.
 */
struct CurlDeleter {
    void operator()(CURL* handle) const noexcept {
        if (handle) {
            curl_easy_cleanup(handle);
        }
    }
};

/*
 * Custom deleter for `curl_slist*` linked lists of HTTP headers.
 * Automatically frees the header list via `curl_slist_free_all` on scope exit.
 */
struct SlistDeleter {
    void operator()(curl_slist* list) const noexcept {
        if (list) {
            curl_slist_free_all(list);
        }
    }
};

/* RAII smart-pointer aliases for safe libcurl resource management. */
using CurlHandle = std::unique_ptr<CURL, CurlDeleter>;
using CurlSlist = std::unique_ptr<curl_slist, SlistDeleter>;

/*
 * Remove any trailing '/' characters from the base URL so concatenating paths
 * like "/status" never produces double slashes (e.g. "http://host//status").
 */
std::string strip_trailing_slash(std::string url) {
    while (!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    return url;
}

} // namespace

/* Store normalized base URL and optional Bearer token for Reflex requests. */
ReflexClient::ReflexClient(std::string base_url, std::string bearer_token)
    : base_url_(strip_trailing_slash(std::move(base_url))),
      bearer_token_(std::move(bearer_token)) {}

/* Fetch OLED controller status via HTTP GET /status. */
ReflexResult ReflexClient::get_status() {
    return request("GET", "/status");
}

/* Clear the OLED display via HTTP POST /clear with an empty JSON object. */
ReflexResult ReflexClient::clear() {
    return request("POST", "/clear", "{}");
}

/* Trigger the OLED test pattern via HTTP POST /test with an empty JSON object. */
ReflexResult ReflexClient::test_pattern() {
    return request("POST", "/test", "{}");
}

/* Send text lines/title/invert options as JSON to HTTP POST /text. */
ReflexResult ReflexClient::show_text(const nlohmann::json& payload) {
    return request("POST", "/text", payload.dump());
}

/* Send a base64-encoded 1-bit bitmap and invert option to HTTP POST /bitmap. */
ReflexResult ReflexClient::show_bitmap(const nlohmann::json& payload) {
    return request("POST", "/bitmap", payload.dump());
}

/*
 * Perform a thread-safe HTTP request to `base_url_ + path` using libcurl.
 */
ReflexResult ReflexClient::request(const std::string& method,
                                   const std::string& path,
                                   const std::string& json_body) {
    /*
     * Lock the mutex for the entire duration of this function. Because
     * cpp-httplib handles incoming MCP requests across multiple worker threads,
     * this ensures Reflex receives one command at a time.
     */
    std::lock_guard<std::mutex> lock(mutex_);

    ReflexResult result;

    /* Create a fresh libcurl easy handle for this request. */
    CurlHandle curl(curl_easy_init());
    if (!curl) {
        result.error = "Failed to initialize libcurl handle";
        return result;
    }

    const std::string url = base_url_ + path;
    std::string response_body;

    /*
     * Build the linked list of HTTP request headers:
     * - Always ask for JSON responses ("Accept: application/json").
     * - For POST requests, declare the request body as JSON.
     * - If a Reflex Bearer token is configured, attach Authorization header.
     */
    curl_slist* raw_headers = nullptr;
    raw_headers = curl_slist_append(raw_headers, "Accept: application/json");
    if (method == "POST") {
        raw_headers = curl_slist_append(raw_headers, "Content-Type: application/json");
    }
    if (!bearer_token_.empty()) {
        const std::string auth_header = "Authorization: Bearer " + bearer_token_;
        raw_headers = curl_slist_append(raw_headers, auth_header.c_str());
    }
    CurlSlist headers(raw_headers);

    /*
     * Configure libcurl options:
     * - CURLOPT_URL: full target URL.
     * - CURLOPT_HTTPHEADER: custom header list built above.
     * - CURLOPT_WRITEFUNCTION / CURLOPT_WRITEDATA: stream response bytes into
     *   `response_body`.
     * - CURLOPT_CONNECTTIMEOUT: fail if TCP connection takes > 5 seconds.
     * - CURLOPT_TIMEOUT: fail if the entire transfer takes > 10 seconds.
     * - CURLOPT_NOSIGNAL: avoid POSIX signals in multi-threaded programs.
     */
    curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response_body);
    curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);

    /* Configure HTTP method and request body if sending a POST or custom verb. */
    if (method == "POST") {
        curl_easy_setopt(curl.get(), CURLOPT_POST, 1L);
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, json_body.c_str());
        curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE, static_cast<long>(json_body.size()));
    } else if (method != "GET") {
        curl_easy_setopt(curl.get(), CURLOPT_CUSTOMREQUEST, method.c_str());
    }

    /* Execute the blocking HTTP request and check for network/curl errors. */
    const CURLcode rc = curl_easy_perform(curl.get());
    if (rc != CURLE_OK) {
        result.error = curl_easy_strerror(rc);
        return result;
    }

    /* Read the HTTP status code and determine whether the call succeeded (2xx). */
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &result.http_status);
    result.body = std::move(response_body);
    result.ok = (result.http_status >= 200 && result.http_status < 300);
    if (!result.ok) {
        result.error = "Reflex HTTP " + std::to_string(result.http_status);
        if (!result.body.empty()) {
            result.error += ": " + result.body;
        }
    }
    return result;
}

} // namespace medulla
