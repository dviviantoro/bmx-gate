#include "status_led.h"
#include "config.h"
#include <Adafruit_NeoPixel.h>

namespace {

constexpr uint32_t BLINK_MS = 250;
constexpr uint32_t SELF_TEST_STEP_MS = 300;

constexpr uint32_t OFF    = 0x000000;
constexpr uint32_t RED    = 0xFF0000;
constexpr uint32_t GREEN  = 0x00FF00;
constexpr uint32_t BLUE   = 0x0000FF;
constexpr uint32_t YELLOW = 0xFFB000;
constexpr uint32_t PURPLE = 0x8000FF;
constexpr uint32_t WHITE  = 0xFFFFFF;

Adafruit_NeoPixel leds(STATUS_LED_COUNT, STATUS_LED_PIN, STATUS_LED_ORDER + NEO_KHZ800);

uint32_t shown[STATUS_LED_COUNT] = {OFF, OFF, OFF};

uint32_t batteryColor(BatteryLevel level, bool blinkOn) {
    switch (level) {
        case BatteryLevel::Good:     return GREEN;
        case BatteryLevel::Medium:   return YELLOW;
        case BatteryLevel::Low:      return RED;
        case BatteryLevel::Critical: return blinkOn ? RED : OFF;
        default:                     return PURPLE;
    }
}

uint32_t linkColor(LinkState link) {
    switch (link) {
        case LinkState::Connected: return GREEN;
        case LinkState::Lost:      return RED;
        default:                   return PURPLE;
    }
}

uint32_t gateColor(GateState gate, bool blinkOn) {
    switch (gate) {
        case GateState::AudioFault:     return blinkOn ? RED : OFF;
        case GateState::Running:        return WHITE;
        case GateState::MasterPaired:   return GREEN;
        case GateState::MasterAlone:    return YELLOW;
        case GateState::SlaveFollowing: return BLUE;
        default:                        return PURPLE;
    }
}

void showAll(uint32_t color) {
    leds.fill(color);
    leds.show();
}

}  // namespace

void statusLedBegin() {
    leds.begin();
    leds.setBrightness(STATUS_LED_BRIGHTNESS);
    showAll(OFF);
}

void statusLedSelfTest() {
    const uint32_t colors[] = {RED, GREEN, BLUE};
    for (uint32_t color : colors) {
        showAll(color);
        delay(SELF_TEST_STEP_MS);
    }
    showAll(OFF);
}

void statusLedUpdate(const Status &status, uint32_t now) {
    bool blinkOn = (now / BLINK_MS) % 2 == 0;
    const uint32_t next[STATUS_LED_COUNT] = {
        batteryColor(status.battery, blinkOn),
        linkColor(status.light),
        gateColor(status.gate, blinkOn),
    };
    if (memcmp(next, shown, sizeof(shown)) == 0) return;

    for (int i = 0; i < STATUS_LED_COUNT; i++) {
        leds.setPixelColor(i, next[i]);
        shown[i] = next[i];
    }
    leds.show();
}
