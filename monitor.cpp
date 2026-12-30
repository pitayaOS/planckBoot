/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * monitor.cpp: see monitor.h. How the monitor is spoken to is macOS's display driver's (DataLine.hpp, unchanged). Of the port itself nothing is written. test/monitor.sh runs it with a made-up board in place of the registers (MONITOR_PORTS) */
#include "monitor.h"
#include "DataLine.hpp"
namespace {
u64 (*clock_)(void);
#ifdef MONITOR_PORTS
#include MONITOR_PORTS
#else
struct Ports {
    static u32 read(u64 at) { return *(volatile u32 *)at; }
    static void write(u64 at, u32 value) { arrive(); *(volatile u32 *)at = value; arrive(); }
    static void arrive() { __asm__ volatile("dsb sy" ::: "memory"); }
    static void wait(u32 microseconds) { arrive(); for (const u64 from = clock_(); clock_() - from <= microseconds;) { } }
};
#endif
constexpr u64 kPictures = 0x107c580100, kHeld = 0x107c700008, kPort = 0x107c701000, kPins = 0x107d510700, kLines = 0x107d517c00;
constexpr u32 kScrambled = 0x5e4, kLimit = 20'000;

/* The wires of a port's data line. When the time is over the clock looks held, and with that DataLine ends by itself and lets the wires go */
struct Pins {
    u32 port; u64 until;
    u32 function() { return Ports::read(kPins); }
    void setFunction(u32 value) { Ports::write(kPins, value); }
    u32 line(u32 at) { const u32 v = Ports::read(kLines + at); return at == 0x24 && clock_() > until ? v & ~(1u << 2 * port) : v; }
    void setLine(u32 at, u32 value) { Ports::write(kLines + at, value); }
    void wait(u32 microseconds) { Ports::wait(microseconds); }
};

u32 make(u32 port, u32 &state)
{
    using Line = Display::DataLine<Pins>;
    if (!(Ports::read(kPictures + 0x40 * port) >> 31)) { return MONITOR_OFF; }
    if (Ports::read(kHeld) & 8u << port) { return MONITOR_HELD; }               // then it may have no clock, and a read of it would never end
    if (Ports::read(kPort + 0x5000 * port + kScrambled) & 1) { return MONITOR_SCRAMBLED; }
    Pins pins { port, clock_() + kLimit }; Line line(pins, port);
    if (line.look(state) != Line::End::done) { state = 0; return MONITOR_SILENT; }
    if (!(state >> 9 & 3)) { return MONITOR_PLAIN; }
    return line.tellScrambled(false) == Line::End::done ? MONITOR_TOLD : MONITOR_DEAF;
}
}

void monitor_plain(u64 (*microseconds)(void), struct monitor_port port[2])
{
    clock_ = microseconds;
    for (u32 i = 0; i < 2; i++) { const u64 from = clock_(); port[i].state = 0; port[i].what = make(i, port[i].state); port[i].took = u32(clock_() - from); }
}
