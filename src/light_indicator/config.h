#pragma once

// GATE_ID (1 or 2) is set by the PlatformIO environment, see platformio.ini.
#if !defined(GATE_ID) || (GATE_ID != 1 && GATE_ID != 2)
    #error "GATE_ID must be 1 or 2"
#endif

// ---------------------------------------------------------------------------
// LED strip: 4 segments, lit in order (red, yellow, yellow, green)
// ---------------------------------------------------------------------------
#define NEO_PIN              2
#define SEGMENT_COUNT        4
#define LEDS_PER_SEGMENT     16
#define LED_BRIGHTNESS       100    // 0-255

// ---------------------------------------------------------------------------
// Timing, ms
// ---------------------------------------------------------------------------
#define LIGHT_STEP_MS        100    // between one segment and the next
#define LIGHT_HOLD_MS        5000   // all segments stay on after green
#define SELF_TEST_STEP_MS    300    // boot test, per segment
