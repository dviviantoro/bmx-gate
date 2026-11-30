#include "battery.h"
#include "config.h"

namespace {

constexpr uint32_t SAMPLE_MS = 250;
constexpr float    SMOOTHING = 0.1f;   // weight of each new sample, ~2.5 s time constant

float        volts = 0.0f;
BatteryLevel level = BatteryLevel::Unknown;
uint32_t     lastSampleMs = 0;

float readVolts() {
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(BAT_ADC_PIN);
    return (sum / 8) / 1000.0f * BAT_DIVIDER_RATIO * BAT_CALIBRATION;
}

BatteryLevel classify(float v) {
    if (v < BAT_PRESENT_V) return BatteryLevel::Unknown;
    if (v >= BAT_GOOD_V)   return BatteryLevel::Good;
    if (v >= BAT_MEDIUM_V) return BatteryLevel::Medium;
    if (v >= BAT_LOW_V)    return BatteryLevel::Low;
    return BatteryLevel::Critical;
}

// Drops at once, but needs a margin to climb, so the color does not flicker.
void updateLevel() {
    BatteryLevel plain = classify(volts);
    if (level == BatteryLevel::Unknown || plain < level) {
        level = plain;
    } else {
        BatteryLevel withMargin = classify(volts - BAT_HYSTERESIS_V);
        if (withMargin > level) level = withMargin;
    }
}

}  // namespace

void batteryBegin() {
    analogSetPinAttenuation(BAT_ADC_PIN, ADC_11db);
    volts = readVolts();
    updateLevel();
}

void batteryUpdate(uint32_t now) {
    if (now - lastSampleMs < SAMPLE_MS) return;
    lastSampleMs = now;
    volts += SMOOTHING * (readVolts() - volts);
    updateLevel();
}

BatteryLevel batteryLevel() { return level; }
float batteryVolts() { return volts; }
