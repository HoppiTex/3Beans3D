# Networking in 3Beans3D

3Beans3D runs the real 3DS operating system, so the OS talks to an emulated **Atheros AR6014 WiFi chip** over SDIO.
Online support is built by emulating that chip: a virtual access point answers the console's scans and connection
attempts, and the network traffic is handed to the host through a pluggable backend.

Current status and open problems are tracked in [TODO.md](TODO.md).

## Architecture

| Layer | What it does | Source |
|---|---|---|
| SDIO / BMI / HTC | Boot and handshake of the chip, firmware download, mailboxes | `src/core/io/wifi.cpp` |
| WMI commands | Scan, probed SSIDs, channel list, connect, disconnect | `src/core/io/wifi.cpp` |
| Virtual access point | Reports an open network (`3Beans-Net`) and any saved SSID the console probes for | `src/core/io/wifi.cpp` |
| WPA2 authenticator | Access point side of the 4-way handshake for saved WPA2 connections | `src/core/io/wpa2.cpp` |
| Data path | Guest frames to the backend and back (802.3 or 802.11, HTC credits) | `src/core/io/wifi.cpp` |
| Backend interface | Raw Ethernet frames in and out, thread-safe receive queue | `src/core/io/net_backend.*` |
| Backend: libslirp | User-mode NAT with DHCP, DNS and NAT. No root needed | `src/core/io/net_slirp.cpp` |
| Backend: TAP | Bridge to a host TAP device (Linux only) | `src/core/io/net_tap.cpp` |

## Using it

1. Install libslirp (for example `libslirp-dev`) and build. The Makefile detects it automatically
   (`make SLIRP=0` or `SLIRP=1` overrides this).
2. Choose **Settings → Network → User-Mode NAT**.
3. Either create a new connection to the open network `3Beans-Net` in the 3DS system settings, or keep your saved
   WPA2 connection and set `wifiPassphrase` (see below).
4. To collect diagnostics run `B3_NETLOG=1 ./3beans`; this writes a compact `3beans-net.log`.

### Settings (`3beans.ini`)

| Key | Default | Meaning |
|---|---|---|
| `wifiBackend` | `0` | `0` off, `1` user-mode NAT (libslirp), `2` TAP device |
| `wifiPassphrase` | empty | WPA2 passphrase of the saved connection to emulate. Empty means open networks only. Stored in plain text: do not share your `.ini` |
| `wifiNetworks` | empty | Per-network passphrases for several saved connections: `SSID=passphrase\|SSID2=passphrase2`. Takes precedence over `wifiPassphrase`. SSIDs containing `=` or `\|` are not supported |
| `wifiApName` | `3Beans-Net` | Name of the open virtual access point |
| `wifiTapName` | `3beans0` | TAP device name for backend 2 |
| `wifiBssFormat` | `0` | BSS info header layout: `0` long (16 bytes, RSSI and 32-bit IE mask), `1` version 2 (12 bytes) |
| `wifiAutoScan` | `1` | Answer directed probes without a START_SCAN (the saved-profile flow) |
| `wifiScanDelay` | `60` | Milliseconds of emulated time before scan results, the connect event and the handshake arrive (`0` delivers them inside the command transfer) |
| `wifiDot11` | `0` | Frame format handed to the guest: `0` 802.3, `1` 802.11 |
| `wifiCredits` | `1` | HTC flow control: offer a pool of send credits and report them back after every guest packet. `0` restores the original behaviour |

### TAP backend (Linux)

    sudo ip tuntap add dev 3beans0 mode tap user $USER
    sudo ip addr add 10.0.3.1/24 dev 3beans0 && sudo ip link set 3beans0 up
    sudo sysctl -w net.ipv4.ip_forward=1
    sudo iptables -t nat -A POSTROUTING -s 10.0.3.0/24 -j MASQUERADE
    # plus a DHCP server on 3beans0, e.g. dnsmasq --interface=3beans0 --dhcp-range=10.0.3.10,10.0.3.50 --no-daemon

## Debugging

* `B3_NETLOG=1 ./3beans` writes `3beans-net.log`: every WMI command with its body, HTC headers, the first frames in
  each direction, WPA2 handshake steps, and unknown hardware accesses. It is small enough to attach to a report.
* `make LOG=3` enables the emulator's own verbose log. It is very large and rarely needed for networking.
* For crashes: `gdb -batch -ex run -ex bt ./3beans`. For hangs: attach with
  `gdb -p $(pidof 3beans) -batch -ex "thread apply all bt"`.

## Findings

Notes gathered while bringing the chip up, in the order they were discovered. They record *why* the code does what
it does.

1. **Reset behavior.** NWM powers the chip down by sending the Nintendo-specific `WMI_HOST_EXIT_NOTIFY` (0x49), then
   cold-resets it (RESET_CONTROL `0x4000` = `0x100`) and polls RESET_CAUSE (`0x40C0`). The original emulator never
   reset the chip, so NWM polled forever. The emulated chip now returns to the BMI stage, and RESET_CAUSE answers 2
   (other values are tried automatically if the host keeps polling).
2. **Regulatory event.** The real firmware follows the ready event with a regulatory domain event (country flag in
   bit 31, ISO numeric country 840 = US in the low bits).
3. **Service IDs.** DSi and 3DS use HTC service IDs `0x100..` (the Linux ath6kl driver uses `0x300..`). The control
   endpoint is 1 and data endpoints are 2 to 5.
4. **SDIO re-initialization.** The first write of the host's SDIO init, CCCR `0x12` (power control), power-cycles the
   chip. NWM then reloads the firmware via BMI. Without a reset those BMI commands were parsed as WMI, the boot
   failed, and NWM threw a fatal error after three retries (result `0xF9606C02`, in the retry loop at `0x109386`
   of the NWM module).
5. **libslirp callbacks.** libslirp keeps a pointer to the callback table passed to `slirp_new`; it must outlive the
   call. (It was a stack variable, which crashed on the first guest packet.)
6. **NWM contains a WPA supplicant** (4-way handshake and RSN checks), so a saved WPA2 connection needs an access
   point that advertises an RSN element and completes the handshake. This is implemented (`wpa2.cpp`) but has not
   been exercised by the real NWM yet, because no CONNECT command has been seen so far.
7. **Periodic scan cycles are normal.** With the console idle in the HOME menu, NWM repeatedly boots the chip, scans
   for the saved network (to show the reception icon), powers the chip down and starts over. This was first
   mistaken for a failed connection attempt. A CONNECT command only appears when a connection is actually tested
   (Connection Settings, connection test) or an application goes online.
8. **BSS info layout.** Both the long and the short header were tried (`wifiBssFormat=0` alternates per boot cycle);
   neither produced a CONNECT on its own, which is expected as long as nothing requests a connection. The
   reception icon in the status bar is a visible indicator of whether NWM accepts the scan results.
10. **Scan answers must match the scanned channel.** NWM scans in two ways: a set of channels (1, 6, 11) followed by
    START_SCAN, and single-channel passes (the saved network on the channel stored in its profile, or one step of the
    access point search) that have no START_SCAN: the chip is expected to report what it finds and a finished scan.
    The connection test showed error 003-4199 ("could not connect to or locate the access point"), and no CONNECT was
    sent, so the first answers were rejected. They reported every network on channel 6 regardless of the channel being
    scanned. Answers now use the channel requested (per-channel passes) and the virtual access point lives on channel 6.
11. **Timing of answers.** NWM's event handler swallows a SCAN_COMPLETE event only while a global "scan pending" flag is
    set, and forwards it to a callback otherwise. If the answer arrives inside the same transfer as the command, the
    flag may not be set yet. Real scans take tens of milliseconds, so answers are now delivered from a poll task after
    `wifiScanDelay` milliseconds (results at half that time, scan complete at the full time).
12. **HTC send credits.** In every log, each chip session stopped after exactly 11 WMI commands, in both scan
    flows, and NWM then re-initialized the chip. The chip never returned the send credits used by commands (only data
    frames got a report), so NWM ran out and could not send the next command (connect, or the scan of the saved
    network). The ready message now offers 32 credits of 128 bytes, and every guest packet's credits are reported back
    on endpoint 0.
13. **Connecting works up to the handshake.** With credits returned, NWM sends CONNECT (WPA2-PSK, AES) for the
    saved network. Two things were wrong after that: DSi/3DS data packets have a **2-byte** WMI data header (RSSI,
    info), not 4 bytes, so message 1 was parsed shifted; and NWM's heartbeat challenge (extension command 0x2E, WMIX
    id `0x2008`) was not answered (reply: extension event `0x1010` with id `0x3007`, cookie and source).
14. **Multi-block SDIO transfers (bug inherited from 3Beans).** The transfer address was advanced byte by byte and then
    advanced again by the block length after every block. Single-block transfers were unaffected, which is why this only
    showed with the first packet larger than 128 bytes (WPA2 message 1): the second block was read from mailbox 1
    ("RX FIFO 1 drained" in the log), the rest of the packet stayed in mailbox 0 and the host never recovered.
9. **Scan flows.** NWM uses two flows: a scan with a random 32-character decoy SSID and the PROBED_SSID filter, and a
   saved-profile flow (probed SSID, scan parameters with the connect-scan flag, channel parameters, no START_SCAN).
   The decoy SSID is not reported as a network.

## Limitations

* The AP list in the 3DS settings did not show `3Beans-Net` in tests so far; the BSS info layout expected by NWM is
  not confirmed (see `wifiBssFormat`).
* The WPA2 handshake is verified against reference implementations of the cryptography and a complete simulated
  handshake, but not yet against the real NWM supplicant.
* No WMI statistics, power-save, roaming or multiple BSSIDs. Data frames are not encrypted (the chip hands them to the
  host in plain form).
* Local wireless (LDN, StreetPass, Download Play) is a different mechanism and is not covered.
* The libslirp glue uses `poll()`: Linux and macOS only. TAP is Linux only.
