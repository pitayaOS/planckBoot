/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
#ifndef PCIE_H
#define PCIE_H
#include "disk.h"

enum { PCIE_OK, PCIE_NOT_IT = -1, PCIE_KEEPS = -2, PCIE_PHY = -3, PCIE_NO_LINK = -4, PCIE_SILENT = -5, PCIE_NO_DRIVE = -6 };
/* Where the drive sees its own registers. A read of the drive's to memory at these addresses would not reach memory: nothing may be loaded there. */
#define PCIE_WINDOW_BUS 0x3c000000ull
#define PCIE_WINDOW_SIZE 0x04000000ull

int pcie_start(u64 (*microseconds)(void), u64 *registers);                      /* the link, then the drive's registers, for the processor */
void pcie_stop(void);                                                           /* the drive back into reset, as the firmware leaves it to the kernel */
extern u32 pcie_said[3];                                                        /* after a failure: the register, or the controller's status, the link's status, tries */
#endif
