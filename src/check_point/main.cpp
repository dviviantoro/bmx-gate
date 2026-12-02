#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include <VL53L1X.h>
#include <timing_protocol.h>
#include <zone_detector.h>
#include <battery_monitor.h>
#include <indicator_leds.h>
#include <debounced_button.h>
#include <node_id.h>
#include <peer_pairing.h>
#include "config.h"

// Check point, ESP32-C3.
//
//   VL53L1X distance sensor --> ESP32-C3 --ESP-NOW--> countdown timer
//   distance button ---------->    |    --> 3 x WS2818 status LEDs
//   battery (ADC) ------------>----+
//
// Both check points run this same firmware: the countdown timer starts at whichever
// is crossed first and stops at the other. The sensor looks across the track. Anything closer than the set distance counts
// as a rider crossing, and the timer is told once per crossing. Each crossing is
// sent with a sequence number and retried until the radio reports delivery.

static VL53L1X         sensor;
static BatteryMonitor  battery;
static IndicatorLeds   leds;
static Preferences     prefs;
static DebouncedButton distButton(DIST_BUTTON_PIN, 30);

static timing::ZoneDetector zone({CONFIRM_SAMPLES, CLEAR_MS, HOLDOFF_MS, BLOCKED_MS});

static PeerPairing timerPairing;
static uint32_t    selfId = 0;

static uint8_t distanceM = DISTANCE_DEFAULT_M;

// ---------------------------------------------------------------------------
// ESP-NOW to the timer
// ---------------------------------------------------------------------------

enum class Tx : uint8_t { None, Ping, Trigger };

static volatile bool     txInFlight = false;
static volatile Tx       txKind = Tx::None;
static volatile bool     txDone = false;
static volatile bool     txOk = false;
static volatile bool     everAnswered = false;
static volatile bool     everSent = false;
static volatile uint32_t answeredMs = 0;
static uint32_t          txStartedMs = 0;

static void onDataSent(const esp_now_send_info_t *, esp_now_send_status_t status) {
    bool ok = status == ESP_NOW_SEND_SUCCESS;
    if (ok) {
        answeredMs = millis();
        everAnswered = true;
    }
    everSent = true;
    txOk = ok;
    txDone = true;
    txInFlight = false;
}

static bool    espNowReady = false;
static bool    timerPeerAdded = false;
static uint8_t timerPeerMac[6] = {};

// Makes the paired countdown timer the one ESP-NOW peer. Called at boot and again
// whenever the pairing changes.
static void syncTimerPeer() {
    if (!espNowReady) return;
    if (timerPeerAdded) {
        esp_now_del_peer(timerPeerMac);
        timerPeerAdded = false;
    }
    everSent = false;
    everAnswered = false;
    if (!timerPairing.paired()) return;

    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, timerPairing.mac(), 6);
    peer.channel = timing::ESPNOW_CHANNEL;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) == ESP_OK) {
        memcpy(timerPeerMac, timerPairing.mac(), 6);
        timerPeerAdded = true;
    } else {
        Serial.println("[ESP-NOW] could not add the timer as peer");
    }
}

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    esp_wifi_set_channel(timing::ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP-NOW] init failed");
        return false;
    }
    esp_now_register_send_cb(onDataSent);
    espNowReady = true;
    syncTimerPeer();
    return true;
}

static bool sendToTimer(const char *msg, int len, Tx kind, uint32_t now) {
    if (!timerPeerAdded || txInFlight) return false;
    txKind = kind;
    txInFlight = true;
    txStartedMs = now;
    if (esp_now_send(timerPeerMac, (const uint8_t *)msg, len + 1) != ESP_OK) {
        txInFlight = false;
        return false;
    }
    return true;
}

static LinkState timerLink() {
    if (!timerPeerAdded) return LinkState::Lost;
    if (!everSent) return LinkState::Unknown;
    if (!everAnswered) return LinkState::Lost;
    uint32_t at = answeredMs;       // read before millis(), the callback may update it
    return millis() - at < LINK_TIMEOUT_MS ? LinkState::Connected : LinkState::Lost;
}

// ---------------------------------------------------------------------------
// One crossing, delivered with retries
// ---------------------------------------------------------------------------

struct PendingTrigger {
    bool     active = false;
    uint16_t seq = 0;
    uint8_t  tries = 0;
    uint32_t lastTryMs = 0;
    uint32_t startedMs = 0;
};

static PendingTrigger pending;
static uint16_t       nextSeq;          // starts at a random value, so a restart cannot repeat the last sequence number

static void startTrigger(uint32_t now) {
    if (!timerPeerAdded) {
        Serial.println("[CP] crossing detected, but no countdown timer is paired, nothing sent");
        return;
    }
    pending = PendingTrigger{};
    pending.active = true;
    pending.seq = nextSeq++;
    pending.startedMs = now;
    Serial.printf("[CP] crossing detected, sequence %u\n", pending.seq);
}

static void serviceTrigger(uint32_t now) {
    if (!pending.active) return;

    if (txDone && txKind == Tx::Trigger) {
        txDone = false;                 // consumed, whether it worked or not
        if (txOk) {
            Serial.printf("[CP] delivered after %u attempt(s), %lu ms\n", pending.tries,
                          (unsigned long)(now - pending.startedMs));
            pending.active = false;
            return;
        }
    }
    if (pending.tries >= TRIGGER_TRIES && !txInFlight) {
        Serial.printf("[CP] NOT delivered after %u attempts, this crossing is lost\n", pending.tries);
        pending.active = false;
        return;
    }
    if (txInFlight || now - pending.lastTryMs < TRIGGER_RETRY_MS) return;

    char msg[timing::MAX_MESSAGE];
    int len = timing::formatTrigger(msg, sizeof(msg), selfId, pending.seq);
    if (sendToTimer(msg, len, Tx::Trigger, now)) pending.tries++;
    pending.lastTryMs = now;
}

static void servicePing(uint32_t now) {
    static uint32_t lastPingMs = 0;
    if (pending.active || now - lastPingMs < PING_MS) return;
    char msg[timing::MAX_MESSAGE];
    int len = timing::formatPing(msg, sizeof(msg), selfId);
    if (sendToTimer(msg, len, Tx::Ping, now)) lastPingMs = now;
}

static void serviceSendGuard(uint32_t now) {
    if (txDone && txKind == Tx::Ping) txDone = false;
    if (txInFlight && now - txStartedMs > SEND_GUARD_MS) txInFlight = false;
}

// ---------------------------------------------------------------------------
// Distance sensor
// ---------------------------------------------------------------------------

enum class SensorState : uint8_t { Starting, Working, Failed };
static SensorState sensorState = SensorState::Starting;
static uint32_t    lastReadingMs = 0;
static uint32_t    lastInitMs = 0;
static uint16_t    lastRangeMm = 0;
static bool        lastRangeValid = false;

static bool startSensor(uint32_t now) {
    lastInitMs = now;
    sensor.setTimeout(SENSOR_TIMEOUT_MS);
    if (!sensor.init()) return false;
    sensor.setDistanceMode(VL53L1X::Long);
    sensor.setMeasurementTimingBudget(SENSOR_PERIOD_MS * 1000UL);
    sensor.startContinuous(SENSOR_PERIOD_MS);
    lastReadingMs = now;
    return true;
}

static void serviceSensor(uint32_t now) {
    if (sensorState == SensorState::Failed) {
        if (now - lastInitMs >= SENSOR_RETRY_MS && startSensor(now)) {
            sensorState = SensorState::Working;
            Serial.printf("[CP] sensor started\n");
        }
        return;
    }

    if (sensor.dataReady()) {
        sensor.read(false);
        lastReadingMs = now;
        lastRangeMm = sensor.ranging_data.range_mm;
        lastRangeValid = sensor.ranging_data.range_status == VL53L1X::RangeValid;
        // Out of range, no target and signal failures all count as an empty zone.
        bool inZone = lastRangeValid && lastRangeMm < (uint16_t)distanceM * 1000;
        if (zone.update(inZone, now)) startTrigger(now);
    } else if (now - lastReadingMs > SENSOR_TIMEOUT_MS) {
        sensorState = SensorState::Failed;
        lastInitMs = now;
        Serial.printf("[CP] sensor stopped answering\n");
    }
}

// ---------------------------------------------------------------------------
// Distance button and status LEDs
// ---------------------------------------------------------------------------

static uint32_t distanceBlinkStartMs = 0;
static bool     distanceBlinking = false;

static void serviceButton(uint32_t now) {
    if (!distButton.pressed(now)) return;
    distanceM = distanceM >= DISTANCE_MAX_M ? DISTANCE_MIN_M : distanceM + 1;
    prefs.putUChar("distance", distanceM);
    distanceBlinkStartMs = now;
    distanceBlinking = true;
    Serial.printf("[CP] distance set to %u m\n", distanceM);
}

static uint32_t zoneColor(uint32_t now) {
    if (distanceBlinking) {
        uint32_t t = now - distanceBlinkStartMs;
        if (t < (uint32_t)distanceM * 2 * DISTANCE_BLINK_MS) {
            return (t / DISTANCE_BLINK_MS) % 2 == 0 ? led::BLUE : led::OFF;
        }
        distanceBlinking = false;
    }
    if (sensorState == SensorState::Failed) return led::RED;
    if (sensorState == SensorState::Starting) return led::PURPLE;
    if (zone.blocked(now)) return led::YELLOW;      // something is always inside the set distance
    if (zone.inZone() || pending.active) return led::WHITE;
    return zone.armed() ? led::GREEN : led::PURPLE; // purple until the zone has been clear
}

static void serviceStatus(uint32_t now) {
    battery.update(now);
    LinkState link = timerLink();

    static LinkState lastLink = LinkState::Unknown;
    if (link != lastLink) {
        lastLink = link;
        if (link != LinkState::Unknown) {
            Serial.printf("[CP] timer %s\n", link == LinkState::Connected ? "connected" : "not answering");
        }
    }

    static uint32_t lastLogMs = 0;
    if (now - lastLogMs >= 30000) {
        lastLogMs = now;
        Serial.printf("[CP] battery %.2f V, set %u m, last reading %s %u mm\n", battery.volts(), distanceM,
                      lastRangeValid ? "valid" : "invalid", lastRangeMm);
    }

    leds.set(0, led::batteryColor(battery.level(), led::blinkOn(now)));
    leds.set(1, zoneColor(now));
    leds.set(2, led::linkColor(link));
    leds.update();
}

// ---------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);   // never let logging stall timing when no PC is reading
#endif

    leds.begin(STATUS_LED_PIN, STATUS_LED_COUNT, STATUS_LED_ORDER + NEO_KHZ800, STATUS_LED_BRIGHTNESS);
    leds.selfTest();

    const BatteryConfig batteryConfig = {
        BAT_ADC_PIN, BAT_DIVIDER_RATIO, BAT_CALIBRATION,
        {BAT_GOOD_V, BAT_MEDIUM_V, BAT_LOW_V, BAT_HYSTERESIS_V, BAT_PRESENT_V},
    };
    battery.begin(batteryConfig);

    distButton.begin();
    prefs.begin("bmx-cp", false);
    distanceM = constrain((int)prefs.getUChar("distance", DISTANCE_DEFAULT_M), DISTANCE_MIN_M, DISTANCE_MAX_M);
    nextSeq = (uint16_t)esp_random();
    selfId = nodeId();

    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
    Wire.setClock(400000);
    if (startSensor(millis())) {
        sensorState = SensorState::Working;
    } else {
        sensorState = SensorState::Failed;
        Serial.printf("[CP] sensor not found, check the wiring\n");
    }

    timerPairing.begin("countdown timer");
    initEspNow();

    Serial.printf("[BOOT] check point %08lx, set %u m, MAC %s\n", (unsigned long)selfId, distanceM, WiFi.macAddress().c_str());
}

void loop() {
    uint32_t now = millis();

    if (timerPairing.pollConsole()) syncTimerPeer();
    serviceButton(now);
    serviceSensor(now);
    serviceTrigger(now);
    servicePing(now);
    serviceSendGuard(now);
    serviceStatus(now);
    delay(1);
}
