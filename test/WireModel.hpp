/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * WireModel.hpp: a monitor at the two wires of its data line, from the tests of macOS's display driver (DataLineTests.mm). It sees the wires alone, as a real one does: starts, stops and bits are what they are on the wires, and it measures
 * each time between them against the I2C specification's for 100 kHz. A wire moves only if the pin's function is GPIO, and the wires of the other port and of the power chip must not move */
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
struct Wires {
    const uint32_t port; unsigned long &now;
    uint32_t functions = 0x1111, data = 0x30, direction = 0x3f;
    uint8_t registers[256] = {}, answersAt = 0x54;
    std::vector<uint8_t> edid;                                                  // empty: nobody is there
    std::vector<std::pair<uint32_t, uint8_t>> turned;                           // the so-manieth byte of it that is sent comes with these bits turned
    uint32_t holds = 0;                                                         // microseconds that it holds the clock after each byte
    bool isStuck = false;
    uint32_t sent = 0, segment = 0; uint8_t at = 0, place = 0;
    bool pullsData = false, pullsClock = false, clock = true, wire = true, isOn = false, isSending = false, isAddressed = false, isOver = false;
    uint32_t bits = 0, shift = 0, bytes = 0, out = 0;
    uint64_t lastRise = 0, lastFall = 0, lastData = 0, lastStart = 0, lastStop = 0, heldUntil = 0;
    std::vector<std::pair<uint8_t, uint8_t>> writes; std::string wrong;

    Wires(uint32_t p, unsigned long &time) : port(p), now(time) {}
    virtual ~Wires() {}
    virtual void asked() {}                                                     // its registers are about to be read
    void fault(const std::string &what) { if (wrong.size() < 400) { wrong += what + " at " + std::to_string(now) + "; "; } }
    uint32_t mask(uint32_t which) const { return which << 2 * port; }
    bool isOurs(uint32_t which) const { return (functions >> (8 * port + (which == 2 ? 4 : 0)) & 0xf) == 0; }
    bool drives(uint32_t which) const { return isOurs(which) && (direction & mask(which)) == 0; }
    bool level(uint32_t which) const { return !(drives(which) && (data & mask(which)) == 0) && !(which == 1 ? pullsClock : pullsData); }
    void next()
    {
        const uint32_t from = 256 * segment + place++; out = from < edid.size() ? edid[from] : 0xff;
        for (const auto &one : turned) { out ^= one.first == sent ? one.second : 0; }
        sent++;
    }
    void setFunction(uint32_t value)
    {
        if (((value ^ functions) & ~(0xffu << 8 * port)) != 0) { fault("another pin's function"); }
        const bool c = level(1), d = level(2); functions = value; if (c != level(1) || d != level(2)) { fault("a wire moved with the pins' function"); }
    }
    uint32_t line(uint32_t offset) const { return offset == 0x28 ? direction : (data & ~mask(3)) | (level(1) ? mask(1) : 0) | (level(2) ? mask(2) : 0); }
    void setLine(uint32_t offset, uint32_t value)
    {
        uint32_t &old = offset == 0x24 ? data : direction; if (((value ^ old) & ~mask(3)) != 0) { fault("another pin's line"); }
        old = value; for (uint32_t which : { 1u, 2u }) { if (drives(which) && (data & mask(which)) != 0) { fault("a wire driven high"); } }
        look();
    }
    void waited() { if (pullsClock && now >= heldUntil) { pullsClock = false; look(); } }
    void atLeast(uint64_t since, uint32_t least, const char *what) { if (now - since < least) { fault(std::string(what) + " only " + std::to_string(now - since) + " us"); } }
    void look()
    {
        const bool c = level(1), d = level(2);
        if (c && clock && d != wire) {                                          // a start or a stop
            wire = d;
            if (!d) { atLeast(lastRise, 5, "before a start"); atLeast(lastStop, 5, "between a stop and a start"); lastStart = now; isOn = true; isSending = isAddressed = isOver = false; bits = shift = bytes = 0; pullsData = false; }
            else { atLeast(lastRise, 4, "before a stop"); lastStop = now; isOn = false; segment = 0; if (isSending && at == 0x50 && !isOver) { fault("a stop while it sends"); } }
        } else if (c != clock) {
            clock = c;
            if (c) { atLeast(lastFall, 5, "clock low"); if (d == wire) { atLeast(lastData, 1, "data before the clock"); } lastRise = now; rise(d); }
            else { atLeast(lastRise, 4, "clock high"); if (isOn && bits == 0 && bytes == 0) { atLeast(lastStart, 4, "a start"); } lastFall = now; fall(); }
            wire = level(2);
        } else if (d != wire) { wire = d; lastData = now; }
    }
    void rise(bool d)
    {
        if (!isOn) { return; }
        bits++; if (bits <= 8) { shift = shift << 1 | (d ? 1 : 0); } else if (isSending && bytes != 0 && at != 0x50 && !d) { fault("the last byte was acknowledged"); } else if (isSending && bytes != 0) { isOver = d; }
    }
    void fall()
    {
        if (isStuck) { pullsData = true; return; }
        if (!isOn) { return; }
        if (bits == 8) { pullsData = isSending ? false : take(uint8_t(shift)); if (holds != 0) { pullsClock = true; heldUntil = now + holds; } }
        else if (bits == 9) { bits = shift = 0; bytes++; pullsData = false; if (isSending && at == 0x50 && !isOver) { next(); } if (isSending) { send(); } }
        else if (isSending) { send(); }
    }
    void send() { pullsData = (at == 0x50 ? !isOver : bytes == 1) && (out >> (7 - bits) & 1) == 0; }
    bool take(uint8_t byte)                                                     // whether it acknowledges
    {
        if (bytes == 0) {
            at = byte >> 1; if (at != 0x54 && at != 0x50 && at != 0x30) { fault("another address"); }
            isAddressed = at == answersAt || (at == 0x50 && !edid.empty()) || (at == 0x30 && !edid.empty() && (byte & 1) == 0);
            if (isAddressed && (byte & 1) != 0) { asked(); isSending = true; out = registers[place]; }
            return isAddressed;
        }
        if (!isAddressed) { return false; }
        if (at == 0x30) { segment = byte; return true; }
        if (at == 0x50) { if (bytes != 1) { fault("THE DESCRIPTION IS WRITTEN"); } place = byte; return true; }
        if (bytes == 1) { place = byte; } else { writes.push_back({ place, byte }); registers[place] = byte; place++; }
        return true;
    }
};
