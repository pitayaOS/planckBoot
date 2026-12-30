// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0

// The types between the SD card's host (SDHost.hpp) and the driver around it.

#ifndef SDTypes_hpp
#define SDTypes_hpp

#include <stdint.h>

namespace SD {

constexpr uint32_t kBlockSize = 512;
constexpr uint32_t kBufferSize = 512 * 1024;        ///< Hardware's memory for data: also the largest piece
constexpr uint32_t kTableSize = 4096;               ///< and what is behind it, for the host's own use
constexpr uint32_t kSegments = 64;                  ///< Enough for kBufferSize in 16 KiB pages that lie anywhere
constexpr uint32_t kCacheLine = 64;

constexpr uint32_t kTries = 4;                      ///< Of one piece, before its request fails
constexpr uint32_t kDirectTries = 2;                ///< Of those, straight to the caller's memory; the others go through the buffer
constexpr uint32_t kTransferTimeout = 4000;         ///< Milliseconds that the caller waits for the interrupt, at most: Host::patience() may say less

/// Memory in one piece, as the host sees it
struct Segment {
    uint64_t address;
    uint32_t length;
};

enum class Status : uint32_t {
    ok,
    busy,               ///< The lines do not become free
    noResponse,         ///< The card does not answer
    error,              ///< The host reports an error
    timeout,            ///< The host does not report anything
    cardError,          ///< The transfer went well, but the card says in its status that the data did not
    refused,            ///< A write outside of what may be written to, or a card that counts as gone. Nothing was sent to the card
};

/// Why a card counts as gone. That is for good, until the next identify()
enum class Loss : uint32_t {
    none,
    silent,             ///< It gave no answer for ten seconds
    wasOut,             ///< The host's card detect says that the slot was empty
    otherCard,          ///< After its power was cut there was another one
    neverEnds,          ///< It answers, but its transfers do not end
    hostHangs,          ///< It is the host: it does not come out of its reset, so nobody knows whether it still moves data
};

enum class Found : uint32_t {
    card,
    hostDoesNotReset,
    noDMA,              ///< The host has no ADMA2, or does not reach the buffer. Nothing was sent to the card
    noClock,
    noCard,             ///< Or one from before SD 2.0
    noOperatingConditions,  ///< The card does not take the question for its operating conditions
    notReady,           ///< Or not a high capacity card
    stopsAnswering,     ///< Anywhere after that
};

/// How the card was left at the end, for the log
struct Left {
    bool asNew = false;                             ///< As after power-on, at 3.3 V, and the host at rest. Then nothing has to be said
    bool low = false;                               ///< Its lines are still at 1.8 V, and it has kept its power
    bool powerAnew = false;                         ///< Its power was cut and is back, and it was told nothing since. false: it has kept it
    bool mayStore = false;                          ///< It may still be storing a write of ours
    Loss loss = Loss::none;                         ///< Whether it had counted as gone, or the host hangs
};

/// How the card's lines run, slowest first, by the standard's names. The first two at 3.3 V, the others at 1.8 V.
enum class Mode : uint32_t {
    defaultSpeed,       ///< 25 MHz
    highSpeed,          ///< 50 MHz
    SDR25,              ///< 50 MHz: no faster than highSpeed, but it is reached from the faster ones without cutting the card's power
    DDR50,              ///< 50 MHz, on both edges
    SDR50,              ///< 100 MHz
    SDR104,             ///< 208 MHz at most
};

/// Modes as a set, for Host::allowModes()
constexpr uint32_t only(Mode mode) { return 1u << uint32_t(mode); }
constexpr uint32_t kSlowModes = only(Mode::defaultSpeed) | only(Mode::highSpeed);
constexpr uint32_t kAllModes = 0x3f;

/// The last time that the card had to go to a slower mode
struct StepDown {
    Mode from = Mode::defaultSpeed, to = Mode::defaultSpeed;
    uint32_t hostStatus = 0;                        ///< of the failure that was one too many. 0: the host said nothing
};

/// What a card says about itself
struct Card {
    uint64_t sectors = 0;                           ///< Of kBlockSize
    uint32_t operatingConditions = 0;               ///< Its OCR
    uint32_t address = 0;                           ///< Its RCA
    bool highSpeed = false;                         ///< 50 MHz or more
    Mode mode = Mode::defaultSpeed;                 ///< May change at each end() and begin()
    uint32_t megahertz = 0;
    uint32_t revision = 0;                          ///< major << 4 | minor
    char product[8] = {};                           ///< The name in its CID, with a 0 behind it
    bool writeProtected = false;                    ///< It says so in its CSD, for good or for now
    uint8_t identity[15] = {};                      ///< The CID without its checksum, the highest byte first. It has the serial number: not for logs
};

/// Blocks of the card: `count` from `first` on
struct Range {
    uint64_t first = 0, count = 0;

    /// Whether all of these blocks are in it. No blocks at all are nowhere.
    constexpr bool has(uint64_t block, uint64_t blocks) const
    {
        return blocks != 0 && blocks <= count && block >= first && block - first <= count - blocks;
    }
};

/// One read or write of the caller's, in blocks. It is done in pieces of at most kBufferSize.
struct Request {
    uint64_t block = 0, count = 0, done = 0;
    bool write = false;
    uint32_t tries = 0;
    uint64_t since = 0;                             ///< Its beginning or its last good piece, by Hardware::now(). It gets only so much time from there
};

} // namespace SD

#endif /* SDTypes_hpp */
