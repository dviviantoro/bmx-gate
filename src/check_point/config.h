#pragma once
#include <Arduino.h>

// CP_ID (1 or 2) is set by the PlatformIO environment, see platformio.ini.
// Check point 1 starts the countdown timer, check point 2 stops it.
#if !defined(CP_ID) || (CP_ID != 1 && CP_ID != 2)
    #error "CP_ID must be 1 or 2"
#endif

// ---------------------------------------------------------------------------
// MAC address of the countdown timer. The timer prints it on the serial port at
// boot. While it is all zeros the check point cannot send anything.
// ---------------------------------------------------------------------------
static const uint8_t TIMER_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// ---------------------------------------------------------------------------
// Pins (ESP32-C3 Super Mini). Wiring is in README.md.
// The default I2C pins (GPIO8, GPIO9) are boot strapping pins, so others are used.
// ---------------------------------------------------------------------------
#define I2C_SDA_PIN      6    // VL53L1X sensor, powered from 3.3 V
#define I2C_SCL_PIN      7
#define STATUS_LED_PIN   5    // (LS) data in of the 3-LED WS2818 status indicator
#define BAT_ADC_PIN      0    // battery voltage through a divider (must be an ADC1 pin)
#define DIST_BUTTON_PIN  3    // between the pin and GND, internal pull-up

// ---------------------------------------------------------------------------
// Distance setting: how far from the sensor an object is detected, in metres.
// One button steps 1, 2, 3, 4, 5, 1, ... and the choice is kept through power cycles.
// The VL53L1X is specified for 4 m at best, and much less in bright sunlight.
// ---------------------------------------------------------------------------
#define DISTANCE_DEFAULT_M  3
#define DISTANCE_MIN_M      1
#define DISTANCE_MAX_M      5
#define DISTANCE_BLINK_MS   250    // on and off time of the "N metres" blinks

// ---------------------------------------------------------------------------
// Sensor and detection
// ---------------------------------------------------------------------------
#define SENSOR_PERIOD_MS     33    // long range mode needs at least 33 ms per reading
#define SENSOR_TIMEOUT_MS    500   // no reading for this long means the sensor failed
#define SENSOR_RETRY_MS      2000  // how often a failed sensor is started again
#define CONFIRM_SAMPLES      2     // readings in a row inside the zone before triggering
#define CLEAR_MS             300   // the zone must be empty this long before re-arming
#define HOLDOFF_MS           2000  // at least this long between two triggers
#define BLOCKED_MS           5000  // something inside the zone this long = "blocked"

// ---------------------------------------------------------------------------
// Link to the countdown timer
// ---------------------------------------------------------------------------
#define PING_MS              1000  // link check, doubles as "I am alive" for the timer
#define LINK_TIMEOUT_MS      3500  // timer shown as missing after this long without an answer
#define TRIGGER_TRIES        6     // attempts to deliver one crossing
#define TRIGGER_RETRY_MS     10    // pause between attempts
#define SEND_GUARD_MS        200   // a send that never reports back is forgotten after this

// ---------------------------------------------------------------------------
// Status indicator: 3 x WS2818
// ---------------------------------------------------------------------------
#define STATUS_LED_COUNT       3
#define STATUS_LED_BRIGHTNESS  40        // 0-255
// If red and green look swapped during the boot test, change this to NEO_RGB.
#define STATUS_LED_ORDER       NEO_GRB

// ---------------------------------------------------------------------------
// Battery monitor
// Divider: battery -- 100k --+-- 20k -- GND, with 100 nF across the 20k.
// Never connect more than about 16 V to this divider: the pin takes 3.3 V at most.
// ---------------------------------------------------------------------------
#define BAT_DIVIDER_RATIO   6.0f     // (100k + 20k) / 20k
#define BAT_CALIBRATION     1.000f   // multimeter volts / volts shown in the serial log

// Thresholds for a 3S lithium-ion pack (12.6 V full). Change them for other types.
#define BAT_GOOD_V          11.4f    // green at or above
#define BAT_MEDIUM_V        10.8f    // yellow at or above
#define BAT_LOW_V           10.2f    // red at or above, blinking red below
#define BAT_HYSTERESIS_V    0.15f    // extra volts needed to move back up a level
#define BAT_PRESENT_V       5.0f     // below this there is no battery reading
