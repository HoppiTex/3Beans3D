# Status and to-do list

This file describes the current state of 3Beans3D: what works, what does not, and what is planned. It is updated as
the project moves forward. The [README](../README.md) describes the project itself; networking details are in
[NETWORK.md](NETWORK.md).

*Last updated: December 2026.*

## What works

* Everything inherited from 3Beans: low-level emulation of the 3DS, booting the HOME menu, many games playable.
* Luma3DS runs inside the emulator (the Rosalina menu opens), so Luma-based tools can be used later.
* WiFi chip emulation up to the scan: boot, reset and re-initialization, firmware download handshake (BMI/HTC), WMI
  commands for scanning and channel setup, scan results.
* Virtual access point, WPA2-PSK handshake (access point side) and libslirp / TAP network backends. These are
  implemented and unit-tested but have **not yet been confirmed against the real NWM module**.

## What does not work yet

### Networking

| Problem | Details |
|---|---|
| AP list stays empty | NWM does not accept the reported network. The expected BSS info layout is unconfirmed (`wifiBssFormat`) |
| Reception icon / AP list | Unclear whether NWM accepts the reported networks. Test: look at the status-bar reception icon and run the connection test; a `Connect to` line in `3beans-net.log` means NWM is trying to connect. Connection test currently ends with error 003-4199 (access point not found) |
| Leaving the settings appears to hang | Consequence of the retry loop above; to be re-tested with `wifiPassphrase` set |
| Internet access, DHCP/DNS through slirp | Not reached yet |
| Friends, Pretendo Network, online play | Depend on a working connection |

### Graphics and stability

* Mario Kart 7 and Sonic Lost World: wrong lighting, untextured enemies.
* Freaky Forms Deluxe: crashes when entering a dungeon.
* Animal Crossing: New Leaf and The Chase Begins: crash or black screen before the main menu.
* Performance: Mario Kart 7 should run at a steady 60 FPS on the development machine; it currently does not.

## Upstream

* The original 3Beans received an update. Merge it into the fork (the networking changes touch `core.h`, `core.cpp`,
  `settings.*`, `wifi.*`, `b3_frame.*` and the `Makefile`).

## Roadmap

1. **Connect to the internet.** Get the AP list, saved connections and DHCP working. Test with homebrew (Anemone,
   Universal-Updater) and the 3DS browser.
2. **Bugs and speed.** Compare the GPU code against reference implementations, fix the crashes above, profile and
   optimize. Stable timing is also a requirement for fair online play.
3. **Online services.** Friend list, Pretendo Network (Nimbus), online play such as Mario Kart 7. Console-specific
   files come from the user's own dump; nothing is shared. Most games need only Nimbus, not a PNID; see
   [PretendoSetup.md](PretendoSetup.md).
4. **Missing features.** See below.

## Planned features and changes

* **Controls**
  * Missing bindings: **power button**, **network (WiFi) slider** and **3D slider**. (The volume slider is not
    needed.)
  * Better controller handling, gyro support, webcam support.
* **Cartridges:** inserting or swapping a cartridge must not restart the emulator.
* **Cart Auto-Boot:** remove the setting.
* **Code style (to be done in one pass, across all code):**
  1. Rename everything to 3Beans3D.
  2. No abbreviations: every variable, function and type gets a full, descriptive name.
  3. Use PascalCase for all names.
  4. Apply the same rules to file and folder names, including the `docs` folder itself.
  New code (for example `src/core/io/wpa2.*`) already follows rules 2 and 3.
* **Per-user data folder:** keep the settings file, logs (`3beans-net.log`) and other data in a dedicated per-user
  directory (on Linux `~/.config` and `~/.local/share` under a `3Beans3D` folder, with the equivalents on other
  platforms) instead of the working directory.
* **Platforms:** the networking backend currently supports Linux and macOS only; Windows needs a `WSAPoll` port.

## Reporting problems

* Networking: attach `3beans-net.log` (run with `B3_NETLOG=1`) and say which settings were active.
* Crashes: attach `gdb -batch -ex run -ex bt ./3beans` output.
* Never attach NAND or SD images, `.ini` files containing passphrases, or other console data.
