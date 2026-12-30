// Entry point for the ESP32 OLED firmware.
// Initializes the SSD1306 OLED display, connects to Wi-Fi, starts the HTTP
// control server, and displays the device's IP address and listening port.

#include "esp_err.h"
#include "esp_log.h"
#include "http_server.hpp"
#include "secrets.hpp"
#include "ssd1306.hpp"
#include "wifi_manager.hpp"

namespace {
// Logging tag used by ESP_LOG* macros in this file.
constexpr const char* TAG = "esp32_oled_main";
// TCP port where the embedded HTTP server will listen for requests.
constexpr uint16_t HTTP_PORT = 8080;
}  // namespace

// ESP-IDF calls app_main() from the main FreeRTOS task once the RTOS and
// basic hardware startup are complete.
extern "C" void app_main(void) {
    // Declared static so these objects stay alive in memory after app_main()
    // returns, because background Wi-Fi events and HTTP handler tasks continue
    // to reference them.
    static esp32_oled::SSD1306 display;
    static esp32_oled::WifiManager wifi;
    static esp32_oled::HttpServer server;

    // Configure the I2C bus pins, clock speed (400 kHz fast mode), and OLED
    // 7-bit I2C address (0x3C is standard for 128x64 SSD1306 modules).
    esp32_oled::SSD1306::Config oled_cfg;
    oled_cfg.i2c_port = I2C_NUM_0;
    oled_cfg.sda_pin = GPIO_NUM_21;
    oled_cfg.scl_pin = GPIO_NUM_22;
    oled_cfg.scl_freq_hz = 400000;
    oled_cfg.i2c_addr = 0x3C;

    // Initialize the I2C bus and OLED controller; abort if hardware init fails.
    ESP_ERROR_CHECK(display.init(oled_cfg));

    // Lock the display mutex while drawing the boot splash screen so no other
    // task can modify the framebuffer mid-update.
    display.lock();
    display.clear();
    display.draw_text(0, 0, "ESP32 OLED");
    display.hline(0, 10, esp32_oled::SSD1306::WIDTH);
    display.draw_text(0, 18, "Connecting WiFi");
    display.show();
    display.unlock();

    // Initialize Wi-Fi in station mode and wait up to 15 seconds for an IP.
    // Credentials come from secrets.hpp.
    ESP_ERROR_CHECK(wifi.init_and_connect(
        esp32_oled::secrets::WIFI_SSID,
        esp32_oled::secrets::WIFI_PASSWORD,
        15000));

    // Configure and start the HTTP server, passing pointers to the shared
    // OLED display and Wi-Fi manager.
    esp32_oled::HttpServer::Config srv_cfg;
    srv_cfg.port = HTTP_PORT;
    srv_cfg.auth_token = esp32_oled::secrets::AUTH_TOKEN;
    srv_cfg.display = &display;
    srv_cfg.wifi = &wifi;

    ESP_ERROR_CHECK(server.start(srv_cfg));

    // Update the OLED with the ready status, assigned IP (or pending notice),
    // and HTTP port number.
    display.lock();
    display.clear();
    display.draw_text(0, 0, "ESP32 READY");
    display.hline(0, 10, esp32_oled::SSD1306::WIDTH);
    display.draw_text(0, 18, wifi.is_connected() ? wifi.get_ip() : "WiFi pending...");
    display.draw_text(0, 30, "Port: 8080");
    display.show();
    display.unlock();

    ESP_LOGI(TAG, "ESP32 OLED firmware initialized (IP=%s, port=%u)",
             wifi.get_ip().c_str(), HTTP_PORT);
}
