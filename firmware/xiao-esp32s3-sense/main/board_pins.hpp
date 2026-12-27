#pragma once

// Verified camera & LED pinout for Seeed Studio XIAO ESP32S3 Sense
namespace xiao_pins {
    constexpr int PWDN  = -1;
    constexpr int RESET = -1;
    constexpr int XCLK  = 10;
    constexpr int SIOD  = 40;
    constexpr int SIOC  = 39;

    constexpr int Y9    = 48;
    constexpr int Y8    = 11;
    constexpr int Y7    = 12;
    constexpr int Y6    = 14;
    constexpr int Y5    = 16;
    constexpr int Y4    = 18;
    constexpr int Y3    = 17;
    constexpr int Y2    = 15;

    constexpr int VSYNC = 38;
    constexpr int HREF  = 47;
    constexpr int PCLK  = 13;

    // Onboard user LED (active LOW on XIAO ESP32S3)
    constexpr int LED_USER = 21;
}
