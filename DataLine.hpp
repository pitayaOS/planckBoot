//
//  DataLine.hpp
//  BroadcomBCM2712Display
//
//  Copyright 2026 Alex Garcia
//  SPDX-License-Identifier: Apache-2.0
//
//  A monitor's data line (DDC): two wires on which the monitor answers under several addresses. Here for two things only: telling it that the signal is scrambled, without which it shows nothing above
//  340 MHz, and reading its EDID, which says what it can show. The EDID is never written. The Pi 5 has a controller for it, whose registers nobody has published. So the wires are moved one by one, as pins: they belong to the always-on GPIO block, and two of its registers are enough.
//
//  | What | From |
//  |---|---|
//  | Which pins (AON_SGPIO0 to 3), their function's place, data and direction | `pinctrl` in Raspberry Pi's `utils` (BSD-3-Clause); the names also in the board's device tree |
//  | Start, stop, acknowledge, a monitor that holds the clock | The I2C bus specification |
//  | Address 0x54 and its registers | HDMI 2.0, status and control data channel |
//  | Addresses 0x50 and 0x30, blocks of 128 bytes, two of them in a segment | VESA's enhanced DDC (E-DDC) |
//
//  Nobody else writes these registers: the functions of these four pins fill one register, and the other two pins of the lines' register, the power chip's, are not GPIO, so what is there for them has no effect.
//  Our writes keep it all the same. Both ports' pins are in the same registers, which are read and written back:
//  only one DataLine at a time, whichever the port.
//

#ifndef DataLine_hpp
#define DataLine_hpp

#include <stdint.h>

namespace Display {

/// Pins: uint32_t function(), void setFunction(uint32_t), the register with the four pins' functions; uint32_t line(uint32_t offset), void setLine(uint32_t offset, uint32_t value), the GPIO block;
/// void wait(uint32_t microseconds), at least so long
template <typename Pins>
class DataLine
{
public:
    static constexpr uint64_t kFunctions = 0x107d510700, kLines = 0x107d517c00;     ///< Where the blocks are
    static constexpr uint32_t kData = 0x24, kDirection = 0x28;                      ///< Of the second 32 lines. Direction: 1 is input

    enum class End : uint32_t { done, held, noAnswer, refused, otherValue };
    static constexpr const char *text(End end)
    {
        switch (end) {
        case End::done: return "done";
        case End::held: return "somebody holds the monitor's data line";
        case End::noAnswer: return "nobody answers on the monitor's data line";
        case End::refused: return "the monitor does not take what it is told";
        case End::otherValue: return "the monitor says something else than what it was told";
        }
        return "?";
    }

    DataLine(Pins &pins, uint32_t port) : _pins(pins), _clock(1u << 2 * port), _data(2u << 2 * port), _shift(8 * port) {}

    /// Whether the signal that comes is scrambled, with a clock of a fortieth of the bits in place of a tenth; the two go together. To be told while there is no signal, at least 1 ms before the next one
    /// and at most 100: PortProgram.hpp waits for the first
    End tellScrambled(bool isScrambled)
    {
        constexpr uint8_t kOurVersion = 0x02, kSignal = 0x20;
        const uint8_t signal = isScrambled ? 0x03 : 0x00;
        End end = End::done;
        for (uint32_t attempt = 0; attempt < 3; attempt++) {
            take();
            end = freed() ? End::done : End::held;
            if (end == End::done) {
                end = write(kOurVersion, 1);
            }
            if (end == End::done) {
                end = write(kSignal, signal);
            }
            uint8_t said = 0;
            if (end == End::done) {
                end = read(kSignal, said);
            }
            if (end == End::done && (said & 0x03) != signal) {
                end = End::otherValue;
            }
            give();
            if (end == End::done) {
                break;
            }
            _pins.wait(1'000);
        }
        return end;
    }

    /// Once there is a signal: bit 0, the monitor has its clock; 1 to 3, it understands the three channels; 8, it sees that the signal is scrambled; 9 and 10,
    /// what it was told, if it still knows: that the signal is scrambled, and that the clock is a fortieth of the bits
    End look(uint32_t &state)
    {
        uint8_t channels = 0, scrambled = 0, told = 0;
        take();
        End end = freed() ? read(0x40, channels) : End::held;
        if (end == End::done) {
            end = read(0x21, scrambled);
        }
        if (end == End::done) {
            end = read(0x20, told);
        }
        give();
        state = (channels & 0xfu) | (scrambled & 1u) << 8 | (told & 3u) << 9;
        return end;
    }

    /// What came wrong on each of the three channels since it was asked last, up to 32767; kNotCounted if the monitor does not count, as without a signal that it can read. Tells a signal that is too
    /// weak from one that it does not understand at all. Only read; that sets the counters to 0
    static constexpr uint32_t kNotCounted = ~0u;
    End countErrors(uint32_t (&errors)[3])
    {
        constexpr uint8_t kErrors = 0x50, kBytes = 7;           // two for each channel, bit 15 if it counts, and one that makes the sum 0
        uint8_t bytes[kBytes] = {};
        uint32_t sum = 0;
        for (uint32_t &one : errors) {
            one = kNotCounted;
        }
        take();
        End end = freed() ? End::done : End::held;
        for (uint8_t i = 0; i < kBytes && end == End::done; i++) {
            end = read(static_cast<uint8_t>(kErrors + i), bytes[i]);
            sum += bytes[i];
        }
        give();
        if (end == End::done && (sum & 0xff) != 0) {
            end = End::otherValue;
        }
        for (uint32_t i = 0; i < 3 && end == End::done; i++) {
            const uint32_t both = bytes[2 * i] | static_cast<uint32_t>(bytes[2 * i + 1]) << 8;
            errors[i] = (both & 0x8000) != 0 ? both & 0x7fff : kNotCounted;
        }
        return end;
    }

    /// One block of the EDID as it comes; whether it is right the caller has to see: a monitor that goes away in the middle leaves ones behind, and nothing here notices it. The two blocks from 2 on are in
    /// another segment, which is told in the same breath: a stop in between would set it back. Many monitors have only one and do not answer there, so it is not told for blocks 0 and 1
    static constexpr uint32_t kBlock = 128;
    End readBlock(uint32_t block, uint8_t (&bytes)[kBlock])
    {
        take();
        _patience = kMostHeld;
        End end = freed() ? End::done : End::held;
        if (end == End::done && block >= 2) {
            end = address(kSegment, false);
            if (end == End::done) {
                end = send(block / 2);
            }
        }
        if (end == End::done) {
            end = address(kEDID, false);
        }
        if (end == End::done) {
            end = send(block % 2 * kBlock);                     // where to read from: all that is ever sent to this address
        }
        if (end == End::done) {
            end = address(kEDID, true);
        }
        for (uint32_t i = 0; i < kBlock && end == End::done; i++) {
            end = receive(bytes[i], i + 1 == kBlock);
        }
        end = stop() || end != End::done ? end : End::held;
        _patience = kForEver;
        give();
        return end;
    }

private:
    static constexpr uint8_t kMonitor = 0x54;
    static constexpr uint8_t kEDID = 0x50, kSegment = 0x30;
    static constexpr uint32_t kHalf = 5, kLongest = 3'000;      ///< Microseconds: half a clock, so at most 100 kHz; how long a monitor may hold it
    static constexpr uint32_t kMostHeld = 20'000, kForEver = ~0u;                   ///< And how long in all while a block is read, which has 1,200 clocks

    Pins &_pins;
    const uint32_t _clock, _data, _shift;                       ///< The two wires in the lines' registers; the pins' functions
    uint32_t _before = 0, _patience = kForEver;

    /// From the controller to us. Both wires are let go first, so nothing moves
    void take()
    {
        _pins.setLine(kDirection, _pins.line(kDirection) | _clock | _data);
        _pins.setLine(kData, _pins.line(kData) & ~(_clock | _data));                // a wire is only ever pulled down or let go
        const uint32_t all = _pins.function();
        _before = all >> _shift & 0xff;
        _pins.setFunction(all & ~(0xffu << _shift));
        _pins.wait(kHalf);
    }
    void give()
    {
        _pins.setLine(kDirection, _pins.line(kDirection) | _clock | _data);
        _pins.setFunction((_pins.function() & ~(0xffu << _shift)) | _before << _shift);
    }

    void pull(uint32_t wire) { _pins.setLine(kDirection, _pins.line(kDirection) & ~wire); }
    void letGo(uint32_t wire) { _pins.setLine(kDirection, _pins.line(kDirection) | wire); }
    bool isHigh(uint32_t wire) { return (_pins.line(kData) & wire) != 0; }

    /// The clock goes up when the monitor lets it, too
    bool clockUp()
    {
        letGo(_clock);
        for (uint32_t waited = 0; !isHigh(_clock); waited += kHalf) {
            if (waited >= kLongest || _patience < kHalf) {
                return false;
            }
            _patience -= _patience != kForEver ? kHalf : 0;
            _pins.wait(kHalf);
        }
        _pins.wait(kHalf);
        return true;
    }
    void clockDown()
    {
        pull(_clock);
        _pins.wait(kHalf);
    }

    /// A monitor that was left in the middle of a byte holds the data wire until it has had its clocks
    bool freed()
    {
        for (uint32_t i = 0; i < 9 && !isHigh(_data); i++) {
            clockDown();
            if (!clockUp()) {
                return false;
            }
        }
        if (!isHigh(_data) || !isHigh(_clock)) {
            return false;
        }
        return start() && stop();                               // whatever it believed, it is at the beginning now
    }

    bool start()
    {
        letGo(_data);
        _pins.wait(kHalf);
        if (!clockUp()) {
            return false;
        }
        pull(_data);
        _pins.wait(kHalf);
        clockDown();
        return true;
    }
    bool stop()
    {
        pull(_data);
        _pins.wait(kHalf);
        const bool isUp = clockUp();
        letGo(_data);
        _pins.wait(kHalf);
        return isUp;
    }

    /// One clock: what is on the data wire while it is high
    bool bit(bool isOne, bool &seen)
    {
        isOne ? letGo(_data) : pull(_data);
        _pins.wait(kHalf);
        if (!clockUp()) {
            return false;
        }
        seen = isHigh(_data);
        clockDown();
        return true;
    }
    /// End::refused if it is not acknowledged
    End send(uint32_t byte)
    {
        bool seen = false;
        for (uint32_t i = 0; i < 8; i++) {
            if (!bit((byte << i & 0x80) != 0, seen)) {
                return End::held;
            }
        }
        if (!bit(true, seen)) {
            return End::held;
        }
        return seen ? End::refused : End::done;
    }
    /// The last byte that is wanted is not acknowledged: that ends the monitor's sending
    End receive(uint8_t &byte, bool isLast)
    {
        bool seen = false;
        uint32_t all = 0;
        for (uint32_t i = 0; i < 9; i++) {
            if (!bit(i < 8 || isLast, seen)) {
                return End::held;
            }
            all = i < 8 ? all << 1 | (seen ? 1u : 0u) : all;
        }
        byte = static_cast<uint8_t>(all);
        return End::done;
    }
    End address(uint8_t which, bool reads)
    {
        if (!start()) {
            return End::held;
        }
        const End end = send(static_cast<uint32_t>(which) << 1 | (reads ? 1u : 0u));
        return end == End::refused ? End::noAnswer : end;
    }

    End write(uint8_t place, uint8_t value)
    {
        End end = address(kMonitor, false);
        if (end == End::done) {
            end = send(place);
        }
        if (end == End::done) {
            end = send(value);
        }
        return stop() || end != End::done ? end : End::held;
    }
    End read(uint8_t place, uint8_t &value)
    {
        End end = address(kMonitor, false);
        if (end == End::done) {
            end = send(place);
        }
        if (end == End::done) {
            end = address(kMonitor, true);
        }
        if (end == End::done) {
            end = receive(value, true);
        }
        return stop() || end != End::done ? end : End::held;
    }
};

} // namespace Display

#endif /* DataLine_hpp */
