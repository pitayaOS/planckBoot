/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * card-ports.hpp: SDModel in place of the registers, for card.cpp in card-test.cpp */
struct Ports {
    static u32 read(u32 at) { return model->read(at); }
    static void write(u32 at, u32 value) { model->write(at, value); }
    static u32 pins() { return model->readPins(); }
    static void setPins(u32 value) { model->writePins(value); }
    static void wait(u32 microseconds) { model->advance(microseconds); }
    static u64 place(const void *p) { const u8 *const b = (const u8 *)p; return b == model->buffer() ? SDModel::kAddress : SDModel::callerAddress(b - model->caller.cpu.data()); }
    static u32 pieces(const u8 *to, u32 length, SD::Segment *segments, u32 most)        // the model's memory lies in pages of 16 KiB, anywhere
    {
        const u64 first = to - model->caller.cpu.data(); u32 n = 0; if (withoutDirect) { return 0; }
        for (u64 at = first; at < first + length;) { const u32 part = std::min<u64>(first + length - at, SDModel::kPage - at % SDModel::kPage); if (n == most) { return 0; } segments[n++] = { SDModel::callerAddress(at), part }; at += part; }
        model->map(first, length); return n;
    }
    static void done() { model->unmap(); }
    static void flush(u32 at, u32 length) { model->flush(at, length); }
};
