#pragma once
// ESP-NOW messages from a check point to the countdown timer.
// Plain C++ with no Arduino dependency, so both firmwares share it and it can be
// tested on a computer.
//
//   "bmx_cp_N,0,"         ping, every second: shows the link is alive
//   "bmx_cp_N,1,<seq>,"   check point N was crossed; <seq> lets the timer drop
//                         retransmissions of the same crossing

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace timing {

constexpr uint8_t ESPNOW_CHANNEL = 1;   // both ends must be on the same WiFi channel
constexpr size_t  MAX_MESSAGE    = 32;  // including the terminating NUL

inline const char *name(int cp) { return cp == 1 ? "bmx_cp_1" : "bmx_cp_2"; }

inline int formatPing(char *out, size_t cap, int cp) {
    return snprintf(out, cap, "%s,0,", name(cp));
}

inline int formatTrigger(char *out, size_t cap, int cp, uint16_t seq) {
    return snprintf(out, cap, "%s,1,%u,", name(cp), (unsigned)seq);
}

enum class Kind : uint8_t { Ping, Trigger };

struct Message {
    Kind     kind = Kind::Ping;
    int      cp = 0;
    uint16_t seq = 0;
};

// Parses a received packet. `data` need not be NUL-terminated. Returns false for
// anything that is not a well-formed message from check point 1 or 2.
inline bool parse(const uint8_t *data, size_t len, Message &out) {
    char buf[MAX_MESSAGE];
    size_t n = 0;
    while (n < len && n < sizeof(buf) - 1 && data[n] != '\0') { buf[n] = (char)data[n]; n++; }
    buf[n] = '\0';

    for (int cp = 1; cp <= 2; cp++) {
        const char *prefix = name(cp);
        size_t plen = strlen(prefix);
        if (strncmp(buf, prefix, plen) != 0 || buf[plen] != ',') continue;

        const char *rest = buf + plen + 1;
        if (strcmp(rest, "0,") == 0) {
            out.kind = Kind::Ping; out.cp = cp; out.seq = 0;
            return true;
        }
        if (rest[0] == '1' && rest[1] == ',' && rest[2] >= '0' && rest[2] <= '9') {
            char *end = nullptr;
            unsigned long seq = strtoul(rest + 2, &end, 10);
            if (strcmp(end, ",") != 0 || seq > 65535) return false;
            out.kind = Kind::Trigger; out.cp = cp; out.seq = (uint16_t)seq;
            return true;
        }
        return false;
    }
    return false;
}

}  // namespace timing
