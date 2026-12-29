# Using planckBoot

## What it starts

At each start planckBoot looks at the drive and at the settings and decides what comes next:

| What it finds | What it starts |
|---|---|
| no macOS on the drive, or the setting `boot-command = recover` | macOS Recovery |
| an installation that Apple's installer has begun | the installer's second stage; after three failed attempts, Recovery |
| an installation that has just finished | the first start of the new macOS |
| an installed macOS | macOS |

## Memory

4 GB is the least that planckBoot accepts, and of more it uses 8 GB. SD cards and USB drives are not supported.

## The flash chip

A W25Q128 (3.3 V, JEDEC identity `EF4018`) on the header's SPI0: pins 19 (MOSI), 21 (MISO), 23 (SCLK) and 24 (CE0).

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

`--build` is the build of macOS that the drivers are for. If Apple's installer has fetched another one, planckBoot does not start its second stage. After an update of macOS you need a new `macos.img`.

`--add-recovery`, `--add-update`, `--add-first` and `--add-macos` give one stage more boot arguments: `--add-macos="-v"`, with the equals sign. With `--time` the same input makes the same file, byte for byte.

`macos.img` works on any board, but it has Apple's drivers in it: do not pass it on.

## The drive

| Partition | Type | Contents |
|---|---|---|
| `FIRMWARE` | EFI system, FAT32; the first of this type | `macos.img`, `config.txt`, `planck.txt`, and the Raspberry Pi's `bcm2712-rpi-5-b.dtb` and `overlays` |
| Recovery | `50495245-434F-5645-5259-494D41474531` | what `./recovery-part.py make <disk image> <file>` makes |

`planck.txt` has one line, `settings=chip`. `config.txt`:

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
- The nodes of the film decoder, `arm-io/hevc` and `arm-io/iommu-codec`, go only into macOS's tree.
- A node `vram` at the root is memory for pictures, only with the [display driver](https://github.com/pitayaOS/BroadcomBCM2712) in the collection. The last four of the 12 bytes of its `reg` are its size, 64 MiB or more and a multiple of 16 KiB; planckBoot puts it at the end of the memory, or takes the node out on a BCM2712 before stepping D0. 256 MiB hold the pictures of a 4K screen.

## Security

- **Programs' signatures.** Some programs for the Raspberry Pi, such as the graphics files, are not signed by Apple. Give `pack.py` a list of them, `--trust-cache=<file>` (a trust cache of version 2, up to 169 programs), and the installed macOS checks signatures as on a Mac and trusts these programs too. Without a list it checks none. Recovery and the installer never do.
- **There is no secure boot and no Secure Enclave.** Whoever can write to the drive decides what starts. planckBoot checks that Apple's files belong together, but no signatures.
- **The machine's number.** Apple's servers approve an installation for a machine's number (ECID). A Pi has none, so planckBoot makes one from the board's serial number. It is always the same for a board.
- **What the machine calls itself** is in the device tree. Apple's installer needs a machine that it knows, such as its virtual Mac, `VirtualMac2,1`.
- **The local policy** that Apple's installer leaves on the drive is handed to macOS, as on a Mac.

## Wi-Fi and Bluetooth

These files of the radio chip go into the root folder of `FIRMWARE`, beside `macos.img`. Raspberry Pi OS has them in `/lib/firmware/brcm`; some are links there, so copy them with `cp -L`.

- Wi-Fi: `brcmfmac43455-sdio.bin`, `brcmfmac43455-sdio.clm_blob` and `brcmfmac43455-sdio.txt`
- Bluetooth: `BCM4345C0.hcd`

If one is missing, macOS starts without Wi-Fi or without Bluetooth, and the serial line says so.

## Tests

`test/run.sh` runs all tests on a Mac in about a minute. It needs Apple's Command Line Tools, but no Raspberry Pi and no file of Apple's. The code that talks to the hardware is not covered.

## The files

| File | What it does |
|---|---|
| `head.S`, `counter24.S` | the beginning of `macos.img`: puts the pieces in their places, checks them, sets the system counter to 24 MHz |
| `launch.c`, `secondary.S`, `handoff.c` | the step from the firmware's state to the kernel's, for all four cores |
| `one.c`, `stage.c` | which stage comes, and what it needs |
| `pcie.c`, `nvme.c`, `apfs.c`, `fat.c` | reading the drive |
| `nor.c`, `settings.c` | reading the flash chip and the settings on it |
| `boot.c`, `fetch.c`, `im4p.h` | what the kernel is told about the installed macOS |
| `board.c`, `machine.c`, `recovery.c`, `bare.c` | the board's own values, the machine's number, Recovery, a few basics |
| `screen.c`, `letters/` | the text on the screen |
| `pack.py`, `recovery-part.py` | make `macos.img` and Recovery's partition |
