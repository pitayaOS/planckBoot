# Using planckBoot

## What it starts

At each start planckBoot looks at the drive and at the settings and decides what comes next:

| What it finds | What it starts |
|---|---|
| no macOS on the drive, a macOS that asks for Recovery because it could not start, or the setting `boot-command = recover` | macOS Recovery |
| another macOS on the drive was chosen on Apple's start page, the first page of Recovery | that one, once; with "Always use" from then on |
| an installation that Apple's installer has begun | the installer's second stage; after three failed attempts, Recovery |
| an installation that has just finished | the first start of the new macOS |
| an installed macOS | macOS |

If the same stage fails again and again, planckBoot stops and says so. A new `macos.img` begins to count anew. After a new `recovery.img` alone, switch the power off and on. An installation whose second stage has failed three times has to begin again, from Recovery.

A macOS that was chosen on Apple's start page is for the restart right after it. If the Pi is shut down instead, or that macOS does not start twice in a row, the usual one comes. This needs a bootloader of the Raspberry Pi (EEPROM) from February 2025 or newer; an older one does not count its starts, and planckBoot always starts the usual macOS.

The start page also needs the file `SFR/current/RestoreVersion.plist` on the volume `iSCPreboot`; Apple's installer puts it there. `pack.py --restore-version=<RestoreLongVersion>` writes the version from that file into the device trees, as it is on a Mac.

planckBoot reads these words in macOS's settings (`nvram`):

| Setting | What it does |
|---|---|
| `boot-command=recover` | the next start is Recovery |
| `recovery-boot-mode` | the same: with it macOS asks for Recovery when it could not start |
| `pitaya-text-<the first 8 letters of the volume group>=1` | the next start of this macOS has a login in text in place of the desktop, with the kernel's messages on the screen. It counts for that one start; if macOS stops before it has saved its settings, it can come once more. It needs a kernel that knows `text-start`, and an image that closes the protected folders (`--setup`): with them open, launchd leaves out in every start what is switched off. Don't set it by hand: [`raspi-config`](https://github.com/pitayaOS/PiUtilities) does, together with what macOS needs for it, and again at each login in text; it also leads back to the desktop. Set alone, the desktop comes and each key counts twice, in that one start. A planckBoot that can do this says `pitaya-text` = 2 in `/chosen` of macOS's device tree. See [Security](#security) |
| `pitaya-setup-<the first 8 letters of the volume group>=<number>` | [PitayaSetup](https://github.com/pitayaOS/PitayaSetup) has done its job; see [Security](#security) |

## Memory

4 GB is the least that planckBoot accepts, and of more it uses 8 GB. The drive is the one that the Pi's firmware has started from: an SD card, else the NVMe drive. planckBoot never looks at the other one, and never writes to either. macOS needs the driver of the same drive in its kernel collection. USB drives are not supported.

## The screen

One monitor may be at either HDMI port. With two, the start screen is at the port beside the USB-C plug. The Pi's firmware sets up at most 1920 x 1080; macOS then takes the monitor's own size.

## The flash chip

A W25Q128 (3.3 V, JEDEC identity `EF4018`) on the header's SPI0: pins 19 (MOSI), 21 (MISO), 23 (SCLK) and 24 (CE0).

## If nothing starts

planckBoot then says why on the screen. It changes nothing on the drive. "The SD card" or "The NVMe drive" is the one that the Pi was started from.

| It says | What helps |
|---|---|
| there is no macOS for this Pi on it | The drive is not damaged; something else is on it. If macOS is on another drive, take the SD card out. |
| its list of partitions is damaged | Switch the power off and on. If it stays so, repair the list, or write the drive anew, which erases it. |
| its sectors have 4096 bytes | Another drive, or the same one formatted with 512 bytes. |
| it does not answer | Look at the cable, then switch the power off and on. |
| planck.txt: is not on FIRMWARE | Put it back, with the line `settings=chip` or `settings=partition`. |
| settings: the flash chip ... does not answer | Look at the chip's wires, then switch the power off and on. |

## A partition in place of the chip

With `settings=partition` in `planck.txt`, the partition `PitayaNOR` on the same drive takes the chip's place. It needs the driver [PitayaNOR](https://github.com/pitayaOS/PitayaNOR) in the kernel collection and its node in the device trees.

- `partition.py make <file>`, from there, makes its contents: 16 MiB, blank, and nobody's. It has to be on the drive before Recovery starts.
- The first Pi that saves something in it is its owner. No other Pi uses it then.
- planckBoot uses what `planck.txt` names, and never the other one. If that cannot be used, nothing starts, and the screen says why.
- Changing the line moves nothing: macOS starts with what lies in the other one, which may be old or empty.
- If blocks of the partition do not read, planckBoot says so on the screen, and goes on with the newest settings that are whole.
- Do not leave a copy of the drive in the Pi beside the drive itself: if both have the same serial number, macOS may save its settings on the copy.

## Building

Recovery is a raw disk image, taken out of Apple's installer. The three device trees, for Recovery, the installer's second stage and macOS, are in [DeviceTrees](https://github.com/pitayaOS/DeviceTrees).

```
./build.sh build/launch.bin
./pack.py --kernel <kernel collection> --loader build/launch.bin \
          --recovery ../DeviceTrees/raspberrypi/rpi5-macos-recovery.dts \
          --update ../DeviceTrees/raspberrypi/rpi5-macos-update.dts \
          --macos ../DeviceTrees/raspberrypi/rpi5-macos.dts \
          --build 25G450 build/macos.img
```

`--build` is the build of macOS that the drivers are for: 25G450 is macOS 26.7.5, 26C91 is 27.3.1. If Apple's installer has fetched another one, planckBoot does not start its second stage. After an update of macOS you need a new `macos.img`.

A drive's files are for one version of macOS. planckBoot does not support an upgrade from macOS 26 to 27, nor the two beside each other on one drive: install macOS 27 on an empty drive.

`--text` is for developers: a start then shows the kernel's text on the screen and on the serial line. `--add-recovery`, `--add-update`, `--add-first` and `--add-macos` give one stage more boot arguments: `--add-macos="serial=3"`, with the equals sign. With `--time` the same input makes the same file, byte for byte.

### macOS 27

- Take XNU and the device trees from the same release as planckBoot: macOS 27 asks for things in both that macOS 26 does not know.
- macOS's collection needs `com.apple.iokit.IOTimeSyncFamily` and `com.apple.plugin.IOgPTPPlugin`. Without them the screen keeps the kernel's text.
- A device tree of your own names the form of Apple's certificates in `chosen`: `secureboot-certificate-format` and `cryptex1-certificate-format` are `"x509"`, `secureboot-key-scheme` and `cryptex1-key-scheme` are `"rsa4096"`. Without them the installer stops after Apple's approval.

### The kernel's exception level

planckBoot starts the kernel at EL2 if the kernel is made for it, and at EL1 otherwise. Take the kernel and planckBoot from the same release: an older planckBoot starts every kernel at EL1.

If a start at EL2 makes trouble, `el2=0` in the boot arguments gives a start at EL1 with the same kernel, for example `--add-macos="el2=0"`. The serial line says `to EL2` or `to EL1`.

### Two files

With `--recovery-kernel <kernel collection>` Recovery and the installer's second stage get drivers of their own: `pack.py` then also writes `recovery.img`, beside `macos.img`. A driver that keeps macOS from starting does not keep Recovery from it.

- Both files go to `FIRMWARE`. planckBoot reads `recovery.img` only for these two stages, and looks at all of it before it uses it. If it is missing or damaged, Recovery does not start, and the screen says why; macOS does.
- Recovery's collection needs the driver [PitayaMemoryDisk](https://github.com/pitayaOS/PitayaMemoryDisk), macOS's does not.
- After an update of macOS a new `macos.img` is enough: the same call without `--recovery`, `--update` and `--recovery-kernel`.

`macos.img` works on any board, but it has Apple's drivers in it: do not pass it on.

## The drive

| Partition | Type | Contents |
|---|---|---|
| `FIRMWARE` | EFI system, FAT32 with clusters of 4096 bytes or more; the first of this type | `macos.img`, `recovery.img` if there are [two files](#two-files), `config.txt`, `planck.txt`, and the Raspberry Pi's `bcm2712-rpi-5-b.dtb` and `overlays` |
| Recovery | `50495245-434F-5645-5259-494D41474531` | what `./recovery-part.py make <disk image> <file>` makes |
| `PitayaNOR`, only for `settings=partition` | `DDD47AC9-C75D-45FE-A2A2-D4783A985CAE` | what `partition.py make <file>` makes. Exactly 16 MiB, at a multiple of 4096 bytes, and only one on the drive |

`planck.txt` has one line, `settings=chip` or `settings=partition`. `config.txt`:

```
kernel=macos.img
arm_64bit=1
os_check=0
auto_initramfs=0
max_framebuffers=2
framebuffer_depth=32
framebuffer_ignore_alpha=1
disable_overscan=1
dtoverlay=vc4-kms-v3d
pciex4_reset=0
dtoverlay=nospi10
enable_rp1_uart=1
dtparam=uart0_console
```

The serial line is on the header, pins 8 and 10, at 115200 baud.

**Use one chip for one drive.** If the macOS that the chip's settings name is not on the drive, Recovery starts with empty settings, and macOS saves them over the old ones. An installation also belongs to the board that made it: Apple approves it for that board's number.

## Device trees

The trees in [DeviceTrees](https://github.com/pitayaOS/DeviceTrees) fit as they are. For a tree of your own:

- What belongs to one board or one start is a placeholder, such as `placeholder("loader/dram-size/0x8")`, or zeros of that length. If something is missing, has another length, or is a placeholder that nobody fills in, `pack.py` stops and names it. It also refuses a serial number.
- It has the node `cpus/cpu0` alone, and `pack.py` adds the other three cores, or all four. Their clock (`timebase-frequency`, `fixed-frequency`) is 24 or 54 MHz; macOS gets 24.
- Wi-Fi needs the node `arm-io/cyw43455`, and Bluetooth `arm-io/bluetooth`.
- The node `pitaya-nor` at the root is for [the partition in place of the chip](#a-partition-in-place-of-the-chip), with `pitaya-nor-owner`, 16 bytes, in `chosen`. All three trees have it, or none. planckBoot fills it in and takes out the chip's node, `arm-io/rp1/spi0`, or leaves that one and takes this one out.
- The nodes of the film decoder, `arm-io/hevc` and `arm-io/iommu-codec`, go only into macOS's tree. So does `sound` at the root, for the [sound driver](https://github.com/pitayaOS/BroadcomBCM2712): `dma-channels` and `dma-requests` have the values of a BCM2712 of stepping D0, and planckBoot takes the node out on any other.
- A node `vram` at the root is memory for pictures, only with the [display driver](https://github.com/pitayaOS/BroadcomBCM2712) in the collection. The last four of the 12 bytes of its `reg` are its size, 64 MiB or more and a multiple of 16 KiB; planckBoot puts it at the end of the memory, or takes the node out on a BCM2712 before stepping D0. 256 MiB hold the pictures of a 4K screen.

## Security

- **Programs' signatures.** Some programs for the Raspberry Pi, such as the graphics files, are not signed by Apple. Give `pack.py` a list of them, `--trust-cache=<file>` (a trust cache of version 2, up to 169 programs), and the installed macOS checks signatures and trusts these programs too. The check is weaker than on a Mac as long as the device tree switches System Integrity Protection off (`lp-sip0`): a program that was changed after it was signed can still start. For an image with [PitayaSetup](https://github.com/pitayaOS/PitayaSetup), `--setup=<number of its job>` closes the protected folders as soon as that job is done, and then such a program does not start. Without a list it checks none. Recovery, the installer and the first start after an installation never do.
- **There is no secure boot and no Secure Enclave.** Whoever can write to the drive decides what starts. planckBoot checks that Apple's files belong together, but no signatures.
- **Recovery.** Without FileVault it asks for no password: whoever can start it at the Pi has root in its Terminal, and can read and change what is on the drive. With FileVault it asks for a user's password, and the volume with your files stays locked until somebody unlocks it. Without a Secure Enclave that is not the protection of a Mac: don't count on it against somebody who has the Pi in hand.
- **A start with a login in text** (`pitaya-text-...`) can be asked for by root alone. In that start launchd treats root as if System Integrity Protection were off: root can switch off, stop and signal Apple's own services, and set environment variables for them. The protected folders stay closed, and the next ordinary start is as strict as always. Not every effect of this is known. The kernel's messages, network addresses among them, are on the screen before anybody has logged in.
- **The machine's number.** Apple's servers approve an installation for a machine's number (ECID). A Pi has none, so planckBoot makes one from the board's serial number. It is always the same for a board.
- **What the machine calls itself** is in the device tree. Apple's installer needs a machine that it knows, such as its virtual Mac, `VirtualMac2,1`.
- **The local policy** that Apple's installer leaves on the drive is handed to macOS, as on a Mac.

## Wi-Fi and Bluetooth

These files of the radio chip go into the root folder of `FIRMWARE`, beside `macos.img`. Raspberry Pi OS has them in `/lib/firmware/brcm`; some are links there, so copy them with `cp -L`. [The chip's files](https://github.com/pitayaOS/InfineonCYW43455/blob/main/Using.md#the-chips-files) says how to get them without a Raspberry Pi.

- Wi-Fi: `brcmfmac43455-sdio.bin`, `brcmfmac43455-sdio.clm_blob` and `brcmfmac43455-sdio.txt`
- Bluetooth: `BCM4345C0.hcd`

If one is missing, macOS starts without Wi-Fi or without Bluetooth, and the serial line says so.

## Tests

`test/run.sh` runs all tests on a Mac in about a minute. It needs Apple's Command Line Tools, but no Raspberry Pi and no file of Apple's. The code that talks to the hardware is not covered.

## The files

| File | What it does |
|---|---|
| `head.S`, `counter24.S` | the beginning of `macos.img`: puts the pieces in their places, checks them, sets the system counter to 24 MHz |
| `launch.c`, `secondary.S`, `leave.S`, `handoff.c` | the step from the firmware's state to the kernel's, for all four cores |
| `one.c`, `stage.c` | which stage comes, and what it needs |
| `pcie.c`, `nvme.c`, `apfs.c`, `fat.c` | reading the drive |
| `card.cpp`, `SDHost.hpp`, `SDTypes.hpp` | reading an SD card |
| `monitor.cpp`, `DataLine.hpp` | telling a monitor that the 4K signal of the start before is over |
| `image.c` | checking and laying out `recovery.img` |
| `nor.c`, `settings.c` | reading the flash chip and the settings on it |
| `partition.c` | the partition in place of the flash chip |
| `boot.c`, `fetch.c`, `im4p.h` | what the kernel is told about the installed macOS |
| `board.c`, `machine.c`, `recovery.c`, `bare.c` | the board's own values, the machine's number, Recovery, a few basics |
| `screen.c`, `letters/` | the mark and the text on the screen |
| `mark/` | the mark of a start, not under planckBoot's licence: [LICENSE.txt](mark/LICENSE.txt). Without `mark.h` the screen is black |
| `pack.py`, `recovery-part.py` | make `macos.img`, `recovery.img` and Recovery's partition |
