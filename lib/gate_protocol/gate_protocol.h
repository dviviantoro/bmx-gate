#pragma once
// Messages shared by the gate controller and the light indicator.
// Plain C++ with no Arduino dependency, so both firmwares use the same code.
//
//   ESP-NOW  controller -> light       "<name>,1,"             go
//   ESP-NOW  controller -> light       "<name>,0,"             link check, no action
//   RS-485   master     -> slave       "<name>,you_are_slave,"   heartbeat
//   RS-485   master     -> slave       "<name>,<delay ms>,"      start a run
//   RS-485   slave      -> master      "<name>,ack,"             answers a heartbeat

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace gate {

constexpr uint8_t  ESPNOW_CHANNEL = 1;        // both ends must be on the same WiFi channel
constexpr uint32_t RS485_BAUD     = 115200;
constexpr size_t   MAX_MESSAGE    = 48;       // including the terminating NUL

constexpr uint32_t RANDOM_DELAY_MIN_MS = 2000;
constexpr uint32_t RANDOM_DELAY_MAX_MS = 6000;

inline const char *name(int gateId) { return gateId == 1 ? "bmx_gate_1" : "bmx_gate_2"; }
inline int peerOf(int gateId)       { return gateId == 1 ? 2 : 1; }

// Each format function returns the text length, without the NUL.
inline int formatLightGo(char *out, size_t cap, int gateId) {
    return snprintf(out, cap, "%s,1,", name(gateId));
}

// The radio acknowledges delivery by itself, so the light ignores this packet.
inline int formatLightPing(char *out, size_t cap, int gateId) {
    return snprintf(out, cap, "%s,0,", name(gateId));
}

inline int formatHeartbeat(char *out, size_t cap, int gateId) {
    return snprintf(out, cap, "%s,you_are_slave,", name(gateId));
}

inline int formatReply(char *out, size_t cap, int gateId) {
    return snprintf(out, cap, "%s,ack,", name(gateId));
}

inline int formatStart(char *out, size_t cap, int gateId, uint32_t delayMs) {
    return snprintf(out, cap, "%s,%lu,", name(gateId), (unsigned long)delayMs);
}

// True if `data` is a "go" packet for this gate. `data` need not be NUL-terminated.
inline bool isLightGo(const uint8_t *data, size_t len, int gateId) {
    char expected[MAX_MESSAGE];
    int n = formatLightGo(expected, sizeof(expected), gateId);
    return len >= (size_t)n && memcmp(data, expected, n) == 0;
}

enum class BusMessage : uint8_t { Invalid, Heartbeat, Start, Reply };

// Parses one RS-485 line. Only lines from the other gate are accepted, which also
// drops our own echo and most line noise. `delayMs` is set only for Start.
inline BusMessage parseBusLine(const char *line, int myGateId, uint32_t &delayMs) {
    const char *peer = name(peerOf(myGateId));
    size_t peerLen = strlen(peer);
    if (strncmp(line, peer, peerLen) != 0 || line[peerLen] != ',') return BusMessage::Invalid;

    const char *field = line + peerLen + 1;
    if (strcmp(field, "you_are_slave,") == 0) return BusMessage::Heartbeat;
    if (strcmp(field, "ack,") == 0) return BusMessage::Reply;

    if (*field < '0' || *field > '9') return BusMessage::Invalid;
    char *end = nullptr;
    unsigned long value = strtoul(field, &end, 10);
    if (strcmp(end, ",") != 0) return BusMessage::Invalid;   // truncated or trailing junk
    if (value < RANDOM_DELAY_MIN_MS || value > RANDOM_DELAY_MAX_MS) return BusMessage::Invalid;

    delayMs = (uint32_t)value;
    return BusMessage::Start;
}

}  // namespace gate
