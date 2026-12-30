// Manages ESP32 Wi-Fi station mode: connecting to an access point, tracking
// the assigned IPv4 address, and automatically reconnecting on disconnect.
#pragma once

#include <cstdint>
#include <string>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace esp32_oled {

class WifiManager {
public:
    WifiManager() = default;
    ~WifiManager();

    // Disable copying because this class owns an ESP-IDF netif pointer and
    // a FreeRTOS event group handle.
    WifiManager(const WifiManager&) = delete;
    WifiManager& operator=(const WifiManager&) = delete;

    // Initializes NVS, TCP/IP stack, and Wi-Fi station mode, then waits up to
    // timeout_ms for an IP address before returning.
    esp_err_t init_and_connect(const char* ssid, const char* password, uint32_t timeout_ms = 15000);

    // Status helpers queried by main.cpp and HTTP endpoints.
    bool is_connected() const;
    std::string get_ip() const;
    int get_rssi() const;

private:
    // Static C-compatible callback registered with the ESP-IDF event loop;
    // forwards events to the instance method on_event().
    static void event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
    void on_event(esp_event_base_t event_base, int32_t event_id, void* event_data);

    esp_netif_t* sta_netif_ = nullptr;          // Default Wi-Fi station network interface
    EventGroupHandle_t event_group_ = nullptr;  // FreeRTOS event group signaling IP ready
    char ip_str_[16] = "0.0.0.0";               // Cached IPv4 address string
    bool connected_ = false;                    // True while station has an IP address
};

}  // namespace esp32_oled
