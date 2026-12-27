#pragma once

// Verified camera & LED pinout for the Seeed Studio XIAO ESP32S3 Sense.
// Note: These GPIO numbers match the physical wiring on the camera expansion
// board that snaps onto the XIAO ESP32S3—do not change them unless you use
// a different board.
namespace xiao_pins {
    // Power-down and reset pins are not wired to GPIOs on this board (-1 = unused)
    constexpr int PWDN  = -1;
    constexpr int RESET = -1;

    // Clock and I2C (SCCB) pins used to configure the camera sensor (e.g. resolution)
    constexpr int XCLK  = 10;  // Master clock sent from ESP32-S3 to the camera
    constexpr int SIOD  = 40;  // I2C data line (SDA)
    constexpr int SIOC  = 39;  // I2C clock line (SCL)

    // 8-bit parallel data bus (DVP) that carries pixel bytes from the camera
    constexpr int Y9    = 48;  // D7 (most significant bit)
    constexpr int Y8    = 11;  // D6
    constexpr int Y7    = 12;  // D5
    constexpr int Y6    = 14;  // D4
    constexpr int Y5    = 16;  // D3
    constexpr int Y4    = 18;  // D2
    constexpr int Y3    = 17;  // D1
    constexpr int Y2    = 15;  // D0 (least significant bit)

    // Frame and line sync signals so the ESP32 knows when a new image starts/ends
    constexpr int VSYNC = 38;  // Vertical sync (start of a new frame)
    constexpr int HREF  = 47;  // Horizontal reference (active row of pixels)
    constexpr int PCLK  = 13;  // Pixel clock (pulses once per byte on Y2..Y9)

    // Onboard user LED on the XIAO ESP32S3 (active LOW: 0 turns it ON, 1 turns it OFF)
    constexpr int LED_USER = 21;
}
