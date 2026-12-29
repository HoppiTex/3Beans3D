# Setting up Pretendo Network on a 3DS

[Pretendo Network](https://pretendo.network) is an independent project that replaces Nintendo's shut-down online
services. This page summarizes the setup for a hacked 3DS and the points that commonly go wrong. The official guide
at <https://pretendo.network/docs> is the authority; if it disagrees with this page, follow the official guide.

3Beans3D runs the console's real operating system, so the same steps apply to the emulated console in principle.
That has **not been tested yet**: it first needs the networking work described in [NETWORK.md](NETWORK.md).

## What you need

* A 3DS with Luma3DS (current version) and homebrew access
* Nimbus, the Pretendo switcher app (install `nimbus.cia`, or get it through Universal-Updater, which also keeps it
  updated)
* In Luma's settings (hold `Select` while booting): enable **loading external FIRMs and modules** and
  **game patching**. Nimbus relies on both

## Setup

1. Install Nimbus and open it.
2. Select **Pretendo**, then open Nimbus again and check that Pretendo shows as loaded. Rebooting between attempts
   helps if it does not.
3. Start an online game. For most 3DS games (for example Mario Kart 7) nothing else is required: they use friend codes
   and Pretendo's game servers, **not** a PNID.

## When you need a PNID

A Pretendo Network ID (PNID) is currently only needed for Juxtaposition, Pretendo's replacement for Miiverse. It is a
separate account from any Nintendo Network ID (NNID) and cannot be merged with one.

1. Create the PNID on pretendo.network and confirm the e-mail address.
2. With Pretendo selected in Nimbus, open **System Settings → Nintendo Network ID Settings**.
3. Choose **Link an Existing ID** (not "Create New ID") and sign in with the PNID name and Pretendo password.
4. Check by opening Juxtaposition.

If the console has an NNID, see below for the same-name case.

## The NNID and the PNID name

Pretendo's own guide advises against removing the NNID for the general case: Nimbus provides a separate environment for
Pretendo, so removal is normally not needed. There is one situation where it matters: **if the PNID name is the same
as the NNID name, linking fails** while the NNID is still on the console.

You have two options:

1. **Choose a different PNID name.** This is the simplest and keeps everything untouched.
2. **Keep the same name and remove the NNID locally.** This is what the maintainer did on an Old 3DS, and linking
   worked afterwards with an identical name, e-mail and password. It is not the officially recommended path, so
   read the cautions first.

### Removing the NNID locally (only if you must keep the same name)

1. **Back up SysNAND.** Hold `Start` while powering on to enter GodMode9, press `Home`, then
   `Scripts...` → `GM9Megascript` → `Backup Options` → `SysNAND Backup`. Keep the backup off the console.
2. In GodMode9: `Home` → `Scripts...` → `GM9Megascript` → `Scripts from Plailect's Guide` → `Remove NNID`. Confirm
   with `A` and enter the key combination to unlock SysNAND write access when prompted. Return to the main menu,
   choose `Exit`, relock write permissions when asked, then reboot with `Start`.
3. Select Pretendo in Nimbus and link the PNID as described above.

Cautions:

* Local removal only logs the console out of the NNID. The NNID stays bound to the console on Nintendo's side, and
  installed software keeps working.
* Purchases are tied to the NNID. Without it on the console, re-downloads may not be possible.
* Do not delete `00000000` inside `sysdata/00010038` by hand. If it is missing, `mset` crashes with a data abort.
  The fix is to mount the SysNAND backup in GodMode9, copy that file from the backup, and paste it into the same path
  on `1:`.
* If the system refuses with "You cannot use this Nintendo Network ID on this system", hold `X` and `Y`, tap `OK`,
  and choose `Yes` to unlink the NNID.

## Common errors

| Error | Meaning and usual fix |
|---|---|
| `015-5015` in Juxtaposition | No PNID is linked yet. Link one as described above |
| `022-5432` when opening the NNID settings | Pretendo and Nintendo mode got out of sync. Switch to Nintendo in Nimbus, open the eShop, switch back to Pretendo (rebooting in between helps), then link again. If that fails, reinstall Nimbus |
| Nimbus does not show Pretendo as loaded | Update Luma, check the two Luma options above, reinstall Nimbus, reboot |
| `022-2812` / `102-2812` | The console is banned from the network |
| `022-2802` / `102-2802` | The account is banned from the network |

## Using it with 3Beans3D

* The emulated console uses your own dumps. Pretendo expects a real console, which you already have.
* **Never be online with the emulator and the real console at the same time**, since they share one identity.
* Read Pretendo's rules, including what they say about emulators, before connecting.
* Make changes (such as installing Nimbus) on a copy of your `sd.img` and `nand.bin`, and keep the originals as
  backups.
