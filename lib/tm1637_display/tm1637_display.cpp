#include "tm1637_display.h"

namespace {
constexpr uint32_t HALF_BIT_US = 5;   // about 100 kHz, well inside the chip's limit
}

void Tm1637Display::begin(uint8_t brightness) {
    brightness_ = brightness > 7 ? 7 : brightness;
    pinMode(clk_, OUTPUT);
    pinMode(dio_, OUTPUT);
    digitalWrite(clk_, HIGH);
    digitalWrite(dio_, HIGH);
    clear();
}

void Tm1637Display::start() {
    digitalWrite(dio_, HIGH);
    digitalWrite(clk_, HIGH);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(dio_, LOW);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(clk_, LOW);
}

void Tm1637Display::stop() {
    digitalWrite(clk_, LOW);
    digitalWrite(dio_, LOW);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(clk_, HIGH);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(dio_, HIGH);
    delayMicroseconds(HALF_BIT_US);
}

void Tm1637Display::writeByte(uint8_t value) {
    for (uint8_t i = 0; i < 8; i++) {          // least significant bit first
        digitalWrite(clk_, LOW);
        digitalWrite(dio_, (value >> i) & 1);
        delayMicroseconds(HALF_BIT_US);
        digitalWrite(clk_, HIGH);
        delayMicroseconds(HALF_BIT_US);
    }
    // The chip pulls DIO low to acknowledge. The answer is not needed, but DIO must
    // be released so the chip can pull it.
    digitalWrite(clk_, LOW);
    pinMode(dio_, INPUT_PULLUP);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(clk_, HIGH);
    delayMicroseconds(HALF_BIT_US);
    digitalWrite(clk_, LOW);
    pinMode(dio_, OUTPUT);
}

void Tm1637Display::write(uint8_t command, const uint8_t *data, uint8_t length) {
    start(); writeByte(0x40); stop();                    // automatic address increment
    start(); writeByte(command);                         // first digit address
    for (uint8_t i = 0; i < length; i++) writeByte(data[i]);
    stop();
    start(); writeByte(0x88 | brightness_); stop();      // display on, set brightness
}

void Tm1637Display::showSegments(const uint8_t segments[4]) { write(0xC0, segments, 4); }

void Tm1637Display::showCentis(uint16_t centis, bool colon) {
    uint8_t segments[4];
    sevenseg::encodeCentis(centis, colon, segments);
    showSegments(segments);
}

void Tm1637Display::clear() {
    const uint8_t blank[4] = {0, 0, 0, 0};
    showSegments(blank);
}
