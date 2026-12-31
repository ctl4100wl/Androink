<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Android 10 on Kindle Paperwhite 5

Installs alongside Android 5.1 (`android/`) and 8.1 (`androidgo/`); only one runs at a time. Android shares the Kindle's Wi-Fi as **Kindle Wi-Fi** (connect on the Kindle first). No sound yet. To update and keep your apps, use Androink.

## Install

Requires 1.8 GB free. Copy to `/mnt/us/`:
- this folder as `android10/`
- `documents/Android10.sh` → `documents/`
- `extensions/android10/` → `extensions/`

## Start / exit

- **Start:** tap **Android10** in the library or KUAL (~2 min boot).
- **Exit:** open **Exit to Kindle**; wait 1–2 min for the Kindle home screen before restarting Android.
- **Auto-exit:** returns after 15 minutes if boot stalls. `SESSION_LIMIT` in `debug.conf` caps session length in minutes (`0` = no limit).
- **SSH stop:** `RESTORE_UI=1 /mnt/us/android10/stop_android.sh`

## Troubleshooting

- **Touch stops:** wait ~15 s without touching; the guard resets the chip (`logs/touch-guard.log`).
- **Sleep:** press the power button. Press it again, or tap the screen, to wake Android, then swipe up.
- **Frozen:** hold the power button to reboot (Android does not auto-start).
- **Logs:** `android10/start.log` and `android10/logs/` (previous run in `logs.old/`).
- **USB drive mode:** blocked while Android runs — never enable it during a session.

## Remove

Exit Android, then delete `android10/`, `documents/Android10.sh`, and `extensions/android10/`.
