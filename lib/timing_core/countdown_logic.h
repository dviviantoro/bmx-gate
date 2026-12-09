#pragma once
// State machine of the countdown timer, without any hardware.
//
//   Ready --first check point--> Running --the other check point--> Stopped
//                                   |
//                                   +-- count-down reaches zero --> Expired
//   reset() returns to Ready from any state.
//
// The check points are identical: whichever is crossed first starts the timer and
// the other one stops it, so riders can go in either direction.
//
// Times are in microseconds from a free-running clock chosen by the caller.

#include <stdint.h>

namespace timing {

enum class Mode  : uint8_t { CountDown, CountUp };
enum class State : uint8_t { Ready, Running, Stopped, Expired };

class Countdown {
public:
    static constexpr uint16_t MAX_CENTIS = 9999;    // display shows 99.99 s at most
    static constexpr uint8_t  MIN_PRESET_S = 1;
    static constexpr uint8_t  MAX_PRESET_S = 99;

    explicit Countdown(uint8_t presetSeconds = 30, Mode mode = Mode::CountDown)
        : preset_(clampPreset(presetSeconds)), mode_(mode) {}

    State   state() const { return state_; }
    Mode    mode() const { return mode_; }
    uint8_t presetSeconds() const { return preset_; }

    // Settings only change while Ready. Each returns true if something changed.
    bool stepPreset(int delta) {
        if (state_ != State::Ready) return false;
        uint8_t next = clampPreset((int)preset_ + delta);
        if (next == preset_) return false;
        preset_ = next;
        return true;
    }
    bool toggleMode() {
        if (state_ != State::Ready) return false;
        mode_ = mode_ == Mode::CountDown ? Mode::CountUp : Mode::CountDown;
        return true;
    }

    void reset() { state_ = State::Ready; startUs_ = stopUs_ = 0; startedBy_ = -1; }

    // The check point `source` (any small number that identifies it) was crossed
    // at `nowUs`. Returns true if the state changed. The first crossing starts the
    // timer; the next crossing by a different check point stops it. Everything else
    // is ignored.
    bool onCheckpoint(int source, int64_t nowUs) {
        if (state_ == State::Ready) {
            state_ = State::Running; startUs_ = nowUs; startedBy_ = source;
            return true;
        }
        if (state_ == State::Running && source != startedBy_) {
            state_ = State::Stopped; stopUs_ = nowUs;
            return true;
        }
        return false;
    }

    // Call regularly. Returns true if the count-down just ran out.
    bool update(int64_t nowUs) {
        if (state_ == State::Running && mode_ == Mode::CountDown && elapsedUs(nowUs) >= presetUs()) {
            state_ = State::Expired;
            return true;
        }
        return false;
    }

    // What the display should show, in hundredths of a second (0..9999).
    uint16_t centis(int64_t nowUs) const {
        int64_t e = elapsedUs(nowUs);
        int64_t value;
        if (mode_ == Mode::CountDown) {
            int64_t remaining = presetUs() - e;
            if (remaining < 0) remaining = 0;
            value = (remaining + 9999) / 10000;           // round up: shows the full preset at the start
        } else {
            value = e / 10000;
        }
        return value > MAX_CENTIS ? MAX_CENTIS : (uint16_t)value;
    }

    // Count-up only: the elapsed time no longer fits on the display.
    bool overflow(int64_t nowUs) const {
        return mode_ == Mode::CountUp && elapsedUs(nowUs) / 10000 > MAX_CENTIS;
    }

private:
    static uint8_t clampPreset(int s) {
        return s < MIN_PRESET_S ? MIN_PRESET_S : s > MAX_PRESET_S ? MAX_PRESET_S : (uint8_t)s;
    }
    int64_t presetUs() const { return (int64_t)preset_ * 1000000; }

    int64_t elapsedUs(int64_t nowUs) const {
        switch (state_) {
            case State::Running: return nowUs > startUs_ ? nowUs - startUs_ : 0;
            case State::Stopped: return stopUs_ > startUs_ ? stopUs_ - startUs_ : 0;
            case State::Expired: return presetUs();
            default:             return 0;
        }
    }

    State   state_ = State::Ready;
    uint8_t preset_;
    Mode    mode_;
    int64_t startUs_ = 0;
    int64_t stopUs_ = 0;
    int     startedBy_ = -1;
};

}  // namespace timing
