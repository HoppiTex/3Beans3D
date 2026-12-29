# Linking a PNID on a Nintendo 3DS

How to set up Pretendo on a 3DS and link a Pretendo Network ID (PNID) to the console.

## Prerequisites

- Luma3DS custom firmware, current version
- Nimbus installed (2.1.0 or newer recommended), see the official Pretendo 3DS setup guide
- A PNID created on pretendo.network with a confirmed email address
- A SysNAND backup (recommended, see step 1)

## Steps

### 1. Back up SysNAND (recommended)

1. Boot into GodMode9 by holding `Start` while powering on.
2. Press `Home`, then select `Scripts...` → `GM9Megascript` → `Backup Options` → `SysNAND Backup`.
3. Keep the backup file somewhere safe off the console.

### 2. Create the PNID

Register on pretendo.network and confirm the email address. A PNID is a separate account and cannot be merged with an NNID.

### 3. Activate Pretendo in Nimbus

1. Open Nimbus and select **Pretendo**.
2. Open Nimbus again and check that **LOADED** is shown under Pretendo.
3. Repeat the switch if it is not. Rebooting between attempts helps.

### 4. Link the PNID

1. Open `System Settings` → `Nintendo Network ID Settings`.
2. Select **Link an Existing ID**. Do not select "Create New ID".
3. Sign in with your PNID username and your Pretendo password.

### 5. Verify

Open Miiverse (Rosaverse). If it loads without an error, the PNID is linked.

## If an NNID Is Already Linked to the Console

The Nintendo "reason" flow may suggest formatting. Do not format. Remove the NNID locally instead:

1. In GodMode9 press `Home` → `Scripts...` → `GM9Megascript` → `Scripts from Plailect's Guide` → `Remove NNID`.
2. Confirm with `A` and enter the key combo to unlock SysNAND write access when prompted.
3. Return to the main menu, select `Exit`, and relock write permissions when asked.
4. Press `Start` to reboot, then continue with step 3 above.

Notes:

- Local removal only logs the console out of the NNID. The NNID stays bound to the console on Nintendo's side, and installed software keeps working.
- Purchases are tied to the NNID. Without it on the console, eShop re-downloads are not available.
- Do not delete `00000000` in `sysdata/00010038` manually. If it is missing, `mset` crashes with a data abort.
- The Pretendo wiki recommends a PNID name that differs from the NNID name when both exist on the console. Linking worked with identical name, email and password after the NNID had been removed locally with the script.

## Troubleshooting

| Problem | Fix |
|---|---|
| Nimbus does not show LOADED | Update Luma `boot.firm` and reinstall Nimbus via Universal Updater. Reboot, open Nimbus, press `Start`, open it again, select Pretendo. |
| System Settings still shows an old NNID | Pretendo did not switch properly. Repeat step 3 and reboot. |
| Error `022-5432` or `015-5015` | Pretendo is not active, or no PNID is linked yet. |
| "This ID is already in use" | You are probably in "Create New ID". Use "Link an Existing ID" instead. |
| `mset` crashes after removing an NNID | Mount the SysNAND backup in GodMode9, copy `00000000` from `data/<ID0>/sysdata/00010038/` of the backup, and paste it into the same path on `1:`. |
| Error "You cannot use this Nintendo Network ID on this system" | Hold `X` and `Y`, tap `OK`, then choose `Yes` to unlink the NNID. |

## Unlinking a PNID Later

Open Nimbus (2.1.0 or newer), press `X` for **Unlink PNID**, and confirm with `A`.
