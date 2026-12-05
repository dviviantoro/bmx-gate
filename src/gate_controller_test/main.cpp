#include <Arduino.h>
#include <ESP_I2S.h>
#include <LittleFS.h>
#include <debounced_button.h>
#include <wav_file.h>
#include "../gate_controller/config.h"   // same pins and volume range as the real firmware

// Bench test of the gate controller's audio output. One WAV file from LittleFS
// plays over and over, without a gap, until you pick another one.
//
//   volume +/- buttons   volume
//   foot switch          next file
//   serial monitor       1-4 pick a file, n next, + / - volume, p pause, ? help
//
// The magnet stays released while this firmware runs. Keep riders off the gate.

namespace {

const char *const FILES[] = {"/test_tone.wav", "/ready.wav", "/go.wav", "/master.wav"};
constexpr size_t   FILE_COUNT    = sizeof(FILES) / sizeof(FILES[0]);
constexpr uint32_t SAMPLE_RATE   = 16000;
constexpr size_t   CHUNK_SAMPLES = 256;    // 16 ms of audio; the buttons are read this often
constexpr uint32_t REPORT_MS     = 5000;

I2SClass i2s;
bool     i2sOk = false;
bool     fsOk = false;

File     file;
size_t   fileIndex = 0;
uint32_t dataStart = 0;
uint32_t dataSize = 0;      // 0 = the selected file cannot be played
uint32_t remaining = 0;
uint32_t plays = 0;
int      volume = VOLUME_DEFAULT;
bool     paused = false;

DebouncedButton volUp(VOL_UP_PIN, BUTTON_DEBOUNCE_MS);
DebouncedButton volDown(VOL_DOWN_PIN, BUTTON_DEBOUNCE_MS);

void report() {
    if (!i2sOk) {
        Serial.println("[TEST] I2S did not start: check I2S_BCLK, I2S_LRC and I2S_DIN in config.h");
    } else if (!fsOk) {
        Serial.println("[TEST] no filesystem. Run: pio run -e gate_controller_test -t uploadfs");
    } else if (dataSize == 0) {
        Serial.printf("[TEST] %s is missing or not 16 kHz mono 16-bit WAV. Run: "
                      "pio run -e gate_controller_test -t uploadfs\n", FILES[fileIndex]);
    } else {
        Serial.printf("[TEST] %s %s, volume %d/%d, played %lu times\n", paused ? "paused" : "playing",
                      FILES[fileIndex], volume, VOLUME_MAX, (unsigned long)plays);
    }
}

void selectFile(size_t index) {
    fileIndex = index % FILE_COUNT;
    dataSize = remaining = plays = 0;
    if (file) file.close();
    if (fsOk) file = LittleFS.open(FILES[fileIndex], "r");
    if (file) {
        dataSize = wav::openData(file, SAMPLE_RATE) & ~1u;
        dataStart = file.position();
        remaining = dataSize;
    }
    report();
}

void changeVolume(int step) {
    volume = constrain(volume + step, 0, VOLUME_MAX);
    report();
}

// Sends the next piece of audio. i2s.write() waits for room in the DMA buffer,
// which paces loop().
void playChunk() {
    static int16_t mono[CHUNK_SAMPLES];
    static int16_t stereo[CHUNK_SAMPLES * 2];
    size_t samples = 0;

    if (!paused && dataSize > 0) {
        if (remaining == 0) {              // end of file: start again
            file.seek(dataStart);
            remaining = dataSize;
            plays++;
        }
        size_t want = remaining < sizeof(mono) ? remaining : sizeof(mono);
        size_t got = file.read((uint8_t *)mono, want) & ~(size_t)1;
        remaining = got == 0 ? 0 : remaining - got;
        samples = got / 2;
    }

    // Same squared volume curve as the real firmware.
    int32_t gain = (volume * volume * 256) / (VOLUME_MAX * VOLUME_MAX);
    for (size_t i = 0; i < samples; i++) {
        int16_t s = (int16_t)((mono[i] * gain) >> 8);
        stereo[2 * i] = stereo[2 * i + 1] = s;
    }

    // Paused or nothing to play: keep sending silence, or the DMA may repeat old audio.
    if (samples == 0) {
        memset(stereo, 0, sizeof(stereo));
        samples = CHUNK_SAMPLES;
    }
    i2s.write((const uint8_t *)stereo, samples * 4);
}

bool pedalPressed(uint32_t now) {
    static bool raw = false, state = false;
    static uint32_t changedAt = 0;
    bool reading = digitalRead(FOOT_PIN) == HIGH;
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

void help() {
    Serial.println("[TEST] keys: 1-4 pick a file, n next, + / - volume, p pause, ? help");
    for (size_t i = 0; i < FILE_COUNT; i++) Serial.printf("         %u = %s\n", (unsigned)(i + 1), FILES[i]);
}

void readSerial() {
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c >= '1' && c < (char)('1' + FILE_COUNT)) selectFile(c - '1');
        else if (c == 'n') selectFile(fileIndex + 1);
        else if (c == '+' || c == '=') changeVolume(+1);
        else if (c == '-') changeVolume(-1);
        else if (c == 'p') { paused = !paused; report(); }
        else if (c == '?') help();
    }
}

}  // namespace

void setup() {
    pinMode(SWITCH_PIN, OUTPUT);
    digitalWrite(SWITCH_PIN, GATE_DROP_LEVEL);   // magnet off, never left floating
    pinMode(FOOT_PIN, INPUT_PULLDOWN);

    Serial.begin(115200);
    volUp.begin();
    volDown.begin();

    delay(1500);    // give the USB serial monitor time to connect
    Serial.println("\n[TEST] gate controller audio test (the magnet stays released)");
    help();

    fsOk = LittleFS.begin(false);
    i2s.setPins(I2S_BCLK, I2S_LRC, I2S_DIN);
    i2sOk = i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);

    selectFile(0);
}

void loop() {
    uint32_t now = millis();
    static uint32_t reportedAt = 0;

    if (volUp.pressed(now))   changeVolume(+1);
    if (volDown.pressed(now)) changeVolume(-1);
    if (pedalPressed(now))    selectFile(fileIndex + 1);
    readSerial();

    if (now - reportedAt >= REPORT_MS) {
        reportedAt = now;
        report();
    }

    if (i2sOk) playChunk();
    else delay(20);
}
