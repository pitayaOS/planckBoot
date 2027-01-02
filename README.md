# planckBoot

planckBoot starts macOS on a Raspberry Pi 5 from an NVMe drive. The Pi's firmware loads it together with the kernel, the drivers and the device trees, and planckBoot starts what the drive and the settings ask for: macOS Recovery, an installation that Apple's installer has begun, or the installed macOS.

planckBoot shows its mark on the screen, with a progress bar if the kernel can take it over, and text only if it cannot go on; the serial line says more. It never writes to the flash chip, and only one thing to the drive, with an image that was packed for it: that a [saved session](Using.md#hibernation) of macOS is used.

## What you need

- a Raspberry Pi 5 with at least 4 GB of memory
- macOS 26.7.5 or 27.3.1
- an NVMe drive with sectors of 512 bytes. planckBoot can read an SD card (SDHC or SDXC) too, but nobody has started macOS from one yet
- a W25Q128 flash chip on the header, for the settings that a Mac keeps in such a chip, or [a partition of the drive](Using.md#a-partition-in-place-of-the-chip) in its place
- a kernel collection: [XNU for the Raspberry Pi 5](https://github.com/pitayaOS/xnu), the drivers ([BroadcomBCM2712](https://github.com/pitayaOS/BroadcomBCM2712), [RP1](https://github.com/pitayaOS/RP1)) and Apple's extensions
- [DeviceTrees](https://github.com/pitayaOS/DeviceTrees), in the folder beside this one, and Apple's Recovery

Nothing of Apple's is in this repository.

## Building

You need a Mac, Python 3, [adtc](https://github.com/pitayaOS/adtc) and `aarch64-none-elf-gcc` (`brew install --cask gcc-aarch64-embedded`).

```
./build.sh build/launch.bin
./pack.py --kernel <kernel collection> --loader build/launch.bin \
          --recovery ../DeviceTrees/raspberrypi/rpi5-macos-recovery.dts \
          --update ../DeviceTrees/raspberrypi/rpi5-macos-update.dts \
          --macos ../DeviceTrees/raspberrypi/rpi5-macos.dts \
          --build 25G450 build/macos.img
```

For macOS 27.3.1 it is `--build 26C91`.

[Using.md](Using.md) has the options, the layout of the drive, the wiring of the chip and what the device trees need.

## Security

There is no secure boot and no Secure Enclave, and the installed macOS checks programs' signatures only if `pack.py` is given a list of those that are not Apple's. See [Using.md](Using.md#security).

## Licence

Apache-2.0, see [LICENSE](LICENSE), [NOTICE](NOTICE) and [CREDITS.md](CREDITS.md). planckBoot is not affiliated with or endorsed by Apple Inc. or Raspberry Pi Ltd. macOS and Mac are trademarks of Apple Inc. Raspberry Pi is a trademark of Raspberry Pi Ltd.
