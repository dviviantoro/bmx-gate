#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include <timing_protocol.h>
#include <checkpoint_roster.h>
#include <countdown_logic.h>
#include <tm1637_display.h>
#include <indicator_leds.h>
#include <debounced_button.h>
#include "config.h"

// Countdown timer, ESP32-C3.
//
//   check point --ESP-NOW--> ESP32-C3 --> 4-digit 7-segment display
//   check point --ESP-NOW-->    |    --> 3 x WS2818 status LEDs
//   RESET, MODE, +, - buttons ->+
//
// The two check points are identical. The first one crossed starts the timer and
// the other one stops it, so riders can go either way. The display counts down from
// a preset time, or counts up, depending on the mode. The time is taken when the
// packet arrives, so the radio delay (a few milliseconds) is included.

using timing::State;
using timing::Mode;

static timing::Countdown countdown(PRESET_DEFAULT_S, Mode::CountDown);
static timing::CheckpointRoster roster;
static Tm1637Display     display(TM_CLK_PIN, TM_DIO_PIN);
static IndicatorLeds     leds;
static Preferences       prefs;

static DebouncedButton btnReset(BTN_RESET_PIN, BUTTON_DEBOUNCE_MS);
static DebouncedButton btnMode(BTN_MODE_PIN, BUTTON_DEBOUNCE_MS);
static DebouncedButton btnUp(BTN_UP_PIN, BUTTON_DEBOUNCE_MS);
static DebouncedButton btnDown(BTN_DOWN_PIN, BUTTON_DEBOUNCE_MS);

// ---------------------------------------------------------------------------
// Messages from the check points. The receive callback runs in the WiFi task, so it
// only stamps the time and queues the message. loop() does the rest.
// ---------------------------------------------------------------------------

struct Event {
    uint32_t id;
    uint16_t seq;
    bool     trigger;     // false = ping
    int64_t  atUs;
};

constexpr uint8_t QUEUE_SIZE = 16;
static Event             queue[QUEUE_SIZE];
static volatile uint8_t  queueHead = 0;   // written by the callback
static volatile uint8_t  queueTail = 0;   // written by loop()

static void onReceive(const esp_now_recv_info_t *, const uint8_t *data, int len) {
    int64_t atUs = esp_timer_get_time();
    timing::Message msg;
    if (len <= 0 || !timing::parse(data, (size_t)len, msg)) return;

    uint8_t next = (queueHead + 1) % QUEUE_SIZE;
    if (next == queueTail) return;            // full: a lost event is better than a corrupted queue
    queue[queueHead] = {msg.id, msg.seq, msg.kind == timing::Kind::Trigger, atUs};
    queueHead = next;
}

static bool initEspNow() {
    WiFi.mode(WIFI_STA);
    esp_wifi_set_channel(timing::ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (esp_now_init() != ESP_OK) {
        Serial.println("[ESP-NOW] init failed");
        return false;
    }
    esp_now_register_recv_cb(onReceive);
    return true;
}

// Per check point, in the order the timer first heard them.
static uint32_t lastHeardMs[timing::CheckpointRoster::SLOTS] = {};

static LinkState linkOf(int slot, uint32_t now) {
    if (slot >= roster.count()) return now < LINK_GRACE_MS ? LinkState::Unknown : LinkState::Lost;
    return now - lastHeardMs[slot] < LINK_TIMEOUT_MS ? LinkState::Connected : LinkState::Lost;
}

// ---------------------------------------------------------------------------
// Settings kept through power cycles. Writes are delayed until the buttons rest,
// to spare the flash.
// ---------------------------------------------------------------------------

static bool     settingsDirty = false;
static uint32_t settingsChangedMs = 0;

static void settingsChanged(uint32_t now) {
    settingsDirty = true;
    settingsChangedMs = now;
}

static void saveSettingsIfRested(uint32_t now) {
    if (!settingsDirty || now - settingsChangedMs < 1000) return;
    settingsDirty = false;
    prefs.putUChar("preset", countdown.presetSeconds());
    prefs.putUChar("mode", countdown.mode() == Mode::CountUp ? 1 : 0);
}

// ---------------------------------------------------------------------------
// Check point events
// ---------------------------------------------------------------------------

static const char *stateName(State s) {
    switch (s) {
        case State::Ready:   return "ready";
        case State::Running: return "running";
        case State::Stopped: return "stopped";
        default:             return "expired";
    }
}

static void handleEvents(uint32_t now) {
    static uint16_t lastSeq[timing::CheckpointRoster::SLOTS] = {};
    static uint32_t lastAcceptedMs[timing::CheckpointRoster::SLOTS] = {};
    static bool     any[timing::CheckpointRoster::SLOTS] = {};
    static uint32_t lastStrangerMs = 0;

    while (queueTail != queueHead) {
        Event e = queue[queueTail];
        queueTail = (queueTail + 1) % QUEUE_SIZE;

        int slot = roster.slotFor(e.id);
        if (slot < 0) {
            if (now - lastStrangerMs > 5000) {
                lastStrangerMs = now;
                Serial.printf("[LINK] a third check point (%08lx) is sending, ignored. Only two are used.\n", (unsigned long)e.id);
            }
            continue;
        }
        bool first = linkOf(slot, now) != LinkState::Connected;
        lastHeardMs[slot] = now;
        if (first) Serial.printf("[LINK] check point %c (%08lx) connected\n", 'A' + slot, (unsigned long)e.id);
        if (!e.trigger) continue;

        bool duplicate = any[slot] && e.seq == lastSeq[slot] && now - lastAcceptedMs[slot] < DUPLICATE_WINDOW_MS;
        if (duplicate) continue;
        any[slot] = true;
        lastSeq[slot] = e.seq;
        lastAcceptedMs[slot] = now;

        State before = countdown.state();
        if (countdown.onCheckpoint(slot, e.atUs)) {
            Serial.printf("[TIMER] check point %c -> %s, display %u.%02u\n", 'A' + slot,
                          countdown.state() == State::Running ? "RUNNING" : "STOPPED",
                          countdown.centis(e.atUs) / 100, countdown.centis(e.atUs) % 100);
        } else {
            Serial.printf("[TIMER] check point %c ignored while %s\n", 'A' + slot, stateName(before));
        }
    }
}

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

static uint32_t modeNoticeUntilMs = 0;

static void handleButtons(uint32_t now) {
    if (btnReset.pressed(now)) {
        countdown.reset();
        Serial.println("[TIMER] reset");
    }

    bool up = btnUp.pressed(now) || btnUp.repeated(now, BUTTON_HOLD_MS, BUTTON_REPEAT_MS);
    bool down = btnDown.pressed(now) || btnDown.repeated(now, BUTTON_HOLD_MS, BUTTON_REPEAT_MS);
    if (up && countdown.stepPreset(+1)) settingsChanged(now);
    if (down && countdown.stepPreset(-1)) settingsChanged(now);

    if (btnMode.pressed(now) && countdown.toggleMode()) {
        modeNoticeUntilMs = now + MODE_NOTICE_MS;
        settingsChanged(now);
        Serial.printf("[TIMER] mode: count %s\n", countdown.mode() == Mode::CountDown ? "down" : "up");
    }
}

// ---------------------------------------------------------------------------
// Display and status LEDs
// ---------------------------------------------------------------------------

struct Frame {
    uint8_t segments[4];
    bool operator==(const Frame &o) const { return memcmp(segments, o.segments, 4) == 0; }
};

static Frame buildFrame(uint32_t now, int64_t nowUs) {
    Frame f;
    if (now < modeNoticeUntilMs) {
        bool down = countdown.mode() == Mode::CountDown;
        const uint8_t text[4] = {sevenseg::BLANK, down ? sevenseg::D : sevenseg::U,
                                 down ? sevenseg::N : sevenseg::P, sevenseg::BLANK};
        memcpy(f.segments, text, 4);
        return f;
    }

    State state = countdown.state();
    bool flash = state == State::Expired || countdown.overflow(nowUs);
    if (flash && !led::blinkOn(now)) {
        memset(f.segments, 0, 4);
        return f;
    }
    sevenseg::encodeCentis(countdown.centis(nowUs), true, f.segments);
    return f;
}

static void updateDisplay(uint32_t now, int64_t nowUs) {
    static Frame shown = {{0xFF, 0xFF, 0xFF, 0xFF}};
    static uint32_t lastMs = 0;
    if (now - lastMs < DISPLAY_REFRESH_MS) return;

    Frame f = buildFrame(now, nowUs);
    if (f == shown) return;
    lastMs = now;
    shown = f;
    display.showSegments(f.segments);
}

static uint32_t stateColor(State state, uint32_t now) {
    switch (state) {
        case State::Ready:   return led::GREEN;
        case State::Running: return led::BLUE;
        case State::Stopped: return led::WHITE;
        default:             return led::blinkOn(now) ? led::RED : led::OFF;
    }
}

static void updateLeds(uint32_t now) {
    static LinkState last[timing::CheckpointRoster::SLOTS] = {LinkState::Unknown, LinkState::Unknown};
    for (int slot = 0; slot < timing::CheckpointRoster::SLOTS; slot++) {
        LinkState link = linkOf(slot, now);
        leds.set(slot, led::linkColor(link));
        if (link != last[slot]) {
            last[slot] = link;
            if (link == LinkState::Lost) Serial.printf("[LINK] check point %c lost\n", 'A' + slot);
        }
    }
    leds.set(2, stateColor(countdown.state(), now));
    leds.update();
}

// ---------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);   // never let logging stall timing when no PC is reading
#endif

    display.begin(DISPLAY_BRIGHTNESS);
    leds.begin(STATUS_LED_PIN, STATUS_LED_COUNT, STATUS_LED_ORDER + NEO_KHZ800, STATUS_LED_BRIGHTNESS);
    leds.selfTest();

    btnReset.begin();
    btnMode.begin();
    btnUp.begin();
    btnDown.begin();

    prefs.begin("bmx-timer", false);
    countdown = timing::Countdown(prefs.getUChar("preset", PRESET_DEFAULT_S),
                                  prefs.getUChar("mode", 0) ? Mode::CountUp : Mode::CountDown);

    initEspNow();
    Serial.printf("[BOOT] countdown timer, MAC %s\n", WiFi.macAddress().c_str());
    Serial.println("[BOOT] on each check point's serial monitor type: pair <this MAC>");
    Serial.printf("[BOOT] count %s, preset %u s\n",
                  countdown.mode() == Mode::CountDown ? "down" : "up", countdown.presetSeconds());
}

void loop() {
    uint32_t now = millis();
    int64_t nowUs = esp_timer_get_time();

    handleEvents(now);
    if (countdown.update(nowUs)) Serial.println("[TIMER] time ran out");
    handleButtons(now);
    saveSettingsIfRested(now);
    updateDisplay(now, nowUs);
    updateLeds(now);
    delay(1);
}
