#pragma once
#include <Arduino.h>

// ---------------------------------------------------------------------------
// Pins (ESP32-C3 Super Mini). Wiring is in README.md.
// ---------------------------------------------------------------------------
#define TM_CLK_PIN       6    // 4-digit 7-segment module (TM1637), powered from 3.3 V
#define TM_DIO_PIN       7

#define STATUS_LED_PIN   5    // (LS) data in of the 3-LED WS2818 status indicator

// Buttons: each between the pin and GND, using the internal pull-up.
#define BTN_RESET_PIN    0
#define BTN_MODE_PIN     1
#define BTN_UP_PIN       3
#define BTN_DOWN_PIN     4

// ---------------------------------------------------------------------------
// Display and buttons
// ---------------------------------------------------------------------------
#define DISPLAY_BRIGHTNESS  5      // 0 (dim) to 7 (bright)
#define DISPLAY_REFRESH_MS  40     // the last digit changes faster than anyone can read it
#define MODE_NOTICE_MS      800    // how long "dn" or "UP" shows after the mode changes

#define BUTTON_DEBOUNCE_MS  30
#define BUTTON_HOLD_MS      500    // hold this long before time + / - starts repeating
#define BUTTON_REPEAT_MS    120

// Start-up values. Changes made with the buttons are kept through power cycles.
#define PRESET_DEFAULT_S    30     // count-down start, 1 to 99 seconds

// ---------------------------------------------------------------------------
// Links to the check points
// ---------------------------------------------------------------------------
#define LINK_TIMEOUT_MS     3500   // check point shown as missing after this silence
#define LINK_GRACE_MS       5000   // after boot, "not heard yet" shows purple, not red
#define DUPLICATE_WINDOW_MS 3000   // a repeated sequence number inside this window is a retransmission

// ---------------------------------------------------------------------------
// Status indicator: 3 x WS2818
// ---------------------------------------------------------------------------
#define STATUS_LED_COUNT       3
#define STATUS_LED_BRIGHTNESS  40        // 0-255
// If red and green look swapped during the boot test, change this to NEO_RGB.
#define STATUS_LED_ORDER       NEO_GRB
