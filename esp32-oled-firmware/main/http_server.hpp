// Embedded HTTP REST server built on ESP-IDF's esp_http_server.
// Exposes JSON endpoints to query device status and draw text or bitmaps on
// the SSD1306 OLED display, with optional Bearer token authentication.
#pragma once

#include <cstdint>
#include <string>

#include "esp_err.h"
#include "esp_http_server.h"
#include "ssd1306.hpp"
#include "wifi_manager.hpp"

namespace esp32_oled {

class HttpServer {
public:
    // Configuration passed to start(): listening port, optional Bearer token,
    // and non-owning pointers to the display and Wi-Fi manager.
    struct Config {
        uint16_t port = 8080;
        const char* auth_token = "";
        SSD1306* display = nullptr;
        WifiManager* wifi = nullptr;
    };

    HttpServer() = default;
    ~HttpServer();

    // Disable copying so the underlying httpd_handle_t is uniquely owned.
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    // Starts the HTTP server task and registers all route handlers.
    esp_err_t start(const Config& cfg);
    // Stops the HTTP server if running.
    void stop();

private:
    // Static route handlers registered with esp_http_server (req->user_ctx
    // holds the HttpServer* instance).
    static esp_err_t handle_status(httpd_req_t* req);  // GET  /status
    static esp_err_t handle_clear(httpd_req_t* req);   // POST /clear
    static esp_err_t handle_test(httpd_req_t* req);    // POST /test
    static esp_err_t handle_text(httpd_req_t* req);    // POST /text
    static esp_err_t handle_bitmap(httpd_req_t* req);  // POST /bitmap

    // Request/response helper methods.
    bool check_auth(httpd_req_t* req) const;
    esp_err_t read_body(httpd_req_t* req, std::string& out_body, size_t max_len) const;
    esp_err_t send_json(httpd_req_t* req, const char* status, const std::string& body) const;
    esp_err_t send_error(httpd_req_t* req, const char* status, const char* message) const;

    // Filters input to printable ASCII (32..126) and caps line length.
    static std::string sanitize_ascii_line(const char* input, size_t max_chars = 16);

    httpd_handle_t server_ = nullptr;   // ESP-IDF HTTP server handle
    std::string auth_token_;            // Expected Bearer token (empty = no auth)
    SSD1306* display_ = nullptr;        // Shared OLED display driver
    WifiManager* wifi_ = nullptr;       // Shared Wi-Fi manager for IP/RSSI
};

}  // namespace esp32_oled
