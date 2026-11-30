#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <gate_protocol.h>
#include "config.h"
#include "audio.h"
#include "battery.h"
#include "status_led.h"

// Gate controller, ESP32-C3.
//
//   foot switch --> ESP32-C3 --> MOSFET --> magnetic switch (the gate)
//   volume +/-  -->    |    --> I2S DAC --> amplifier --> speaker
//   RS-485 <---------->|    --> ESP-NOW --> light indicator
//   battery (ADC) ---->+    --> 3 x WS2818 status LEDs
//
// Two gates share an RS-485 bus. A controller that hears nothing for ROLE_TIMEOUT_MS
// becomes master. If both end up master, gate 2 steps down. Only the master reads
// its foot switch. It picks the random delay, tells the slave over RS-485, and both
// gates run the same sequence:
//
//   Ready (voice) -> Wait (random delay) -> Go (gate drops, light, "go" sound) -> Idle
//
// Everything is non-blocking, so RS-485, the buttons and the audio keep running
// during a start.

enum class Role  : uint8_t { Slave, Master };
enum class Phase : uint8_t { Idle, Ready, Wait, Go };

static Role     role = Role::Slave;
static Phase    phase = Phase::Idle;
static uint32_t phaseStartMs = 0;
static uint32_t randomDelayMs = 0;
static uint32_t lastHeardMs = 0;
static uint32_t lastHeartbeatMs = 0;
static bool     audioOk = false;
static bool     startRequested = false;
static bool     peerSeen = false;
static uint32_t lastPeerMs = 0;
static uint32_t lastPingMs = 0;

// Written by the ESP-NOW send callback, which runs in the WiFi task.
static volatile bool     lightResultSeen = false;
static volatile bool     lightAnswered = false;
static volatile uint32_t lightAnsweredMs = 0;
static volatile bool     reportGoResult = false;

static uint8_t     volume = VOLUME_DEFAULT;
static Preferences prefs;

// ---------------------------------------------------------------------------
// ESP-NOW (controller -> light indicator)
// ---------------------------------------------------------------------------

static void onDataSent(const esp_now_send_info_t *, esp_now_send_status_t status) {
    bool delivered = status == ESP_NOW_SEND_SUCCESS;
    if (delivered) {
        lightAnsweredMs = millis();
        lightAnswered = true;
    }
    lightResultSeen = true;
    if (reportGoResult) {
        reportGoResult = false;
        Serial.printf("[ESP-NOW] go %s\n", delivered ? "delivered" : "FAILED");
    }
}

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    esp_wifi_set_channel(gate::ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP-NOW] init failed");
        return false;
    }
    esp_now_register_send_cb(onDataSent);

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, LIGHT_MAC, 6);
    peer.channel = gate::ESPNOW_CHANNEL;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) {
        Serial.println("[ESP-NOW] could not add light indicator as peer");
        return false;
    }
    return true;
}

static bool sendToLight(const char *msg, int len) {
    return esp_now_send(LIGHT_MAC, (const uint8_t *)msg, len + 1) == ESP_OK;
}

static void sendLightGo() {
    char msg[gate::MAX_MESSAGE];
    int len = gate::formatLightGo(msg, sizeof(msg), GATE_ID);
    reportGoResult = true;
    if (!sendToLight(msg, len)) Serial.println("[ESP-NOW] send error");
}

static void pingLight(uint32_t now) {
    if (now - lastPingMs < LIGHT_PING_MS) return;
    // Keep the radio free just before "go".
    if (phase == Phase::Wait && now - phaseStartMs + PING_GUARD_MS >= randomDelayMs) return;
    lastPingMs = now;

    char msg[gate::MAX_MESSAGE];
    int len = gate::formatLightPing(msg, sizeof(msg), GATE_ID);
    sendToLight(msg, len);
}

static LinkState lightLink() {
    if (!lightResultSeen) return LinkState::Unknown;
    if (!lightAnswered) return LinkState::Lost;
    uint32_t answeredAt = lightAnsweredMs;   // read before millis(), the callback may update it
    return millis() - answeredAt < LIGHT_TIMEOUT_MS ? LinkState::Connected : LinkState::Lost;
}

// ---------------------------------------------------------------------------
// RS-485 (controller <-> controller)
// ---------------------------------------------------------------------------

static void rs485Send(const char *text) {
#ifdef DE_485
    digitalWrite(DE_485, HIGH);
#endif
    Serial1.print(text);
    Serial1.print("\r\n");
    Serial1.flush();
#ifdef DE_485
    digitalWrite(DE_485, LOW);
#endif
}

// Collects bytes without blocking. Returns true once a whole line is in `line`.
// Lines too long for the buffer are thrown away.
static bool rs485ReadLine(char *line, size_t cap) {
    static size_t len = 0;
    static bool overflow = false;
    while (Serial1.available() > 0) {
        char c = (char)Serial1.read();
        if (c == '\r') continue;
        if (c == '\n') {
            bool usable = len > 0 && !overflow;
            line[len] = '\0';
            len = 0;
            overflow = false;
            if (usable) return true;
            continue;
        }
        if (len < cap - 1) {
            line[len++] = c;
        } else {
            overflow = true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Start sequence
// ---------------------------------------------------------------------------

static void startRun(uint32_t delayMs) {
    randomDelayMs = delayMs;
    phase = Phase::Ready;
    Serial.printf("[RUN] ready voice, then random delay %lu ms\n", (unsigned long)delayMs);
    audioPlay(Clip::Ready);
}

static void startAsMaster() {
    uint32_t delayMs = random(gate::RANDOM_DELAY_MIN_MS, gate::RANDOM_DELAY_MAX_MS + 1);

    char msg[gate::MAX_MESSAGE];
    gate::formatStart(msg, sizeof(msg), GATE_ID, delayMs);
    rs485Send(msg);

    startRun(delayMs);
}

static void fireGo(uint32_t now) {
    // Release the gate first so nothing else delays it.
    digitalWrite(SWITCH_PIN, GATE_DROP_LEVEL);
    sendLightGo();
    audioPlay(Clip::Go);
    phase = Phase::Go;
    phaseStartMs = now;
    Serial.println("[RUN] GO");
}

static void updateRun(uint32_t now) {
    switch (phase) {
        case Phase::Idle:
            break;
        case Phase::Ready:
            if (!audioIsPlaying()) {
                phase = Phase::Wait;
                phaseStartMs = now;
            }
            break;
        case Phase::Wait:
            if (now - phaseStartMs >= randomDelayMs) fireGo(now);
            break;
        case Phase::Go:
            if (now - phaseStartMs >= GATE_DROP_MS) {
                digitalWrite(SWITCH_PIN, GATE_HOLD_LEVEL);
                phase = Phase::Idle;
                Serial.println("[RUN] finished, gate held again");
            }
            break;
    }
}

// ---------------------------------------------------------------------------
// Foot switch
// ---------------------------------------------------------------------------

struct FootSwitch {
    bool     latched = true;     // must be released once before it can start a run
    bool     counting = false;
    uint32_t pressedAt = 0;

    void reset() { *this = FootSwitch(); }

    // True once, after the switch has been held for FOOT_HOLD_MS while armed.
    bool triggered(uint32_t now, bool armed) {
        if (digitalRead(FOOT_PIN) != HIGH) {
            latched = false;
            counting = false;
            return false;
        }
        if (latched) return false;       // still held from before
        if (!armed) {                    // pressed during a run, wait for release
            latched = true;
            counting = false;
            return false;
        }
        if (!counting) {
            counting = true;
            pressedAt = now;
        }
        if (now - pressedAt < FOOT_HOLD_MS) return false;
        latched = true;
        counting = false;
        return true;
    }
};

static FootSwitch footSwitch;

// ---------------------------------------------------------------------------
// Roles
// ---------------------------------------------------------------------------

static void promoteToMaster(uint32_t now) {
    role = Role::Master;
    lastHeartbeatMs = now;
    footSwitch.reset();
    startRequested = false;
    Serial.println("[ROLE] no master heard, I am master now");
    if (phase == Phase::Idle) audioPlay(Clip::Master);   // never cut off a run's audio
}

static void handleRs485(const char *line, uint32_t now) {
    uint32_t delayMs = 0;
    gate::BusMessage type = gate::parseBusLine(line, GATE_ID, delayMs);
    if (type == gate::BusMessage::Invalid) return;

    peerSeen = true;
    lastPeerMs = now;
    if (type == gate::BusMessage::Reply) return;   // only shows the other gate is there

    lastHeardMs = now;   // heartbeats and starts come from a master

    if (role == Role::Master) {
        // Two masters: gate 1 keeps the role, gate 2 steps down.
        if (GATE_ID == 2) {
            role = Role::Slave;
            startRequested = false;
            Serial.println("[ROLE] gate 1 is also master, stepping down to slave");
        } else {
            return;
        }
    }

    if (type == gate::BusMessage::Heartbeat && audioOk) {
        // A gate that cannot start stays quiet, so the master shows it as missing.
        char msg[gate::MAX_MESSAGE];
        gate::formatReply(msg, sizeof(msg), GATE_ID);
        rs485Send(msg);
    }

    if (type == gate::BusMessage::Start && phase == Phase::Idle) {
        if (!audioOk) {
            Serial.println("[RUN] start ignored: audio unavailable, gate stays held");
            return;
        }
        Serial.println("[RS485] start from the other gate");
        startRun(delayMs);
    }
}

// ---------------------------------------------------------------------------
// Status LEDs
// ---------------------------------------------------------------------------

static GateState gateState(uint32_t now) {
    if (!audioOk) return GateState::AudioFault;
    if (phase != Phase::Idle) return GateState::Running;
    bool peerPresent = peerSeen && now - lastPeerMs < PEER_TIMEOUT_MS;
    if (role == Role::Master) {
        return peerPresent ? GateState::MasterPaired : GateState::MasterAlone;
    }
    return peerPresent ? GateState::SlaveFollowing : GateState::WaitingForMaster;
}

static void updateStatus(uint32_t now) {
    batteryUpdate(now);
    LinkState light = lightLink();

    static LinkState lastLight = LinkState::Unknown;
    if (light != lastLight) {
        lastLight = light;
        Serial.printf("[ESP-NOW] light indicator %s\n",
                      light == LinkState::Connected ? "connected" : "not answering");
    }

    static uint32_t lastLogMs = 0;
    if (now - lastLogMs >= 30000) {
        lastLogMs = now;
        Serial.printf("[BATTERY] %.2f V\n", batteryVolts());
    }

    statusLedUpdate({batteryLevel(), light, gateState(now)}, now);
}

// ---------------------------------------------------------------------------
// Volume buttons
// ---------------------------------------------------------------------------

struct Button {
    uint8_t  pin;
    bool     state = false;      // debounced, true = pressed
    bool     raw = false;
    uint32_t changedAt = 0;

    void begin() {
        pinMode(pin, INPUT_PULLUP);
        raw = state = (digitalRead(pin) == LOW);
    }

    // True once per press, after the contact has been steady for BUTTON_DEBOUNCE_MS.
    bool pressed(uint32_t now) {
        bool reading = (digitalRead(pin) == LOW);
        if (reading != raw) {
            raw = reading;
            changedAt = now;
        }
        if (raw != state && now - changedAt >= BUTTON_DEBOUNCE_MS) {
            state = raw;
            return state;
        }
        return false;
    }
};

static Button volUp{VOL_UP_PIN};
static Button volDown{VOL_DOWN_PIN};

static void changeVolume(int step) {
    int next = constrain((int)volume + step, 0, VOLUME_MAX);
    if (next == volume) return;
    volume = (uint8_t)next;
    audioSetVolume(volume);
    prefs.putUChar("volume", volume);
    Serial.printf("[VOLUME] %u/%u\n", volume, VOLUME_MAX);
}

// ---------------------------------------------------------------------------

void setup() {
    // Hold the gate before anything else.
    pinMode(SWITCH_PIN, OUTPUT);
    digitalWrite(SWITCH_PIN, GATE_HOLD_LEVEL);

    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);   // never let logging stall timing when no PC is reading
#endif

    statusLedBegin();
    statusLedSelfTest();
    batteryBegin();

    pinMode(FOOT_PIN, INPUT);
    volUp.begin();
    volDown.begin();

#ifdef DE_485
    pinMode(DE_485, OUTPUT);
    digitalWrite(DE_485, LOW);
#endif
    Serial1.begin(gate::RS485_BAUD, SERIAL_8N1, RX_485, TX_485);

    prefs.begin("bmx-gate", false);
    volume = constrain((int)prefs.getUChar("volume", VOLUME_DEFAULT), 0, VOLUME_MAX);
    audioSetVolume(volume);
    audioOk = audioBegin();
    initEspNow();   // the gate still works without the light if this fails

    lastHeardMs = millis();
    Serial.printf("[BOOT] %s, volume %u/%u, listening as slave\n",
                  gate::name(GATE_ID), volume, VOLUME_MAX);
    if (!audioOk) {
        // A gate that drops without the "ready" voice gives the rider no warning.
        Serial.println("[BOOT] audio unavailable, starts are DISABLED");
    }
}

void loop() {
    uint32_t now = millis();

    char line[gate::MAX_MESSAGE];
    while (rs485ReadLine(line, sizeof(line))) {
        handleRs485(line, now);
    }

    if (role == Role::Slave) {
        // Without audio, stay slave so a healthy gate can take the master role.
        if (audioOk && now - lastHeardMs >= ROLE_TIMEOUT_MS) promoteToMaster(now);
    } else {
        if (now - lastHeartbeatMs >= HEARTBEAT_MS) {
            lastHeartbeatMs = now;
            char msg[gate::MAX_MESSAGE];
            gate::formatHeartbeat(msg, sizeof(msg), GATE_ID);
            rs485Send(msg);
        }
        if (footSwitch.triggered(now, phase == Phase::Idle && !startRequested)) {
            Serial.println("[FOOT] pressed");
            startRequested = true;
        }
        // Do not talk over the reply to the last heartbeat.
        if (startRequested && now - lastHeartbeatMs >= BUS_QUIET_MS) {
            startRequested = false;
            startAsMaster();
        }
    }

    if (volUp.pressed(now))   changeVolume(+1);
    if (volDown.pressed(now)) changeVolume(-1);

    updateRun(now);
    pingLight(now);
    updateStatus(now);
    delay(1);
}
