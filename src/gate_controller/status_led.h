#pragma once
#include <Arduino.h>
#include "battery.h"

// Three WS2818 LEDs. README.md has the color table.

enum class LinkState : uint8_t { Unknown, Connected, Lost };

enum class GateState : uint8_t {
    AudioFault,        // starts disabled
    Running,           // start sequence in progress
    MasterPaired,      // master, other gate answering
    MasterAlone,       // master, other gate not heard
    SlaveFollowing,    // slave, hearing the master
    WaitingForMaster,  // slave, nothing heard yet
};

struct Status {
    BatteryLevel battery;     // LED 1
    LinkState    light;       // LED 2
    GateState    gate;        // LED 3
};

void statusLedBegin();

// Shows red, green, then blue on all three. Blocking, for boot only.
void statusLedSelfTest();

// Call from loop(). The LEDs are only rewritten when a color changes.
void statusLedUpdate(const Status &status, uint32_t now);
