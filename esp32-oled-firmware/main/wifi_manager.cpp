// Implementation of WifiManager using ESP-IDF Wi-Fi, NVS, and FreeRTOS events.

#include "wifi_manager.hpp"

#include <cstring>

#include "esp_log.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

namespace esp32_oled {

namespace {
constexpr const char* TAG = "wifi_mgr";
// Bit 0 in the FreeRTOS event group is set when Wi-Fi obtains an IP address.
constexpr EventBits_t WIFI_CONNECTED_BIT = BIT0;
}  // namespace

// Destructor frees the FreeRTOS event group if it was created.
WifiManager::~WifiManager() {
    if (event_group_ != nullptr) {
        vEventGroupDelete(event_group_);
        event_group_ = nullptr;
    }
}

// Initializes flash storage, networking, and Wi-Fi station mode, then waits
// up to timeout_ms for a DHCP IP address.
esp_err_t WifiManager::init_and_connect(const char* ssid, const char* password, uint32_t timeout_ms) {
    // Non-Volatile Storage (NVS) is required by the ESP-IDF Wi-Fi driver to
    // store calibration and configuration data. Erase and re-init if full/old.
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
        return err;
    }

    // Create the FreeRTOS event group used to wait for WIFI_CONNECTED_BIT.
    event_group_ = xEventGroupCreate();
    if (event_group_ == nullptr) {
        return ESP_ERR_NO_MEM;
    }

    // Initialize the underlying lwIP TCP/IP stack and default system event loop.
    err = esp_netif_init();
    if (err != ESP_OK) {
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    // Create the default Wi-Fi station network interface and initialize Wi-Fi.
    sta_netif_ = esp_netif_create_default_wifi_sta();
    if (sta_netif_ == nullptr) {
        return ESP_FAIL;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        return err;
    }

    // Register callbacks for Wi-Fi state changes and IPv4 address assignment.
    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &WifiManager::event_handler, this, nullptr);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &WifiManager::event_handler, this, nullptr);
    if (err != ESP_OK) {
        return err;
    }

    // Populate SSID, password, and security settings for station mode.
    wifi_config_t wifi_cfg = {};
    if (ssid != nullptr) {
        std::strncpy(reinterpret_cast<char*>(wifi_cfg.sta.ssid), ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    }
    if (password != nullptr) {
        std::strncpy(reinterpret_cast<char*>(wifi_cfg.sta.password), password, sizeof(wifi_cfg.sta.password) - 1);
    }
    wifi_cfg.sta.threshold.authmode = (password != nullptr && password[0] != '\0') ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wifi_cfg.sta.pmf_cfg.capable = true;
    wifi_cfg.sta.pmf_cfg.required = false;

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
    if (err != ESP_OK) {
        return err;
    }

    // Start the Wi-Fi driver; this triggers WIFI_EVENT_STA_START in on_event().
    err = esp_wifi_start();
    if (err != ESP_OK) {
        return err;
    }

    ESP_LOGI(TAG, "Connecting to SSID '%s'...", ssid != nullptr ? ssid : "");

    // Block until WIFI_CONNECTED_BIT is set or timeout_ms elapses. If it times
    // out, return ESP_OK anyway so the rest of the firmware can start while
    // Wi-Fi keeps retrying in the background.
    const TickType_t wait_ticks = (timeout_ms == 0) ? 0 : pdMS_TO_TICKS(timeout_ms);
    EventBits_t bits = xEventGroupWaitBits(event_group_, WIFI_CONNECTED_BIT, pdFALSE, pdTRUE, wait_ticks);
    if ((bits & WIFI_CONNECTED_BIT) != 0) {
        ESP_LOGI(TAG, "WiFi connected, IP=%s", ip_str_);
    } else {
        ESP_LOGW(TAG, "WiFi not yet connected after %lu ms; continuing in background",
                 static_cast<unsigned long>(timeout_ms));
    }
    return ESP_OK;
}

// Returns true if the ESP32 currently has a Wi-Fi connection and IP address.
bool WifiManager::is_connected() const {
    return connected_;
}

// Returns the current IPv4 address as a string (or "0.0.0.0" if disconnected).
std::string WifiManager::get_ip() const {
    return std::string(ip_str_);
}

// Queries the current Wi-Fi signal strength (RSSI in dBm), or 0 if offline.
int WifiManager::get_rssi() const {
    if (!connected_) {
        return 0;
    }
    wifi_ap_record_t ap_info = {};
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        return static_cast<int>(ap_info.rssi);
    }
    return 0;
}

// Static trampoline invoked by the ESP-IDF event loop task; routes to `this`.
void WifiManager::event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    auto* self = static_cast<WifiManager*>(arg);
    if (self != nullptr) {
        self->on_event(event_base, event_id, event_data);
    }
}

// Handles Wi-Fi connection lifecycle events on the ESP-IDF event loop task.
void WifiManager::on_event(esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            // Wi-Fi driver is ready; initiate the first connection attempt.
            esp_wifi_connect();
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            // Lost connection: clear IP/connected state and trigger reconnect.
            connected_ = false;
            std::strncpy(ip_str_, "0.0.0.0", sizeof(ip_str_));
            xEventGroupClearBits(event_group_, WIFI_CONNECTED_BIT);
            ESP_LOGW(TAG, "WiFi disconnected, reconnecting...");
            esp_wifi_connect();
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        // DHCP succeeded: cache the IPv4 string and wake init_and_connect().
        const auto* event = static_cast<const ip_event_got_ip_t*>(event_data);
        esp_ip4addr_ntoa(&event->ip_info.ip, ip_str_, sizeof(ip_str_));
        connected_ = true;
        xEventGroupSetBits(event_group_, WIFI_CONNECTED_BIT);
        ESP_LOGI(TAG, "Got IP: %s", ip_str_);
    }
}

}  // namespace esp32_oled
