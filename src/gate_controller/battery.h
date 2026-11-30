#pragma once
#include <Arduino.h>

enum class BatteryLevel : uint8_t { Unknown, Critical, Low, Medium, Good };

void batteryBegin();

// Samples the battery a few times a second. Call from loop().
void batteryUpdate(uint32_t now);

BatteryLevel batteryLevel();
float batteryVolts();
