<p align="center"><img src="https://raw.githubusercontent.com/ctl4100wl/androink/main/docs/banner.png" alt="Androink" width="700"></p>

# Android 10 on the Kindle Paperwhite 5 

Lives beside Android 5.1 (`android/`) and 8.1 (`androidgo/`) and changes neither. Only one can run at a time.
Wi-Fi: Android uses the connection the Kindle has, shown as "Kindle Wi-Fi". Choose networks on the Kindle, before starting Android.
No sound inside Android yet. To update and keep your apps, use Androink.

## Install
Needs 1.7 GB free. Copy to the Kindle's storage (`/mnt/us`):
- this folder, as `android10/`
- `documents/Android10.sh` to `documents/`
- `extensions/android10/` to `extensions/`

## Start and leave
- Start: "Android10" in the library, or KUAL. The home screen comes after about 2 minutes.
- Leave: "Exit to Kindle" on the Android home screen.
  The Kindle needs a minute or two; wait for its home screen before starting Android again.
- By itself: back to the Kindle after 15 minutes if Android does not start.
  `SESSION_LIMIT` in `debug.conf` can also end a session after some minutes (0 = no limit).
- Over SSH: `RESTORE_UI=1 /mnt/us/android10/stop_android.sh`

## If something goes wrong
- Touch stops: wait about 15 seconds without touching; a guard resets the touch chip (`logs/touch-guard.log`).
- Screen frozen: hold the power button until the Kindle restarts. Android never starts by itself.
- Logs: `android10/start.log` and `android10/logs/` (`logs.old/` = the run before).
- Never switch on USB drive mode while Android runs; the start script blocks it.

## Remove
Leave Android, then delete `android10/`, `documents/Android10.sh` and `extensions/android10/`.
