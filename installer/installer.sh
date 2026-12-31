# DontUseFBInk
#
# Androink: installs, updates and removes Android on a jailbroken Kindle, from the library. No KUAL needed.
# The versions come from the releases of github.com/ctl4100wl/Androink. This is one file: the program that
# draws the window is packed at the end (sources: installer/ in the repository).

umask 022       # over SSH the Kindle has 0133, and Android can not start with folders made like that

ME=4            # the version of this file. Its release is called androink-installer-v4 (the last number counts)
US="${ANDROINK_US:-/mnt/us}"
API="${ANDROINK_API:-https://api.github.com/repos/ctl4100wl/Androink/releases?per_page=50}"
WORK=/tmp/androink
STORE="$US/androink"          # the download and the unpacked files, until they are in place
LOG="$US/androink.log"
LOCK=/tmp/androink.pid
BAR=/tmp/androink.bar           # exists while the status bar is stopped
MNT=/tmp/androink.mnt           # the image, during an update. Never delete anything recursively up here!
LOOP=/tmp/androink.loop         # the loop device attached here, while there is one
JOBF=/tmp/androink.job          # the process ID of a running download or unpacking
PAUSED=/tmp/androink.volumd     # exists while volumd is paused
SELF="$0"
grep -q '^#PAYLOAD$' "$SELF" 2>/dev/null || SELF="$US/documents/Androink.sh"

say() { echo "$1"; command -v eips >/dev/null 2>&1 && eips 2 2 "$1" >/dev/null 2>&1; return 0; }

# The library waits for this script, so go on in a session of its own
if [ "${1:-}" != "--run" ]; then
    P="$(cat "$LOCK" 2>/dev/null)"
    if [ -n "$P" ] && grep -q -e --run "/proc/$P/cmdline" 2>/dev/null; then
        # it may be hidden behind the home screen
        sleep 1; kill -USR1 $(pidof androink-ui) 2>/dev/null; exit 0
    fi
    if command -v setsid >/dev/null 2>&1; then nohup setsid sh "$SELF" --run </dev/null >"$LOG" 2>&1 &
    else nohup sh "$SELF" --run </dev/null >"$LOG" 2>&1 & fi
    exit 0
fi

# ---------------------------------------------------------------- the window
TAB="$(printf '\t')"
ui() { printf '%s\n' "$*" >&3 2>/dev/null || true; }
title() { ui "T $1"; }
p() { ui "P $1"; }
b() { ui "B $1$TAB$2$TAB${3:-}"; }
ask() { ui S; ANS=""; read -r ANS <&4 || { echo "the window closed"; exit 1; }; echo "tapped: $ANS"; }
message() { title "$1"; shift; for m in "$@"; do p "$m"; done; b ok "OK"; ask; }

# The window asks for no bars (PC:N in its name). The status bar's own service is stopped as well.
bar_off() {
    command -v stop >/dev/null 2>&1 || return 0
    status statusbar 2>/dev/null | grep -q start/running || return 0
    : > "$BAR"; stop statusbar >/dev/null 2>&1 || true
}
bar_on() { [ ! -f "$BAR" ] || { start statusbar >/dev/null 2>&1; rm -f "$BAR"; }; }
# If this script is killed, bring the status bar and USB drive mode back all the same
watchdog() {
    trap - EXIT INT TERM; trap '' HUP
    while kill -0 "$1" 2>/dev/null; do sleep 2; done
    # a download or unpacking that was left behind is of no use, and it would keep the image and the window open
    x="$(cat "$JOBF" 2>/dev/null)"
    if [ -n "$x" ] && grep -q -e "$STORE" -e "$WORK" -e sha256sum -e --run "/proc/$x/cmdline" 2>/dev/null; then kill "$x" 2>/dev/null; fi
    rm -f "$JOBF"; TRIES=60; release_image
    [ ! -f "$PAUSED" ] || { kill -CONT $(cat "$PAUSED") 2>/dev/null; rm -f "$PAUSED"; }
    bar_on
}

FROZEN=""; MUST=""; AWAKE=""; JOB=""; UI=""; START=""
cleanup() {
    trap - EXIT INT TERM HUP
    # a filesystem that is being resized must be finished, whatever happens to the window
    if [ -n "$JOB" ]; then if [ -n "$MUST" ]; then wait "$JOB"; else kill "$JOB" 2>/dev/null; fi; fi
    [ -z "$UI" ] || { ui Q; sleep 1; kill "$UI" 2>/dev/null; }
    release_image
    thaw; bar_on
    [ -z "$AWAKE" ] || lipc-set-prop com.lab126.powerd preventScreenSaver 0 >/dev/null 2>&1
    rm -rf "${STORE:?}/new" "${WORK:?}"
    rmdir "$STORE" 2>/dev/null
    rm -f "$LOCK" "$JOBF"
    if [ -n "$START" ] && [ -f "$START" ]; then sh "$START"; fi
    exit 0
}

# USB drive mode would take the storage away in the middle of writing, so volumd is paused meanwhile
freeze() {
    [ -z "$FROZEN" ] || return 0
    case "$(lipc-get-prop com.lab126.volumd driveModeState 2>/dev/null)" in 0|'') ;; *) return 1 ;; esac
    V="$(pidof volumd 2>/dev/null)"
    [ -n "$V" ] || return 1
    FROZEN="$V"; echo "$V" > "$PAUSED"
    kill -STOP $V 2>/dev/null || { thaw; return 1; }
    sleep 1
    for x in $V; do grep -q '^State:[[:space:]]*T' "/proc/$x/status" 2>/dev/null || { thaw; return 1; }; done
    return 0
}
thaw() { [ -z "$FROZEN" ] || kill -CONT $FROZEN 2>/dev/null; FROZEN=""; rm -f "$PAUSED"; }

# ---------------------------------------------------------------- what is there
free_mb() { df -k "$US" | awk 'END{print int($(NF-2)/1024)}'; }
# not wc -c: the Kindle's reads the whole file, and an image has 2 GB
bytes() { ls -lnL "$1" 2>/dev/null | awk '{print $5}'; }
size_mb() { [ -f "$1" ] && echo $(( $(bytes "$1") / 1048576 )) || echo 0; }

# Android 10 or 8.1: file names of that package
# MB of the filesystem inside an image (257), or what is free in it (259)
fs_mb() {
    X="$(dd if="$1" bs=4 skip="${2:-257}" count=1 2>/dev/null | hexdump -e '1/4 "%u"')"
    Y="$(dd if="$1" bs=4 skip=262 count=1 2>/dev/null | hexdump -e '1/4 "%u"')"
    echo $(( ${X:-0} / (1024 >> ${Y:-0}) ))
}
# the file is smaller than the filesystem in it: the end is missing, for example after "truncate -s 500M" instead of +500M
cut_short() { [ "$(size_mb "$1")" -lt "$(fs_mb "$1")" ]; }

# Every image has its own ID (the ext4 UUID) and the time it was made. That tells the version of an image that was
# copied here by hand, too. Oldest first: ID, time, image name, release.
known() { cat <<'X'
46a4f93b021548168383cbb904e5d36c 1798522169 android10-pw5.ext4 android10-v0.1
bd42174bd02f42ff8bbc980b6a41a920 1798529611 android10-pw5.ext4 android10-v0.2
49addf93aefd4c83b7d14f5b2fe1ea31 1798695295 android10-pw5.ext4 android10-v0.3
afd6f15cc9ac4184b6d1c997dbfc7fee 1798696586 android10-pw5.ext4 android10-v0.3.1
dda72bbfbfd44c88987dbb14d105ec66 1798526988 android10-pw6.ext4 android10-pw6-test1
89c97df3911a49ff8085543475b75d14 1798528875 android10-pw6.ext4 android10-pw6-test2
328141923dc04ac1a6f61d6f21d385bf 1798371146 android81-pw5.ext4 android8-v1.0
c8491bbc9ea2436e862753fe76b20f39 1798284539 android51-pw5.ext3 v1.0
5b7ef9f84c8b471fa3e86925a5f0f4e5 1798345250 android51-pw5.ext3 v1.0
X
}
image_id() { dd if="$1" bs=8 skip=141 count=2 2>/dev/null | hexdump -v -e '1/1 "%02x"'; }
# VER = the release, or "own" for any other build; BASE = the newest release that is not newer than it; ABOUT = in words
image_version() {
    ID="$(image_id "$IMG")"; VER="$(sed -n 1p "$HERE/.androink" 2>/dev/null)"; X="$(sed -n 2p "$HERE/.androink" 2>/dev/null)"
    # the note is only good for the image it was written for
    if [ -z "$VER" ] || { [ -n "$X" ] && [ "$X" != "$ID" ]; }; then VER="$(known | awk -v i="$ID" -v n="$IMGN" '$1 == i && $3 == n {print $4}')"; fi
    BASE="$VER"; ABOUT="$(short "$VER")"
    if cut_short "$IMG"; then VER="${VER:-own}"; ABOUT="damaged: a part of its file is missing"; return 0; fi
    [ -z "$VER" ] || return 0
    MADE="$(dd if="$IMG" bs=4 skip=322 count=1 2>/dev/null | hexdump -e '1/4 "%u"')"; VER=own
    BASE="$(known | awk -v m="${MADE:-0}" -v n="$IMGN" '$3 == n && $2 <= m {b = $4} END{print b}')"
    if [ -n "$BASE" ]; then ABOUT="a test build, newer than $(short "$BASE")"
    else ABOUT="a test build from before $(short "$(known | awk -v n="$IMGN" '$3 == n {print $4; exit}')")"; fi
}
product() {
    UNPACKED=1800       # MB
    case "$1" in
        10) NAME="Android 10"; ASSET="Android10-PW$MODEL.zip"; DIRN=android10; IMGN="android10-pw$MODEL.ext4"; DOC=Android10.sh; EXT=android10 ;;
        81) NAME="Android 8.1 Go"; ASSET="AndroidGo-8.1-PW$MODEL.zip"; DIRN=androidgo; IMGN="android81-pw$MODEL.ext4"; DOC=AndroidGo.sh; EXT=androidgo ;;
        51) [ "$MODEL" = 5 ] || return 1
            NAME="Android 5.1"; ASSET="android5onpw5-fw5.18.1.zip"; DIRN=android; IMGN=android51-pw5.ext3; DOC=Android.sh; EXT=android51; UNPACKED=600 ;;
        *) return 1 ;;
    esac
    HERE="$US/$DIRN"; IMG="$HERE/$IMGN"
    HALF=""
    # An update renames the image while it swaps the system, so that a half updated Android can not be started
    if [ -f "$IMG.updating" ] && [ ! -f "$IMG" ]; then HALF=1; VER="unfinished"
    elif [ ! -f "$IMG" ]; then VER=""
    else image_version; fi
}
# android10-v0.2 -> v0.2, android10-pw6-test2 -> test2
mine() { case "$ABOUT" in damaged*) echo "$ABOUT" ;; *) echo "you have $ABOUT" ;; esac; }
short() { echo "$1" | sed 's/^android[0-9]*-//; s/^pw[0-9]-//'; }
# the releases with this package, newest first; only stable ones unless test versions are on
versions() { awk -F'|' -v a="$ASSET" -v t="$TEST" '$3 == a && (t == 1 || $2 == "false")' "$WORK/list"; }

android_open() {
    r="$(readlink -f /tmp/android 2>/dev/null)"
    [ -z "$r" ] || ! grep -q " $r " /proc/mounts || return 0
    for l in /sys/block/loop*/loop/backing_file; do
        case "$(cat "$l" 2>/dev/null)" in */android51-pw*|*/android81-pw*|*/android10-pw*) return 0 ;; esac
    done
    x="$(cat /tmp/pw5-android-launch.pid 2>/dev/null)"
    [ -n "$x" ] && grep -q start_android "/proc/$x/cmdline" 2>/dev/null
}

get_list() {
    title "Androink"; p "Looking for versions..."; ui S
    if curl -fsSL --connect-timeout 20 --max-time 60 -o "$WORK/json" "$API" 2>"$WORK/err" &&
       "$WORK/androink-ui" --releases < "$WORK/json" > "$WORK/list" && [ -s "$WORK/list" ]; then return 0; fi
    cat "$WORK/err"; : > "$WORK/list"
    return 1
}

# ---------------------------------------------------------------- what is new
# show_notes <release> <title> [button]: the release's text, a page at a time. 0 = that button was tapped
show_notes() {
    "$WORK/androink-ui" --notes "$1" < "$WORK/json" > "$WORK/notes" 2>/dev/null
    [ -s "$WORK/notes" ] || echo "There are no notes for this version." > "$WORK/notes"
    # about 50 letters fit in a line, and about 20 lines above the buttons
    awk '{n = int(length($0) / 50) + 1.3; if (used && used + n > 28) {page++; used = 0} used += n; print page + 1 "|" $0} ' "$WORK/notes" > "$WORK/pages"
    LAST="$(tail -n 1 "$WORK/pages" | cut -d'|' -f1)"; AT=1
    while :; do
        [ "$LAST" = 1 ] && title "$2" || title "$2  ($AT/$LAST)"
        awk -F'|' -v p="$AT" '$1 == p {sub(/^[0-9]*[|]/, ""); print "P " $0}' "$WORK/pages" >&3
        [ "$AT" = "$LAST" ] || b more "Next page"
        [ -z "${3:-}" ] || b yes "$3"
        b back "Back"; ask
        case "$ANS" in
            more) AT=$((AT + 1)) ;;
            yes) return 0 ;;
            *) [ "$AT" -gt 1 ] || return 1; AT=$((AT - 1)) ;;
        esac
    done
}

# ---------------------------------------------------------------- Androink itself
# The newest Androink.sh among the releases: number|tag|bytes|sum|url. Nothing if this one is as new.
newer_me() { awk -F'|' -v me="$ME" '$3 == "Androink.sh" {n = $1; sub(/.*[^0-9]/, "", n); if (n + 0 > me + 0 && n + 0 > top + 0) {top = n; row = n "|" $1 "|" $4 "|" $5 "|" $6}} END{if (row) print row}' "$WORK/list"; }
update_me() {
    L="$(newer_me)"; [ -n "$L" ] || return 0
    show_notes "$(echo "$L" | cut -d'|' -f2)" "Androink ${L%%|*}" "Update now" || return 0
    SUM="$(echo "$L" | cut -d'|' -f4)"; URL="$(echo "$L" | cut -d'|' -f5)"; F="$WORK/Androink.sh"
    title "Androink"; p "Updating Androink to version ${L%%|*}..."; ui S
    echo "updating Androink $ME to ${L%%|*}"
    if ! curl -fsSL --connect-timeout 20 --max-time 180 --retry 2 -o "$F" "$URL" 2>"$WORK/err"; then
        cat "$WORK/err"; message "Download stopped" "Androink wasn't changed. Check your Wi-Fi and try again."; return 1
    fi
    if [ "$(sha256sum < "$F" | cut -d' ' -f1)" != "$SUM" ] || ! grep -q '^#PAYLOAD$' "$F" || ! sh -n "$F"; then
        message "Download problem" "The new file was damaged on the way. Androink wasn't changed. Please try again."; return 1
    fi
    case "$SELF" in "$US"/*) TO="$SELF" ;; *) TO="$US/documents/Androink.sh" ;; esac
    freeze || { message "Unplug it first" "Your Kindle is connected to a computer. Unplug it, then try again."; return 1; }
    # written beside the old one, read back, then renamed over it: there is always a complete file
    if ! cp "$F" "$TO.new" || ! sync || [ "$(sha256sum < "$TO.new" | cut -d' ' -f1)" != "$SUM" ] || ! mv "$TO.new" "$TO"; then
        [ ! -f "$TO.new" ] || rm -f "$TO.new"
        thaw; message "Couldn't save it" "Androink wasn't changed. Check the free space on your Kindle and try again."; return 1
    fi
    sync; thaw
    START="$TO"; exit 0         # cleanup opens the new one
}

# ---------------------------------------------------------------- download and install
# The page of a long step has a log: LIVE holds its lines. note = a line for it and for androink.log
LIVE="$WORK/live"
note() { echo "$(date +%T) $*" | tee -a "$LIVE"; }
show_log() { tail -n "$1" "$2" 2>/dev/null | tr -d '\r' | cut -c1-110 | sed 's/^/L /' >&3 2>/dev/null; }
now() { sed 's/[. ].*//' /proc/uptime; }
rate() { if [ "$1" -ge 1024 ]; then echo "$(($1 / 1024)).$(($1 % 1024 * 10 / 1024)) MB/s"; else echo "$1 KB/s"; fi; }
# what curl -v says that is worth reading. Not the addresses: GitHub's contain a key.
curl_says() { tr -d '\r' < "$WORK/curl" 2>/dev/null | grep -iE '^\* +(Connected to|SSL connection using|Connection.*(reset|timed)|Resuming)|^< (HTTP/|content-length|content-range)|^curl: |^Warning: ' | sed 's/^[*<] *//' | cut -c1-100; }
done_so_far() {
    case "$1" in
        "$MNT") echo $(( ($(df -k "$MNT" | awk 'END{print $(NF-3)}') - USED0) * 1024 )) ;;
        pos) sed -n 's/^pos:[^0-9]*//p' "/proc/$JOB/fdinfo/0" 2>/dev/null ;;       # how far it has read
        lines:*) wc -l < "${1#lines:}" 2>/dev/null ;;
        *) [ ! -f "$1" ] && echo 0 || bytes "$1" ;;
    esac
}
# wait_job <what> <how to measure it, see above> <the whole> <a note> <cancel or ""> [log to show]
# shows progress, speed and the log; 1 = cancelled or failed
wait_job() {
    CANCELLED=""; echo "$JOB" > "$JOBF"; LOGF="${6:-$LIVE}"
    S0="$(done_so_far "$2")"; S0=${S0:-0}; T0="$(now)"; V=""; n=0; SEEN=0
    while kill -0 "$JOB" 2>/dev/null; do
        S="$(done_so_far "$2")"; S=${S:-$S0}; T="$(now)"
        PCT=$(( S / ($3 / 100 + 1) )); [ "$PCT" -le 100 ] || PCT=100
        case "$2" in
            lines:*) INFO="$S of $3 files" ;;
            *)  if [ $((T - T0)) -ge 2 ]; then
                    X=$(( (S - S0) / 1024 / (T - T0) )); [ "$X" -ge 0 ] || X=0
                    [ -n "$V" ] && V=$(( (V * 2 + X) / 3 )) || V=$X
                    S0=$S; T0=$T
                fi
                INFO="$((S / 1048576)) of $(($3 / 1048576)) MB,  $PCT%"
                if [ -n "$V" ]; then
                    INFO="$INFO,  $(rate "$V")"
                    if [ "$V" -gt 0 ]; then
                        LEFT=$(( ($3 - S) / 1024 / V ))
                        if [ "$LEFT" -ge 90 ]; then INFO="$INFO,  about $(((LEFT + 30) / 60)) min left"; else INFO="$INFO,  less than 2 min left"; fi
                    fi
                fi ;;
        esac
        if [ -n "$5" ]; then      # the download
            curl_says | tail -n +$((SEEN + 1)) > "$WORK/said"; SEEN=$((SEEN + $(wc -l < "$WORK/said")))
            while read -r x; do note "$x"; done < "$WORK/said"
            n=$((n + 1)); [ $((n % 5)) != 0 ] || [ -z "$V" ] || note "$((S / 1048576)) MB, $(rate "$V")"
        fi
        title "$NAME $(short "$TAG")"; p "$1"; p "$4"
        ui "G $PCT"; ui "L $INFO"; ui "L "; show_log 14 "$LOGF"
        [ -z "$5" ] || b cancel "Cancel"; ui S
        ANS=""; read -t 2 ANS <&4
        [ "$ANS" != cancel ] || { CANCELLED=1; note "cancelled"; kill "$JOB" 2>/dev/null; }
        kill -0 "$UI" 2>/dev/null || { echo "the window closed"; exit 1; }
    done
    wait "$JOB"; R=$?; JOB=""; rm -f "$JOBF"
    [ -z "$5" ] || [ "$R" = 0 ] || curl_says | tail -n +$((SEEN + 1))
    [ -z "$CANCELLED" ] && [ "$R" = 0 ]
}
busy() { title "$NAME $(short "$TAG")"; p "$1"; p "Please don't connect your Kindle to a computer yet."; note "$1" >&2; show_log 14 "$LIVE"; ui S; }
STAY="Please don't connect your Kindle to a computer yet."

# both of these show their own message when they fail
prepare() {
    if android_open; then message "Android is still running" "Close it first, then try again. If it doesn't close, restart your Kindle."; return 1; fi
    freeze || { message "Unplug it first" "Your Kindle is connected to a computer. Unplug it, then try again."; return 1; }
    lipc-set-prop com.lab126.powerd preventScreenSaver 1 >/dev/null 2>&1 && AWAKE=1
    mkdir -p "$STORE"
    # downloads of other versions are of no use any more
    for f in "$STORE"/*.zip "$STORE"/*.update "$STORE"/*.part; do case "$f" in "$ZIP"|"$ZIP.part") ;; *) rm -f "$f" ;; esac; done
    return 0
}
download() {   # URL BYTES SUM -> ZIP
    if [ ! -f "$ZIP" ]; then
        if [ -f "$ZIP.part" ] && [ "$(bytes "$ZIP.part")" -ge "$BYTES" ]; then rm -f "$ZIP.part"; fi
        : > "$WORK/curl"; note "Downloading ${URL##*/}, $((BYTES / 1048576)) MB"
        [ ! -s "$ZIP.part" ] || note "Continuing at $(size_mb "$ZIP.part") MB"
        curl -fsSLv --connect-timeout 20 --speed-limit 500 --speed-time 60 --retry 5 -C - -o "$ZIP.part" "$URL" 2>"$WORK/curl" 3>&- 4<&- & JOB=$!
        if ! wait_job "Downloading..." "$ZIP.part" "$BYTES" "You can cancel at any time and continue later." cancel; then
            thaw; note "The download stopped at $(size_mb "$ZIP.part") MB"
            [ -n "$CANCELLED" ] || message "Download stopped" "Check your Wi-Fi, then choose the same version to continue."
            return 1
        fi
        mv "$ZIP.part" "$ZIP"
    fi
    note "Checking the download against GitHub's SHA-256"; note "$SUM"
    sha256sum < "$ZIP" > "$WORK/sum" 3>&- 4<&- & JOB=$!
    wait_job "Checking the download..." pos "$BYTES" "$STAY" ""
    if [ "$(cut -d' ' -f1 "$WORK/sum")" != "$SUM" ]; then
        rm -f "$ZIP"; thaw
        note "It is different: $(cut -d' ' -f1 "$WORK/sum")"
        message "Download problem" "The file was damaged on the way, so it was deleted. Nothing else changed. Please try again."; return 1
    fi
    note "The download is fine"
    return 0
}

# ---------------------------------------------------------------- update that keeps /data, like an OTA
# The new system is unpacked beside the old one inside the image and checked. Then the folders change places by
# renaming, which takes a moment. If that is cut off, the renaming simply goes on the next time (finish_update).
release_image() {
    [ -f "$LOOP" ] || return 0
    sync; L="$(cat "$LOOP")"; k=0
    while grep -q " $(readlink -f "$MNT") " /proc/mounts && [ "$k" -lt "${TRIES:-5}" ]; do
        umount "$MNT" 2>/dev/null || sleep 2
        k=$((k + 1))
    done
    ! grep -q " $(readlink -f "$MNT") " /proc/mounts || { echo "the image is still in use"; return 1; }
    [ -z "$L" ] || losetup -d "$L" 2>/dev/null
    rm -f "$LOOP"; rmdir "$MNT" 2>/dev/null
    return 0
}
mount_image() {   # $1: the image
    # like start_android.sh: not through the slower layer that /mnt/us is on
    F="$1"; case "$F" in /mnt/us/*) [ ! -f "/mnt/base-us/${F#/mnt/us/}" ] || F="/mnt/base-us/${F#/mnt/us/}" ;; esac
    e2fsck -p "$F"; [ $? -le 1 ] || return 1
    mkdir -p "$MNT"; L="$(losetup -f 2>/dev/null)"
    [ -b "$L" ] || L="/dev/loop/${L#/dev/loop}"
    [ -b "$L" ] || return 1
    losetup "$L" "$F" || return 1
    echo "$L" > "$LOOP"
    mount -t ext4 -o rw,noatime "$L" "$MNT" && [ -d "$MNT/system" ] && [ -d "$MNT/data" ] && return 0
    release_image; return 1
}
there() { [ -e "$1" ] || [ -L "$1" ]; }
swap_system() {   # can be repeated after it was cut off anywhere
    rm -rf "$MNT/.ota.done"
    N="$MNT/.ota/new"; mkdir -p "$MNT/.ota/old" "$N/root"
    for n in $(ls -A "$N/root"); do
        case "$n" in data|mnt|storage|cache|dev|proc|sys|lost+found|.ota) echo "unexpected: $n"; return 1 ;; esac
        if there "$MNT/$n"; then
            ! there "$MNT/.ota/old/$n" || { echo "$n is there twice"; return 1; }
            mv "$MNT/$n" "$MNT/.ota/old/$n" || return 1
        fi
        mv "$N/root/$n" "$MNT/$n" || return 1
    done
    sync
    # Android compares this with its own build. A difference makes it bring its app database up to date.
    # The second file: new system apps get their permissions (KOReader needs the storage to start).
    for X in "$MNT/data/system/packages.xml" "$MNT/data/system/users/0/runtime-permissions.xml"; do
        [ -f "$X" ] && ! grep -q 'fingerprint="androink"' "$X" || continue
        cp -p "$X" "$X.new" && sed 's/ fingerprint="[^"]*"/ fingerprint="androink"/g' "$X" > "$X.new" && [ -s "$X.new" ] && mv "$X.new" "$X"
    done
    rm -rf "$MNT/data/system/package_cache" "$MNT/data/dalvik-cache"
    sync
    # the files outside the image: start scripts, kernel modules
    if [ -d "$N/kindle" ]; then
        rm -f "$N/kindle/debug.conf"; cp "$N/kindle/"* "$HERE/" || return 1
        mkdir -p "$US/documents"; cp "$N/documents/$DOC" "$US/documents/" || return 1
        [ ! -d "$US/extensions" ] || cp -r "$N/extensions/$EXT" "$US/extensions/"
    fi
    [ ! -f "$N/tag" ] || cp "$N/tag" "$HERE/.androink"
    sync; mv "$MNT/.ota" "$MNT/.ota.done" || return 1    # all done, the rest is only tidying up
    rm -rf "$MNT/.ota.done"; sync
    return 0
}
finish_update() {
    busy "Updating Android. Please don't restart your Kindle..."
    R=1
    if mount_image "$IMG.updating"; then swap_system; R=$?; release_image || R=1; fi
    if [ "$R" != 0 ]; then
        thaw; message "The update couldn't be finished" "Your apps and files are still there, but Android can't start yet. Restart your Kindle, open Androink and tap Finish the update."; return 1
    fi
    mv "$IMG.updating" "$IMG"; sync; thaw
    lipc-set-prop com.lab126.scanner doFullScan 1 >/dev/null 2>&1
    title "All done"
    p "$NAME is up to date, and your apps and files are still there. The first start takes a few minutes longer."
    p "Important: don't connect your Kindle to a computer while Android is running. It can damage your storage."
    b start "Start it now"; b ok "Later"; ask
    [ "$ANS" != start ] || { START="$US/documents/$DOC"; exit 0; }
    return 0
}
update_version() {   # TAG UBYTES USUM UURL are set
    BYTES="$UBYTES"; SUM="$USUM"; URL="$UURL"; ZIP="$STORE/$TAG-$ASSET.update"
    if [ $(( $(free_mb) + $(size_mb "$ZIP") + $(size_mb "$ZIP.part") )) -lt $((BYTES / 1048576 + 40)) ]; then
        message "Not enough space" "You need $((BYTES / 1048576 + 40)) MB for the update, but only $(free_mb) MB is available."; return
    fi
    prepare || return
    download || return
    busy "Preparing the update..."
    gzip -dc "$ZIP" 2>/dev/null | head -c 10240 | tar -xf - -C "$WORK" info 2>/dev/null     # the first file in it
    MB="$(sed -n 's/^mb=//p' "$WORK/info")"; [ "$(sed -n 's/^model=//p' "$WORK/info")" = "$MODEL" ] || MB=""
    case "$MB" in ''|*[!0-9]*) thaw; message "Wrong download" "This update doesn't fit your Kindle. Nothing was changed."; return ;; esac
    if ! mount_image "$IMG"; then thaw; message "Can't open Android" "Your Android image couldn't be opened. Nothing was changed. Restart your Kindle and try again."; return; fi
    rm -rf "$MNT/.ota"
    ROOM="$(df -k "$MNT" | awk 'END{print int($(NF-2)/1024)}')"
    if [ "$ROOM" -lt $((MB + 40)) ]; then
        release_image; thaw
        message "Android is too full" "The update needs $((MB + 40)) MB free inside Android, but there is only $ROOM MB. Remove some apps or files in Android and try again. Your download is saved."; return
    fi
    mkdir -p "$MNT/.ota/new"; USED0="$(df -k "$MNT" | awk 'END{print $(NF-3)}')"
    note "Unpacking the new system beside the old one"
    tar -xzvf "$ZIP" -C "$MNT/.ota/new" >> "$LIVE" 3>&- 4<&- & JOB=$!
    if ! wait_job "Unpacking the update..." "$MNT" $((MB * 1048576)) "$STAY" ""; then
        rm -rf "$MNT/.ota"; release_image; thaw; message "Couldn't unpack it" "Your Android wasn't changed. Restart your Kindle and try again."; return
    fi
    busy "Checking the files. This can take a few minutes..."
    sync; echo 3 > /proc/sys/vm/drop_caches 2>/dev/null; : > "$WORK/sums"
    (cd "$MNT/.ota/new" && exec sha256sum -c SUMS) > "$WORK/sums" 2>&1 3>&- 4<&- & JOB=$!
    wait_job "Checking the files. This can take a few minutes..." "lines:$WORK/sums" "$(wc -l < "$MNT/.ota/new/SUMS")" "$STAY" "" "$WORK/sums"; R=$?
    if [ "$R" != 0 ] || [ "$(find "$MNT/.ota/new/root" -type l | wc -l)" != "$(sed -n 's/^links=//p' "$WORK/info")" ]; then
        grep -v ': OK$' "$WORK/sums" | head; rm -rf "$MNT/.ota"; release_image; thaw
        message "Copying problem" "Some files were not copied correctly. Your Android wasn't changed. Restart your Kindle and try again."; return
    fi
    { echo "$TAG"; image_id "$IMG"; } > "$MNT/.ota/new/tag"
    release_image || { thaw; message "Can't continue" "Android's image is still in use. Restart your Kindle and try again. Nothing was changed."; return; }
    mv "$IMG" "$IMG.updating" || { thaw; message "Can't continue" "The image couldn't be renamed. Nothing was changed."; return; }
    sync
    finish_update && rm -f "$ZIP"
}

install_version() {   # TAG BYTES SUM URL are set
    if [ -n "$UURL" ]; then while :; do
        title "$NAME $(short "$TAG")"
        p "Update keeps your apps, accounts and files. It's a $((UBYTES / 1048576)) MB download."
        p "Erase and install starts fresh. Use it if Android has problems."
        b update "Update and keep my apps"; b fresh "Erase and install"; b notes "What's new"; b back "Back"; ask
        case "$ANS" in
            update) update_version; return ;;
            notes) show_notes "$TAG" "$NAME $(short "$TAG")" ;;
            fresh) break ;;
            *) return ;;
        esac
    done; fi
    NEED=$((BYTES / 1048576 + UNPACKED)); OLD="$(size_mb "$IMG")"; ZIP="$STORE/$TAG-$ASSET"
    HAVE=$(( $(free_mb) + $(size_mb "$ZIP") + $(size_mb "$ZIP.part") ))
    while :; do
    title "$NAME $(short "$TAG")"
    p "This is a $((BYTES / 1048576)) MB download, so it may take a while. Stay on Wi-Fi and make sure the battery is charged."
    if [ $((HAVE + OLD)) -lt "$NEED" ]; then
        p "There isn't enough space. You need $NEED MB, but only $((HAVE + OLD)) MB is available."
        b back "Back"; ask; return
    fi
    if [ -n "$VER" ]; then
        p "Warning: this replaces the Android you have now ($ABOUT). All apps, accounts and files inside it will be erased. Your books are not affected."
        [ "$HAVE" -ge "$NEED" ] || p "There isn't room for both, so the old one is deleted once the download is finished and checked."
        b go "Erase and install"
    else b go "Install"; fi
    b notes "What's new"; b back "Back"; ask
    case "$ANS" in go) break ;; notes) show_notes "$TAG" "$NAME $(short "$TAG")" ;; *) return ;; esac
    done

    prepare || return
    download || return

    # From here on the Kindle's own files are written
    NEW="$STORE/new"; rm -rf "${NEW:?}"; mkdir -p "$NEW"
    IMGB="$(unzip -l "$ZIP" | awk -v f="$DIRN/$IMGN" '$NF == f {print $1}')"
    case "$IMGB" in ''|*[!0-9]*) thaw; message "Wrong download" "This download is missing $IMGN, so it can't be installed. Nothing was changed."; return ;; esac
    ROOM=$((IMGB / 1048576 + 60))
    if [ "$(free_mb)" -lt "$ROOM" ]; then
        [ -z "$VER" ] || { echo "deleting the old image for space"; rm -f "$IMG" "$HERE/.androink"; sync; }
        if [ "$(free_mb)" -lt "$ROOM" ]; then thaw; message "Not enough space" "You need $ROOM MB free to unpack it. Your download is saved, so you can continue after making some room."; return; fi
    fi
    note "Unpacking $NAME"
    unzip -o "$ZIP" "$DIRN/*" "documents/*" "extensions/*" -d "$NEW" >> "$LIVE" 3>&- 4<&- & JOB=$!
    if ! wait_job "Unpacking..." "$NEW/$DIRN/$IMGN" "$IMGB" "$STAY" ""; then
        rm -rf "${NEW:?}"; thaw; message "Couldn't unpack it" "Your download is saved. Restart your Kindle and try again."; return
    fi
    busy "Checking the files. This can take a few minutes..."
    sync; echo 3 > /proc/sys/vm/drop_caches 2>/dev/null    # read back what really is on the storage
    mv "$NEW/documents" "$NEW/$DIRN/documents"
    : > "$WORK/sums"
    if [ -f "$NEW/$DIRN/SHA256SUMS" ]; then
        (cd "$NEW/$DIRN" && exec sha256sum -c SHA256SUMS) > "$WORK/sums" 2>&1 3>&- 4<&- & JOB=$!
        wait_job "Checking the files. This can take a few minutes..." "lines:$WORK/sums" "$(wc -l < "$NEW/$DIRN/SHA256SUMS")" "$STAY" "" "$WORK/sums"; R=$?
    else        # 5.1 comes without that list, so compare the image with the one in the download
        unzip -p "$ZIP" "$DIRN/$IMGN" 2>/dev/null | sha256sum > "$WORK/want" 3>&- 4<&- & JOB=$!
        wait_job "Checking the files..." "lines:$WORK/want" 1 "$STAY" ""
        sha256sum < "$NEW/$DIRN/$IMGN" > "$WORK/sum" 3>&- 4<&- & JOB=$!
        wait_job "Checking the files..." pos "$IMGB" "$STAY" ""
        [ -s "$WORK/want" ] && cmp -s "$WORK/want" "$WORK/sum"; R=$?
    fi
    mv "$NEW/$DIRN/documents" "$NEW/documents"
    if [ "$R" != 0 ] || [ ! -f "$NEW/$DIRN/start_android.sh" ]; then
        cat "$WORK/sums"; rm -rf "${NEW:?}"; thaw; message "Copying problem" "Some files were not copied correctly. Restart your Kindle and try again."; return
    fi

    busy "Almost done..."
    if [ -d "$HERE" ]; then     # keep the user's settings, logs and the apps waiting to be installed
        mkdir -p "$NEW/$DIRN/apks"
        for f in "$HERE"/apks/*.apk; do [ ! -f "$f" ] || mv "$f" "$NEW/$DIRN/apks/"; done
        [ ! -f "$HERE/debug.conf" ] || cp "$HERE/debug.conf" "$NEW/$DIRN/debug.conf"
        [ ! -d "$HERE/logs" ] || mv "$HERE/logs" "$NEW/$DIRN/logs.old"
        rm -rf "${STORE:?}/old"
        mv "$HERE" "$STORE/old" || { thaw; message "Couldn't replace the old one" "Restart your Kindle and try again."; return; }
    fi
    if ! mv "$NEW/$DIRN" "$HERE"; then
        [ ! -d "$STORE/old" ] || mv "$STORE/old" "$HERE"
        thaw; message "Couldn't install it" "The files could not be moved into place. Restart your Kindle and try again."; return
    fi
    { echo "$TAG"; image_id "$IMG"; } > "$HERE/.androink"
    mkdir -p "$US/documents"; cp "$NEW/documents/$DOC" "$US/documents/"
    if [ -d "$US/extensions" ]; then cp -r "$NEW/extensions/$EXT" "$US/extensions/"; fi     # only for KUAL users
    rm -rf "${STORE:?}/old" "${NEW:?}"; rm -f "$ZIP"
    sync; thaw
    lipc-set-prop com.lab126.scanner doFullScan 1 >/dev/null 2>&1
    title "All done"
    p "$NAME is ready. You'll find it in your library as ${DOC%.sh}."
    p "Important: don't connect your Kindle to a computer while Android is running. It can damage your storage."
    b start "Start it now"; b ok "Later"; ask
    [ "$ANS" != start ] || { START="$US/documents/$DOC"; exit 0; }
}

# ---------------------------------------------------------------- more room inside Android
expand_job() {   # <text> <command...>: can not be stopped half way
    X="$1"; shift; note "$*"
    ( trap '' INT TERM HUP; exec "$@" ) >> "$LIVE" 2>&1 3>&- 4<&- & JOB=$!
    MUST=1; wait_job "$X" "$IMG" "$TOTAL" "$STAY" ""; MUST=""      # it leaves the exit code in R
    [ "$R" = 0 ] || note "ended with $R"
}
expand_storage() {
    TAG=""
    for x in e2fsck resize2fs truncate; do
        command -v "$x" >/dev/null 2>&1 || { message "Expand storage" "Your Kindle doesn't have $x, so this isn't possible here."; return; }
    done
    if cut_short "$IMG"; then
        message "$NAME is damaged" "Its file is $(size_mb "$IMG") MB, but it should be $(fs_mb "$IMG") MB. The missing part can't be brought back by making it bigger." "Put back a copy if you have one, or choose a version and install it again."; return
    fi
    SIZE="$(size_mb "$IMG")"
    MAX=$(( $(free_mb) - 100 )); [ $((SIZE + MAX)) -le 4000 ] || MAX=$((4000 - SIZE))     # a file can't pass 4 GB here
    title "Expand storage"
    p "$NAME has $(fs_mb "$IMG") MB of storage, and $(fs_mb "$IMG" 259) MB of it is free. Your Kindle has $(free_mb) MB free."
    if [ "$MAX" -lt 64 ]; then
        p "There isn't enough space on your Kindle to make it bigger."
        b back "Back"; ask; return
    fi
    p "How much would you like to add? Your apps and files stay. It can't be made smaller again."
    for x in 256 512 1024 2048; do [ "$x" -ge "$MAX" ] || b "add:$x" "Add $x MB"; done
    b "add:$MAX" "Add $MAX MB" "the most that fits"
    b back "Back"; ask
    case "$ANS" in add:*) ADD="${ANS#add:}" ;; *) return ;; esac
    title "Expand storage"
    p "This adds $ADD MB to $NAME. It can take several minutes."
    p "Charge your Kindle first, and don't restart it while this is running. Android could be damaged."
    b go "Add $ADD MB"; b back "Back"; ask
    [ "$ANS" = go ] || return
    ZIP=""; prepare || return
    : > "$LIVE"; WAS="$(fs_mb "$IMG")"; OLDB="$(bytes "$IMG")"; TOTAL=$(( (SIZE + ADD) * 1048576 ))
    expand_job "Checking Android's storage..." e2fsck -f -p "$IMG"
    if [ "$R" -gt 1 ]; then thaw; message "Can't expand it" "Android's storage has errors that can't be repaired automatically. It wasn't made bigger. androink.log has the details."; return; fi
    expand_job "Making the file bigger..." truncate -s "$TOTAL" "$IMG"
    if [ "$R" != 0 ] || [ "$(bytes "$IMG")" != "$TOTAL" ]; then
        # nothing uses the new part yet, so it can go again; never below the old size
        truncate -s "$OLDB" "$IMG"; sync; thaw
        message "Can't expand it" "The file couldn't be made bigger. Your Android is as it was."; return
    fi
    expand_job "Expanding the storage..." resize2fs "$IMG"; DONE=$R
    expand_job "Checking it again..." e2fsck -f -p "$IMG"
    sync; thaw; NOW="$(fs_mb "$IMG")"
    if [ "$R" -gt 1 ]; then message "Please check" "The storage has an error after expanding. Don't start $NAME yet. Restart your Kindle and choose Expand storage again to repair it."; return; fi
    if [ "$DONE" != 0 ] || [ "$NOW" -le "$WAS" ]; then message "Can't expand it" "It didn't work, but your apps and files are fine. androink.log has the details."; return; fi
    message "All done" "$NAME now has $NOW MB of storage, and $(fs_mb "$IMG" 259) MB of it is free."
}

remove_product() {
    title "Remove $NAME"
    p "This deletes $NAME and everything in it: apps, accounts and files. Your books are not affected."
    b go "Delete"; b back "Keep it"; ask
    [ "$ANS" = go ] || return
    if android_open; then message "Android is still running" "Close it first, then try again."; return; fi
    freeze || { message "Unplug it first" "Your Kindle is connected to a computer. Unplug it, then try again."; return; }
    busy "Deleting..."
    rm -rf "${US:?}/${DIRN:?}" "${US:?}/extensions/${EXT:?}"; rm -f "$US/documents/$DOC"; sync; thaw
    lipc-set-prop com.lab126.scanner doFullScan 1 >/dev/null 2>&1
    message "Removed" "$NAME has been removed from your Kindle."
}

product_menu() {
    while product "$1"; do
        title "$NAME"
        if [ -n "$HALF" ]; then
            p "The last update was interrupted. Your apps and files are still there. Finish the update to use Android again."
            b finish "Finish the update"; b remove "Remove $NAME"; b back "Back"; ask
            case "$ANS" in
                finish) TAG="update"; if prepare; then finish_update; fi ;;
                remove) remove_product ;;
                *) return ;;
            esac
            continue
        fi
        if [ -n "$VER" ]; then p "Installed: $ABOUT"; else p "Not installed yet."; fi
        p "Free space: $(free_mb) MB. Choose a version:"
        versions | head -n 4 > "$WORK/shown"
        [ -s "$WORK/shown" ] || p "No versions found. Turn on test versions in the main menu, or check your Wi-Fi."
        while IFS='|' read -r t pre a s d u; do
            [ "$pre" = true ] && K="test version" || K="stable"
            [ "$t" != "$VER" ] || K="$K, installed"
            b "v:$t" "$(short "$t")" "$K, $((s / 1048576)) MB"
        done < "$WORK/shown"
        [ -z "$VER" ] || { b start "Start $NAME"; b expand "Expand storage"; b remove "Remove $NAME"; }
        b back "Back"; ask
        case "$ANS" in
            v:*) L="$(awk -F'|' -v t="${ANS#v:}" '$1 == t {print; exit}' "$WORK/shown")"
                 TAG="$(echo "$L" | cut -d'|' -f1)"; BYTES="$(echo "$L" | cut -d'|' -f4)"; SUM="$(echo "$L" | cut -d'|' -f5)"; URL="$(echo "$L" | cut -d'|' -f6)"
                 # an update is offered for a newer version than the installed one, never for an older one
                 U=""; UURL=""
                 [ -z "$VER" ] || cut_short "$IMG" || U="$(awk -F'|' -v a="$ASSET" -v t="$TAG" -v v="$BASE" '
                     $3 == a && $1 == v {exit} $3 == a && $1 == t {hit=1} $1 == t && $3 == u {row=$0; } END{if (hit) print row}' u="${ASSET%.zip}-update.tar.gz" "$WORK/list")"
                 if [ -n "$U" ]; then UBYTES="$(echo "$U" | cut -d'|' -f4)"; USUM="$(echo "$U" | cut -d'|' -f5)"; UURL="$(echo "$U" | cut -d'|' -f6)"; fi
                 case "$BYTES" in ''|*[!0-9]*) continue ;; esac
                 install_version ;;
            start) start_it ;;
            expand) expand_storage ;;
            remove) remove_product ;;
            *) return ;;
        esac
    done
}

# the first page: start one of the installed Androids. It needs no Wi-Fi.
main_menu() {
    ONLINE=""
    while :; do
        FOUND=""; HALFWAY=""
        for x in 10 81 51; do product "$x" && [ -n "$VER" ] && { [ -n "$HALF" ] && HALFWAY=1 || FOUND=1; }; done
        [ -n "$FOUND$HALFWAY" ] || { manage_menu; exit 0; }
        title "Androink"
        [ -z "$FOUND" ] || p "Which Android would you like to start?"
        for x in 10 81 51; do
            product "$x" && [ -n "$VER" ] || continue
            if [ -n "$HALF" ]; then b "$x" "$NAME" "the last update isn't finished, tap to continue"
            else b "start:$x" "Start $NAME" "$ABOUT"; fi
        done
        b manage "Install, update or remove"
        b close "Close"; ask
        case "$ANS" in
            start:*) product "${ANS#start:}"; start_it ;;
            10|81|51) TEST="${TEST:-0}"; [ -f "$WORK/list" ] || : > "$WORK/list"; product_menu "$ANS" ;;
            manage) manage_menu ;;
            close) exit 0 ;;
        esac
    done
}
start_it() {
    if android_open; then message "Android is already running" "Only one Android can run at a time. Close it first, then try again."; return; fi
    START="$US/documents/$DOC"; [ ! -f "$START" ] || exit 0
    START=""; message "Can't start it" "$DOC is missing from your documents folder. Installing $NAME again fixes that."
}
manage_menu() {
    if [ -z "$ONLINE" ]; then
        get_list; ONLINE=$?
        # a model without any stable version yet: show the test ones at once
        grep -q "|false|Android[A-Za-z0-9.-]*-PW$MODEL\.zip|" "$WORK/list" || TEST=1
    fi
    while :; do
        title "Install, update or remove"
        p "These are the versions for your Paperwhite $MODEL. You can keep one of each."
        [ "$ONLINE" = 0 ] || p "Couldn't load the list of versions. Check your Wi-Fi, then tap Try again."
        for x in 10 81 51; do
            product "$x" || continue
            TOP="$(versions | head -n 1 | cut -d'|' -f1)"
            if [ -n "$HALF" ]; then N="the last update isn't finished, tap to continue"
            elif [ -z "$VER" ]; then [ -n "$TOP" ] || continue; N="not installed, latest is $(short "$TOP")"
            elif [ -z "$TOP" ] || [ "$TOP" = "$VER" ]; then N="$(mine)"
            else N="$(mine), latest is $(short "$TOP")"; fi
            b "$x" "$NAME" "$N"
        done
        N="$(newer_me)"
        if [ -n "$N" ]; then b me "Update Androink" "version ${N%%|*} is available, you have $ME. Your Androids stay as they are."
        elif [ "$ONLINE" = 0 ]; then p "Androink itself is up to date (version $ME)."; fi
        if [ "$TEST" = 1 ]; then b test "Test versions: on" "Newer, but may have problems"
        else b test "Test versions: off" "Only stable versions are shown"; fi
        [ "$ONLINE" = 0 ] || b again "Try again"
        b back "Back"; ask
        case "$ANS" in
            10|81|51) product_menu "$ANS" ;;
            test) TEST=$((1 - TEST)) ;;
            me) update_me ;;
            again) get_list; ONLINE=$? ;;
            back) return ;;
        esac
    done
}

main() {
    echo $$ > "$LOCK"
    trap '' PIPE; trap cleanup EXIT; trap 'exit 1' INT TERM HUP
    echo "Androink installer $ME, kernel $(uname -r)"
    rm -rf "${WORK:?}"; mkdir -p "$WORK" || { say "Androink: no room in /tmp"; exit 1; }
    sed '1,/^#PAYLOAD$/d' "$SELF" | base64 -d | gzip -dc > "$WORK/androink-ui"; chmod 755 "$WORK/androink-ui"
    export DISPLAY="${DISPLAY:-:0}"
    watchdog $$ &
    bar_off
    mkfifo "$WORK/in" "$WORK/out"
    "$WORK/androink-ui" < "$WORK/in" > "$WORK/out" & UI=$!
    exec 3> "$WORK/in" 4< "$WORK/out"
    sleep 1
    kill -0 "$UI" 2>/dev/null || { UI=""; say "Androink could not open, see androink.log"; exit 1; }
    TEST=0
    case "${ANDROINK_KERNEL:-$(uname -r)}" in
        4.9.77-lab126) MODEL=5 ;;
        5.15.41-lab126) MODEL=6 ;;
        *) message "This Kindle isn't supported" "Androink only works on a Paperwhite 5 or 6 with the right firmware (kernel 4.9.77 or 5.15.41). Yours has $(uname -r). Nothing was changed."; exit 0 ;;
    esac
    [ "$(id -u)" = 0 ] || [ -n "${ANDROINK_KERNEL:-}" ] || { message "Jailbreak needed" "Your Kindle needs to be jailbroken for this."; exit 0; }
    for c in curl unzip sha256sum awk; do command -v $c >/dev/null 2>&1 || { message "Can't install" "Your Kindle is missing $c, which this needs."; exit 0; }; done
    main_menu
}
main
exit 0
