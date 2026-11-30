#include "light_bar.h"
#include "config.h"
#include <Adafruit_NeoPixel.h>

namespace {

constexpr uint16_t LED_COUNT = SEGMENT_COUNT * LEDS_PER_SEGMENT;

Adafruit_NeoPixel strip(LED_COUNT, NEO_PIN, NEO_GRB + NEO_KHZ800);

struct Color { uint8_t r, g, b; };

constexpr Color SEGMENT_COLORS[SEGMENT_COUNT] = {
    {255, 0, 0},      // red
    {255, 255, 0},    // yellow
    {255, 255, 0},    // yellow
    {0, 255, 0},      // green
};

uint8_t  lit = 0;            // segments currently on, 0 = idle
uint32_t lastChangeMs = 0;

void lightSegment(uint8_t index) {
    const Color &c = SEGMENT_COLORS[index];
    strip.fill(strip.Color(c.r, c.g, c.b), index * LEDS_PER_SEGMENT, LEDS_PER_SEGMENT);
    strip.show();
}

void allOff() {
    strip.clear();
    strip.show();
    lit = 0;
}

}  // namespace

void lightBarBegin() {
    strip.begin();
    strip.setBrightness(LED_BRIGHTNESS);
    allOff();
}

void lightBarSelfTest() {
    for (uint8_t i = 0; i < SEGMENT_COUNT; i++) {
        lightSegment(i);
        delay(SELF_TEST_STEP_MS);
    }
    allOff();
}

void lightBarStart(uint32_t now) {
    allOff();
    lightSegment(0);
    lit = 1;
    lastChangeMs = now;
}

void lightBarUpdate(uint32_t now) {
    if (lit == 0) return;

    if (lit < SEGMENT_COUNT) {
        if (now - lastChangeMs >= LIGHT_STEP_MS) {
            lightSegment(lit);
            lit++;
            lastChangeMs = now;
        }
    } else if (now - lastChangeMs >= LIGHT_HOLD_MS) {
        allOff();
    }
}
