# 3Beans3D

A low-level Nintendo 3DS emulator, continuing the work of [3Beans](https://github.com/Hydr8gon/3Beans) by Hydr8gon.

---

## Overview

3Beans3D emulates the 3DS at a low level: it runs the console's real operating system exactly as the hardware would,
instead of re-implementing system services. Software and hardware GPU rendering are available; CPUs are fully
interpreted. This approach is unusually faithful, and it allows features such as online connectivity to be built by
emulating the *hardware* (for example the WiFi chip) rather than faking OS services.

### Features

* Low-level emulation: boots the HOME menu and runs games on the real operating system
* Software and hardware (OpenGL) rendering
* Online connectivity through an emulated WiFi chip and a virtual access point, with a user-mode network stack
  (see [Networking](docs/NETWORK.md))
* Works with the console's own data, including homebrew setups such as Luma3DS

### Goals

1. Make most games playable without errors
2. Provide complete online functionality
3. Add missing features such as gyro and webcam support

Current status, known issues and the roadmap are kept in [docs/TODO.md](docs/TODO.md).

## Setup

3Beans3D needs files dumped from your own physical 3DS with homebrew access. An Old 3DS is preferable: the original
author reports that the New 3DS has more issues and is much slower, and this fork is developed and tested on an Old 3DS
only.

At minimum you need `boot9.bin`, `boot11.bin` and `nand.bin`, all of which can be dumped with
[GodMode9](https://github.com/d0k3/GodMode9). You will also want an `sd.img`, which can be any
[FAT-formatted image file](https://kuribo64.net/get.php?id=mRJJ5GggXOPbKUMZ) acting as the SD card. If you copy the
contents of your real SD card into it, you get a 1:1 replica of your console. The paths can be set in the path
settings.

Because the real operating system runs, your console's own data (including the friend code seeds that come with the
NAND) is used as-is. Nothing has to be mounted separately.

### Keep your data safe

* **Work on copies.** The emulator writes to `nand.bin` and `sd.img`. Keep untouched backups of your dumps.
* **Never share your dumps.** They identify your console. Do not upload them anywhere, including issue trackers.
* **Do not copy `sd.img` back to your real SD card** without a backup of the real card first, and never while the
  emulator is running.
* **One console identity online at a time.** Do not be online with the emulator and the real console that the dumps
  came from at the same time.

## Usage

Once the files are in place, 3Beans3D behaves like the console they were dumped from. Controls can be viewed and changed
in the Settings menu. You can boot without a cartridge through the System menu, or select one through the File menu.

Note that 3Beans3D needs **encrypted** cartridge dumps, unlike high-level emulators which typically expect decrypted
ones. GodMode9 can dump both, so make sure you get the right one.

### Networking

Choose **Settings → Network** to select how the emulated console reaches the internet. Details, options and
troubleshooting are in [docs/NETWORK.md](docs/NETWORK.md). Services such as [Pretendo Network](https://pretendo.network)
are independent projects with their own rules; read them before connecting (a setup summary is in
[docs/PretendoSetup.md](docs/PretendoSetup.md)). 3Beans3D is not affiliated with them.

## Building

**Windows:** install [MSYS2](https://www.msys2.org) and run
`pacman -Syu mingw-w64-ucrt-x86_64-{gcc,pkg-config,wxwidgets3.3-msw,portaudio,libepoxy,jbigkit} make` to get the
dependencies. In the project root, run `make -j$(nproc)`.

**macOS/Linux:** install [wxWidgets](https://www.wxwidgets.org) (v3.3.2 or higher), [PortAudio](https://www.portaudio.com)
and [Epoxy](https://github.com/anholt/libepoxy), plus [libslirp](https://gitlab.freedesktop.org/slirp/libslirp) for
networking. Use a package manager such as [Homebrew](https://brew.sh) on macOS, or the built-in one on Linux. Then run
`make` in the project root.

Build options:

| Option | Meaning |
|---|---|
| `make SLIRP=0` | Build without networking, even if libslirp is installed |
| `make SLIRP=1` | Require libslirp (the default is automatic detection) |
| `make LOG=3` | Verbose emulator logging (very large output, for debugging only) |

After changing these options, run `rm -rf build` first so everything is rebuilt.

## Contributing

Like the original, this is a hobby project. **I will not accept pull requests, and I do not want donations.**
Bug reports with logs are welcome; see [docs/TODO.md](docs/TODO.md) for what to include.

Transparency note: this fork relies heavily on AI assistance for coding, and the maintainer does not claim to
understand every line of it. Changes are tested on real dumps before they are published, but expect rough edges.

## License and credits

3Beans3D is a fork of [3Beans](https://github.com/Hydr8gon/3Beans) by **Hydr8gon** and is licensed under the same terms
(GPLv3, see `LICENSE`). Almost all of the emulator is Hydr8gon's work. 3Beans3D is not affiliated with Nintendo,
Hydr8gon or Pretendo Network.

## References

* [GBATEK](https://problemkaputt.de/gbatek.htm): incomplete but great reference for the 3DS hardware
* [3dbrew](https://www.3dbrew.org): comprehensive wiki covering high- and low-level details
* [libctru](https://github.com/devkitPro/libctru): a homebrew library that shows how to interact with the OS
* [Teakra](https://github.com/wwylele/teakra): the only source for newer aspects of the Teak architecture
* [Corgi3DS](https://github.com/PSI-Rockin/Corgi3DS): the first LLE 3DS emulator
* [Hydra's Lair](https://hydr8gon.github.io): the original author's blog
* [Discord Server](https://discord.gg/JbNz7y4): the original author's community (for the original projects)
