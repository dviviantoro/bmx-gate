#pragma once
#include <Arduino.h>

// GATE_ID (1 or 2) is set by the PlatformIO environment, see platformio.ini.
#if !defined(GATE_ID) || (GATE_ID != 1 && GATE_ID != 2)
    #error "GATE_ID must be 1 or 2"
#endif

// ---------------------------------------------------------------------------
// MAC address of the light indicator paired with each gate.
// A light indicator prints its MAC on the serial port at boot.
// Update this when you replace a light indicator.
// ---------------------------------------------------------------------------
#if GATE_ID == 1
    static const uint8_t LIGHT_MAC[6] = {0xBC, 0xDD, 0xC2, 0x86, 0x9A, 0x96};
#else
    static const uint8_t LIGHT_MAC[6] = {0x5C, 0xCF, 0x7F, 0x7D, 0x6C, 0x4A};
#endif

// ---------------------------------------------------------------------------
// Pins (ESP32-C3 Super Mini). Wiring diagram is in README.md.
// ---------------------------------------------------------------------------
#define FOOT_PIN        3    // foot switch, external 10k pull-down, HIGH = pressed
#define SWITCH_PIN      4    // MOSFET gate driving the magnetic switch
#define VOL_UP_PIN      2    // button to GND, external 10k pull-up (strapping pin)
#define VOL_DOWN_PIN    8    // button to GND, external 10k pull-up (strapping pin)

// Signals marked (LS) pass through the 4-channel logic level converter.
#define RX_485          20   // (LS) RS-485 module RO
#define TX_485          1    // (LS) RS-485 module DI
// #define DE_485       21   // (LS) only if the RS-485 module does not switch direction by itself

#define STATUS_LED_PIN  7    // (LS) data in of the 3-LED WS2818 status indicator
#define BAT_ADC_PIN     0    // battery voltage through a divider (must be an ADC1 pin)

#define I2S_BCLK        5    // I2S DAC bit clock
#define I2S_LRC         6    // I2S DAC word select
#define I2S_DIN         10   // I2S DAC data

// MOSFET is low-side and active HIGH: HIGH energizes the magnet (gate held),
// LOW releases it (gate drops). Flip these two if your driver is inverted.
#define GATE_HOLD_LEVEL HIGH
#define GATE_DROP_LEVEL LOW

// ---------------------------------------------------------------------------
// Timing, ms. The random delay range is in lib/gate_protocol because both
// controllers must agree on it.
// ---------------------------------------------------------------------------
#define GATE_DROP_MS        4000   // how long the magnet stays released after "go"
#define FOOT_HOLD_MS        500    // foot switch must stay HIGH this long to start a run
#define BUTTON_DEBOUNCE_MS  30
#define HEARTBEAT_MS        1000   // master announces itself this often
#define BUS_QUIET_MS        20     // leave room for the reply before sending a start
#define PEER_TIMEOUT_MS     3500   // other gate shown as missing after this silence
#define LIGHT_PING_MS       1000   // how often the light indicator link is checked
#define LIGHT_TIMEOUT_MS    3500   // light shown as missing after this long unanswered
#define PING_GUARD_MS       200    // no ping this close before "go"

// A slave that hears nothing for this long becomes master. Gate 2 waits longer, so
// when both power up together gate 1 takes the role first.
#if GATE_ID == 1
    #define ROLE_TIMEOUT_MS 5000
#else
    #define ROLE_TIMEOUT_MS 7000
#endif

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
#define VOLUME_MAX      10
#define VOLUME_DEFAULT  7

// ---------------------------------------------------------------------------
// Status indicator: 3 x WS2818
// ---------------------------------------------------------------------------
#define STATUS_LED_COUNT       3
#define STATUS_LED_BRIGHTNESS  40        // 0-255
// If red and green look swapped during the boot test, change this to NEO_RGB.
#define STATUS_LED_ORDER       NEO_GRB

// ---------------------------------------------------------------------------
// Battery monitor
// Divider: switched 12 V -- 100k --+-- 20k -- GND, with 100 nF across the 20k.
// ---------------------------------------------------------------------------
#define BAT_DIVIDER_RATIO   6.0f     // (100k + 20k) / 20k
#define BAT_CALIBRATION     1.000f   // multimeter volts / volts shown in the serial log

// Thresholds for a 3S lithium-ion pack (12.6 V full). Change them for other types.
#define BAT_GOOD_V          11.4f    // green at or above
#define BAT_MEDIUM_V        10.8f    // yellow at or above
#define BAT_LOW_V           10.2f    // red at or above, blinking red below
#define BAT_HYSTERESIS_V    0.15f    // extra volts needed to move back up a level
#define BAT_PRESENT_V       5.0f     // below this there is no battery reading
