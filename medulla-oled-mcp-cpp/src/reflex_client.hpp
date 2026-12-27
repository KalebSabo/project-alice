/*
 * reflex_client.hpp
 *
 * Declares the data structure and HTTP client class used to talk to the
 * Reflex SSD1306 OLED controller over HTTP.
 */
#pragma once

#include <mutex>
#include <string>
#include <nlohmann/json.hpp>

namespace medulla {

/*
 * ReflexResult holds the outcome of a single HTTP call to the Reflex device.
 * - ok: true if the HTTP request succeeded and returned a 2xx status code.
 * - http_status: HTTP status code from the server (0 if the request failed
 *   before receiving a response).
 * - body: raw response body text returned by Reflex.
 * - error: human-readable error message when ok is false.
 */
struct ReflexResult {
    bool ok = false;
    long http_status = 0;
    std::string body;
    std::string error;
};

/*
 * ReflexClient wraps libcurl to send commands to the Reflex OLED controller.
 * Each public method maps to one Reflex HTTP endpoint (status, clear,
 * test pattern, text display, or bitmap display).
 */
class ReflexClient {
public:
    /*
     * Construct a client targeting `base_url` (e.g. "http://reflex.local:8080")
     * with an optional `bearer_token` for Authorization headers.
     */
    ReflexClient(std::string base_url, std::string bearer_token);

    /* Query the current status of the OLED controller (GET /status). */
    ReflexResult get_status();

    /* Clear the OLED screen (POST /clear). */
    ReflexResult clear();

    /* Draw a built-in test pattern on the OLED screen (POST /test). */
    ReflexResult test_pattern();

    /* Display lines of text on the OLED screen (POST /text). */
    ReflexResult show_text(const nlohmann::json& payload);

    /* Display a base64-encoded 1-bit bitmap on the OLED screen (POST /bitmap). */
    ReflexResult show_bitmap(const nlohmann::json& payload);

private:
    /*
     * Shared internal helper that performs an HTTP request using libcurl.
     * Protected by `mutex_` so concurrent server threads cannot interleave
     * requests to the Reflex device.
     */
    ReflexResult request(const std::string& method,
                         const std::string& path,
                         const std::string& json_body = "");

    std::string base_url_;
    std::string bearer_token_;

    /*
     * Mutex (mutual exclusion lock) that serializes outbound HTTP calls.
     * Only one thread at a time can enter `request()`, preventing race
     * conditions on the hardware OLED controller.
     */
    std::mutex mutex_;
};

} // namespace medulla
