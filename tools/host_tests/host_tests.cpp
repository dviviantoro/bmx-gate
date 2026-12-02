// Checks of the hardware-free logic, run on a computer: tools/run_host_tests.sh
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <initializer_list>

#include <gate_protocol.h>
#include <start_coordinator.h>
#include <timing_protocol.h>
#include <checkpoint_roster.h>
#include <countdown_logic.h>
#include <zone_detector.h>
#include <battery_level.h>
#include <mac_address.h>
#include <seven_segment.h>

// ---------------------------------------------------------------------------------
// Gate messages
// ---------------------------------------------------------------------------------

static void gateProtocol() {
    using namespace gate;
    char m[MAX_MESSAGE]; BusMessage out;

    formatPresence(m, sizeof m, 0xDEADBEEF);
    assert(parseBus(m, out) && out.kind == BusKind::Presence && out.from == 0xDEADBEEF);
    formatPresence(m, sizeof m, 0x0000002A);
    assert(!strcmp(m, "bmx,0000002a,P,") && parseBus(m, out) && out.from == 0x2A);

    for (uint32_t d : {RANDOM_DELAY_MIN_MS, 4321u, RANDOM_DELAY_MAX_MS}) {
        formatStart(m, sizeof m, 0x12345678, d, 65535);
        assert(parseBus(m, out) && out.kind == BusKind::Start && out.from == 0x12345678 && out.delayMs == d && out.nonce == 65535);
    }
    formatAck(m, sizeof m, 0xABCDEF01, 0);
    assert(parseBus(m, out) && out.kind == BusKind::Ack && out.from == 0xABCDEF01 && out.nonce == 0);
    assert(parseBus("bmx,ABCDEF01,A,7,", out) && out.from == 0xABCDEF01);        // upper case id is fine

    for (const char *b : {"", "bmx", "bmx,", "bmx,1234567,P,", "bmx,123456789,P,", "bmx,1234567g,P,", "bmx,12345678,P", "bmx,12345678,P,x",
                          "bmx,12345678,Q,", "bmx,12345678,S,3000,5", "bmx,12345678,S,3000,5,x", "bmx,12345678,S,1999,5,",
                          "bmx,12345678,S,6001,5,", "bmx,12345678,S,-3000,5,", "bmx,12345678,S,3000,65536,", "bmx,12345678,S,3000,,",
                          "bmx,12345678,S,,5,", "bmx,12345678,S,3000x,5,", "bmx,12345678,A,", "bmx,12345678,A,99999999999,",
                          "xbmx,12345678,P,", "bmx_cp,12345678,0,", "bmx_gate_1,3000,"})
        assert(!parseBus(b, out));

    int n = formatLightGo(m, sizeof m);
    assert(isLightGo((const uint8_t *)m, n) && isLightGo((const uint8_t *)m, n + 1) && !isLightGo((const uint8_t *)m, n - 1));
    n = formatLightPing(m, sizeof m);
    assert(!isLightGo((const uint8_t *)m, n) && !isLightGo((const uint8_t *)m, n + 1) && !isLightGo((const uint8_t *)m, 0));
}

// ---------------------------------------------------------------------------------
// Two controllers on a bus: who starts, repeats, lost messages, simultaneous pedals
// ---------------------------------------------------------------------------------

using gate::StartCoordinator;
using Role = StartCoordinator::Role;

struct Node {
    uint32_t id;
    StartCoordinator c;
    bool running = false;          // a run is under way
    uint32_t delayMs = 0;          // the delay it runs with
    int runsStarted = 0;
    int acksSent = 0;
    explicit Node(uint32_t i) : id(i), c(i) {}

    // returns the START to put on the bus, if one is due
    bool pedal(uint16_t nonce, uint32_t delay, uint32_t now) {
        if (!c.beginAsMaster(nonce, delay, now)) return false;
        running = true; delayMs = delay; runsStarted++;     // master starts as soon as it has sent
        return true;
    }
    // receive a START; returns true if an ACK must be sent
    bool receiveStart(uint32_t from, uint16_t nonce, uint32_t delay, uint32_t now, bool canYield = true) {
        auto d = c.onStart(from, nonce, delay, canYield, now);
        if (d.beginRun) { running = true; delayMs = d.delayMs; runsStarted++; }
        if (d.sendAck) acksSent++;
        return d.sendAck;
    }
    void finish() { c.finish(); running = false; }
};

static void startCoordinator() {
    const uint32_t A = 5, B = 9;     // A has the lower id

    {   // one pedal: the other gate follows, then the repeats stop
        Node a(A), b(B); uint32_t t = 1000;
        assert(a.pedal(100, 4000, t) && a.c.role() == Role::Master);
        assert(a.c.shouldResend(t) && a.c.sends() == 1);
        assert(b.receiveStart(A, 100, 4000, t + 2) && b.c.role() == Role::Slave && b.running && b.delayMs == 4000);
        a.c.onAck(B, 100);
        assert(a.c.acked() && !a.c.shouldResend(t + 1000));
        assert(!b.pedal(7, 3000, t + 50));                        // a controller already in a run cannot start another
    }
    {   // the START is lost twice: it is repeated every 80 ms, never earlier
        Node a(A), b(B); uint32_t t = 0;
        a.pedal(1, 3000, t);
        assert(a.c.shouldResend(t));                              // lost
        assert(!a.c.shouldResend(t + 79));
        assert(a.c.shouldResend(t + 80));                         // lost
        assert(!a.c.shouldResend(t + 100));
        assert(a.c.shouldResend(t + 160));
        assert(b.receiveStart(A, 1, 3000, t + 162) && b.running);
        a.c.onAck(B, 1);
        assert(!a.c.shouldResend(t + 1000));
    }
    {   // only the ACK is lost: the repeat is acknowledged again but does not restart the run
        Node a(A), b(B); uint32_t t = 0;
        a.pedal(2, 5000, t); a.c.shouldResend(t);
        assert(b.receiveStart(A, 2, 5000, t + 1) && b.runsStarted == 1);
        assert(a.c.shouldResend(t + 80));
        assert(b.receiveStart(A, 2, 5000, t + 81) && b.runsStarted == 1 && b.acksSent == 2);
    }
    {   // nobody answers: it gives up after 8 sends and runs alone
        Node a(A); uint32_t t = 0; int sent = 0;
        a.pedal(3, 2500, t);
        for (uint32_t k = 0; k < 100; k++) if (a.c.shouldResend(t + k * 80)) sent++;
        assert(sent == StartCoordinator::MAX_SENDS && !a.c.acked() && a.running);
    }
    {   // both pedals at once: the lower id stays master, the other follows its delay
        Node a(A), b(B); uint32_t t = 0;
        a.pedal(10, 3000, t); b.pedal(20, 5500, t);
        a.c.shouldResend(t); b.c.shouldResend(t);
        assert(!a.receiveStart(B, 20, 5500, t + 2));              // A ignores B
        assert(a.c.role() == Role::Master && a.delayMs == 3000);
        assert(b.receiveStart(A, 10, 3000, t + 2));               // B yields and acknowledges
        assert(b.c.role() == Role::Slave && b.delayMs == 3000 && b.runsStarted == 2);
        a.c.onAck(B, 10);
        assert(a.c.acked() && !b.c.shouldResend(t + 500));        // B stops repeating its own START
    }
    {   // both pedals at once and the first STARTs collide: a repeat gets through and settles it
        Node a(A), b(B); uint32_t t = 0;
        a.pedal(10, 3000, t); b.pedal(20, 5500, t);
        a.c.shouldResend(t); b.c.shouldResend(t);                 // both lost in the collision
        assert(!a.c.shouldResend(t + 79) && !b.c.shouldResend(t + 79));
        assert(b.c.shouldResend(t + 80));                         // B repeats first; A hears it and ignores it
        assert(!a.receiveStart(B, 20, 5500, t + 82) && a.c.role() == Role::Master);
        assert(a.c.shouldResend(t + 83));                         // A repeats; B yields
        assert(b.receiveStart(A, 10, 3000, t + 85) && b.c.role() == Role::Slave && b.delayMs == 3000);
    }
    {   // too late to yield: a run that has reached "go" is never taken over
        Node a(A), b(B); uint32_t t = 0;
        b.pedal(20, 5500, t);
        assert(!b.receiveStart(A, 10, 3000, t + 6000, /*canYield*/ false));
        assert(b.c.role() == Role::Master && b.delayMs == 5500);
    }
    {   // a follower ignores a second master while it follows the first
        Node a(A), b(B);
        assert(b.receiveStart(A, 1, 3000, 0));
        assert(!b.receiveStart(0x77, 9, 4000, 10) && b.delayMs == 3000);
    }
    {   // our own echo on the bus is ignored
        Node a(A); a.pedal(1, 3000, 0);
        assert(!a.receiveStart(A, 1, 3000, 1) && a.runsStarted == 1);
        a.c.onAck(A, 1); assert(!a.c.acked());
    }
    {   // after a run: a late repeat is not a new run, a new nonce is
        Node a(A), b(B);
        assert(b.receiveStart(A, 50, 3000, 0)); b.finish();
        assert(b.c.role() == Role::None);
        assert(b.receiveStart(A, 50, 3000, 15000) && b.runsStarted == 1);   // repeat: only acknowledged
        assert(b.receiveStart(A, 51, 4000, 16000) && b.runsStarted == 2 && b.delayMs == 4000);
    }
    {   // a wrong acknowledgement does not count
        Node a(A); a.pedal(5, 3000, 0);
        a.c.onAck(B, 6); assert(!a.c.acked());
        a.c.onAck(B, 5); assert(a.c.acked());
    }
    {   // millis() wrapping around must not break the timing
        Node a(A); uint32_t t = 0xFFFFFFF0u;
        a.pedal(1, 3000, t);
        assert(a.c.shouldResend(t) && !a.c.shouldResend(t + 40) && a.c.shouldResend(t + 80));
    }
}

// ---------------------------------------------------------------------------------
// Check point messages, the roster and the timer
// ---------------------------------------------------------------------------------

static void timingProtocol() {
    using namespace timing;
    char m[MAX_MESSAGE]; Message out;
    for (uint32_t id : {1u, 0xCAFEF00Du, 0xFFFFFFFFu}) {
        int n = formatPing(m, sizeof m, id);
        assert(parse((const uint8_t *)m, n, out) && out.kind == Kind::Ping && out.id == id);
        assert(parse((const uint8_t *)m, n + 1, out) && out.id == id);              // with NUL, as sent
        for (uint16_t seq : {0, 1, 4242, 65535}) {
            n = formatTrigger(m, sizeof m, id, seq);
            assert(n < (int)MAX_MESSAGE && parse((const uint8_t *)m, n + 1, out));
            assert(out.kind == Kind::Trigger && out.id == id && out.seq == seq);
        }
    }
    for (const char *b : {"", "bmx_cp,", "bmx_cp,1234567,0,", "bmx_cp,123456789,0,", "bmx_cp,1234567g,0,", "bmx_cp,12345678", "bmx_cp,12345678,",
                          "bmx_cp,12345678,0", "bmx_cp,12345678,0,x", "bmx_cp,12345678,2,", "bmx_cp,12345678,1,", "bmx_cp,12345678,1,,",
                          "bmx_cp,12345678,1,-5,", "bmx_cp,12345678,1,65536,", "bmx_cp,12345678,1,12", "bmx_cp,12345678,1,1x,",
                          "xbmx_cp,12345678,0,", "bmx_cp_1,0,", "bmx,12345678,P,", "bmx_light,1,"})
        assert(!parse((const uint8_t *)b, strlen(b), out));
    uint8_t junk[200]; memset(junk, 'A', sizeof junk); assert(!parse(junk, sizeof junk, out));
    uint8_t zeros[8] = {0}; assert(!parse(zeros, sizeof zeros, out));
    // messages of the two systems never mix
    gate::formatLightGo(m, sizeof m); assert(!parse((const uint8_t *)m, strlen(m), out));
    formatPing(m, sizeof m, 7); gate::BusMessage bm; assert(!gate::parseBus(m, bm) && !gate::isLightGo((const uint8_t *)m, strlen(m)));
}

static void roster() {
    timing::CheckpointRoster r;
    assert(r.slotFor(111) == 0 && r.slotFor(222) == 1 && r.slotFor(111) == 0 && r.slotFor(222) == 1);
    assert(r.slotFor(333) == -1 && r.slotFor(333) == -1 && r.count() == 2);
}

static void countdown() {
    using namespace timing;
    const int64_t S = 1000000;
    Countdown c(30, Mode::CountDown);
    assert(c.state() == State::Ready && c.centis(0) == 3000);
    assert(c.onCheckpoint(0, 10 * S) && c.state() == State::Running);          // either check point can start
    assert(!c.onCheckpoint(0, 11 * S) && c.state() == State::Running);         // the same one again does nothing
    assert(c.centis(10 * S) == 3000 && c.centis(12 * S + 345000) == 2766);
    assert(!c.stepPreset(1) && !c.toggleMode());
    assert(c.onCheckpoint(1, 17 * S + 500000) && c.state() == State::Stopped); // the other one stops it
    assert(c.centis(99 * S) == 2250);
    assert(!c.onCheckpoint(0, 100 * S) && !c.onCheckpoint(1, 100 * S) && c.state() == State::Stopped);
    c.reset();
    assert(c.state() == State::Ready && c.centis(0) == 3000);

    // the other direction
    assert(c.onCheckpoint(1, 0) && !c.onCheckpoint(1, S) && c.onCheckpoint(0, 5 * S) && c.state() == State::Stopped);
    assert(c.centis(0) == 2500);
    c.reset();

    // expiry
    assert(c.onCheckpoint(0, 0));
    assert(!c.update(29 * S + 990000) && c.state() == State::Running);
    assert(c.update(30 * S) && c.state() == State::Expired && c.centis(31 * S) == 0);
    assert(!c.onCheckpoint(1, 31 * S) && c.state() == State::Expired);
    c.reset();
    assert(c.onCheckpoint(1, 100 * S) && c.state() == State::Running);        // after a reset it starts again, from either one

    // count up
    Countdown u(30, Mode::CountUp);
    assert(u.centis(0) == 0);
    assert(u.onCheckpoint(0, 0) && !u.update(1000 * S) && u.state() == State::Running);
    assert(u.centis(12 * S + 340000) == 1234 && !u.overflow(50 * S));
    assert(u.centis(150 * S) == 9999 && u.overflow(150 * S));
    assert(u.onCheckpoint(1, 7 * S + 5000) && u.centis(1000 * S) == 700);

    // settings
    Countdown s(30);
    assert(s.stepPreset(+1) && s.presetSeconds() == 31 && s.stepPreset(-10) && s.presetSeconds() == 21);
    assert(s.stepPreset(-100) && s.presetSeconds() == 1 && !s.stepPreset(-1));
    assert(s.stepPreset(+200) && s.presetSeconds() == 99 && !s.stepPreset(1) && s.centis(0) == 9900);
    assert(s.toggleMode() && s.mode() == Mode::CountUp && s.toggleMode() && s.mode() == Mode::CountDown);
    assert(Countdown(0).presetSeconds() == 1 && Countdown(200).presetSeconds() == 99);
    Countdown b; b.onCheckpoint(0, 100 * S); assert(b.centis(50 * S) == 3000);
}

static void zone() {
    using namespace timing;
    ZoneConfig cfg{2, 300, 2000, 5000};
    ZoneDetector z(cfg);
    uint32_t t = 0;
    for (; t < 500; t += 33) assert(!z.update(false, t));
    assert(z.armed());
    assert(!z.update(true, t)); t += 33;
    assert(z.update(true, t)); t += 33;
    for (int i = 0; i < 20; i++, t += 33) assert(!z.update(true, t));
    assert(!z.armed());
    for (int i = 0; i < 30; i++, t += 33) z.update(false, t);
    assert(!z.armed());
    for (int i = 0; i < 30; i++, t += 33) z.update(false, t);
    assert(z.armed());
    assert(!z.update(true, t)); t += 33;
    assert(!z.update(false, t)); t += 33;
    assert(!z.update(true, t)); t += 33;
    assert(z.armed());

    ZoneDetector w(cfg);
    for (t = 0; t < 20000; t += 33) assert(!w.update(true, t));
    assert(!w.armed() && w.blocked(t));
    for (int i = 0; i < 12; i++, t += 33) w.update(false, t);
    assert(w.armed() && !w.blocked(t));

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
    BatteryLevel l = nextBatteryLevel(BatteryLevel::Unknown, 12.0f, th); assert(l == BatteryLevel::Good);
    l = nextBatteryLevel(l, 11.3f, th); assert(l == BatteryLevel::Medium);
    l = nextBatteryLevel(l, 11.45f, th); assert(l == BatteryLevel::Medium);
    l = nextBatteryLevel(l, 11.6f, th); assert(l == BatteryLevel::Good);
    l = nextBatteryLevel(l, 0.0f, th); assert(l == BatteryLevel::Unknown);
    l = nextBatteryLevel(l, 12.0f, th); assert(l == BatteryLevel::Good);
}

static void macAddress() {
    uint8_t m[6]; char text[18];
    assert(parseMac("AA:BB:CC:DD:EE:FF", m) && m[0] == 0xAA && m[5] == 0xFF);
    assert(parseMac("  5c-cf-7f-7d-6c-4a \r\n", m) && m[0] == 0x5C && m[5] == 0x4A);
    formatMac(m, text); assert(!strcmp(text, "5C:CF:7F:7D:6C:4A"));
    assert(!macIsZero(m));
    uint8_t zero[6] = {0}; assert(macIsZero(zero));
    uint8_t keep[6] = {1, 2, 3, 4, 5, 6};
    for (const char *b : {"", "AA:BB:CC:DD:EE", "AA:BB:CC:DD:EE:FF:00", "AA:BB:CC:DD:EE:GG", "AABBCCDDEEFF", "AA:BB:CC:DD:EE:F", "AA BB CC DD EE FF", "AA:BB:CC:DD:EE:FF x"}) {
        assert(!parseMac(b, keep));
        assert(keep[0] == 1 && keep[5] == 6);                                   // a bad address leaves the output alone
    }
}

static void display() {
    uint8_t s[4];
    sevenseg::encodeCentis(3005, true, s);
    assert(s[0] == sevenseg::DIGITS[3] && s[1] == (sevenseg::DIGITS[0] | sevenseg::COLON));
    assert(s[2] == sevenseg::DIGITS[0] && s[3] == sevenseg::DIGITS[5]);
    sevenseg::encodeCentis(9999, false, s); assert(s[1] == sevenseg::DIGITS[9]);
    sevenseg::encodeCentis(65535, true, s); assert(s[0] == sevenseg::DIGITS[9] && s[3] == sevenseg::DIGITS[9]);
    sevenseg::encodeCentis(0, true, s); assert(s[0] == 0x3F && s[3] == 0x3F);
}

int main() {
    gateProtocol(); startCoordinator(); timingProtocol(); roster(); countdown(); zone(); battery(); macAddress(); display();
    puts("all host checks passed");
}
