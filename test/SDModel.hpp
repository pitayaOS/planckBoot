//
//  SDModel.hpp
//  BroadcomBCM2712SDHCI
//
//  Copyright 2026 Alex Garcia
//  SPDX-License-Identifier: Apache-2.0
//
//  A model of the BCM2712's SD host, the card in it, the slot's power and the caches. It is strict where the hardware is: what the
//  specifications forbid is a violation, also where a real host would forgive it. It shares no constant with the driver; keep it so,
//  or it repeats the driver's mistakes.
//
//  A copy of the frame's file, extended by the writer of SDHost.hpp for sd-card-fast: 1.8 V, the modes above 50 MHz, tuning, lines that fail. What is new or
//  changed is marked with "fast:"; and what sd-card-driver needs, cards that fail and that come and go, with "driver:". With the values that the variables have here it behaves as the frame's.
//
//  Time passes when a register is read and when the driver waits.
//

#ifndef SDModel_hpp
#define SDModel_hpp

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

class SDModel {
public:
    using Block = std::array<uint8_t, 512>;

    /// What goes wrong, at the next `times` commands `command` that the host sends; the first `skip` go well.
    struct Fault {
        enum Kind { noAnswer, badCRC, badIndex, silent, dataTimeout, dataCRC, adma, auto12, dataSilent, cardSays } kind;
        int command, times = 1, skip = 0;
        uint32_t bits = 0;  ///< cardSays: what the card has in its status; with kAutomatic12, in its answer to that
    };
    static constexpr int kAutomatic12 = 212;                ///< The host's own CMD12, not one that the driver sends
    struct Event {
        char kind;          ///< w register, p pins, f flush, s sleep
        uint64_t a, b;
        bool operator==(const Event &o) const { return kind == o.kind && a == o.a && b == o.b; }
    };

    // The board, for a test to change before it starts
    uint64_t sectors = 60874 * 1024;
    bool present = true, resets = true, clockStabilises = true, answersCMD8 = true, highCapacity = true, hasHighSpeed = true;
    bool endIsOutOfRange = true;                            ///< The card says so after a transfer up to its last block, as it may
    int looksUntilReady = 3;
    bool resetClearsControl2 = true;                        ///< As the standard says; false: what an earlier system left there stays
    std::vector<Fault> faults;
    uint32_t capabilities[2] = { 0x1168c832, 0x00000000 };   ///< 64-bit addresses, ADMA2, high speed, 3.3 V, 200 MHz

    // fast: what the card and the lines can do, for a test to change
    uint8_t functions = 0x03;                               ///< Of group 1, as in byte 13 of the answer to CMD6: 1 high speed, 2 SDR50, 3 SDR104, 4 DDR50
    bool takes18 = false;                                   ///< The card agrees to 1.8 V
    uint32_t refuses = 0;                                   ///< Functions that it says it has, a bit for each, and does not change to
    bool holdsLines = true, hostKeeps18 = true, letsGo = true, answersAt18 = true;      ///< The steps of the change
    bool otherAfterCut = false;                             ///< When its power was cut, there is another card; driver: once, and not the first one again at the second cut
    int tuneBlocks = 12;                                    ///< The host needs so many
    bool tuningEnds = true;
    std::function<bool(uint32_t function)> tunable = [](uint32_t) { return true; };
    uint64_t tunedFor = 0;                                  ///< So long, in microseconds; 0: for ever
    bool asksForTuning = false;
    /// Whether the data of this command get damaged on the lines, at this function of the card and this clock in 100 kHz
    std::function<bool(int command, uint32_t function, uint32_t megahertz10)> damages = [](int, uint32_t, uint32_t) { return false; };
    /// Whether the card does not even hear it
    std::function<bool(int command, uint32_t function, uint32_t megahertz10)> deafens = [](int, uint32_t, uint32_t) { return false; };
    uint64_t moved = 0;                                     ///< Blocks, by CMD18 and CMD25
    unsigned tunings = 0, cuts = 0;                         ///< Tunings that went well; times that the power was cut
    // driver: what a card may do beside that, for a test to change
    uint64_t storesFor = 0;                                 ///< So long, in microseconds, it is busy after the data of each write; ~0: for ever
    uint64_t resetTakes = 200;                              ///< in microseconds
    uint64_t dataAfter = 40;                                ///< So long after the command the DMA moves the data
    uint64_t storesPerBlock = 0;                            ///< and so much more for each block of the write
    bool failsToStore = false;                              ///< It says bit 19 after a write, although its count is right
    std::function<bool(int command, uint32_t megahertz10)> endless = [](int, uint32_t) { return false; };      ///< as neverEnds, by command and clock
    uint32_t keepsBlocks = ~0u;                             ///< Of each write it stores only so many from the beginning, and says nothing of it
    uint64_t wrongByteAt = ~0ull;                           ///< In this block it stores one wrong byte
    // From the reader who tried it with random cards
    std::function<uint32_t(int command, uint32_t count)> breaksAt;      ///< How many blocks get through before the host says "took too long"; ~0: all of them
    std::function<bool(uint64_t block)> loses;              ///< A block that it does not store and says nothing of. Only asked for a write that does not end well: of another nobody could know
    uint64_t stopStores = 0;                                ///< After a write that broke off it stores for so long when it is told to stop
    uint64_t breakTakes = 0;                                ///< So long until the host says so, if it breaks off
    bool locked = false;
    bool wholeResetHangs = false;                           ///< Not the one of the lines
    uint32_t saysIn1Ch = 0;                                 ///< When the host gives up, this is in the answer to its own CMD12
    std::function<bool(int command, uint32_t megahertz10)> breaksOff = [](int, uint32_t) { return false; };      ///< Half of the blocks get through, then the host says "took too long"
    uint64_t takenAlready = 0;                              ///< So long after the card's clock went the DMA still ends what the host had taken before
    uint64_t clockWent = 0;
    bool aimedAtCaller = false;                             ///< The transfer goes straight to the caller's memory
    static bool data_(uint32_t flags) { return flags & 0x20; }
    uint64_t badFrom = 0, badTo = 0;                        ///< Blocks that it cannot read, and says so
    bool foreign = false;                                   ///< The DMA under way is that of an earlier system
    bool keepsAnswer = true;                                ///< The host has the answer to its own CMD12 in 1Ch
    bool simulator = false;                                 ///< A host with the standard's registers only, and no pins: from 100h on ones are read, and nothing is written
    /// The machine slept: the host has lost all that it was set to, also outside of the standard's registers.
    void loseHost() { finishReset(1); control2 = 0; pinsel = 0x55; maximum50MHz = 1; }
    uint64_t movesFor = 0;                                  ///< So long the data of a write take on the lines
    bool hostSeesStoring = false;                           ///< The host says that a write is done only when the card is no longer busy
    uint64_t hostGivesUp = 0;                               ///< Not 0: and says "took too long" after so much of it
    uint64_t silentFrom = ~0ull, silentUntil = ~0ull;       ///< From here to there it hears nothing. It keeps its state
    bool forgets = false;                                   ///< but not if it is without power for that time
    int neverEnds = 0;                                      ///< The transfers of this command (18 or 25), or of both (1), never end
    bool wornOut = false;                                   ///< It refuses writes as write-protected and stores nothing
    bool saysProtected = false;                             ///< and says so in its CSD
    bool detects = true;                                    ///< The slot's switch works. false: the host always sees a card
    bool records = true;                                    ///< Keep `trace` and `commands`
    bool strictPower = true;                                ///< Look at when the card's power is cut
    uint64_t lastWriteThing = 0;                            ///< When the card was last sent anything of a write; 0: it has said since that it is done
    uint64_t ignoredAt = 0;                                 ///< The first command or transfer that the card left without an answer since it was set to 0
    int mishapAt = -1, mishapKind = 0;                      ///< The how-many-th command from now on has this Fault::Kind, whichever it is
    int numbers = 0;                                        ///< Commands so far, since a test set it to 0
    bool silentNow() const { return now >= silentFrom && now < silentUntil; }
    bool storing() const { return card.state == programming && now < storingUntil; }
    void storesStill(uint64_t time) { storingUntil = now + time; }      ///< and then it is done
    /// Another system had the card until now: when its last write was is not known to the driver.
    /// Its DMA may still go to its own memory, until the host is reset.
    void newSystem() { foreign = resetting == 0 && inhibitData; lastWriteThing = 0; if (card.state == programming) { card.state = transfer; storingUntil = 0; } }

    /// Somebody pulls the card out, at any moment.
    void pull()
    {
        present = false;
        epoch++;
        swapped = true;
        card = Card();
        at1V8 = down = false;
        storingUntil = lastWriteThing = 0;
        if (detects && enable & 0x80) { status |= 0x80; }
        lineVoltage();
    }
    /// And puts one in: `serialNumber` and `contents` say which. The first one has 0x3456 and 0.
    void put(uint32_t serialNumber = 0x3456, int contents = 0)
    {
        if (contents != medium) {
            shelf[medium] = std::move(written);
            medium = contents;
            written = shelf[medium];
        }
        serial = serialNumber;
        card = Card();
        swapped = present = true;
        onSince = now;
        if (detects && enable & 0x40) { status |= 0x40; }
    }
    unsigned epoch = 0;                                     ///< A transfer that began with one card does not go on with the next
    bool swapped = false;                                   ///< Pulled out or just put in: the driver may speak to it once as to the one before, which it does not know
    int medium = 0;
    std::map<int, std::map<uint64_t, Block>> shelf;         ///< What is on the cards that are not in the slot

    uint32_t function() const { return card.function; }
    bool low() const { return at1V8; }
    uint32_t hostMode() const { return control2 >> 16; }
    uint32_t maximum50() const { return maximum50MHz; }

    std::map<uint64_t, Block> written;
    std::vector<std::string> violations;
    std::vector<Event> trace;
    std::vector<std::pair<int, uint32_t>> commands;         ///< Index, argument; application commands are 100 + index
    uint64_t now = 0;                                       ///< Microseconds

    static constexpr uint32_t kData = 0x80000, kAll = kData + 0x1000;
    static constexpr uint64_t kAddress = 0x7'3c5f'4000;     ///< Above 4 GiB, so that the upper half matters

    /// Memory behind a cache that the host does not see. Lines have 64 bytes.
    struct Memory {
        std::vector<uint8_t> cpu, ram, synced;

        explicit Memory(size_t size) : cpu(size, 0xa5), ram(size, 0x5a), synced(cpu) {}
        /// A line that the CPU changed is written back, then it is dropped.
        void flush(uint64_t offset, uint64_t length)
        {
            for (uint64_t at = offset & ~63ull; at < std::min<uint64_t>(offset + length, cpu.size()); at += 64) {
                if (!std::equal(&cpu[at], &cpu[at] + 64, &synced[at])) {
                    std::copy_n(&cpu[at], 64, &ram[at]);
                }
                std::copy_n(&ram[at], 64, &cpu[at]);
                std::copy_n(&ram[at], 64, &synced[at]);
            }
        }
    };

    // The caller's memory: pages of 16 KiB that follow each other for the caller, and lie anywhere for the host
    static constexpr uint32_t kPage = 0x4000, kPages = 96;
    static constexpr uint64_t kCallerAddress = 0x3'8000'0000;
    Memory caller { kPage * kPages };
    uint64_t mappedFrom = 0, mappedTo = 0;                  ///< What the driver has made ready for DMA
    static uint64_t callerAddress(uint64_t offset) { return kCallerAddress + offset / kPage * 37 % kPages * kPage + offset % kPage; }

    void map(uint64_t offset, uint64_t length)
    {
        check(mappedTo == 0, "memory is mapped twice");
        caller.flush(offset, length);
        mappedFrom = offset;
        mappedTo = offset + length;
    }
    void unmap()
    {
        check(mappedTo != 0, "memory that is not mapped is unmapped");
        check(!inhibitData || (!resets && !(clock & 4) && now - clockWent >= 50000), "the caller's memory goes while the host may still use it");      // driver: one that hangs keeps nothing for 50 ms
        caller.flush(mappedFrom, mappedTo - mappedFrom);
        mappedFrom = mappedTo = 0;
    }

    SDModel() : own(kAll) { pins = 0x10 | 0x04 | 0x200; }

    /// As an earlier system that used the card's fast modes may leave the slot and the card
    void leaveAt1V8()
    {
        pins |= 8;
        at1V8 = true;
    }

    static Block fresh(uint64_t sector, int medium = 0)
    {
        Block block;
        uint64_t x = (sector + (uint64_t(medium) << 40)) * 0x9e3779b97f4a7c15 + 1;            // driver: each card has its own
        for (auto &byte : block) {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17;
            byte = uint8_t(x);
        }
        return block;
    }
    Block content(uint64_t sector) const
    {
        const auto found = written.find(sector);
        return found == written.end() ? fresh(sector, medium) : found->second;
    }
    uint32_t megahertz10() const { const uint32_t d = divisor(); return d ? 1000 / d : 2000; }     ///< The card's clock in 100 kHz
    bool wide() const { return control & 2; }
    uint32_t pinSelect() const { return pinsel; }
    uint32_t pinState() const { return pins; }
    uint32_t statusNow() const { return status; }
    uint8_t *buffer() { return own.cpu.data(); }
    uint8_t *behindTheCaches() { return own.ram.data(); }                                               // driver:

    // MARK: The surroundings

    void advance(uint64_t us)
    {
        const uint64_t end = now + us;
        for (;;) {
            auto next = std::min_element(pending.begin(), pending.end(), [](auto &a, auto &b) { return a.due < b.due; });
            if (next == pending.end() || next->due > end) {
                break;
            }
            now = std::max(now, next->due);
            auto action = next->action;
            pending.erase(next);
            action();
        }
        now = end;
    }
    bool line() const { return (status & signal) != 0; }

    /// driver: when something will happen by itself; ~0: never
    uint64_t next() const
    {
        uint64_t due = ~0ull;
        for (auto &action : pending) { due = std::min(due, action.due); }
        return due;
    }

    void sleep(uint32_t ms)
    {
        note({ 's', ms, 0 });
        advance(ms * 1000ull);
    }
    uint32_t readPins() const { return pins; }
    void writePins(uint32_t value)
    {
        note({ 'p', value, 0 });
        check((value ^ pins) & ~0x18u ? false : true, "another block's pin changes");
        check(!(at1V8 && present && pins & 0x10 && value & 0x10 && !(value & 8)), "3.3 V on the lines of a card that runs at 1.8 V");      // driver: from here
        if (!(value & 0x10) && pins & 0x10 && strictPower && present && resets) {           // of a host that hangs it is taken whatever the card does
            check(!storing(), "the power is cut while the card stores");
            check(!lastWriteThing || now - lastWriteThing >= 2000000, "the power is cut less than 2 s after the last sign of a write, and the card has not said that it is done");
        }
        if (value & 0x10 && !(pins & 0x10)) { check(resets || !(clock & 4), "a host that hangs gives the card a clock"); check(!cutLow || now - offSince >= 100000, "the power of a card at 1.8 V is off for less than 100 ms"); }
        if (!(value & 0x10) && pins & 0x10) { cutLow = at1V8; storingUntil = lastWriteThing = 0; swapped = false; }
        if (!(value & 0x10)) {
            offSince = pins & 0x10 ? now : offSince;
            card = Card();
            at1V8 = false;
            if (pins & 0x10) { cuts++; if (otherAfterCut) { serial ^= 0x1111; otherAfterCut = false; } }                       // fast:
            down = false; lowSince = 0; cancel('v');                                                    // fast:
        } else if (!(pins & 0x10)) {
            check(now - offSince >= 1000, "the card's power is off for less than a millisecond");
            onSince = now;
        }
        pins = value;
        lineVoltage();                                                                                  // fast:
    }

    void flush(uint64_t offset, uint64_t length)
    {
        note({ 'f', offset, length });
        check(offset + length <= kAll, "a flush past the buffer");
        own.flush(offset, length);
    }

    // MARK: The host

    uint32_t read(uint32_t offset)
    {
        advance(1);
        if (simulator && offset >= 0x100) { return ~0u; }                                               // driver:
        switch (offset) {
        case 0x04: return blocks;
        case 0x08: return argument;
        case 0x10: case 0x14: case 0x18: case 0x1c: return response[(offset - 0x10) / 4];
        case 0x24: return uint32_t(inhibitCommand) | uint32_t(inhibitData) << 1 | (present || !detects ? 0x70000 : 0x20000) | (down ? 0 : storing() ? 0xe00000 : 0xf00000) | uint32_t(asksForTuning) << 3;     // fast: levels, tuning
        case 0x28: return control;
        case 0x2c: return clock | (stable ? 2 : 0) | resetting << 24;
        case 0x30: return status;
        case 0x34: return enable;
        case 0x38: return signal;
        case 0x3c: return control2;
        case 0x40: return capabilities[0];
        case 0x44: return capabilities[1];
        case 0x54: return admaError;
        case 0x58: return adma[0];
        case 0x5c: return adma[1];
        case 0xfc: return 0x10020000;                                                                   // driver: version 3, and the maker's
        case 0x444: return pinsel;
        case 0x5ac: return maximum50MHz;                                                                // fast:
        }
        fail("a read of register 0x%x, which the driver has no reason to know", offset);
        return ~0u;
    }

    void write(uint32_t offset, uint32_t value)
    {
        note({ 'w', offset, value });
        if (simulator && offset >= 0x100) { return; }                                                   // driver:
        check(!resetting || offset == 0x2c || (!resets && (offset == 0x38 || offset == 0x28)) || offset == 0x5ac, "a write during a reset");
        switch (offset) {
        case 0x04:
            check(!inhibitData, "the block register changes during a transfer");
            blocks = value;
            return;
        case 0x08: argument = value; return;
        case 0x0c: issue(value >> 24 & 0x3f, value >> 16 & 0xff, value & 0xffff); return;
        case 0x28:
            check((value & 0xffff0000) == 0, "block gap or wake-up bits");
            control = value;
            return;
        case 0x2c: writeClock(value); return;
        case 0x30:
            status &= ~value;
            status = status & 0xffff0000 ? status | 0x8000 : status & ~0x8000u;
            return;
        case 0x34: enable = value; return;
        case 0x38: signal = value; return;
        case 0x3c:                                              // the lower half only tells errors of the automatic CMD12
            check(!((value ^ control2) & 0x70000) || !(clock & 4), "the mode changes while the card has a clock");      // fast: from here
            if (value & 1u << 22 && !(control2 & 1u << 22)) { tuneCount = 0; }
            control2 = value & 0xffff0000;
            if (!hostKeeps18) { control2 &= ~(1u << 19); }
            lineVoltage();
            return;
        case 0x5ac: maximum50MHz = value; return;
        case 0x58: case 0x5c:
            check(!inhibitData, "the ADMA2 address changes during a transfer");
            adma[(offset - 0x58) / 4] = value;
            return;
        case 0x444: pinsel = value; return;
        }
        fail("a write to register 0x%x", offset);
    }

private:
    enum State { idle, ready, ident, standby, transfer, sending, receiving, programming };
    struct Card {
        State state = idle;
        bool application = false, known8 = false, fast = false, wide = false;
        bool agreed18 = false;      // fast:
        uint32_t function = 0;      // fast: of group 1
        int looks = 0;
        uint32_t rca = 0, said = 0;
        uint64_t at = 0;
    };
    struct Action {
        uint64_t due;
        char line;              ///< c command, d data, r reset, k clock
        std::function<void()> action;
    };
    void note(const Event &event) { if (records) { trace.push_back(event); } }                          // driver:

    void check(bool good, const char *what)
    {
        if (!good) {
            violations.push_back(what);
        }
    }
    void fail(const char *format, uint32_t n)
    {
        char text[160];
        snprintf(text, sizeof(text), format, n);
        violations.push_back(text);
    }
    void after(uint64_t us, char line, std::function<void()> action) { pending.push_back({ now + us, line, action }); }
    void cancel(char line) { std::erase_if(pending, [line](auto &p) { return p.line == line; }); }
    uint32_t divisor() const { return (clock >> 8 & 0xff) | (clock >> 6 & 3) << 8; }

    void raise(uint32_t bits)
    {
        if (bits & 0xffff0000) {
            bits |= 0x8000;
            commandBroken |= (bits & 0x000f0000) != 0;
            dataBroken |= (bits & 0x03f00000) != 0;
        }
        status |= bits & enable;
    }

    void writeClock(uint32_t value)
    {
        const uint32_t reset = value >> 24 & 7, setting = value & 0x000fffc5;
        if (reset) {
            check(setting == (clock & 0x000fffc5), "the clock changes together with a reset");
            resetting |= reset;
            // driver: until the reset is over the host goes on with what it does, its DMA too; if it is never over, for ever
            if (reset & 1 && wholeResetHangs) { resets = false; }
            if (resets) { after(resetTakes, 'r', [this, reset] { finishReset(reset); }); }
            return;
        }
        if (resetting && !resets && !(value & 4)) { if (clock & 4) { clockWent = now; } clock &= ~(4u | (~value & 1)); return; }     // driver: from a host that hangs the clock can still be taken
        check(!resetting, "the clock changes during a reset");
        if (clock & 4 && value & 4) {
            check((clock & 0xffc0) == (value & 0xffc0), "the divisor changes while the card has a clock");
        }
        if (value & 4) {
            check(stable && value & 1, "the card gets a clock that is not stable");
        }
        if (value & 4 && !(clock & 4) && down) {                                                        // fast: the change to 1.8 V ends
            check(lowSince && now - lowSince >= 5000, "the clock comes back before the lines had 1.8 V for 5 ms");
            if (lowSince && letsGo) {
                at1V8 = true;
                after(400, 'v', [this] { down = false; });
            }
        }
        if (!(value & 1)) {
            stable = false;
            cancel('k');
        } else if (!(clock & 1) && clockStabilises) {
            after(150, 'k', [this] { stable = true; });
        }
        clock = setting;
    }

    void finishReset(uint32_t reset)                        // driver: was a part of writeClock()
    {
        resetting = 0;
        foreign = false;
        if (reset & 3) { cancel('c'); inhibitCommand = false; commandBroken = false; }
        if (reset & 5 && inhibitData && card.state == receiving && lastWriteThing) { lastWriteThing = now; }        // until now the host could send more of it
        if (reset & 5) { cancel('d'); inhibitData = false; dataBroken = false; }
        if (reset & 1) {
            cancel('k');
            blocks = argument = control = clock = status = enable = signal = admaError = adma[0] = adma[1] = 0;
            stable = false;
            if (resetClearsControl2) { control2 = 0; }
        }
    }

    Fault *fault(int command)
    {
        for (auto &f : faults) {
            if (f.command == command && f.times > 0) {
                if (f.skip > 0) {
                    f.skip--;
                    return nullptr;
                }
                f.times--;
                return &f;
            }
        }
        return nullptr;
    }

    static int flagsFor(int command)
    {
        switch (command) {
        case 0: return 0x00;
        case 2: case 9: return 0x09;                                                        // R2: 136 bits, CRC
        case 141: return 0x02;                                                              // R3: no CRC, no index
        case 7: case 12: return 0x1b;                                                       // R1b
        case 6: case 18: case 25: return 0x3a;                                              // R1 and data
        case 3: case 8: case 13: case 55: case 106: case 11: return 0x1a;                    // fast: 11
        case 19: return 0x3a;                                                               // fast:
        }
        return -1;
    }

    void issue(int index, uint32_t flags, uint32_t mode)
    {
        const bool application = card.application && index != 55;
        const int command = application ? 100 + index : index;
        const uint32_t sent = argument;
        if (records) { commands.push_back({ command, sent }); }
        if (silentNow() && forgets) { card = Card(); at1V8 = false; swapped = true; }                       // driver: from here
        if (command == 25) { stops = 0; }
        if (command == 25 || (command == 12 && lastWriteThing && stops++ < 4)) { lastWriteThing = now; }        // a card that is told again and again and does not obey stores nothing new
        check(command != 0 || !storing(), "CMD0 to a card that stores");
        const bool tuning = index == 19 && control2 & 1u << 22;                             // fast:
        check(!inhibitCommand, "a command while the command line is in use");
        check(!((flags & 0x20 || (flags & 3) == 3) && inhibitData), "a command with data or busy while the data lines are in use");
        check(!commandBroken, "a command after an error without a reset of the command line");
        check(!dataBroken, "a command after a data error without a reset of the data lines");
        check((control & 0xf00) == 0xf00, "a command without 3.3 V from the host");
        check((clock & 5) == 5 && stable, "a command without a clock");
        check((pinsel & 3) == 2 || simulator, "a command while the pins are not the slot's");
        check(!(status & ~0x1c0u), "old status when a command starts");                    // driver: but that the card came or went may stay
        check(tuning || (enable & 0x037f8003) == 0x037f8003, "status bits that the driver needs are not enabled");      // fast: tuning
        const uint32_t speed = megahertz10();
        static constexpr uint32_t limits[] = { 250, 500, 1000, 2080, 500 };                 // fast: from here
        const uint32_t selected = control2 >> 16 & 7;
        check(speed <= (card.state <= ident ? 4u : at1V8 ? limits[card.function] : card.fast ? 500u : 250u) || swapped, "the clock is too fast for the card");
        check(!(speed > 250) || at1V8 || control & 4 || swapped, "50 MHz without the host's high speed timing");
        check(at1V8 || control2 == 0 || swapped, "a command while Host Control 2 (3Ch, upper half) still has an earlier system's setting");
        check(!(control2 & 0x80000000), "preset values");
        check(!down, "a command while the card holds the lines down");
        check(!at1V8 || speed <= 250 || selected == card.function, "host and card are fast in different modes");
        check(speed <= 1000 || (maximum50MHz & 0x80000001) == 0x80000000, "more than 50 MHz without SDIO_CFG_MAX_50MHZ_MODE");
        check(card.state <= ident || divisor() != 0 || card.function == 3, "no divisor");
        check((control2 >> 22 & 1) == tuning, "another command while the host is being tuned");
        check(now >= onSince + 1000 || swapped, "a command right after the card's power came");
        if (flagsFor(command) != int(flags)) {
            fail("the wrong flags for command %u", uint32_t(command));
        }
        inhibitCommand = true;
        if (data_(flags)) { aimedAtCaller = mappedTo != 0; }                                // driver:
        if (tuning) { return tune(mode); }                                                  // fast:
        const bool data = flags & 0x20;
        const Fault *f = fault(command);
        const int kind = numbers++ == mishapAt ? mishapKind : f ? int(f->kind) : -1;        // driver:
        if ((silentNow() || !present) && !ignoredAt) { ignoredAt = now; }
        if (kind == Fault::cardSays) {
            card.said |= f->bits;
        }
        if (kind == Fault::silent) {
            return;
        }
        after(index == 0 ? 20 : 12, 'c', [=, this, epoch = epoch] {
            const bool answers = kind != Fault::noAnswer && present && !silentNow() && pins & 0x10 && voltagesFit() && !deafens(command, card.function, speed) && answer(command, sent);     // fast:
            if (command != 0 && !answers) {
                return raise(1u << 16);
            }
            inhibitData = data || (flags & 3) == 3;         // also when the answer is damaged: the card has begun
            if (kind == Fault::badCRC || kind == Fault::badIndex) {
                return raise(kind == Fault::badCRC ? 1u << 17 : 1u << 19);
            }
            inhibitCommand = false;
            raise(1);
            if (data) {
                after(dataAfter, 'd', [=, this] { move(command, mode, epoch == this->epoch ? kind : int(Fault::dataSilent)); });
            } else if ((flags & 3) == 3) {
                if (command == 12 && storing() && storingUntil == ~0ull) { return; }        // driver: it holds the line for as long as it stores
                after(command == 12 && storing() ? std::max<uint64_t>(300, storingUntil - now) : 300, 'd', [this] { if (lastWriteThing && now - lastWriteThing > 5000) { lastWriteThing = now; } inhibitData = false; raise(2); });
            }
        });
    }

    /// What the card says in an R1; its errors are gone once they are said.
    uint32_t cardStatus()
    {
        if (card.state == programming && !storing()) { card.state = transfer; }             // driver: from here
        if (card.state == programming) {
            if (lastWriteThing) { lastWriteThing = now; }                                   // it says that it still stores
            const uint32_t out = uint32_t(programming) << 9 | card.said;
            card.said = 0;
            return out;
        }
        const uint32_t out = 0x100u | uint32_t(card.state) << 9 | card.said;
        card.said = 0;
        return out;
    }

    /// The card takes a command: false if it does not answer.
    bool answer(int command, uint32_t sent)
    {
        auto r1 = [this] { response[0] = cardStatus(); return true; };
        const bool application = card.application;
        card.application = false;
        switch (command) {
        case 0:
            card = Card();
            return false;
        case 8:
            if (card.state != idle || !answersCMD8) { return false; }
            check((sent & 0xf00) == 0x100, "CMD8 for another voltage");
            card.known8 = true;
            response = { sent & 0xfff, 0, 0, 0 };
            return true;
        case 55:
            if (sent >> 16 != card.rca) { return false; }
            r1();
            response[0] |= 1u << 5;                                                         // APP_CMD
            card.application = true;
            return true;
        case 141:
            if (card.state != idle) { return false; }
            check((sent & 0xff8000) != 0, "ACMD41 without a voltage");
            check(card.known8 && sent & 1u << 30, "ACMD41 without support for high capacity");
            check((sent & 1u << 24) == 0 || capabilities[1] & 7, "ACMD41 asks for 1.8 V");      // fast: the host may be able to
            check(!at1V8, "ACMD41 at 1.8 V");
            if (++card.looks > looksUntilReady) {
                card.state = ready;
            }
            card.agreed18 = takes18 && sent & 1u << 24;                                     // fast: this and the next line
            response = { 0xff8000u | (card.state == ready ? 1u << 31 | uint32_t(highCapacity) << 30 | uint32_t(card.agreed18) << 24 : 0), 0, 0, 0 };
            return true;
        case 11:                                                                            // fast:
            if (card.state != ready || !card.agreed18) { return false; }
            if (holdsLines) { after(100, 'v', [this] { down = true; }); }
            return r1();
        case 19:                                                                            // fast:
            if (card.state != transfer || !at1V8 || card.function < 2 || card.function > 3) { return false; }
            return r1();
        case 2:
            if (card.state != ready) { return false; }
            card.state = ident;
            // 03 "SD" "SN32G" 8.5, serial number, date; bits 127:8
            response = { serial << 16 | 0x7801, 0x47851212, 0x534e3332, 0x00035344 };                       // fast: serial
            return true;
        case 3:
            if (card.state != ident && card.state != standby) { return false; }
            card.state = standby;
            card.rca = 0xaaaa;
            response = { card.rca << 16 | 0x500, 0, 0, 0 };
            return true;
        case 9: {
            if (card.state != standby || sent >> 16 != card.rca) { return false; }
            const uint32_t size = uint32_t(sectors / 1024 - 1);                             // C_SIZE, CSD bits 69:48
            response = { 0x7f800a40 | (saysProtected ? 1u << 5 : 0), size << 8 | 0x7f, 0x325b5900, 0x00400e00 };
            return true;
        }
        case 7:
            if (card.state != standby || sent >> 16 != card.rca) { return false; }
            card.state = transfer;
            response = { 0x700 | (locked ? 1u << 25 : 0), 0, 0, 0 };
            return true;
        case 106:
            if (card.state != transfer || !application) { return false; }
            card.wide = (sent & 3) == 2;
            return r1();
        case 6:
            if (card.state != transfer) { return false; }
            check(card.wide == wide(), "the host and the card disagree about the width of the bus");
            switchArgument = sent;
            return r1();
        case 13:
            if (card.state < standby || sent >> 16 != card.rca) { return false; }
            if (card.state == transfer || (card.state == programming && !storing())) { lastWriteThing = 0; }       // driver: it says that it is done
            return r1();
        case 12:
            if (card.state == receiving && stopStores) { storingUntil = now + stopStores; }
            if (card.state == receiving && storingUntil > now) { card.state = programming; return r1(); }     // driver:
            if (card.state != sending && card.state != receiving) {
                card.said |= 1u << 22;                                                      // illegal: the next answer says so
                return false;
            }
            card.state = transfer;
            return r1();
        case 18: case 25:
            if (card.state == programming && !storing()) { card.state = transfer; }         // driver:
            if (card.state < standby) { return false; }                                     // driver: one that was just put in
            if (card.state != transfer) {
                violations.push_back("a read or write while the card is busy with another");
                return false;
            }
            check(card.wide == wide(), "the host and the card disagree about the width of the bus");
            r1();
            card.at = sent;
            card.state = command == 18 ? sending : receiving;
            return true;
        }
        fail("command %u, which no driver of ours sends", uint32_t(command));
        return false;
    }

    /// Where the host's address is in RAM, or null if it may not go there
    uint8_t *place(uint64_t address)
    {
        if (address >= kAddress && address < kAddress + kData) {
            return &own.ram[address - kAddress];
        }
        if (address >= kCallerAddress && address < kCallerAddress + kPage * kPages) {
            for (uint64_t page = 0; page < kPages; page++) {
                const uint64_t offset = page * kPage + address % kPage;
                if (callerAddress(offset) == address) {
                    return offset >= mappedFrom && offset < mappedTo ? &caller.ram[offset] : nullptr;
                }
            }
        }
        return nullptr;
    }

    /// The memory that the ADMA2 table at `adma` describes, or false: then the host stops with an error.
    bool gather(uint32_t bytes, std::vector<uint8_t *> &places)
    {
        const uint64_t table = uint64_t(adma[1]) << 32 | adma[0];
        if ((control >> 3 & 3) != 3 || table < kAddress || table % 8 != 0) {
            violations.push_back("no 64-bit ADMA2, or a table in no memory of ours");
            return false;
        }
        for (uint64_t at = table - kAddress;; at += 12) {
            if (at + 12 > kAll) {
                violations.push_back("the ADMA2 table does not end");
                return false;
            }
            const std::vector<uint8_t> &ram = own.ram;
            auto word = [&](uint64_t i) { return uint32_t(ram[i]) | uint32_t(ram[i + 1]) << 8 | uint32_t(ram[i + 2]) << 16 | uint32_t(ram[i + 3]) << 24; };
            const uint32_t head = word(at), attributes = head & 0xffff;
            const uint64_t from = uint64_t(word(at + 8)) << 32 | word(at + 4);
            const uint32_t length = head >> 16 ? head >> 16 : 65536;
            if (!(attributes & 1) || (attributes & 0x30) != 0x20 || attributes & ~0x33u) {
                violations.push_back("a descriptor that is not valid, or does not transfer");
                return false;
            }
            if (from % 4 || length % 4) {
                violations.push_back("a descriptor that is not aligned");
                return false;
            }
            for (uint32_t i = 0; i < length; i += 64) {
                uint8_t *line = place(from + i);
                if (!line || !place(from + std::min(i + 63, length - 1))) {
                    violations.push_back("a descriptor for memory that is not ready for DMA");
                    return false;
                }
                for (uint32_t k = 0; k < 64 && i + k < length; k++) { places.push_back(line + k); }
            }
            if (attributes & 2) {
                break;
            }
        }
        check(places.size() == bytes, "the descriptors are not as long as the transfer");
        return places.size() >= bytes;
    }

    void move(int command, uint32_t mode, int kind)
    {
        const bool reads = command != 25, multi = command != 6 && command != 19;             // fast: 19
        const uint32_t size = blocks & 0xfff, count = multi ? blocks >> 16 : 1;
        check(mode == (multi ? reads ? 0x37u : 0x27u : 0x11u), "the wrong transfer mode");
        check(size == (multi ? 512u : 64u) && count > 0, "the wrong size or count of blocks");
        std::vector<uint8_t *> places;
        if (foreign) { return; }                                                            // driver:
        const bool taken = takenAlready && now - clockWent <= takenAlready;
        if (taken && !(clock & 4)) { return check(!aimedAtCaller || mappedTo, "what the host had already taken comes into memory that was given back"); }
        if (!(clock & 4) || !(pins & 0x10)) { return; }                          // driver: without its clock or its power the card moves nothing
        const bool table = gather(size * count, places);
        if (kind == Fault::dataSilent || !present || silentNow() || (neverEnds && (neverEnds == 1 ? multi : neverEnds == command)) || (multi && endless(command, megahertz10()))) {     // driver: also gone, silent, or for ever
            if ((!present || silentNow()) && !ignoredAt) { ignoredAt = now; }
            return;
        }
        if (command == 25) { lastWriteThing = now; }
        if (!table || kind == Fault::adma) {
            admaError = 1;
            return raise(1u << 25);
        }
        // fast: what the lines do to the data
        const uint32_t speed = megahertz10(), selected = control2 >> 16 & 7;
        const bool needsTuning = card.function == 3 || (card.function == 2 && capabilities[1] >> 13 & 1);
        const bool otherEdges = at1V8 && (selected == 4) != (card.function == 4);
        const bool notTuned = at1V8 && speed > 250 && needsTuning && (!(control2 & 1u << 23) || (tunedFor && now - tunedSince > tunedFor));
        const bool damaged = otherEdges || notTuned || damages(command, card.function, speed);
        if (kind < 0 && damaged) { kind = Fault::dataCRC; }
        if (kind == Fault::dataCRC && !multi) {
            for (auto place : places) { *place = 0xee; }
            return raise(1u << 21);
        }
        if (command == 19) {
            uint32_t x = 0x0ff00fff;
            for (auto place : places) { x = x * 1664525 + 1013904223; *place = uint8_t(x >> 24); }
        } else if (command == 6) {
            const bool sets = switchArgument >> 31;
            const uint32_t has = (functions | 1u) & (hasHighSpeed ? ~0u : ~2u) & (at1V8 ? ~0u : 3u), wanted = switchArgument & 15;
            const uint32_t chosen = sets && refuses >> wanted & 1 ? 15 : wanted == 15 ? card.function : has >> wanted & 1 ? wanted : 15;
            if (sets && chosen != 15) {
                card.function = chosen;
                card.fast = chosen == 1;
            }
            std::array<uint8_t, 64> answer = {};
            answer[13] = uint8_t(has);
            answer[16] = uint8_t(chosen);
            for (uint32_t i = 0; i < 64; i++) {
                *places[i] = answer[i];
            }
        } else {
            // A fault in the middle: what came before it did move.
            if (kind < 0 && breaksOff(command, speed)) { kind = Fault::dataTimeout; }
            uint32_t good = kind == Fault::dataCRC || kind == Fault::dataTimeout ? count / 2 : count;
            if (kind < 0 && breaksAt) { const uint32_t n = breaksAt(command, count); if (n < count) { good = n; kind = Fault::dataTimeout; } }
            const bool endsWell = kind < 0 && !(hostSeesStoring && hostGivesUp && storesFor + storesPerBlock * count > hostGivesUp);
            for (uint32_t b = 0; b < good; b++) {
                if (card.at + b >= sectors) {
                    violations.push_back("past the end of the card");
                    return raise(1u << 20);
                }
                moved++;                                                                    // fast:
                if (reads) {
                    const Block block = content(card.at + b);
                    for (uint32_t i = 0; i < 512; i++) { *places[b * 512 + i] = block[i]; }
                } else if (!endsWell && loses && loses(card.at + b)) {
                } else if (!wornOut && b < keepsBlocks) {                                                      // driver:
                    Block &block = written[card.at + b];
                    for (uint32_t i = 0; i < 512; i++) { block[i] = *places[b * 512 + i]; }
                    if (card.at + b == wrongByteAt) { block[300] ^= 1; }                }
            }
            if (reads && good < count) {
                for (uint32_t i = good * 512; i < count * 512; i++) { *places[i] = 0xee; }
            }
        }
        const uint64_t stores = storesFor == ~0ull ? ~0ull : storesFor + storesPerBlock * count;
        if (command == 25 && failsToStore) { card.said |= 1u << 19; }
        if (command == 25 && stores) { storingUntil = stores == ~0ull ? ~0ull : now + stores; }     // driver: also after one that broke off
        if (kind == Fault::dataTimeout && breakTakes) { return after(breakTakes, 'd', [this] { raise(1u << 20); }); }
        if (kind == Fault::dataCRC || kind == Fault::dataTimeout) {
            return raise(kind == Fault::dataCRC ? 1u << 21 : 1u << 20);
        }
        if (command == 25 && hostSeesStoring && hostGivesUp && stores > hostGivesUp) {   // driver: it is still in the write, and nobody has stopped it
            if (saysIn1Ch) { response[3] = 0xc00 | saysIn1Ch; }
            return after(hostGivesUp, 'd', [this] { raise(1u << 20); });
        }
        if (command == 18 && card.at < badTo && card.at + count > badFrom) { card.said |= 1u << 21; }         // driver:
        if (command == 25 && wornOut) { card.said |= 1u << 26; }                            // driver:
        if (mode & 4) {
            if (kind == Fault::auto12) {
                dataBroken = true;
                return raise(1u << 24);
            }
            if (const Fault *f = fault(kAutomatic12); f && f->kind == Fault::cardSays) {
                card.said |= f->bits;
            } else if (endIsOutOfRange && card.at + count == sectors) {
                card.said |= 1u << 31;
            }
            response[3] = !keepsAnswer ? 0 : 0x100u | uint32_t(card.state) << 9 | card.said;                   // driver: not cardStatus(), which would take the write for done
            card.said = 0;
            card.state = command == 25 && stores ? programming : transfer;               // driver:
        }
        if (command == 25 && hostSeesStoring && stores == ~0ull) { return; }             // driver: this and the time in the next line
        if (command == 25 && movesFor) { after(movesFor, 'd', [this] { lastWriteThing = now; inhibitData = false; raise(2); }); return; }      // driver:
        after(reads ? 5 : 250 + (command == 25 && hostSeesStoring ? stores : 0), 'd', [this] { inhibitData = false; raise(2); });
    }

    // fast: from here
    bool voltagesFit() const
    {
        const bool lines = pins & 8, host = control2 >> 19 & 1;
        return lines == at1V8 && host == at1V8 && (!at1V8 || answersAt18);
    }
    void lineVoltage()
    {
        const bool both = pins & 8 && control2 >> 19 & 1;
        if (both && !lowSince) {
            if (down) { check(!(clock & 4), "the lines' voltage changes while the card has a clock"); }
            lowSince = now;
        } else if (!both) {
            lowSince = 0;
        }
    }
    void tune(uint32_t mode)
    {
        check(mode == 0x10 && blocks == (1u << 16 | 64), "tuning by DMA, or with other blocks");
        const Fault *f = fault(19);
        if (!present || silentNow()) { return; }                                            // driver:
        if ((f && f->kind != Fault::cardSays) || !voltagesFit() || card.state != transfer || card.function < 2 || card.function > 3 || deafens(19, card.function, megahertz10())) { return; }
        after(8, 'd', [this] {
            inhibitCommand = false;
            status |= 0x20 & enable;
            if (++tuneCount >= tuneBlocks && tuningEnds) {
                control2 &= ~(1u << 22 | 1u << 23);
                if (tunable(card.function)) { control2 |= 1u << 23; tunedSince = now; tunings++; asksForTuning = false; }
            }
        });
    }
    uint64_t storingUntil = 0;                              ///< driver:
    int stops = 0;
    bool cutLow = false;                                    ///< driver: it was at 1.8 V when its power was cut
    bool down = false;                                      ///< The card holds the data lines down
    uint64_t lowSince = 0, tunedSince = 0;
    int tuneCount = 0;
    uint32_t serial = 0x3456, maximum50MHz = 1;

    Memory own;                                             ///< The driver's buffer and table
    std::vector<Action> pending;
    Card card;
    bool at1V8 = false;
    uint32_t pins, pinsel = 0x55;                           // what the firmware might leave: not the slot's pins
    uint32_t blocks = 0, argument = 0, control = 0, clock = 0, status = 0, enable = 0, signal = 0, admaError = 0, adma[2] = {};
    uint32_t resetting = 0, switchArgument = 0;
    uint32_t control2 = 0x80080000;                         // preset values and 1.8 V signalling: what a loader might leave
    std::array<uint32_t, 4> response = {};
    bool stable = false, inhibitCommand = false, inhibitData = false, commandBroken = false, dataBroken = false;
    uint64_t offSince = 0, onSince = 0;
};

#endif /* SDModel_hpp */
