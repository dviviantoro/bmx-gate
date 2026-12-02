// Checks of the hardware-free logic, run on a computer: tools/run_host_tests.sh
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

#include <gate_protocol.h>
#include <timing_protocol.h>
#include <countdown_logic.h>
#include <zone_detector.h>
#include <battery_level.h>
#include <stdint.h>
#include <string.h>
#include <seven_segment.h>

static void gateProtocol() {
    using namespace gate;
    char m[MAX_MESSAGE]; uint32_t d = 0;
    formatHeartbeat(m, sizeof m, 1); assert(parseBusLine(m, 2, d) == BusMessage::Heartbeat);
    assert(parseBusLine(m, 1, d) == BusMessage::Invalid);
    for (uint32_t v : {RANDOM_DELAY_MIN_MS, 4321u, RANDOM_DELAY_MAX_MS}) {
        formatStart(m, sizeof m, 2, v); assert(parseBusLine(m, 1, d) == BusMessage::Start && d == v);
    }
    for (const char *b : {"", "bmx_gate_1", "bmx_gate_1,", "bmx_gate_1,3000", "bmx_gate_1,1999,", "bmx_gate_1,6001,",
                          "bmx_gate_1,-3000,", "bmx_gate_1,3000x,", "bmx_gate_1,3000,junk", "bmx_gate_10,3000,"})
        assert(parseBusLine(b, 2, d) == BusMessage::Invalid);
    int n = formatLightGo(m, sizeof m, 1);
    assert(isLightGo((const uint8_t *)m, n, 1) && isLightGo((const uint8_t *)m, n + 1, 1));
    assert(!isLightGo((const uint8_t *)m, n, 2) && !isLightGo((const uint8_t *)m, n - 1, 1));
    for (int id : {1, 2}) for (int lamp : {1, 2}) {
        int p = formatLightPing(m, sizeof m, id);
        assert(!isLightGo((const uint8_t *)m, p, lamp) && !isLightGo((const uint8_t *)m, p + 1, lamp));
    }
    formatReply(m, sizeof m, 2); assert(parseBusLine(m, 1, d) == BusMessage::Reply);
}

static void timingProtocol() {
    using namespace timing;
    char m[MAX_MESSAGE]; Message out;
    for (int cp : {1, 2}) {
        int n = formatPing(m, sizeof m, cp);
        assert(parse((const uint8_t *)m, n, out) && out.kind == Kind::Ping && out.cp == cp);
        assert(parse((const uint8_t *)m, n + 1, out) && out.kind == Kind::Ping);          // with NUL, as sent
        for (uint16_t seq : {0, 1, 4242, 65535}) {
            n = formatTrigger(m, sizeof m, cp, seq);
            assert(parse((const uint8_t *)m, n + 1, out));
            assert(out.kind == Kind::Trigger && out.cp == cp && out.seq == seq);
        }
    }
    for (const char *b : {"", "bmx_cp_", "bmx_cp_3,0,", "bmx_cp_1", "bmx_cp_1,", "bmx_cp_1,0", "bmx_cp_1,0,x", "bmx_cp_1,2,",
                          "bmx_cp_1,1,", "bmx_cp_1,1,,", "bmx_cp_1,1,-5,", "bmx_cp_1,1,65536,", "bmx_cp_1,1,12", "bmx_cp_1,1,1x,",
                          "bmx_cp_10,0,", "xbmx_cp_1,0,", "bmx_gate_1,1,"})
        assert(!parse((const uint8_t *)b, strlen(b), out));
    // a go packet for a light must never look like a check point message and vice versa
    gate::formatLightGo(m, sizeof m, 1);
    assert(!parse((const uint8_t *)m, strlen(m), out));
    // long garbage and binary data must not overrun
    uint8_t junk[200]; memset(junk, 'A', sizeof junk); assert(!parse(junk, sizeof junk, out));
    uint8_t zeros[8] = {0}; assert(!parse(zeros, sizeof zeros, out));
}

static void countdown() {
    using namespace timing;
    const int64_t S = 1000000;
    Countdown c(30, Mode::CountDown);
    assert(c.state() == State::Ready && c.centis(0) == 3000);
    assert(!c.onCheckpoint(2, 5 * S));                             // stop before start is ignored
    assert(c.onCheckpoint(1, 10 * S) && c.state() == State::Running);
    assert(!c.onCheckpoint(1, 11 * S));                            // second start ignored
    assert(c.centis(10 * S) == 3000);                              // full preset at the start
    assert(c.centis(12 * S + 345000) == 2766);                     // 30 - 2.345 = 27.655 -> rounds up
    assert(!c.stepPreset(1) && !c.toggleMode());                   // settings locked while running
    assert(c.onCheckpoint(2, 17 * S + 500000) && c.state() == State::Stopped);
    assert(c.centis(99 * S) == 2250);                              // frozen at 30 - 7.5
    assert(!c.onCheckpoint(1, 100 * S) && c.state() == State::Stopped);
    c.reset(); assert(c.state() == State::Ready && c.centis(0) == 3000);

    // expiry
    assert(c.onCheckpoint(1, 0));
    assert(!c.update(29 * S + 990000) && c.state() == State::Running);
    assert(c.update(30 * S) && c.state() == State::Expired && c.centis(31 * S) == 0);
    assert(!c.onCheckpoint(2, 31 * S) && c.state() == State::Expired);

    // count up
    Countdown u(30, Mode::CountUp);
    assert(u.centis(0) == 0);
    assert(u.onCheckpoint(1, 0) && !u.update(1000 * S) && u.state() == State::Running);   // never expires
    assert(u.centis(12 * S + 340000) == 1234 && !u.overflow(50 * S));
    assert(u.centis(150 * S) == 9999 && u.overflow(150 * S));                             // saturates
    assert(u.onCheckpoint(2, 7 * S + 5000) && u.centis(1000 * S) == 700);                 // 7.005 s floors to 7.00

    // settings
    Countdown s(30);
    assert(s.stepPreset(+1) && s.presetSeconds() == 31 && s.stepPreset(-10) && s.presetSeconds() == 21);
    assert(s.stepPreset(-100) && s.presetSeconds() == 1 && !s.stepPreset(-1));
    assert(s.stepPreset(+200) && s.presetSeconds() == 99 && !s.stepPreset(1) && s.centis(0) == 9900);
    assert(s.toggleMode() && s.mode() == Mode::CountUp && s.toggleMode() && s.mode() == Mode::CountDown);
    assert(Countdown(0).presetSeconds() == 1 && Countdown(200).presetSeconds() == 99);
    // clock going backwards must not produce huge numbers
    Countdown b; b.onCheckpoint(1, 100 * S); assert(b.centis(50 * S) == 3000);
}

static void zone() {
    using namespace timing;
    ZoneConfig cfg{2, 300, 2000, 5000};
    // power up with a clear zone, then one rider
    ZoneDetector z(cfg);
    uint32_t t = 0;
    for (; t < 500; t += 33) assert(!z.update(false, t));           // clear: arms after 300 ms
    assert(z.armed());
    assert(!z.update(true, t)); t += 33;                            // first sample is not enough
    assert(z.update(true, t)); t += 33;                             // second one triggers
    for (int i = 0; i < 20; i++, t += 33) assert(!z.update(true, t));   // still crossing: no repeat
    assert(!z.armed());
    for (int i = 0; i < 30; i++, t += 33) z.update(false, t);       // clear ~1 s: held off
    assert(!z.armed());
    for (int i = 0; i < 30; i++, t += 33) z.update(false, t);       // now past the hold-off
    assert(z.armed());

    // a single noisy sample does not trigger and does not break arming
    assert(!z.update(true, t)); t += 33;
    assert(!z.update(false, t)); t += 33;
    assert(!z.update(true, t)); t += 33;
    assert(z.armed());

    // an object that is in view at power-up never triggers, and is reported as blocked
    ZoneDetector w(cfg);
    for (t = 0; t < 20000; t += 33) assert(!w.update(true, t));
    assert(!w.armed() && w.blocked(t));
    for (int i = 0; i < 12; i++, t += 33) w.update(false, t);       // object removed
    assert(w.armed() && !w.blocked(t));

    // blocked is not reported for a short pass
    ZoneDetector v(cfg);
    for (t = 0; t < 500; t += 33) v.update(false, t);
    v.update(true, t); t += 33; assert(v.update(true, t));
    assert(!v.blocked(t + 100));
}

static void battery() {
    BatteryThresholds th{11.4f, 10.8f, 10.2f, 0.15f, 5.0f};
    assert(classifyBattery(12.6f, th) == BatteryLevel::Good && classifyBattery(11.4f, th) == BatteryLevel::Good);
    assert(classifyBattery(11.0f, th) == BatteryLevel::Medium && classifyBattery(10.5f, th) == BatteryLevel::Low);
    assert(classifyBattery(9.0f, th) == BatteryLevel::Critical && classifyBattery(1.0f, th) == BatteryLevel::Unknown);
    // hysteresis: drops at once, climbs only with margin
    BatteryLevel l = nextBatteryLevel(BatteryLevel::Unknown, 12.0f, th); assert(l == BatteryLevel::Good);
    l = nextBatteryLevel(l, 11.3f, th); assert(l == BatteryLevel::Medium);
    l = nextBatteryLevel(l, 11.45f, th); assert(l == BatteryLevel::Medium);     // above 11.4 but inside the margin
    l = nextBatteryLevel(l, 11.6f, th); assert(l == BatteryLevel::Good);
    l = nextBatteryLevel(l, 0.0f, th); assert(l == BatteryLevel::Unknown);      // battery removed
    l = nextBatteryLevel(l, 12.0f, th); assert(l == BatteryLevel::Good);
}

static void display() {
    uint8_t s[4];
    sevenseg::encodeCentis(3005, true, s);
    assert(s[0] == sevenseg::DIGITS[3] && s[1] == (sevenseg::DIGITS[0] | sevenseg::COLON));
    assert(s[2] == sevenseg::DIGITS[0] && s[3] == sevenseg::DIGITS[5]);
    sevenseg::encodeCentis(9999, false, s);
    assert(s[1] == sevenseg::DIGITS[9]);                                         // no colon
    sevenseg::encodeCentis(65535, true, s);                                      // clamps
    assert(s[0] == sevenseg::DIGITS[9] && s[3] == sevenseg::DIGITS[9]);
    sevenseg::encodeCentis(0, true, s);
    assert(s[0] == 0x3F && s[3] == 0x3F);
}

int main() {
    gateProtocol(); timingProtocol(); countdown(); zone(); battery(); display();
    puts("all host checks passed");
}
