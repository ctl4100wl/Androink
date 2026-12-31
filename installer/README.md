<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Androink installer

Start, install, update or remove Android on a jailbroken Kindle Paperwhite 5 or 6, straight from the library. No KUAL needed.

## Use it

1. Copy `Androink.sh` into the `documents` folder of your Kindle, then eject and unplug it.
2. Open **Androink** in the library. It shows the Androids you have; tap one to start it.
3. To add or update one, turn on Wi-Fi and tap **Install, update or remove**. Choose Android 10, 8.1 or 5.1, then a version. Turn on "Test versions" to see the newer ones.

Your Kindle must be able to run `.sh` files from the library (`sh_integration`).

- You can have one of each Android. Only one can run at a time.
- **Update and keep my apps** replaces only the system, like an update on a phone. It is offered when a newer version of the same Android has an update package. It needs about 650 MB free inside Android and 360 MB on the Kindle.
- **Erase and install** erases the apps, accounts and files inside that Android. Your books are not affected.
- **Expand storage** gives an installed Android more room for apps and files, up to 4 GB in total. It checks the storage, makes the file bigger, grows the filesystem and checks it again. It can't be made smaller again.
- **What's new** shows the changes of a version before you install it.
- **Update Androink** appears in the same menu when there is a newer Androink. It replaces `Androink.sh` and opens again; your Androids are not touched. The first version that can do this is 3.
- If an update is cut off, open Androink again. It either starts over or offers to finish it; your apps and files are still there.
- A new install of 10 or 8.1 needs about 2.1 GB free while it runs, and about 1.7 GB afterwards.
- If a download stops, choose the same version again to continue.
- If something goes wrong, look in `androink.log` on the Kindle drive.

## How it works

- `installer.sh`: the menus, download, checks and installing. Versions come from this repository's GitHub releases. Each download must match the SHA-256 that GitHub lists, and the unpacked files are checked again.
- Updating: `ten/make_update.sh` packs the system without `/data`. The installer unpacks it beside the old system inside the image and checks every file. Then it renames the image and swaps the folders. Every step can be repeated, so an interrupted swap simply goes on.
- Versions: every image has its own ID. The list in `installer.sh` (`known`) tells which release it is, also for one that was copied by hand. Add new images there.
- Updating Androink: raise `ME` in `installer.sh`, and end the release tag with the same number (`androink-installer-v3`). The asset must be called `Androink.sh`.
- `androink-ui.c`: draws the window and reads taps. It talks to the X server directly and needs no Kindle libraries.
- `mkfont.c`: turns Roboto (Apache 2.0) into `font.h` on the PC.
- `build.sh`: packs all of it into `dist/Androink.sh`.

While it is open, the status bar is stopped. While it writes, USB drive mode is blocked. Both come back when it closes, even if it is killed.
