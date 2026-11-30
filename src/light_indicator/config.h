#pragma once

// GATE_ID (1 or 2) is set by the PlatformIO environment, see platformio.ini.
#if !defined(GATE_ID) || (GATE_ID != 1 && GATE_ID != 2)
    #error "GATE_ID must be 1 or 2"
#endif

// ---------------------------------------------------------------------------
// LEDs: 4 x WS2818 12-bit rings, chained DOUT -> DIN, lit in chain order
// (red, yellow, yellow, green). Data goes through a logic level converter.
// ---------------------------------------------------------------------------
#define NEO_PIN              2
#define RING_COUNT           4
#define LEDS_PER_RING        12
#define LED_BRIGHTNESS       100    // 0-255
// If the red and green rings look swapped, change this to NEO_RGB.
#define LED_ORDER            NEO_GRB

// ---------------------------------------------------------------------------
// Timing, ms
// ---------------------------------------------------------------------------
#define LIGHT_STEP_MS        100    // between one ring and the next
#define LIGHT_HOLD_MS        5000   // all rings stay on after green
#define SELF_TEST_STEP_MS    300    // boot test, per ring
