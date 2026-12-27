// Standard C/C++ libraries for string formatting and memory operations
#include <cstdio>
#include <cstring>
#include <string>

// ESP-IDF hardware, networking, and FreeRTOS libraries
#include "driver/gpio.h"        // Control digital pins (used for the status LED)
#include "esp_camera.h"         // Espressif camera driver (captures JPEG frames)
#include "esp_event.h"          // System event loop (notifies us when Wi-Fi connects)
#include "esp_http_server.h"    // Built-in lightweight web server
#include "esp_log.h"            // Serial logging macros (ESP_LOGI, ESP_LOGE, etc.)
#include "esp_netif.h"          // Network interface / IP address management
#include "esp_psram.h"          // External PSRAM info (stores large camera frames)
#include "esp_timer.h"          // High-resolution timers
#include "esp_wifi.h"           // Wi-Fi radio driver
#include "freertos/FreeRTOS.h"  // Real-time OS running on the ESP32-S3
#include "freertos/event_groups.h"
#include "freertos/semphr.h"    // Mutexes to prevent two requests using the camera at once
#include "freertos/task.h"
#include "nvs_flash.h"          // Non-volatile flash storage (required by Wi-Fi)

#include "board_pins.hpp"

// Load Wi-Fi SSID/password and API token from main/secrets.hpp (which is gitignored)
#if __has_include("secrets.hpp")
#include "secrets.hpp"
#else
#error "Missing main/secrets.hpp — copy main/secrets.hpp.example to main/secrets.hpp and configure credentials."
#endif

// Tag prefix shown in serial monitor logs
static const char *TAG = "alice_xiao_cam";

// Event group lets tasks wait for or check Wi-Fi connection status
static EventGroupHandle_t s_wifi_event_group = nullptr;
static constexpr EventBits_t WIFI_CONNECTED_BIT = BIT0;

// Mutex ensures only one HTTP request captures from the camera at a time
static SemaphoreHandle_t s_cam_mutex = nullptr;

// Handle for the Wi-Fi station network interface (used to read our IP address)
static esp_netif_t *s_sta_netif = nullptr;

// Helper to turn the onboard LED on or off.
// "Active-low" means 0V (LOW) lights the LED and 3.3V (HIGH) turns it off.
static void set_user_led(bool on) {
    gpio_set_level(static_cast<gpio_num_t>(xiao_pins::LED_USER), on ? 0 : 1);
}

// Configure the LED GPIO pin as a digital output and start with it turned off.
static void init_led() {
    gpio_config_t io_conf{};
    io_conf.pin_bit_mask = 1ULL << xiao_pins::LED_USER;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io_conf);
    set_user_led(false);
}

// Compare two strings in "constant time" (always checks every character).
// This prevents timing attacks that could guess the Bearer token byte-by-byte.
static bool ct_equal(const char *a, const char *b) {
    size_t la = strlen(a);
    size_t lb = strlen(b);
    if (la != lb) {
        return false;
    }
    volatile unsigned char diff = 0;
    for (size_t i = 0; i < la; ++i) {
        diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    }
    return diff == 0;
}

// Check that every incoming HTTP request has the header:
//   Authorization: Bearer <ALICE_CAM_BEARER_TOKEN>
// If missing or wrong, immediately reply with HTTP 401 Unauthorized.
static bool check_bearer_auth(httpd_req_t *req) {
    const size_t expected_len = strlen("Bearer ") + strlen(ALICE_CAM_BEARER_TOKEN);
    char buf[256];
    if (expected_len >= sizeof(buf)) {
        return false;
    }
    size_t hdr_len = httpd_req_get_hdr_value_len(req, "Authorization");
    if (hdr_len == 0 || hdr_len >= sizeof(buf)) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Unauthorized\"}");
        return false;
    }
    if (httpd_req_get_hdr_value_str(req, "Authorization", buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Unauthorized\"}");
        return false;
    }
    char expected[256];
    snprintf(expected, sizeof(expected), "Bearer %s", ALICE_CAM_BEARER_TOKEN);
    if (!ct_equal(buf, expected)) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Unauthorized\"}");
        return false;
    }
    return true;
}

// Initialize the OV2640/OV3660 camera sensor using the XIAO ESP32S3 Sense pins.
// Frame buffers are stored in external 8MB PSRAM so we don't run out of internal RAM.
static esp_err_t init_camera() {
    camera_config_t config{};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = xiao_pins::Y2;
    config.pin_d1 = xiao_pins::Y3;
    config.pin_d2 = xiao_pins::Y4;
    config.pin_d3 = xiao_pins::Y5;
    config.pin_d4 = xiao_pins::Y6;
    config.pin_d5 = xiao_pins::Y7;
    config.pin_d6 = xiao_pins::Y8;
    config.pin_d7 = xiao_pins::Y9;
    config.pin_xclk = xiao_pins::XCLK;
    config.pin_pclk = xiao_pins::PCLK;
    config.pin_vsync = xiao_pins::VSYNC;
    config.pin_href = xiao_pins::HREF;
    config.pin_sccb_sda = xiao_pins::SIOD;
    config.pin_sccb_scl = xiao_pins::SIOC;
    config.pin_pwdn = xiao_pins::PWDN;
    config.pin_reset = xiao_pins::RESET;

    config.xclk_freq_hz = 20000000;            // 20 MHz camera clock
    config.pixel_format = PIXFORMAT_JPEG;      // Hardware JPEG compression
    config.frame_size = FRAMESIZE_SVGA;        // 800x600 default resolution
    config.jpeg_quality = 12;                  // 0-63 (lower = higher quality, larger file)
    config.fb_count = 2;                       // Double-buffering in PSRAM
    config.fb_location = CAMERA_FB_IN_PSRAM;   // Keep large JPEG buffers in PSRAM
    config.grab_mode = CAMERA_GRAB_LATEST;     // Always return the newest frame, not a stale buffered one

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Camera init failed: 0x%x", err);
        return err;
    }

    sensor_t *s = esp_camera_sensor_get();
    if (s != nullptr) {
        ESP_LOGI(TAG, "Camera sensor PID: 0x%04x", s->id.PID);
    }
    return ESP_OK;
}

// Callback triggered automatically by ESP-IDF whenever Wi-Fi state changes
// (started, disconnected, or received an IP address from the router/hotspot).
static void wifi_event_handler(void *, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        ESP_LOGW(TAG, "Wi-Fi disconnected, reconnecting...");
        esp_wifi_connect();  // Automatically try reconnecting if signal drops
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        auto *event = static_cast<ip_event_got_ip_t *>(event_data);
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

// Start Wi-Fi in Station (STA) mode so the board joins the backpack/hotspot Wi-Fi.
static void init_wifi() {
    s_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, nullptr, nullptr));

    wifi_config_t wifi_config{};
    std::strncpy(reinterpret_cast<char *>(wifi_config.sta.ssid), ALICE_WIFI_SSID, sizeof(wifi_config.sta.ssid) - 1);
    std::strncpy(reinterpret_cast<char *>(wifi_config.sta.password), ALICE_WIFI_PASSWORD, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Light modem sleep saves battery between snapshots while staying reachable
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
}

// GET /health — Returns JSON diagnostics (IP, Wi-Fi signal strength RSSI, free RAM/PSRAM).
static esp_err_t health_handler(httpd_req_t *req) {
    if (!check_bearer_auth(req)) {
        return ESP_OK;
    }

    wifi_ap_record_t ap_info{};
    int rssi = 0;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        rssi = ap_info.rssi;
    }

    esp_netif_ip_info_t ip_info{};
    char ip_str[32] = "0.0.0.0";
    if (s_sta_netif && esp_netif_get_ip_info(s_sta_netif, &ip_info) == ESP_OK) {
        snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));
    }

    char resp[256];
    snprintf(
        resp,
        sizeof(resp),
        "{\"ok\":true,\"board\":\"xiao-esp32s3-sense\",\"ip\":\"%s\",\"rssi\":%d,\"free_heap\":%lu,\"psram_free\":%lu}",
        ip_str,
        rssi,
        static_cast<unsigned long>(esp_get_free_heap_size()),
        static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM))
    );
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, resp);
}

// Read optional "?size=..." query parameter to pick JPEG resolution (defaults to SVGA 800x600).
static framesize_t parse_framesize(httpd_req_t *req) {
    char query[128] = {};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[32] = {};
        if (httpd_query_key_value(query, "size", val, sizeof(val)) == ESP_OK) {
            if (std::strcmp(val, "vga") == 0) return FRAMESIZE_VGA;     // 640x480
            if (std::strcmp(val, "svga") == 0) return FRAMESIZE_SVGA;   // 800x600
            if (std::strcmp(val, "xga") == 0) return FRAMESIZE_XGA;     // 1024x768
            if (std::strcmp(val, "hd") == 0) return FRAMESIZE_HD;       // 1280x720
            if (std::strcmp(val, "uxga") == 0) return FRAMESIZE_UXGA;   // 1600x1200
        }
    }
    return FRAMESIZE_SVGA;
}

// GET /capture — Takes a single JPEG snapshot and sends it back as image/jpeg.
static esp_err_t capture_handler(httpd_req_t *req) {
    if (!check_bearer_auth(req)) {
        return ESP_OK;
    }

    // Lock the camera mutex so two simultaneous requests don't collide
    if (xSemaphoreTake(s_cam_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Camera busy\"}");
    }

    framesize_t target_size = parse_framesize(req);
    sensor_t *s = esp_camera_sensor_get();
    if (s != nullptr && s->status.framesize != target_size) {
        s->set_framesize(s, target_size);
        vTaskDelay(pdMS_TO_TICKS(80));  // Brief pause so sensor adjusts to new resolution
    }

    // Flash the user LED while grabbing the frame
    set_user_led(true);
    camera_fb_t *fb = esp_camera_fb_get();
    set_user_led(false);

    if (fb == nullptr) {
        xSemaphoreGive(s_cam_mutex);
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Camera capture failed\"}");
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
    esp_err_t res = httpd_resp_send(req, reinterpret_cast<const char *>(fb->buf), fb->len);

    // Always return the frame buffer to the camera driver to avoid leaking PSRAM!
    esp_camera_fb_return(fb);
    xSemaphoreGive(s_cam_mutex);
    return res;
}

// POST /led?state=on|off|blink — Lets ALICE blink the wearable LED as a visual indicator.
static esp_err_t led_handler(httpd_req_t *req) {
    if (!check_bearer_auth(req)) {
        return ESP_OK;
    }

    char query[64] = {};
    char state[16] = "blink";
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "state", state, sizeof(state));
    }

    if (std::strcmp(state, "on") == 0) {
        set_user_led(true);
    } else if (std::strcmp(state, "off") == 0) {
        set_user_led(false);
    } else {
        set_user_led(true);
        vTaskDelay(pdMS_TO_TICKS(150));
        set_user_led(false);
    }

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

// Configure and start the HTTP server with our 3 routes (/health, /capture, /led).
static httpd_handle_t start_webserver() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.ctrl_port = 32768;
    config.stack_size = 8192;  // Give handler task enough stack for JPEG/header parsing

    httpd_handle_t server = nullptr;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return nullptr;
    }

    const httpd_uri_t health_uri = {
        .uri = "/health",
        .method = HTTP_GET,
        .handler = health_handler,
        .user_ctx = nullptr,
    };
    const httpd_uri_t capture_uri = {
        .uri = "/capture",
        .method = HTTP_GET,
        .handler = capture_handler,
        .user_ctx = nullptr,
    };
    const httpd_uri_t led_uri = {
        .uri = "/led",
        .method = HTTP_POST,
        .handler = led_handler,
        .user_ctx = nullptr,
    };

    httpd_register_uri_handler(server, &health_uri);
    httpd_register_uri_handler(server, &capture_uri);
    httpd_register_uri_handler(server, &led_uri);
    ESP_LOGI(TAG, "HTTP server started on port %d", config.server_port);
    return server;
}

// Main entrypoint called by FreeRTOS after the chip boots.
extern "C" void app_main(void) {
    // 1. Initialize flash storage (needed by the Wi-Fi driver)
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    // 2. Set up the LED and camera mutex
    init_led();
    s_cam_mutex = xSemaphoreCreateMutex();

    // 3. Initialize the camera sensor
    if (init_camera() != ESP_OK) {
        ESP_LOGE(TAG, "Camera initialization failed; check expansion board seating.");
    }

    // 4. Connect to Wi-Fi and start the HTTP API server
    init_wifi();
    start_webserver();

    // 5. Blink twice so you can visually see the board finished booting
    for (int i = 0; i < 2; ++i) {
        set_user_led(true);
        vTaskDelay(pdMS_TO_TICKS(100));
        set_user_led(false);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
