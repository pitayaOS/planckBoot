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

Recovery is a raw disk image, taken out of Apple's installer. There are three device trees: for Recovery, the installer's second stage and macOS.

```
./build.sh build/launch.bin
./pack.py --kernel <kernel collection> --loader build/launch.bin \
          --recovery recovery.dts --update update.dts --macos macos.dts \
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

The form is Apple's, as in [DeviceTrees](https://github.com/pitayaOS/DeviceTrees). `pack.py` wants each tree as one text without `/include/`, `placeholder(...)` and `serial-number`, with one core, `cpus/cpu0`, and there 54 MHz as `timebase-frequency` and `fixed-frequency`; it adds the other three cores. planckBoot fills these values in at each start, so there has to be room for them (sizes in bytes):

| Tree | Node | Properties |
|---|---|---|
| all three | `chosen` | `dram-base` 8, `dram-size` 8, `random-seed` 256, `nvram-proxy-data` 65536, `nvram-current-bank` 4, `unique-chip-id` 8, `utc-time` 8 |
| | `arm-io/rp1/ethernet` | `local-mac-address` 6 |
| | `pram` | `reg` 16 |
| Recovery, macOS | `chosen` | `boot-uuid` 37 |
| Recovery | `chosen/memory-map` | `PiDisk` 16 |
| second stage | `chosen/memory-map` | `RAMDisk` 16 |
| second stage, macOS | `chosen` | `boot-nonce` 8, `boot-manifest-hash` 48 |
| | `chosen/secure-boot-hashes` | `sfr-manifest-hash` 48 |
| macOS | `chosen` | `apfs-preboot-uuid` 37, `boot-objects-path` 140, `root-snapshot-name` 85 |
| | `chosen/secure-boot-hashes` | `system-volume-auth-blob` 208, `base-system-volume-auth-blob` 208 |
| | `chosen/asmb` | `lp-nsih`, `lp-lpnh`, `lp-rpnh`, `lp-spih` 48 each, `lp-stng` 8, `lp-smb0`, `lp-smb1`, `lp-smb2` 4 each, `lp-hrlp` 1 |
| | `chosen/memory-map` | `TrustCache` 16 |
| | `chosen/boot-object-manifests` | `lpol` 16 |

## Security

- **macOS does not check programs' signatures.** `pack.py` gives every stage `amfi_get_out_of_my_way=1 amfi_allow_any_signature=1`, because the drivers for the Raspberry Pi are not signed by Apple. You can change this in `COMMON` in `pack.py`.
- **There is no secure boot and no Secure Enclave.** Whoever can write to the drive decides what starts. planckBoot checks that Apple's files belong together, but no signatures.
- **The machine's number.** Apple's servers approve an installation for a machine's number (ECID). A Pi has none, so planckBoot makes one from the board's serial number. It is always the same for a board.
- **What the machine calls itself** is in the device tree. Apple's installer needs a machine that it knows, such as its virtual Mac, `VirtualMac2,1`.
- **The local policy** that Apple's installer leaves on the drive is handed to macOS, as on a Mac.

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
