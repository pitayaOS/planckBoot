/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * card-test: card.cpp and SDHost.hpp with a made-up card (SDModel.hpp, from the tests of macOS's driver). It is strict: what a card or its controller would not have to forgive is a violation */
#include <cstring>
#include <new>
#include <random>
#include "SDModel.hpp"
#include "../SDTypes.hpp"
#include "../card.h"
static SDModel *model; static bool withoutDirect;
#define CARD_PORTS "test/card-ports.hpp"
#include "../card.cpp"

static int bad; static void check(const char *what, bool right, long a = 0, long b = 0) { if (!right) { bad = 1; printf("WRONG: %s (%ld, %ld)\n", what, a, b); if (model) for (auto &v : model->violations) { printf("    %s\n", v.c_str()); } } else { printf("right: %s\n", what); } }
static u64 now() { return model->now + 60000000; }
/* Another start of the board: planckBoot anew, the card and the slot as they were */
static void again() { host.~Host(); new (&host) SD::Host<Hardware>; model->mappedFrom = model->mappedTo = 0; withoutDirect = false; }
struct Board { SDModel own; Board() { model = &own; again(); } ~Board() { model = nullptr; } };
static int start() { model->newSystem(); return card_start(model->buffer(), now); }
static u8 *place(u64 at) { return model->caller.cpu.data() + at; }
static bool holds(u64 at, u64 block, u64 count) { for (u64 i = 0; i < count; i++) { const auto want = model->content(block + i); if (memcmp(want.data(), place(at + i * 512), 512)) { return false; } } return true; }
static int read(u64 block, u64 count, u64 at = 0) { return card_read(block * 512, place(at), count * 512); }
/* What has to be so after everything: nothing was written, nothing sent that could, no rule broken */
static bool clean()
{
    static const int harmless[] = { 0, 2, 3, 6, 7, 8, 9, 12, 13, 18, 55, 106, 141 }; bool ok = model->violations.empty() && model->written.empty();
    for (auto &c : model->commands) { ok &= std::count(std::begin(harmless), std::end(harmless), c.first) == 1; }
    return ok && !model->line() && !model->read(0x38) && !model->mappedTo;
}

int main()
{
    { Board b; check("a card is found", start() == 0 && card_bytes() == model->sectors * 512, card_said[0]); check("50 MHz, four lines, 3.3 V", model->megahertz10() == 500 && model->wide() && !(model->read(0x3c) >> 16) && (model->readPins() & 0x18) == 0x10); check("in less than a second", model->now < 1000000, model->now);
      check("one block", read(0, 1) == 0 && holds(0, 0, 1)); check("8 blocks", read(4096, 8) == 0 && holds(0, 4096, 8)); check("1 MiB, straight to its place", read(777, 2048) == 0 && holds(0, 777, 2048) && host.highestAddress() > SDModel::kCallerAddress);
      u8 name[40]; card_serial(name); check("its number, as macOS's driver writes it", !memcmp(name, "035344534e333247851212345678010000000000", 30) && !name[30] && !name[39]);
      check("the last blocks", read(model->sectors - 8, 8) == 0 && holds(0, model->sectors - 8, 8)); check("into the middle of the memory", read(5, 3, 0x9000) == 0 && holds(0x9000, 5, 3));
      check("behind the end, half blocks, nothing, a place that is not aligned", card_read(card_bytes(), place(0), 512) == CARD_FORM && read(model->sectors - 1, 2) == CARD_FORM && card_read(256, place(0), 512) == CARD_FORM && card_read(0, place(0), 100) == CARD_FORM && card_read(0, place(0), 0) == CARD_FORM && card_read(0, place(8), 512) == CARD_FORM && card_read(~0ul << 9, place(0), 1024) == CARD_FORM);
      check("nothing was written, no rule broken", clean()); model->commands.clear(); check("at the end all is as after the power came on", card_stop() == 1 && !(model->readPins() & 8) && !model->low() && !(model->read(0x2c) & 4)); check("nothing is read after that", read(0, 1) != 0); check("and nothing was written", model->written.empty() && model->violations.empty()); }
    { Board b; withoutDirect = true; check("by way of the buffer", start() == 0 && read(123, 1500) == 0 && holds(0, 123, 1500) && clean()); }
    { bool ok = true; for (int bits = 0; bits < 4; bits++) { Board b; if (bits & 1) { model->leaveAt1V8(); } model->resetClearsControl2 = !(bits & 2); ok &= start() == 0 && read(5, 300) == 0 && holds(0, 5, 300) && clean() && !model->low(); } check("a card that another system had, also at 1.8 V", ok); }
    { Board b; bool ok = start() == 0; Reading r; r.count = 1024; r.to = place(0); ok &= host.begin(r) == SD::Status::ok; again(); model->violations.clear(); ok &= start() == 0 && read(9, 64) == 0 && holds(0, 9, 64) && clean(); check("planckBoot was cut off in the middle of a read, then a new start", ok); }
    { Board b; model->hasHighSpeed = false; model->functions = 1; check("a slow card", start() == 0 && read(1, 100) == 0 && holds(0, 1, 100) && clean()); }
    { Board b; model->takes18 = true; model->functions = 0x1f; check("a card that could do 1.8 V stays at 3.3 V", start() == 0 && !model->low() && model->megahertz10() == 500 && model->tunings == 0 && read(1, 100) == 0 && clean()); }
    { Board b; model->takes18 = true; bool asked = false; const bool up = start() == 0; for (auto &c : model->commands) { asked |= c.first == 141 && c.second >> 24 & 1; } check("and is never asked for them", up && !asked); }
    { Board b; const bool up = start() == 0; model->dataAfter = 700000; check("a card that takes 0.7 s before its data come", up && read(20, 2000) == 0 && holds(0, 20, 2000) && clean()); }
    { Board b; model->present = false; check("an empty slot", start() == CARD_NONE && model->now < 5000000 && card_bytes() == 0 && read(0, 1) == CARD_FORM && clean(), model->now); (void)card_stop(); check("leaving an empty slot does no harm", clean()); }
    { Board b; model->resets = false; check("a controller that does not reset", start() == CARD_NONE && model->now < 5000000, model->now); }
    { Board b; model->highCapacity = false; check("a card of the old kind, up to 2 GB", start() == CARD_NONE && clean()); }
    using F = SDModel::Fault; int n = 0, right = 0;
    for (auto kind : { F::noAnswer, F::badCRC, F::badIndex, F::silent, F::dataTimeout, F::dataCRC, F::adma, F::auto12, F::dataSilent }) for (int times : { 1, 2 }) for (int skip : { 0, 2 }) { Board b; const bool up = start() == 0; model->faults.push_back({ kind, 18, times, skip }); n++; right += up && read(1000, 2500) == 0 && holds(0, 1000, 2500) && clean(); }
    check("a read that fails once or twice is done again", right == n, right, n);
    { Board b; const bool up = start() == 0; model->silentFrom = model->now; model->silentUntil = model->now + 3000000; check("a card that is silent for 3 s", up && read(50, 200) == 0 && holds(0, 50, 200) && clean()); }
    { Board b; const bool up = start() == 0; model->badFrom = 5000; model->badTo = 5001; const u64 t = model->now; const int r = read(4990, 32); const u64 took = model->now - t; check("a block that the card cannot read is an error, and in time", up && r == CARD_FAILED && took < 25000000, r, took); check("others are read after it", read(6000, 32) == 0 && holds(0, 6000, 32) && clean()); }
    { Board b; const bool up = start() == 0 && read(0, 8) == 0; model->pull(); const u64 t = model->now; const int r = read(8, 8); const u64 took = model->now - t; check("the card is pulled out", up && r != 0 && took < 25000000 && model->written.empty(), r, took); model->put(); check("put in again, and looked for anew", start() == 0 && read(8, 8) == 0 && holds(0, 8, 8)); }
    { Board b; const bool up = start() == 0; model->pull(); model->put(0x9999, 1); const int r = read(8, 8); check("another card in its place is not read as the first one", up && r != 0, r); }
    { Board b; bool ok = start() == 0; for (u32 c = 0; c < 64; c++) { model->commands.clear(); host.hardware.write(0x0c, c << 24 | 0x1a << 16); const bool there = !model->commands.empty(); ok &= !there || (c != 4 && c != 11 && c != 20 && !(c >= 22 && c <= 40) && c != 42 && c != 56); model->advance(100000); } check("of 64 commands none goes out that writes, erases, locks or changes the voltage", ok && model->written.empty()); }
    { Board b; const bool up = start() == 0; host.allowWrites({ 0, model->sectors }); Reading r; r.block = 7; r.count = 8; r.write = true; r.to = place(0); model->commands.clear(); for (int i = 0; i < 20; i++) { SD::Status s = host.begin(r); u32 seen; for (int k = 0; s == SD::Status::ok && k < 5000; k++) { if (host.interrupted(s, seen)) { break; } model->advance(1000); } if (host.end(r, s)) { break; } }
      bool sent = false; for (auto &c : model->commands) { sent |= c.first == 24 || c.first == 25; } check("even if somebody allowed it, nothing is written", up && !sent && model->written.empty() && r.done == 0, r.done); }
    std::minstd_rand random(1); n = right = 0;
    for (int i = 0; i < 40; i++) { Board b; bool ok = start() == 0; const F::Kind kinds[] = { F::noAnswer, F::badCRC, F::silent, F::dataTimeout, F::dataCRC, F::auto12, F::dataSilent };
        for (int k = 0; k < 12; k++) { if (random() % 3 == 0) { model->faults.push_back({ kinds[random() % 7], 18, int(1 + random() % 2), int(random() % 3) }); } withoutDirect = random() % 4 == 0; const u64 count = 1 + random() % 3000, block = random() % (model->sectors - count), at = random() % 32 * 64; const int r = read(block, count, at); ok &= r == 0 ? holds(at, block, count) : r == CARD_FAILED; }
        n++; right += ok && clean(); }
    check("480 reads anywhere, a third with faults: right, or an error, never wrong data", right == n, right, n);
    puts(bad ? "NOT RIGHT" : "ALL RIGHT"); return bad;
}
