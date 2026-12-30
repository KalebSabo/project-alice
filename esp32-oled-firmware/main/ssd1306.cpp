// Implementation of the SSD1306 128x64 I2C OLED driver.

#include "ssd1306.hpp"

#include <algorithm>
#include <cstring>

#include "esp_log.h"
#include "font8x8.hpp"

namespace esp32_oled {

namespace {
constexpr const char* TAG = "ssd1306";
// Maximum time (in milliseconds) to wait for an I2C transfer before failing.
constexpr int I2C_TIMEOUT_MS = 1000;
}  // namespace

// Destructor releases the I2C device, I2C bus, and FreeRTOS mutex if created.
SSD1306::~SSD1306() {
    if (dev_handle_ != nullptr) {
        i2c_master_bus_rm_device(dev_handle_);
        dev_handle_ = nullptr;
    }
    if (bus_handle_ != nullptr) {
        i2c_del_master_bus(bus_handle_);
        bus_handle_ = nullptr;
    }
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

// Sets up thread synchronization, configures the ESP32 I2C master bus, adds
// the SSD1306 device, and sends the display's hardware initialization commands.
esp_err_t SSD1306::init(const Config& cfg) {
    // Create a FreeRTOS mutex once so multiple tasks can safely share the OLED.
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
        if (mutex_ == nullptr) {
            return ESP_ERR_NO_MEM;
        }
    }

    // Configure the ESP32 I2C master bus with internal pull-up resistors enabled.
    i2c_master_bus_config_t bus_cfg = {};
    bus_cfg.i2c_port = cfg.i2c_port;
    bus_cfg.sda_io_num = cfg.sda_pin;
    bus_cfg.scl_io_num = cfg.scl_pin;
    bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_cfg.glitch_ignore_cnt = 7;
    bus_cfg.flags.enable_internal_pullup = true;

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus_handle_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus failed: %s", esp_err_to_name(err));
        return err;
    }

    // Register the SSD1306 display as a 7-bit I2C slave device on the bus.
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = cfg.i2c_addr;
    dev_cfg.scl_speed_hz = cfg.scl_freq_hz;

    err = i2c_master_bus_add_device(bus_handle_, &dev_cfg, &dev_handle_);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_master_bus_add_device failed: %s", esp_err_to_name(err));
        return err;
    }

    // Standard SSD1306 128x64 initialization sequence
    static constexpr uint8_t INIT_CMDS[] = {
        0xAE,        // Display OFF
        0xD5, 0x80,  // Set display clock divide ratio / oscillator freq
        0xA8, 0x3F,  // Set multiplex ratio (64 - 1)
        0xD3, 0x00,  // Set display offset = 0
        0x40,        // Set display start line = 0
        0x8D, 0x14,  // Enable charge pump
        0x20, 0x00,  // Memory addressing mode: Horizontal
        0xA1,        // Segment re-map: col 127 mapped to SEG0
        0xC8,        // COM output scan direction: remapped (COM63 -> COM0)
        0xDA, 0x12,  // Set COM pins hardware configuration (128x64)
        0x81, 0xCF,  // Set contrast control
        0xD9, 0xF1,  // Set pre-charge period
        0xDB, 0x40,  // Set VCOMH deselect level
        0xA4,        // Entire display ON (resume to RAM content)
        0xA6,        // Normal display (not inverted)
        0x2E,        // Deactivate scroll
        0xAF         // Display ON
    };

    err = send_cmds(INIT_CMDS, sizeof(INIT_CMDS));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SSD1306 init sequence failed: %s", esp_err_to_name(err));
        return err;
    }

    // Mark ready, clear the local buffer, and push a blank frame to the screen.
    initialized_ = true;
    clear();
    err = show();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "SSD1306 initialized (SDA=%d, SCL=%d, addr=0x%02X, freq=%lu)",
                 static_cast<int>(cfg.sda_pin), static_cast<int>(cfg.scl_pin),
                 cfg.i2c_addr, static_cast<unsigned long>(cfg.scl_freq_hz));
    }
    return err;
}

// Acquires the FreeRTOS mutex, waiting indefinitely until the display is free.
void SSD1306::lock() {
    if (mutex_ != nullptr) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
    }
}

// Releases the FreeRTOS mutex so other tasks can access the display.
void SSD1306::unlock() {
    if (mutex_ != nullptr) {
        xSemaphoreGive(mutex_);
    }
}

// Clears all pixels in the local framebuffer (sets every byte to 0x00 = off).
void SSD1306::clear() {
    buffer_.fill(0x00);
}

// Sets all pixels in the local framebuffer either ON (0xFF) or OFF (0x00).
void SSD1306::fill(bool on) {
    buffer_.fill(on ? 0xFF : 0x00);
}

// Sets or clears a single pixel at (x, y) in the local framebuffer.
// SSD1306 stores pixels in 8-pixel-tall vertical bytes ("pages"):
// page = y / 8, bit within that byte = y % 8.
void SSD1306::set_pixel(int x, int y, bool on) {
    if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) {
        return;
    }
    const size_t idx = static_cast<size_t>((y >> 3) * WIDTH + x);
    const uint8_t mask = static_cast<uint8_t>(1U << (y & 7));
    if (on) {
        buffer_[idx] |= mask;
    } else {
        buffer_[idx] &= static_cast<uint8_t>(~mask);
    }
}

// Draws a horizontal line starting at (x, y) for `width` pixels, clipped to
// the screen edges.
void SSD1306::hline(int x, int y, int width, bool on) {
    if (y < 0 || y >= HEIGHT || width <= 0) {
        return;
    }
    const int x_start = std::max(0, x);
    const int x_end = std::min(static_cast<int>(WIDTH), x + width);
    for (int cx = x_start; cx < x_end; ++cx) {
        set_pixel(cx, y, on);
    }
}

// Renders a single 8x8 ASCII character from FONT8X8_BASIC at top-left (x, y).
// Characters outside printable ASCII (32..126) are replaced with a space.
void SSD1306::draw_char(int x, int y, char c, bool on) {
    if (c < font::FIRST_CHAR || c > font::LAST_CHAR) {
        c = ' ';
    }
    const uint8_t* glyph = font::FONT8X8_BASIC[c - font::FIRST_CHAR];
    for (int row = 0; row < font::CHAR_HEIGHT; ++row) {
        const uint8_t row_bits = glyph[row];
        for (int col = 0; col < font::CHAR_WIDTH; ++col) {
            if ((row_bits >> col) & 0x01U) {
                set_pixel(x + col, y + row, on);
            }
        }
    }
}

// Draws a string left-to-right starting at (x, y), stopping before any
// character would overflow past the right edge of the 128-pixel display.
void SSD1306::draw_text(int x, int y, const std::string& text, bool on) {
    int cursor_x = x;
    for (char c : text) {
        if (cursor_x + font::CHAR_WIDTH > WIDTH) {
            break;
        }
        draw_char(cursor_x, y, c, on);
        cursor_x += font::CHAR_WIDTH;
    }
}

// Loads a raw 1024-byte 128x64 monochrome image in MONO_HLSB format into the
// SSD1306 page-oriented framebuffer.
esp_err_t SSD1306::load_mono_hlsb(const uint8_t* data, size_t len) {
    if (data == nullptr || len != BUFFER_SIZE) {
        return ESP_ERR_INVALID_ARG;
    }

    clear();
    // MONO_HLSB: 128x64, row-major, 16 bytes per row, MSB-first within each byte.
    // SSD1306 page buffer: 8 pages of 128 columns, LSB is top pixel of the 8-pixel column.
    constexpr int BYTES_PER_ROW = WIDTH / 8;  // 16
    for (int y = 0; y < HEIGHT; ++y) {
        const uint8_t* row_ptr = data + (y * BYTES_PER_ROW);
        const int page_offset = (y >> 3) * WIDTH;
        const uint8_t page_bit = static_cast<uint8_t>(1U << (y & 7));
        for (int byte_col = 0; byte_col < BYTES_PER_ROW; ++byte_col) {
            const uint8_t b = row_ptr[byte_col];
            if (b == 0) {
                continue;
            }
            const int base_x = byte_col * 8;
            for (int bit = 0; bit < 8; ++bit) {
                if ((b & (0x80U >> bit)) != 0) {
                    buffer_[static_cast<size_t>(page_offset + base_x + bit)] |= page_bit;
                }
            }
        }
    }
    return ESP_OK;
}

// Sends a hardware command to invert (0xA7) or normalize (0xA6) display colors.
esp_err_t SSD1306::set_invert(bool invert) {
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }
    return send_cmd(invert ? 0xA7 : 0xA6);
}

// Transfers the entire 1024-byte local framebuffer to the SSD1306 over I2C.
esp_err_t SSD1306::show() {
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }

    // Reset the SSD1306 internal write cursor to cover the full 128x64 area.
    static constexpr uint8_t ADDR_WINDOW[] = {
        0x21, 0x00, 0x7F,  // Column address: 0..127
        0x22, 0x00, 0x07   // Page address: 0..7
    };
    esp_err_t err = send_cmds(ADDR_WINDOW, sizeof(ADDR_WINDOW));
    if (err != ESP_OK) {
        return err;
    }

    // Send 0x40 (data control byte) followed by 1024-byte framebuffer
    std::array<uint8_t, BUFFER_SIZE + 1> tx_buf{};
    tx_buf[0] = 0x40;
    std::memcpy(tx_buf.data() + 1, buffer_.data(), BUFFER_SIZE);

    return i2c_master_transmit(dev_handle_, tx_buf.data(), tx_buf.size(), I2C_TIMEOUT_MS);
}

// Sends a single SSD1306 command byte prefixed with the 0x00 command control byte.
esp_err_t SSD1306::send_cmd(uint8_t cmd) {
    const uint8_t pkt[2] = {0x00, cmd};
    return i2c_master_transmit(dev_handle_, pkt, sizeof(pkt), I2C_TIMEOUT_MS);
}

// Sends a sequence of SSD1306 command bytes one by one.
esp_err_t SSD1306::send_cmds(const uint8_t* cmds, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        esp_err_t err = send_cmd(cmds[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

}  // namespace esp32_oled
