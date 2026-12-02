#pragma once
// Decides when an object has crossed the check point's zone, without hardware.
// Feed it one sample per sensor reading: true if something is inside the set
// distance, false otherwise.
//
// It triggers once per crossing:
//  - an object must be seen in `confirmSamples` readings in a row,
//  - after a trigger it re-arms only when the zone has been clear for `clearMs`
//    and at least `holdoffMs` have passed,
//  - after power-up it arms only once the zone is clear, so an object that is
//    always in view can never trigger.

#include <stdint.h>

namespace timing {

struct ZoneConfig {
    uint8_t  confirmSamples;
    uint32_t clearMs;
    uint32_t holdoffMs;
    uint32_t blockedMs;     // object inside the zone this long while not armed = blocked
};

class ZoneDetector {
public:
    explicit ZoneDetector(const ZoneConfig &config) : cfg_(config) {}

    // Returns true exactly once per crossing.
    bool update(bool inZoneSample, uint32_t nowMs) {
        if (inZoneSample) {
            if (!inZone_) inZoneSince_ = nowMs;
            inZone_ = true;
            clearing_ = false;
            if (hits_ < 255) hits_++;
        } else {
            inZone_ = false;
            hits_ = 0;
            if (!clearing_) { clearing_ = true; clearSince_ = nowMs; }
        }

        if (!armed_) {
            bool clearLongEnough = clearing_ && nowMs - clearSince_ >= cfg_.clearMs;
            bool heldOffLongEnough = !triggered_ || nowMs - lastTriggerMs_ >= cfg_.holdoffMs;
            if (clearLongEnough && heldOffLongEnough) armed_ = true;
            return false;
        }

        if (inZoneSample && hits_ >= cfg_.confirmSamples) {
            armed_ = false;
            triggered_ = true;
            lastTriggerMs_ = nowMs;
            return true;
        }
        return false;
    }

    bool armed() const { return armed_; }
    bool inZone() const { return inZone_; }

    // Something has been inside the zone for a long time and the detector cannot arm.
    bool blocked(uint32_t nowMs) const {
        return !armed_ && inZone_ && nowMs - inZoneSince_ >= cfg_.blockedMs;
    }

private:
    ZoneConfig cfg_;
    bool     armed_ = false;
    bool     inZone_ = false;
    bool     clearing_ = false;
    bool     triggered_ = false;
    uint8_t  hits_ = 0;
    uint32_t inZoneSince_ = 0;
    uint32_t clearSince_ = 0;
    uint32_t lastTriggerMs_ = 0;
};

}  // namespace timing
