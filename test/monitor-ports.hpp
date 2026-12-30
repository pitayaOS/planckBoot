/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * monitor-ports.hpp: the played board of monitor-test.cpp in place of the registers, for monitor.cpp */
struct Ports {
    static u32 read(u64 at) { return board->read(at); }
    static void write(u64 at, u32 value) { board->write(at, value); }
    static void wait(u32 microseconds) { board->wait(microseconds); }
};
