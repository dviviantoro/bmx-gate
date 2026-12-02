#pragma once
// Segment patterns for a 4-digit 7-segment display. No hardware access.

#include <stdint.h>

namespace sevenseg {

constexpr uint8_t DIGITS[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
constexpr uint8_t COLON = 0x80;                 // added to the second digit
constexpr uint8_t D = 0x5E, N = 0x54, U = 0x3E, P = 0x73, BLANK = 0x00;

// Four digits "SS:CC" from hundredths of a second (0..9999).
inline void encodeCentis(uint16_t centis, bool colon, uint8_t out[4]) {
    if (centis > 9999) centis = 9999;
    out[0] = DIGITS[centis / 1000];
    out[1] = DIGITS[(centis / 100) % 10] | (colon ? COLON : 0);
    out[2] = DIGITS[(centis / 10) % 10];
    out[3] = DIGITS[centis % 10];
}

}  // namespace sevenseg
