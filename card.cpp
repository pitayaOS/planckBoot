/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * card.cpp: what SDHost.hpp needs around it, in planckBoot: the registers, the slot's pins, the time, and memory. MMU and caches are off, so memory is what the controller sees, and data go straight to where they are wanted.
 * test/card.sh runs it with a made-up card in place of the registers (CARD_PORTS) */
#include "card.h"
#include "SDHost.hpp"
namespace {
u64 (*clock_)(void);
u8 *memory_;
#ifdef CARD_PORTS
#include CARD_PORTS
#else
struct Ports {
    static constexpr unsigned long kHost = 0x1000fff000, kPins = 0x107d517c04;                  // the levels of the always-on pins, a bit for each
    static u32 read(u32 at) { return *(volatile u32 *)(kHost + at); }
    static void write(u32 at, u32 value) { *(volatile u32 *)(kHost + at) = value; arrive(); }
    static u32 pins() { return *(volatile u32 *)kPins; }
    static void setPins(u32 value) { *(volatile u32 *)kPins = value; arrive(); }
    static void arrive() { __asm__ volatile("dsb sy" ::: "memory"); }
    static void wait(u32 microseconds) { for (const u64 from = clock_(); clock_() - from <= microseconds;) { } }
    // Memory, as the controller sees it: in one piece, at the same address, and nothing of it in a cache
    static u64 place(const void *p) { return (u64)p; }
    static u32 pieces(const u8 *to, u32 length, SD::Segment *segments, u32) { arrive(); segments[0] = { place(to), length }; return 1; }
    static void done() { arrive(); }
    static void flush(u32, u32) { arrive(); }
};
#endif
struct Reading : SD::Request { u8 *to = nullptr; };

struct Hardware {
    u32 read(u32 at) { return Ports::read(at); }
    /// The register 0Ch starts a command; its number is in the bits 29 to 24. Of all those that there are only these go to the card: the ones that find it, ask it and read. So none that writes, erases, locks or protects
    void write(u32 at, u32 value)
    {
        const u64 allowed = 1ull << 0 | 1ull << 2 | 1ull << 3 | 1ull << 6 | 1ull << 7 | 1ull << 8 | 1ull << 9 | 1ull << 12 | 1ull << 13 | 1ull << 18 | 1ull << 41 | 1ull << 55;
        if (at == 0x0c && !(allowed >> (value >> 24 & 63) & 1)) { return; }
        Ports::write(at, value);
    }
    void changePins(u32 clear, u32 set) { Ports::setPins((Ports::pins() & ~clear) | set); }
    void delay(u32 microseconds) { Ports::wait(microseconds); }
    void sleep(u32 milliseconds) { Ports::wait(milliseconds * 1000); }
    uint64_t now() { return clock_(); }
    uint8_t *buffer() { return memory_; }
    uint64_t address() { return Ports::place(memory_); }
    void flush(u32 at, u32 length) { Ports::flush(at, length); }
    u32 map(SD::Request &request, u64 offset, u32 length, SD::Segment *segments, u32 most) { return Ports::pieces(to(request) + offset, length, segments, most); }
    void unmap(SD::Request &) { Ports::done(); }
    void copyIn(SD::Request &, u64, u32) { }                                                    // only for writing, as is compare()
    void copyOut(SD::Request &request, u64 offset, u32 length) { for (u32 i = 0; i < length; i += 8) { *(volatile u64 *)(to(request) + offset + i) = *(volatile u64 *)(memory_ + i); } }
    u32 compare(SD::Request &, u64, u32) { return 0; }
    static u8 *to(SD::Request &request) { return static_cast<Reading &>(request).to; }
};
constinit SD::Host<Hardware> host;              // in the file, as nobody runs constructors here
}

u32 card_said[3];
int card_start(u8 *memory, u64 (*microseconds)(void))
{
    clock_ = microseconds; memory_ = memory; host.allowModes(SD::kSlowModes);
    const SD::Found found = host.identify(); card_said[0] = u32(found); card_said[1] = card_said[2] = 0;
    return found == SD::Found::card && host.readable() ? 0 : CARD_NONE;
}
int card_read(u64 byte, void *to, u64 bytes)
{
    if (byte % SD::kBlockSize || bytes % SD::kBlockSize || !bytes || Ports::place(to) % SD::kCacheLine || byte > card_bytes() || bytes > card_bytes() - byte) { return CARD_FORM; }
    Reading request; request.block = byte / SD::kBlockSize; request.count = bytes / SD::kBlockSize; request.to = static_cast<u8 *>(to);
    for (;;) {
        SD::Status status = host.begin(request);
        if (status == SD::Status::ok) {         // no arm(): nobody takes an interrupt here, and none shall wait for macOS
            u32 seen; const u64 from = clock_(), most = host.patience() * 1000ull; status = SD::Status::timeout;
            for (SD::Status said; clock_() - from <= most;) { if (host.interrupted(said, seen)) { status = said; break; } }
        }
        card_said[1] = u32(status); card_said[2] = host.cardStatus();
        if (host.end(request, status)) { return request.done == request.count ? 0 : CARD_FAILED; }
    }
}
int card_stop(void) { return host.leave(); }
void card_serial(u8 to[40]) { for (u32 i = 0; i < 40; i++) { to[i] = i < 30 ? "0123456789abcdef"[host.card().identity[i / 2] >> (i % 2 ? 0 : 4) & 15] : 0; } }
u64 card_bytes(void) { return host.loss() == SD::Loss::none ? host.card().sectors * SD::kBlockSize : 0; }
