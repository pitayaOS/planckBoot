# Using planckBoot

## What it starts

At each start planckBoot looks at the drive and at the settings and decides what comes next:

| What it finds | What it starts |
|---|---|
| no macOS on the drive, a macOS that asks for Recovery because it could not start, or the setting `boot-command = recover` | macOS Recovery. If it is not there or damaged, an installed macOS in its place, after a text that says why |
| another macOS on the drive was chosen on Apple's start page, the first page of Recovery | that one, once; with "Always use" from then on |
| an installation that Apple's installer has begun | the installer's second stage; after three failed attempts, Recovery |
| an installation that has just finished | the first start of the new macOS |
| an installed macOS | macOS |
| an installed macOS that has saved its session and switched itself off | [that session](#hibernation) |

If the same stage fails again and again, planckBoot stops and says so. A new `macos.img` begins to count anew. After a new `recovery.img` alone, switch the power off and on. An installation whose second stage has failed three times has to begin again, from Recovery.

A macOS that was chosen on Apple's start page is for the restart right after it. If the Pi is shut down instead, or that macOS does not start twice in a row, the usual one comes. This needs a bootloader of the Raspberry Pi (EEPROM) from February 2025 or newer; an older one does not count its starts, and planckBoot always starts the usual macOS.

The start page also needs the file `SFR/current/RestoreVersion.plist` on the volume `iSCPreboot`; Apple's installer puts it there. `pack.py --restore-version=<RestoreLongVersion>` writes the version from that file into the device trees, as it is on a Mac.

planckBoot reads these words in macOS's settings (`nvram`):

| Setting | What it does |
|---|---|
| `boot-command=recover` | the next start is Recovery |
| `recovery-boot-mode` | the same: with it macOS asks for Recovery when it could not start |
| `boot-image=<place>` | macOS sets it itself: where on the drive its saved session begins |
| `boot-args` with `boot-image=0` in it | a saved session is given up |
| `boot-args` with `kaslr=0` in it | the kernel's addresses stay as they were linked. Otherwise planckBoot moves them to another of 1024 places at each start, if the image was packed with `--slide` |
| `pitaya-text-<the first 8 letters of the volume group>=1` | the next start of this macOS has a login in text in place of the desktop, with the kernel's messages on the screen. It counts for that one start; if macOS stops before it has saved its settings, it can come once more. It needs a kernel that knows `text-start`, and an image that closes the protected folders (`--setup`): with them open, launchd leaves out in every start what is switched off. Don't set it by hand: [`raspi-config`](https://github.com/pitayaOS/PiUtilities) does, together with what macOS needs for it, and again at each login in text; it also leads back to the desktop. Set alone, the desktop comes and each key counts twice, in that one start. A planckBoot that can do this says `pitaya-text` = 2 in `/chosen` of macOS's device tree. See [Security](#security) |
| `pitaya-setup-<the first 8 letters of the volume group>=<number>` | [PitayaSetup](https://github.com/pitayaOS/PitayaSetup) has done its job; see [Security](#security) |

## Memory

4 GB is the least that planckBoot accepts, and of more it uses 8 GB. The drive is the one that the Pi's firmware has started from: an SD card, else the NVMe drive. planckBoot never looks at the other one, and writes to neither, but for the mark of a [saved session](#hibernation). macOS needs the driver of the same drive in its kernel collection. USB drives are not supported.

## Hibernation

Only with an image that was packed with `--session`. Any other one leaves the setting `boot-image` out, and never reads or writes a saved session.

**`--session` is for trials only.** It is not safe for everyday use: nothing protects a saved session against being changed or exchanged.

macOS can write its memory to the drive and switch the Pi off. At the next start planckBoot reads the part of it that the kernel needs, checks it and enters the kernel where it stopped; the kernel reads the rest. The form is Apple's own, and the kernel has to be built for it.

- A session is good for one start. Before it goes on, planckBoot marks it on the drive as used. This is the only thing that planckBoot ever writes: four bytes in the first block of the file.
- If something in it is wrong, planckBoot marks it as used, says why on the screen, and macOS starts as usual. What was open and not saved is lost, the files on the drive are not.
- The same happens if something else starts first: Recovery, an installation, or another macOS.
- If the drive does not read the first block or does not take the mark, planckBoot starts nothing: a later start could otherwise go on from a session that is no longer true, and that destroys the file systems. Without the setting `boot-image` macOS starts again.
- **While a session waits, change nothing around it:** neither the start files nor what is on its drives. An image without `--session`, or an older planckBoot, starts macOS anew and leaves the session waiting. An image with `--session` could later go on from it, and that destroys the file systems.
- The kernel made for this does not hibernate if a volume of macOS is encrypted, as with FileVault, and only if the image takes sessions (`pitaya-session` in `/chosen`).
- It is not encrypted: whoever has the drive can read what was in the memory. planckBoot does not take an encrypted one, as nothing keeps its key.
- Only a few numbers of the kernel's own code have a checksum. The packed pages have none that planckBoot could check.
- It needs an NVMe drive, and as much memory as at the time when it was saved.

## The screen

One monitor may be at either HDMI port. With two, the start screen is at the port beside the USB-C plug. The Pi's firmware sets up at most 1920 x 1080; macOS then takes the monitor's own size.

## The flash chip

A W25Q128 (3.3 V, JEDEC identity `EF4018`) on the header's SPI0: pins 19 (MOSI), 21 (MISO), 23 (SCLK) and 24 (CE0).

## Trying new start files for one start

The Pi's firmware can take the file `tryboot.txt` in place of `config.txt` for a single start, if it is asked to before a restart; in Linux that is `sudo reboot "0 tryboot"`. With another `kernel=` in it, a new `macos.img` is tried, and whatever happens, the start after it is the old one again.

In such a start planckBoot starts macOS and nothing else. It gives [PitayaSetup](https://github.com/pitayaOS/PitayaSetup) no new job, and its folders stay closed. PitayaSetup has to have done its work before; after "Erase All Content and Settings" that is not so, until macOS has started once in the ordinary way. If planckBoot cannot go on, as with a damaged `macos.img`, it says why for half a minute and restarts the Pi. If the new kernel hangs, the Pi restarts by itself after about 16 seconds, if [BroadcomBCM2712Watchdog](https://github.com/pitayaOS/BroadcomBCM2712) is in the kernel collection. If macOS runs and only its desktop does not come, or if it stops later, switch the power off and on.

To keep the new one, write its name into `config.txt`.

The files of one set can lie in a folder of their own on FIRMWARE, with a name of at most 8 letters and digits. Pack such a `macos.img` with `--set=<that name>`: planckBoot then takes the `password.img` from there.

## Start files for more than one version of macOS

**Not tried on a Raspberry Pi yet.** Do not update to another version of macOS on a Pi that you need.

The kernel and its drivers belong to one version of macOS. For another version, lay a second set on FIRMWARE, in a folder with the name of its build, such as `26C91/macos.img` for macOS 27.3.1 (26C91), and its `password.img` beside it. planckBoot looks which macOS is about to start and takes the set for it. So each of two macOS on one drive gets its own.

- **For an update of macOS,** lay the set for the new version there first, then update. Apple's installer goes on with it, and so does the new macOS. Pack this `macos.img` with `--update=<its tree>`, and without `--recovery`.
- A folder goes before the files in the top folder, if both are for the same version. An image that lies in a folder itself and says so (`--set`) stays with its own files.
- All sets have to be packed for the same form of planckBoot. The planckBoot of the file that `config.txt` names is the one that runs.
- planckBoot does not find the folder of a beta by itself.

## PCI Express at generation 3

With the line `dtparam=pciex1_gen=3` in `config.txt` on FIRMWARE, macOS uses the NVMe drive at generation 3, nearly twice as fast. The Raspberry Pi 5 is specified for generation 2, and some drives or cables don't work at 3. Without the line, or with any other value, it is 2.

The Pi's firmware then reads `macos.img` at generation 3, too. planckBoot, Recovery and the installation stay at 2. If the Pi does not start any more, take the line out again on any computer that reads the partition FIRMWARE.

## If nothing starts

planckBoot then says why on the screen. "The SD card" or "The NVMe drive" is the one that the Pi was started from.

| It says | What helps |
|---|---|
| there is no macOS for this Pi on it | The drive is not damaged; something else is on it. If macOS is on another drive, take the SD card out. |
| its list of partitions is damaged | Switch the power off and on. If it stays so, repair the list, or write the drive anew, which erases it. |
| its sectors have 4096 bytes | Another drive, or the same one formatted with 512 bytes. |
| it does not answer | Look at the cable, then switch the power off and on. |
| macos.img: it did not come whole from the drive into the memory | Switch the power off and on. With `dtparam=pciex1_gen=3` in `config.txt`, take that line out. |
| planck.txt: is not on FIRMWARE | Put it back, with the line `settings=chip` or `settings=partition`. |
| macOS ...: it cannot be installed yet: its start files are not on FIRMWARE | Nothing: an update of macOS came before the start files for it. The macOS from before starts again by itself. Install the update once its start files are there. |
| macOS ...: it is on this drive, but its start files are not on FIRMWARE | Put the start files for that version of macOS on FIRMWARE. Nothing has to be erased. |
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

`--build` is the build of macOS that the drivers are for: 25G450 is macOS 26.7.5, 26C91 is 27.3.1. If Apple's installer has fetched another one, planckBoot starts its second stage only if there are [start files for that version](#start-files-for-more-than-one-version-of-macos), too. Otherwise the macOS from before starts again.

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
- `recovery.img` stays as it was when macOS is updated. What the new version needs: [start files for more than one version](#start-files-for-more-than-one-version-of-macos).

`macos.img` works on any board, but it has Apple's drivers in it: do not pass it on.

## The drive

| Partition | Type | Contents |
|---|---|---|
| `FIRMWARE` | EFI system, FAT32 with clusters of 4096 bytes or more; the first of this type | `macos.img`, `recovery.img` if there are [two files](#two-files), `config.txt`, `planck.txt`, and the Raspberry Pi's `bcm2712-rpi-5-b.dtb` and `overlays`; `RECOVERY.DSK`, Recovery's disk: what `./recovery-part.py make <disk image> RECOVERY.DSK` makes, about 2 GB |
| Recovery, on older drives in place of `RECOVERY.DSK` | `50495245-434F-5645-5259-494D41474531` | the same contents |
| `PitayaNOR`, only for `settings=partition` | `DDD47AC9-C75D-45FE-A2A2-D4783A985CAE` | what `partition.py make <file>` makes. Exactly 16 MiB, at a multiple of 4096 bytes, and only one on the drive |

**"Erase All Content and Settings"** in macOS removes every partition of a type that Apple does not know: `PitayaNOR`, and an older drive's partition for Recovery. `FIRMWARE` and all files on it stay.

- It also removes macOS's local policy, which says how macOS may start. planckBoot then starts macOS without one, with full protection, as it was approved at the installation. Whether macOS can be updated or erased again without one has not been tried.
- With `RECOVERY.DSK` Recovery is still there afterwards. Without it, and if Recovery is asked for, macOS starts in its place. Starting Recovery from `RECOVERY.DSK` has not been tried on a Raspberry Pi yet.
- **Do not use it with `settings=partition`:** the settings go with the partition, and the Pi does not start any more.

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
- **The local policy** that Apple's installer leaves on the drive is handed to macOS, as on a Mac. Behind "Erase All Content and Settings" there is none, and what only a policy can allow is not allowed.

## Wi-Fi and Bluetooth

These files of the radio chip go into the root folder of `FIRMWARE`, beside `macos.img`. Raspberry Pi OS has them in `/lib/firmware/brcm`; some are links there, so copy them with `cp -L`. [The chip's files](https://github.com/pitayaOS/InfineonCYW43455/blob/main/Using.md#the-chips-files) says how to get them without a Raspberry Pi.

- Wi-Fi: `brcmfmac43455-sdio.bin`, `brcmfmac43455-sdio.clm_blob` and `brcmfmac43455-sdio.txt`
- Bluetooth: `BCM4345C0.hcd`

If one is missing, macOS starts without Wi-Fi or without Bluetooth, and the serial line says so.

## Tests

`test/run.sh` runs all tests on a Mac in about two minutes. It needs Apple's Command Line Tools, but no Raspberry Pi and no file of Apple's. The code that talks to the hardware is not covered, except `nvme.c` and `card.cpp`, with a made-up drive and card.

`test/dry.sh <program>` builds a program that does the whole start of macOS up to the kernel with a real drive, and only reads it. It also runs in Linux on a Raspberry Pi; the head of `test/dry.c` says how.

## The files

| File | What it does |
|---|---|
| `head.S`, `counter24.S` | the beginning of `macos.img`: puts the pieces in their places, checks them, sets the system counter to 24 MHz |
| `launch.c`, `secondary.S`, `leave.S`, `handoff.c` | the step from the firmware's state to the kernel's, for all four cores |
| `one.c`, `stage.c` | which stage comes, and what it needs |
| `pcie.c`, `nvme.c`, `apfs.c`, `fat.c` | reading the drive |
| `card.cpp`, `SDHost.hpp`, `SDTypes.hpp` | reading an SD card |
| `monitor.cpp`, `DataLine.hpp` | telling a monitor that the 4K signal of the start before is over |
| `image.c` | checking and laying out `recovery.img`, and a `macos.img` for another version |
| `before.c` | a macOS that is on the drive already: behind an erase, or while it is being updated |
| `hibernate.c` | a session of macOS that goes on from the drive |
| `nor.c`, `settings.c` | reading the flash chip and the settings on it |
| `partition.c` | the partition in place of the flash chip |
| `panic.c` | keeps the log of the last panic for macOS |
| `boot.c`, `fetch.c`, `im4p.h` | what the kernel is told about the installed macOS |
| `board.c`, `machine.c`, `recovery.c`, `bare.c` | the board's own values, the machine's number, Recovery, a few basics |
| `screen.c`, `letters/` | the mark and the text on the screen |
| `mark/` | the mark of a start, not under planckBoot's licence: [LICENSE.txt](mark/LICENSE.txt). Without `mark.h` the screen is black |
| `build.sh` | makes planckBoot itself |
| `pack.py`, `recovery-part.py` | make `macos.img`, `recovery.img` and Recovery's disk, `RECOVERY.DSK` |
