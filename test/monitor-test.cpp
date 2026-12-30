/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * monitor-test, for monitor.sh: monitor.cpp with a made-up board: two ports, and a monitor at the wires of each (WireModel.hpp). Whatever else is read or written is a fault */
#include <cstdio>
#include <cstring>
#include "WireModel.hpp"
#include "../disk.h"
struct Forgetful : Wires { using Wires::Wires; bool isDeaf = false; void asked() override { if (isDeaf) { registers[0x20] = 3; } } };       // isDeaf: it always says that it expects a scrambled signal
struct Board {
    u64 now = 5'000'000; Forgetful wires[2] = { { 0, now }, { 1, now } }; u32 on[2] = { 0x877f0437, 0x877f0437 }, held = 0, scrambled[2] = { 0, 0 }; std::string wrong; int reads = 0;
    void fault(const char *what, u64 at) { char t[80]; snprintf(t, sizeof t, "%s %lx; ", what, (unsigned long)at); if (wrong.size() < 300) { wrong += t; } }
    u32 read(u64 at)
    {
        now += 1; reads++;
        for (u32 p = 0; p < 2; p++) {
            if (at == 0x107c580100 + 0x40 * p) { return on[p]; }
            if (at == 0x107c701000 + 0x5000 * p + 0x5e4) { if (held & 8u << p || !(on[p] >> 31)) { fault("a port without a clock is read:", at); } return scrambled[p]; }
        }
        if (at == 0x107c700008) { return held; }
        if (at == 0x107d510700) { return (wires[0].functions & 0xff) | (wires[1].functions & 0xff00); }
        if (at == 0x107d517c24 || at == 0x107d517c28) { const u32 o = at - 0x107d517c00; return (wires[0].line(o) & ~0xcu) | (wires[1].line(o) & 0xcu); }
        fault("read:", at); return 0;
    }
    void write(u64 at, u32 value)
    {
        now += 1;
        if (at == 0x107d510700) { for (u32 p = 0; p < 2; p++) { const u32 mine = 0xffu << 8 * p; wires[p].setFunction((wires[p].functions & ~mine) | (value & mine)); } return; }
        if (at == 0x107d517c24 || at == 0x107d517c28) { const u32 o = at - 0x107d517c00; for (u32 p = 0; p < 2; p++) { const u32 mine = 3u << 2 * p, old = o == 0x24 ? wires[p].data : wires[p].direction; wires[p].setLine(o, (old & ~mine) | (value & mine)); } return; }
        fault("write:", at);
    }
    void wait(u32 microseconds) { for (u32 i = 0; i < microseconds; i++) { now++; wires[0].waited(); wires[1].waited(); } }
    bool isClean() const { return wrong.empty() && wires[0].wrong.empty() && wires[1].wrong.empty() && wires[0].functions == 0x1111 && wires[1].functions == 0x1111 && wires[0].direction == 0x3f && wires[1].direction == 0x3f; }
};
static Board *board; static u64 clock_us() { return board->now; }
#define MONITOR_PORTS "test/monitor-ports.hpp"
#include "../monitor.cpp"
static int bad; static monitor_port port[2];
static void check(const char *what, bool right) { if (!right) { bad = 1; printf("WRONG: %s | %u %x %u us, %u %x %u us | %s| %s| %s\n", what, port[0].what, port[0].state, port[0].took, port[1].what, port[1].state, port[1].took, board->wrong.c_str(), board->wires[0].wrong.c_str(), board->wires[1].wrong.c_str()); } }
static bool goes(Board &b, u32 first, u32 second) { board = &b; monitor_plain(clock_us, port); return port[0].what == first && port[1].what == second && b.isClean(); }
using Writes = std::vector<std::pair<uint8_t, uint8_t>>; static const Writes kPlain { { 2, 1 }, { 0x20, 0 } };
static void waits(Forgetful &w) { w.registers[0x20] = 3; w.registers[0x40] = 1; }       // as seen on a board: the clock alone, and told that it is scrambled
int main()
{
    for (u32 p = 0; p < 2; p++) { Board b; b.on[1 - p] = 0; waits(b.wires[p]); const u32 want[2] = { p ? MONITOR_OFF : MONITOR_TOLD, p ? MONITOR_TOLD : MONITOR_OFF }; const bool right = goes(b, want[0], want[1]);
        check("a monitor that waits is told, once, and nothing else is written", right && port[p].state == 0x601 && b.wires[p].registers[0x20] == 0 && b.wires[p].writes == kPlain && port[p].took < 8'000); }
    { Board b; waits(b.wires[0]); waits(b.wires[1]); check("both", goes(b, MONITOR_TOLD, MONITOR_TOLD) && b.wires[0].writes == kPlain && b.wires[1].writes == kPlain); }
    { Board b; b.wires[0].registers[0x40] = 0xf; b.wires[1].answersAt = 0; check("one that knows is only asked, and one that is older says nothing", goes(b, MONITOR_PLAIN, MONITOR_SILENT) && port[0].state == 0xf && b.wires[0].writes.empty() && b.wires[1].writes.empty() && port[0].took < 3'000 && port[1].took < 1'000); }
    { Board b; b.on[0] = b.on[1] = 0; check("two ports that are off: nothing is even asked", goes(b, MONITOR_OFF, MONITOR_OFF) && b.reads == 2); }
    { Board b; b.held = 0x18; waits(b.wires[0]); check("two that are held: not read", goes(b, MONITOR_HELD, MONITOR_HELD) && b.wires[0].registers[0x20] == 3); }
    { Board b; b.held = 0x10; b.scrambled[0] = 1; waits(b.wires[0]); waits(b.wires[1]); check("one whose own signal is scrambled keeps its word", goes(b, MONITOR_SCRAMBLED, MONITOR_HELD) && b.wires[0].registers[0x20] == 3 && b.wires[0].writes.empty()); }
    { Board b; b.on[1] = 0; waits(b.wires[0]); b.wires[0].isDeaf = true; check("one that does not take it", goes(b, MONITOR_DEAF, MONITOR_OFF) && port[0].took < 45'000); }
    for (u32 holds : { 100u, 400u }) { Board b; b.on[1] = 0; waits(b.wires[0]); b.wires[0].holds = holds; check("one that takes its time", goes(b, MONITOR_TOLD, MONITOR_OFF) && port[0].took < 30'000); }
    for (u32 holds : { 1'500u, 2'900u, 100'000u }) { Board b; waits(b.wires[0]); waits(b.wires[1]); b.wires[0].holds = holds; board = &b; monitor_plain(clock_us, port); check("one that takes too long: the time is limited, and the other is told all the same", port[0].took < 45'000 && port[1].what == MONITOR_TOLD && b.wrong.empty() && b.wires[1].wrong.empty()); }
    { Board b; waits(b.wires[0]); waits(b.wires[1]); b.wires[0].isStuck = true; board = &b; monitor_plain(clock_us, port); check("a line that stays low, which reads as zeros: nothing is written, and the other is told", (port[0].what == MONITOR_SILENT || port[0].what == MONITOR_PLAIN) && b.wires[0].writes.empty() && port[0].took < 45'000 && port[1].what == MONITOR_TOLD); }
    if (!bad) { puts("fine"); }
    return bad;
}
