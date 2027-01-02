# Credits

What planckBoot knows about the hardware and about macOS comes from the documents and sources below. Facts were taken, and in two cases an order of steps (EDK2 for PCI Express, NetBSD for the random number generator). No code of others is here.

## Hardware

| Source | Licence | For |
|---|---|---|
| [EDK2's port to the Raspberry Pi 5](https://github.com/worproject/edk2-platforms/tree/8e1779b538bcc1e6dc68d7df625394f933651d7a/Silicon/Broadcom/Bcm27xx): `Bcm2712Pcie.h`, `Bcm2712PciHostBridge.c`, `Bcm2712PciSegmentLib/PciSegmentLib.c` | BSD-2-Clause-Patent, [below](#edk2) | `pcie.c`: the controller's registers, the values for its clock, and the order in which it is set up. By way of our own driver, [BroadcomBCM2712PCIe](https://github.com/pitayaOS/BroadcomBCM2712) |
| [NetBSD](https://www.netbsd.org): `sys/dev/ic/rng200.c`, `rng200reg.h` | BSD-2-Clause, [below](#netbsd) | `launch.c`, `one.c`: the random number generator's registers and the order in which it is started |
| [OpenBSD](https://www.openbsd.org): `sys/dev/fdt/bcm2711_rng.c` | ISC, Copyright (c) 2020 Mark Kettenis | The bit that switches the generator on |
| [FreeBSD](https://www.freebsd.org): `bcm2835_wdog.c`; NetBSD: `bcm2835_pmwdog.c` | BSD-2-Clause, Copyright (c) 2012 Alexander Rybalko; Copyright (c) 2012, 2016 The NetBSD Foundation, Inc. | `one.c`: the watchdog's register, and how it is switched off |
| [Arm Trusted Firmware](https://github.com/ARM-software/arm-trusted-firmware): `plat/rpi/rpi5/include/rpi_hw.h`, `platform_def.h` | BSD-3-Clause, Copyright (c) 2016-2024 (`rpi_hw.h`) and 2015-2024 (`platform_def.h`), Arm Limited and Contributors; Copyright (c) 2024, Mario Bălănică | `counter24.S`: where the counter's prescaler is, and the 54 MHz with which the board starts |
| Raspberry Pi: *BCM2836 ARM-local peripherals* (QA7), *BCM2711 ARM Peripherals* | documents | `counter24.S`: how the prescaler counts; the 1 MHz timer |
| Raspberry Pi's forum: posts of its engineers ([395357](https://forums.raspberrypi.com/viewtopic.php?t=395357)) | posts | Where the 1 MHz timer is on the BCM2712 |
| Raspberry Pi: *RP1 Peripherals*, *RP2040 Datasheet* (4.10, the SPI controller) | documents | `nor.c`, by way of our own driver, [RP1SPI](https://github.com/pitayaOS/RP1); the serial port |
| OpenBSD, `sys/dev/sdmmc`: `sdhcreg.h`, `sdhc.c`, `sdmmcreg.h`, `sdmmc_mem.c` | ISC, Copyright (c) 2006 Uwe Stuehler | `SDHost.hpp`: the SD host's registers, the card's commands and answers |
| FreeBSD 14.2, `sys/dev/sdhci` and `sys/dev/mmc`: `sdhci.c`, `sdhci.h`, `mmc.c`, `mmcreg.h`, `mmc_subr.c`, `mmcsd.c` | BSD-2-Clause, Copyright (c) 2008 Alexander Motin; 2017 Marius Strobl; 2006 Bernd Walter; 2006 M. Warner Losh | `SDHost.hpp`: the same |
| EDK2: `SdMmcPciHci.c`, `SdMmcPciHci.h`, `SdDevice.c`; `MmcIdentification.c`, `MmcBlockIo.c` | BSD-2-Clause-Patent, Copyright (c) 2015-2020, Intel Corporation; 2018-2019, NVIDIA Corporation; 2011-2020, ARM Limited | `SDHost.hpp`: the same, to compare |
| EDK2's port to the Raspberry Pi 5: `BrcmStbSdhciDxe.h`, `BrcmStbSdhciDxe.c`, `Bcm2712.h`, `Bcm2712GpioLib.c`, `Peripherals.c` | BSD-2-Clause-Patent, Copyright (c) 2023, Mario Bălănică | `card.cpp`, `SDHost.hpp`: where the SD host and the slot's pins are, and what is Broadcom's own there |
| [raspberrypi/utils](https://github.com/raspberrypi/utils): `pinctrl/gpiochip_bcm2712.c` | BSD-3-Clause, Copyright (c) 2023, Raspberry Pi Ltd. | `DataLine.hpp`: the pins of the monitors' data lines |
| The I2C specification; VESA: E-DDC; HDMI 2.0 | documents | `DataLine.hpp`, `monitor.cpp`: how a monitor is asked, and what it is told |
| Winbond: the W25Q128JV's data sheet | document | `nor.c`: the two commands that are sent |
| The Raspberry Pi 5's device tree, as its firmware hands it to a kernel, and Raspberry Pi's [documentation of config.txt](https://www.raspberrypi.com/documentation/computers/config_txt.html) | read as a description of the board | `board.c`, `handoff.c`: memory, screen, serial number, count of starts |
| Arm: *Architecture Reference Manual*, DDI 0487; *PSCI*, DEN 0022 | documents | `launch.c`, `secondary.S`, `leave.S`, `counter24.S` |

`SDHost.hpp`, `SDTypes.hpp` and `test/SDModel.hpp` are from the SD card's driver for macOS, and `DataLine.hpp` and `test/WireModel.hpp` from the display's, both of the same project ([BroadcomBCM2712](https://github.com/pitayaOS/BroadcomBCM2712)) and under this licence. The driver may have a newer state of them. Where the HDMI ports are, and which of their bits `monitor.cpp` reads, is from recordings on a Raspberry Pi 5.

## Formats

| Format | Described in | Read by |
|---|---|---|
| APFS | Apple: *Apple File System Reference* | `apfs.c` |
| NVMe | NVM Express: *Base Specification* | `nvme.c` |
| The partition table (GPT) | UEFI Forum: *UEFI Specification* | `nvme.c`, `partition.c` |
| FAT | Microsoft: *FAT32 File System Specification* | `fat.c` |
| The board's own tree | *Devicetree Specification* | `settings.c`, `handoff.c` |
| SHA-256, SHA-384 | NIST: FIPS 180-4 | `machine.c`, `settings.c` |

## macOS

Nothing of Apple's is here. What macOS expects of the program that starts it is not documented. These facts are from:

| File | Fact | From |
|---|---|---|
| `settings.c` | the form of the settings: banks, their heads and sums | Apple's published [XNU](https://github.com/apple-oss-distributions/xnu) (APSL): `IONVRAMCHRPHandler.cpp` |
| `settings.c` | the two copies of iBoot in the flash chip and their heads | a chip that Apple's installer has written |
| `stage.c` | what the settings say at each step of an installation | the settings in a chip during an installation; the names also in Apple's iBEC for virtual Macs |
| `boot.c`, `boot.h`, `im4p.h` | how a local policy, an approval and the fingerprints of the system volumes belong together | Apple's programs: iBEC for virtual Macs, `apfs.kext`, `AppleVPBootPolicy.kext` |
| `fetch.c` | which values the kernel is told, where, and which of them stop the start when they are wrong | the same programs, XNU, and the kernel's own messages on the Raspberry Pi |
| `launch.c`, `leave.S`, `pack.py` | the state in which the kernel is entered, its boot arguments | XNU |
| `panic.c` | the form of a panic's log, and that the program which starts the kernel has to take it out | XNU: `osfmk/kern/debug.h`, `pexpert/arm/pe_init.c` |
| `hibernate.c`, `test/session.py` | a saved session: its head, the order of its parts, its sums, and what the kernel expects in the memory | XNU: `IOHibernatePrivate.h`, `IOHibernateIO.cpp`, `IOHibernateRestoreKernel.c`, `hibernate_restore.c`, `doc/lifecycle/hibernation.md` |

## EDK2

```
Copyright (c) 2024, Mario Bălănică <mariobalanica02@gmail.com>
Copyright (c) 2019, Jeremy Linton
Copyright (c) 2017, Linaro, Ltd. All rights reserved.
Copyright (c) 2007 - 2012, Intel Corporation. All rights reserved.
SPDX-License-Identifier: BSD-2-Clause-Patent

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

Subject to the terms and conditions of this license, each copyright holder
and contributor hereby grants to those receiving rights under this license
a perpetual, worldwide, non-exclusive, no-charge, royalty-free, irrevocable
(except for failure to satisfy the conditions of this license) patent
license to make, have made, use, offer to sell, sell, import, and otherwise
transfer this software, where such license applies only to those patent
claims, already acquired or hereafter acquired, licensable by such copyright
holder or contributor that are necessarily infringed by:

(a) their Contribution(s) (the licensed copyrights of copyright holders and
    non-copyrightable additions of contributors, in source or binary form)
    alone; or

(b) combination of their Contribution(s) with the work of authorship to
    which such Contribution(s) was added by such copyright holder or
    contributor, if, at the time the Contribution is added, such addition
    causes such combination to be necessarily infringed. The patent license
    shall not apply to any other combinations which include the
    Contribution.

Except as expressly stated above, no rights or licenses from any copyright
holder or contributor is granted under this license, whether expressly, by
implication, estoppel or otherwise.

DISCLAIMER

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

## NetBSD

For the order in which the random number generator is started, from `sys/dev/ic/rng200.c`:

```
Copyright (c) 2019 The NetBSD Foundation, Inc.
All rights reserved.

This code is derived from software contributed to The NetBSD Foundation
by Michael van Elst

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS
BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

## Trademarks

macOS and Mac are trademarks of Apple Inc. Raspberry Pi is a trademark of Raspberry Pi Ltd. Broadcom is a trademark of Broadcom Inc. NVM Express is a trademark of NVM Express, Inc. This project is not affiliated with or endorsed by any of them.
