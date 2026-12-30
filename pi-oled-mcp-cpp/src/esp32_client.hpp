/*
 * esp32_client.hpp
 *
 * Declares the data structure and HTTP client class used to talk to the
 * Esp32 SSD1306 OLED controller over HTTP.
 */
#pragma once

#include <mutex>
#include <string>
#include <nlohmann/json.hpp>

namespace pi {

/*
 * Esp32Result holds the outcome of a single HTTP call to the Esp32 device.
 * - ok: true if the HTTP request succeeded and returned a 2xx status code.
 * - http_status: HTTP status code from the server (0 if the request failed
 *   before receiving a response).
 * - body: raw response body text returned by Esp32.
 * - error: human-readable error message when ok is false.
 */
struct Esp32Result {
    bool ok = false;
    long http_status = 0;
    std::string body;
    std::string error;
};

/*
 * Esp32Client wraps libcurl to send commands to the Esp32 OLED controller.
 * Each public method maps to one Esp32 HTTP endpoint (status, clear,
 * test pattern, text display, or bitmap display).
 */
class Esp32Client {
public:
    /*
     * Construct a client targeting `base_url` (e.g. "http://esp32.local:8080")
     * with an optional `bearer_token` for Authorization headers.
     */
    Esp32Client(std::string base_url, std::string bearer_token);

    /* Query the current status of the OLED controller (GET /status). */
    Esp32Result get_status();

    /* Clear the OLED screen (POST /clear). */
    Esp32Result clear();

    /* Draw a built-in test pattern on the OLED screen (POST /test). */
    Esp32Result test_pattern();

    /* Display lines of text on the OLED screen (POST /text). */
    Esp32Result show_text(const nlohmann::json& payload);

    /* Display a base64-encoded 1-bit bitmap on the OLED screen (POST /bitmap). */
    Esp32Result show_bitmap(const nlohmann::json& payload);

private:
    /*
     * Shared internal helper that performs an HTTP request using libcurl.
     * Protected by `mutex_` so concurrent server threads cannot interleave
     * requests to the Esp32 device.
     */
    Esp32Result request(const std::string& method,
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

} // namespace pi
