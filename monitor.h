/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * monitor.h: a monitor that was told that its signal is scrambled, as at 3840 x 2160, can keep that over a restart of the Pi. The firmware's plain signal then stays black for it. Here it is told that the signal is plain */
#ifndef MONITOR_H
#define MONITOR_H
#include "disk.h"
#ifdef __cplusplus
extern "C" {
#endif
/* What became of a port. OFF: it sends nothing; HELD, SCRAMBLED: left alone, as it is held, or its own signal is scrambled; SILENT: no answer, as from every monitor of before HDMI 2.0; PLAIN: it knows, nothing was written; TOLD: it is told now; DEAF: it was told, but does not say so */
enum { MONITOR_OFF, MONITOR_HELD, MONITOR_SCRAMBLED, MONITOR_SILENT, MONITOR_PLAIN, MONITOR_TOLD, MONITOR_DEAF };
struct monitor_port { u32 what, state, took; };                                 /* state: bits 0 to 3 the clock and the channels that it has, 8 whether it reads them as scrambled, 9 and 10 what it was told; took: microseconds */
/* Both ports of a BCM2712 of stepping D0; on any other the registers are other ones. ONLY IF THE FIRMWARE HAS SET UP A SCREEN: else the unit may have no clock, and a read of it never ends. At most some 40 ms for each */
void monitor_plain(u64 (*microseconds)(void), struct monitor_port port[2]);
#ifdef __cplusplus
}
#endif
#endif
