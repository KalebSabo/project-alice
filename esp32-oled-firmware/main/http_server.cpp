// Implementation of the ESP32 OLED HTTP REST server and endpoint handlers.

#include "http_server.hpp"

#include <array>
#include <cstring>
#include <vector>

#include "cJSON.h"
#include "esp_log.h"
#include "mbedtls/base64.h"

namespace esp32_oled {

namespace {
constexpr const char* TAG = "http_srv";
// Maximum accepted HTTP request body sizes for text and bitmap payloads.
constexpr size_t MAX_TEXT_BODY_LEN = 2048;
constexpr size_t MAX_BITMAP_BODY_LEN = 4096;
// Display layout limits for the 128x64 OLED using an 8x8 font (128 / 8 = 16).
constexpr size_t MAX_LINE_CHARS = 16;
constexpr size_t MAX_LINES_WITH_TITLE = 5;
constexpr size_t MAX_LINES_NO_TITLE = 6;
}  // namespace

// Destructor ensures the HTTP server task is cleanly stopped.
HttpServer::~HttpServer() {
    stop();
}

// Configures and starts esp_http_server, then registers all REST endpoints.
esp_err_t HttpServer::start(const Config& cfg) {
    if (cfg.display == nullptr || cfg.wifi == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }

    display_ = cfg.display;
    wifi_ = cfg.wifi;
    auth_token_ = (cfg.auth_token != nullptr) ? cfg.auth_token : "";

    // Use default HTTP server settings with an 8 KB task stack (needed for
    // JSON parsing and Base64 decoding) and LRU purging for idle sockets.
    httpd_config_t httpd_cfg = HTTPD_DEFAULT_CONFIG();
    httpd_cfg.server_port = cfg.port;
    httpd_cfg.stack_size = 8192;
    httpd_cfg.max_uri_handlers = 8;
    httpd_cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&server_, &httpd_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }

    // Route table mapping URI + HTTP method to static handler functions.
    const httpd_uri_t routes[] = {
        {"/status", HTTP_GET, &HttpServer::handle_status, this},
        {"/clear", HTTP_POST, &HttpServer::handle_clear, this},
        {"/test", HTTP_POST, &HttpServer::handle_test, this},
        {"/text", HTTP_POST, &HttpServer::handle_text, this},
        {"/bitmap", HTTP_POST, &HttpServer::handle_bitmap, this},
    };

    for (const auto& route : routes) {
        err = httpd_register_uri_handler(server_, &route);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to register %s: %s", route.uri, esp_err_to_name(err));
            stop();
            return err;
        }
    }

    ESP_LOGI(TAG, "HTTP server listening on port %u (auth=%s)",
             cfg.port, auth_token_.empty() ? "disabled" : "bearer");
    return ESP_OK;
}

// Stops the HTTP server if it is currently running.
void HttpServer::stop() {
    if (server_ != nullptr) {
        httpd_stop(server_);
        server_ = nullptr;
    }
}

// Verifies the "Authorization: Bearer <token>" header if auth_token_ is set.
// Uses a constant-time XOR loop so token length/characters aren't leaked via timing.
bool HttpServer::check_auth(httpd_req_t* req) const {
    if (auth_token_.empty()) {
        return true;
    }

    const size_t hdr_len = httpd_req_get_hdr_value_len(req, "Authorization");
    if (hdr_len == 0 || hdr_len > 512) {
        return false;
    }

    std::string hdr_val(hdr_len + 1, '\0');
    if (httpd_req_get_hdr_value_str(req, "Authorization", hdr_val.data(), hdr_val.size()) != ESP_OK) {
        return false;
    }
    hdr_val.resize(hdr_len);

    const std::string expected = "Bearer " + auth_token_;
    if (hdr_val.size() != expected.size()) {
        return false;
    }

    uint8_t diff = 0;
    for (size_t i = 0; i < expected.size(); ++i) {
        diff |= static_cast<uint8_t>(hdr_val[i] ^ expected[i]);
    }
    return diff == 0;
}

// Reads the full HTTP request body into out_body, rejecting empty or oversized
// payloads and retrying on transient socket timeouts.
esp_err_t HttpServer::read_body(httpd_req_t* req, std::string& out_body, size_t max_len) const {
    if (req->content_len == 0 || req->content_len > max_len) {
        return ESP_ERR_INVALID_SIZE;
    }

    out_body.resize(req->content_len);
    size_t received = 0;
    while (received < req->content_len) {
        const int ret = httpd_req_recv(req, out_body.data() + received, req->content_len - received);
        if (ret <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return ESP_FAIL;
        }
        received += static_cast<size_t>(ret);
    }
    return ESP_OK;
}

// Sends an HTTP response with status line and "application/json" content type.
esp_err_t HttpServer::send_json(httpd_req_t* req, const char* status, const std::string& body) const {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, body.c_str(), static_cast<ssize_t>(body.size()));
}

// Formats and sends a JSON error response: {"ok":false,"error":"<message>"}.
esp_err_t HttpServer::send_error(httpd_req_t* req, const char* status, const char* message) const {
    cJSON* root = cJSON_CreateObject();
    if (root == nullptr) {
        httpd_resp_send_500(req);
        return ESP_ERR_NO_MEM;
    }
    cJSON_AddBoolToObject(root, "ok", false);
    cJSON_AddStringToObject(root, "error", message);
    char* printed = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (printed == nullptr) {
        httpd_resp_send_500(req);
        return ESP_ERR_NO_MEM;
    }
    std::string body(printed);
    cJSON_free(printed);
    return send_json(req, status, body);
}

// Strips non-printable characters (keeping ASCII 32..126) and caps at max_chars.
std::string HttpServer::sanitize_ascii_line(const char* input, size_t max_chars) {
    std::string out;
    if (input == nullptr) {
        return out;
    }
    out.reserve(max_chars);
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(input);
         *p != '\0' && out.size() < max_chars; ++p) {
        if (*p >= 32 && *p <= 126) {
            out.push_back(static_cast<char>(*p));
        }
    }
    return out;
}

// GET /status: Returns device metadata, current IP address, and Wi-Fi RSSI.
esp_err_t HttpServer::handle_status(httpd_req_t* req) {
    auto* self = static_cast<HttpServer*>(req->user_ctx);
    if (!self->check_auth(req)) {
        return self->send_error(req, "401 Unauthorized", "unauthorized");
    }

    cJSON* root = cJSON_CreateObject();
    if (root == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "name", "esp32-oled");
    cJSON_AddStringToObject(root, "platform", "esp-idf");
    cJSON_AddStringToObject(root, "machine", "esp32");
    cJSON_AddStringToObject(root, "ip", self->wifi_->get_ip().c_str());
    cJSON_AddNumberToObject(root, "rssi", self->wifi_->get_rssi());

    char* printed = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (printed == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    std::string body(printed);
    cJSON_free(printed);
    return self->send_json(req, "200 OK", body);
}

// POST /clear: Resets display inversion, clears all pixels, and updates OLED.
esp_err_t HttpServer::handle_clear(httpd_req_t* req) {
    auto* self = static_cast<HttpServer*>(req->user_ctx);
    if (!self->check_auth(req)) {
        return self->send_error(req, "401 Unauthorized", "unauthorized");
    }

    // Lock the display mutex while modifying and flushing the framebuffer.
    self->display_->lock();
    esp_err_t err = self->display_->set_invert(false);
    if (err == ESP_OK) {
        self->display_->clear();
        err = self->display_->show();
    }
    self->display_->unlock();

    if (err != ESP_OK) {
        return self->send_error(req, "500 Internal Server Error", "display_error");
    }

    return self->send_json(req, "200 OK", R"({"ok":true,"status":"cleared"})");
}

// POST /test: Draws a built-in test pattern on the OLED to verify display I2C.
esp_err_t HttpServer::handle_test(httpd_req_t* req) {
    auto* self = static_cast<HttpServer*>(req->user_ctx);
    if (!self->check_auth(req)) {
        return self->send_error(req, "401 Unauthorized", "unauthorized");
    }

    self->display_->lock();
    esp_err_t err = self->display_->set_invert(false);
    if (err == ESP_OK) {
        self->display_->clear();
        self->display_->draw_text(0, 16, "Hello, World!");
        self->display_->hline(0, 28, 128);
        self->display_->draw_text(0, 32, "SzaboMakes");
        err = self->display_->show();
    }
    self->display_->unlock();

    if (err != ESP_OK) {
        return self->send_error(req, "500 Internal Server Error", "display_error");
    }

    return self->send_json(req, "200 OK", R"({"ok":true,"status":"test_pattern_ok"})");
}

// POST /text: Parses JSON {"title"?, "lines"?, "invert"?} and renders text
// lines onto the OLED, echoing back the sanitized values.
esp_err_t HttpServer::handle_text(httpd_req_t* req) {
    auto* self = static_cast<HttpServer*>(req->user_ctx);
    if (!self->check_auth(req)) {
        return self->send_error(req, "401 Unauthorized", "unauthorized");
    }

    // Read and parse the JSON request body.
    std::string body;
    esp_err_t read_err = self->read_body(req, body, MAX_TEXT_BODY_LEN);
    if (read_err == ESP_ERR_INVALID_SIZE) {
        return self->send_error(req, "400 Bad Request", "invalid_body_size");
    }
    if (read_err != ESP_OK) {
        return self->send_error(req, "400 Bad Request", "body_read_failed");
    }

    cJSON* json = cJSON_Parse(body.c_str());
    if (json == nullptr || !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return self->send_error(req, "400 Bad Request", "invalid_json");
    }

    // Extract optional title; if present, fewer body lines fit underneath it.
    std::string title;
    cJSON* title_item = cJSON_GetObjectItemCaseSensitive(json, "title");
    if (cJSON_IsString(title_item) && title_item->valuestring != nullptr) {
        title = sanitize_ascii_line(title_item->valuestring, MAX_LINE_CHARS);
    }

    const bool has_title = !title.empty();
    const size_t max_lines = has_title ? MAX_LINES_WITH_TITLE : MAX_LINES_NO_TITLE;

    // Extract optional array of text lines, sanitized to 16 printable ASCII chars.
    std::vector<std::string> lines;
    cJSON* lines_item = cJSON_GetObjectItemCaseSensitive(json, "lines");
    if (lines_item != nullptr) {
        if (!cJSON_IsArray(lines_item)) {
            cJSON_Delete(json);
            return self->send_error(req, "400 Bad Request", "lines_must_be_array");
        }
        cJSON* elem = nullptr;
        cJSON_ArrayForEach(elem, lines_item) {
            if (lines.size() >= max_lines) {
                break;
            }
            if (cJSON_IsString(elem) && elem->valuestring != nullptr) {
                lines.push_back(sanitize_ascii_line(elem->valuestring, MAX_LINE_CHARS));
            }
        }
    }

    // Extract optional display inversion flag.
    bool invert = false;
    cJSON* invert_item = cJSON_GetObjectItemCaseSensitive(json, "invert");
    if (cJSON_IsBool(invert_item)) {
        invert = cJSON_IsTrue(invert_item);
    }
    cJSON_Delete(json);

    // Render the title (with divider line) and body lines under the display lock.
    self->display_->lock();
    esp_err_t err = self->display_->set_invert(invert);
    if (err == ESP_OK) {
        self->display_->clear();
        if (has_title) {
            self->display_->draw_text(0, 0, title);
            self->display_->hline(0, 10, SSD1306::WIDTH);
            for (size_t i = 0; i < lines.size(); ++i) {
                self->display_->draw_text(0, 14 + static_cast<int>(i) * 10, lines[i]);
            }
        } else {
            for (size_t i = 0; i < lines.size(); ++i) {
                self->display_->draw_text(0, 2 + static_cast<int>(i) * 10, lines[i]);
            }
        }
        err = self->display_->show();
    }
    self->display_->unlock();

    if (err != ESP_OK) {
        return self->send_error(req, "500 Internal Server Error", "display_error");
    }

    // Build and return a JSON summary of what was rendered.
    cJSON* resp = cJSON_CreateObject();
    if (resp == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddStringToObject(resp, "status", "shown");
    cJSON_AddStringToObject(resp, "title", title.c_str());
    cJSON* resp_lines = cJSON_AddArrayToObject(resp, "lines");
    for (const auto& line : lines) {
        cJSON_AddItemToArray(resp_lines, cJSON_CreateString(line.c_str()));
    }
    cJSON_AddBoolToObject(resp, "invert", invert);

    char* printed = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    if (printed == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    std::string resp_body(printed);
    cJSON_free(printed);
    return self->send_json(req, "200 OK", resp_body);
}

// POST /bitmap: Accepts JSON {"bitmap_b64": "...", "invert"?: bool}, decodes a
// Base64-encoded 1024-byte 128x64 MONO_HLSB image, and displays it on the OLED.
esp_err_t HttpServer::handle_bitmap(httpd_req_t* req) {
    auto* self = static_cast<HttpServer*>(req->user_ctx);
    if (!self->check_auth(req)) {
        return self->send_error(req, "401 Unauthorized", "unauthorized");
    }

    // Read and parse the JSON request body.
    std::string body;
    esp_err_t read_err = self->read_body(req, body, MAX_BITMAP_BODY_LEN);
    if (read_err == ESP_ERR_INVALID_SIZE) {
        return self->send_error(req, "400 Bad Request", "invalid_body_size");
    }
    if (read_err != ESP_OK) {
        return self->send_error(req, "400 Bad Request", "body_read_failed");
    }

    cJSON* json = cJSON_Parse(body.c_str());
    if (json == nullptr || !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return self->send_error(req, "400 Bad Request", "invalid_json");
    }

    cJSON* b64_item = cJSON_GetObjectItemCaseSensitive(json, "bitmap_b64");
    if (!cJSON_IsString(b64_item) || b64_item->valuestring == nullptr) {
        cJSON_Delete(json);
        return self->send_error(req, "400 Bad Request", "missing_bitmap_b64");
    }

    const char* b64_str = b64_item->valuestring;
    const size_t b64_len = std::strlen(b64_str);

    bool invert = false;
    cJSON* invert_item = cJSON_GetObjectItemCaseSensitive(json, "invert");
    if (cJSON_IsBool(invert_item)) {
        invert = cJSON_IsTrue(invert_item);
    }

    // First pass with a null output buffer queries the exact decoded byte length
    // and validates that the Base64 input is well-formed.
    size_t decoded_len = 0;
    int rc = mbedtls_base64_decode(
        nullptr, 0, &decoded_len,
        reinterpret_cast<const unsigned char*>(b64_str), b64_len);
    if (rc != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL && rc != 0) {
        cJSON_Delete(json);
        return self->send_error(req, "400 Bad Request", "invalid_base64");
    }

    if (decoded_len != SSD1306::BUFFER_SIZE) {
        cJSON_Delete(json);
        return self->send_error(req, "400 Bad Request", "bitmap_must_be_1024_bytes");
    }

    // Second pass decodes the 1024-byte bitmap directly into raw_bitmap.
    std::array<uint8_t, SSD1306::BUFFER_SIZE> raw_bitmap{};
    rc = mbedtls_base64_decode(
        raw_bitmap.data(), raw_bitmap.size(), &decoded_len,
        reinterpret_cast<const unsigned char*>(b64_str), b64_len);
    cJSON_Delete(json);

    if (rc != 0 || decoded_len != SSD1306::BUFFER_SIZE) {
        return self->send_error(req, "400 Bad Request", "base64_decode_failed");
    }

    // Lock display, convert MONO_HLSB into SSD1306 page format, and flush.
    self->display_->lock();
    esp_err_t err = self->display_->set_invert(invert);
    if (err == ESP_OK) {
        err = self->display_->load_mono_hlsb(raw_bitmap.data(), raw_bitmap.size());
    }
    if (err == ESP_OK) {
        err = self->display_->show();
    }
    self->display_->unlock();

    if (err != ESP_OK) {
        return self->send_error(req, "500 Internal Server Error", "display_error");
    }

    // Return confirmation JSON with byte count and inversion state.
    cJSON* resp = cJSON_CreateObject();
    if (resp == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddStringToObject(resp, "status", "bitmap_shown");
    cJSON_AddNumberToObject(resp, "bytes", static_cast<double>(SSD1306::BUFFER_SIZE));
    cJSON_AddBoolToObject(resp, "invert", invert);

    char* printed = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    if (printed == nullptr) {
        return self->send_error(req, "500 Internal Server Error", "oom");
    }
    std::string resp_body(printed);
    cJSON_free(printed);
    return self->send_json(req, "200 OK", resp_body);
}

}  // namespace esp32_oled
