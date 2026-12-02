#pragma once
// The timer's list of check points. The check points are identical, so the timer
// learns them by id: the first id it hears gets slot 0, the next one slot 1.

#include <stdint.h>

namespace timing {

class CheckpointRoster {
public:
    static constexpr int SLOTS = 2;

    // The slot of this id, adding it if there is room. -1 if both slots belong to
    // other check points.
    int slotFor(uint32_t id) {
        for (int i = 0; i < count_; i++) if (ids_[i] == id) return i;
        if (count_ >= SLOTS) return -1;
        ids_[count_] = id;
        return count_++;
    }

    int count() const { return count_; }

private:
    uint32_t ids_[SLOTS] = {};
    int      count_ = 0;
};

}  // namespace timing
