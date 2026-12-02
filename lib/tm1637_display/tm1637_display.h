#pragma once
#include <Arduino.h>
#include "seven_segment.h"

// Driver for a 4-digit 7-segment module with a TM1637 chip (CLK and DIO pins).
//
// Power the module from 3.3 V. Its pull-ups then match the ESP32-C3's 3.3 V pins.
// The colon of the usual clock-style module is wired to the second digit.



class Tm1637Display {
public:
    Tm1637Display(uint8_t clkPin, uint8_t dioPin) : clk_(clkPin), dio_(dioPin) {}

    void begin(uint8_t brightness);                    // 0 (dim) to 7 (bright)
    void showSegments(const uint8_t segments[4]);      // raw segment bits, one byte per digit
    void showCentis(uint16_t centis, bool colon);
    void clear();

private:
    void start();
    void stop();
    void writeByte(uint8_t value);
    void write(uint8_t command, const uint8_t *data, uint8_t length);

    uint8_t clk_, dio_;
    uint8_t brightness_ = 7;
};
