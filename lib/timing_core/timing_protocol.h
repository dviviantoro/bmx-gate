#pragma once
// ESP-NOW messages from a check point to the countdown timer.
// Plain C++ with no Arduino dependency, so both firmwares share it and it can be
// tested on a computer. <id> is the check point's own id, 8 hex digits.
//
//   "bmx_cp,<id>,0,"         ping, every second: shows the link is alive
//   "bmx_cp,<id>,1,<seq>,"   the check point was crossed; <seq> lets the timer drop
//                            retransmissions of the same crossing

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace timing {

constexpr uint8_t ESPNOW_CHANNEL = 1;   // both ends must be on the same WiFi channel
constexpr size_t  MAX_MESSAGE    = 32;  // including the terminating NUL

inline int formatPing(char *out, size_t cap, uint32_t id) {
    return snprintf(out, cap, "bmx_cp,%08lx,0,", (unsigned long)id);
}

inline int formatTrigger(char *out, size_t cap, uint32_t id, uint16_t seq) {
    return snprintf(out, cap, "bmx_cp,%08lx,1,%u,", (unsigned long)id, (unsigned)seq);
}

enum class Kind : uint8_t { Ping, Trigger };

struct Message {
    Kind     kind = Kind::Ping;
    uint32_t id = 0;
    uint16_t seq = 0;
};

// Parses a received packet. `data` need not be NUL-terminated. Returns false for
// anything that is not a well-formed message.
inline bool parse(const uint8_t *data, size_t len, Message &out) {
    char buf[MAX_MESSAGE];
    size_t n = 0;
    while (n < len && n < sizeof(buf) - 1 && data[n] != '\0') { buf[n] = (char)data[n]; n++; }
    buf[n] = '\0';

    if (strncmp(buf, "bmx_cp,", 7) != 0) return false;
    const char *p = buf + 7;

    uint32_t id = 0;
    for (int i = 0; i < 8; i++, p++) {
        char c = *p;
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return false;
        id = (id << 4) | digit;
    }
    if (*p != ',') return false;
    p++;

    Message m;
    m.id = id;
    if (strcmp(p, "0,") == 0) {
        m.kind = Kind::Ping;
    } else if (p[0] == '1' && p[1] == ',' && p[2] >= '0' && p[2] <= '9') {
        char *end = nullptr;
        unsigned long seq = strtoul(p + 2, &end, 10);
        if (strcmp(end, ",") != 0 || seq > 65535) return false;
        m.kind = Kind::Trigger;
        m.seq = (uint16_t)seq;
    } else {
        return false;
    }
    out = m;
    return true;
}

}  // namespace timing
