// Driver for a 128x64 monochrome SSD1306 OLED display over I2C.
// Maintains an in-memory 1024-byte framebuffer and uses a FreeRTOS mutex so
// multiple tasks (e.g., app_main and HTTP handlers) can safely draw to it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace esp32_oled {

class SSD1306 {
public:
    // Physical resolution and SSD1306 memory layout constants.
    // The 64-pixel height is divided into 8 horizontal "pages", each 8 pixels
    // tall, so 128 columns * 8 pages = 1024 bytes total.
    static constexpr uint16_t WIDTH = 128;
    static constexpr uint16_t HEIGHT = 64;
    static constexpr uint8_t PAGES = HEIGHT / 8;
    static constexpr size_t BUFFER_SIZE = (WIDTH * HEIGHT) / 8;  // 1024 bytes

    // Hardware configuration passed to init() to set up the I2C bus/device.
    struct Config {
        i2c_port_num_t i2c_port = I2C_NUM_0;
        gpio_num_t sda_pin = GPIO_NUM_21;
        gpio_num_t scl_pin = GPIO_NUM_22;
        uint32_t scl_freq_hz = 400000;
        uint8_t i2c_addr = 0x3C;
    };

    SSD1306() = default;
    ~SSD1306();

    // Disable copying so hardware handles and the FreeRTOS mutex are never
    // duplicated or double-freed.
    SSD1306(const SSD1306&) = delete;
    SSD1306& operator=(const SSD1306&) = delete;

    // Initializes the FreeRTOS mutex, I2C master bus, OLED device handle, and
    // sends the SSD1306 startup command sequence.
    esp_err_t init(const Config& cfg);

    // In-memory drawing primitives (call show() afterward to push to screen).
    void clear();
    void fill(bool on);
    void set_pixel(int x, int y, bool on = true);
    void hline(int x, int y, int width, bool on = true);
    void draw_char(int x, int y, char c, bool on = true);
    void draw_text(int x, int y, const std::string& text, bool on = true);

    // Converts 128x64 MONO_HLSB (row-major, MSB-first, 1024 bytes) into
    // the internal SSD1306 page buffer.
    esp_err_t load_mono_hlsb(const uint8_t* data, size_t len);

    // Hardware display control: invert colors (white-on-black vs black-on-white)
    // and flush the local framebuffer to the OLED over I2C.
    esp_err_t set_invert(bool invert);
    esp_err_t show();

    // Thread-safe lock/unlock around display operations using a FreeRTOS mutex.
    void lock();
    void unlock();

private:
    // Low-level I2C helpers for sending one or more SSD1306 control commands.
    esp_err_t send_cmd(uint8_t cmd);
    esp_err_t send_cmds(const uint8_t* cmds, size_t len);

    i2c_master_bus_handle_t bus_handle_ = nullptr;  // ESP-IDF I2C bus handle
    i2c_master_dev_handle_t dev_handle_ = nullptr;  // ESP-IDF I2C OLED device handle
    SemaphoreHandle_t mutex_ = nullptr;             // FreeRTOS mutex protecting buffer_ & I2C
    std::array<uint8_t, BUFFER_SIZE> buffer_{};     // Local 1024-byte pixel framebuffer
    bool initialized_ = false;                      // True after init() succeeds
};

}  // namespace esp32_oled
