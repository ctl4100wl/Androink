#!/usr/bin/env python3
"""Put back what the strip step broke, using the precompiled AOSP 5.1 image.

* every framework jar gets its real classes.dex (deodexed from the stock .odex /
  boot.oat), so nothing depends on odex files compiled against a removed boot image
* precompiled boot.art / boot.oat are restored
* services.jar comes from UNMODIFIED stock code plus one patch: BatteryService
  tolerates a missing healthd (never run here: its binary can call reboot())
* wifi-service.jar comes from stock code with every path that could touch the
  Kindle's Wi-Fi driver, supplicant or wlan0 turned into a no-op
* unused services are disabled the stock way, through <feature> declarations

Needs work/stock/system (debugfs rdump of sdk-img/armeabi-v7a/system.img).
"""
import hashlib, os, re, shutil, subprocess, sys, zipfile

A = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(A)
JAVA = os.environ.get("JAVA", "java")
STOCK, SYS = f"{A}/work/stock/system", f"{A}/rootfs/system"
BOOTDEX = f"{A}/work/oat2dex/boot.oat-dex"
TMP = f"{A}/work/stock/build"
BCP = ("core-libart conscrypt okhttp core-junit bouncycastle ext framework telephony-common "
       "voip-common ims-common mms-common android.policy apache-xml").split()


def java(jar, *args):
    r = subprocess.run([JAVA, "-jar", f"{ROOT}/tools/{jar}", *args], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{jar} {args} failed:\n{r.stdout}{r.stderr}")


def pack(jar, entries):
    """Stock jar with its code added. The other entries matter: e.g. core-libart.jar holds
    java/security/security.properties, without which no TLS connection can be made."""
    with zipfile.ZipFile(f"{STOCK}/framework/{os.path.basename(jar)}") as src, \
         zipfile.ZipFile(jar + ".tmp", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for i in src.infolist():
            assert not i.filename.endswith(".dex"), i.filename
            z.writestr(i, src.read(i))
        for arc, path in entries:
            i = zipfile.ZipInfo(arc, (2016, 7, 20, 0, 0, 0))
            i.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(i, open(path, "rb").read(), compresslevel=9)
    os.chmod(jar + ".tmp", 0o644)
    os.replace(jar + ".tmp", jar)


def method(txt, sig, fn):
    """Apply fn to exactly one method."""
    pat = re.compile(r"^\.method [^\n]*" + re.escape(sig) + r"[^\n]*\n.*?^\.end method", re.S | re.M)
    found = pat.findall(txt)
    assert len(found) == 1, (sig, len(found))
    new = fn(found[0])
    assert new != found[0], sig
    return txt.replace(found[0], new)


def once(txt, old, new):
    assert txt.count(old) == 1, (old, txt.count(old))
    return txt.replace(old, new)


def patch_battery(d):
    p = f"{d}/com/android/server/BatteryService.smali"
    t = open(p).read()
    BP = "Landroid/os/BatteryProperties;"

    def ctor(m):
        # mLastBatteryProps is created here; build the default "on AC, 100%" state beside it.
        anchor = re.search(r"    iput-object v0, p0, Lcom/android/server/BatteryService;->mLastBatteryProps:" + re.escape(BP) + "\n", m).group(0)
        sets = [("chargerAcOnline:Z", "0x1", "iput-boolean"), ("batteryPresent:Z", "0x1", "iput-boolean"),
                ("batteryStatus:I", "0x5", "iput"), ("batteryHealth:I", "0x2", "iput"),
                ("batteryLevel:I", "0x64", "iput"), ("batteryVoltage:I", "0x1068", "iput"),
                ("batteryTemperature:I", "0xfa", "iput")]
        code = f"\n    # PW5: defaults used because healthd is not run\n    new-instance v0, {BP}\n    invoke-direct {{v0}}, {BP}-><init>()V\n"
        for f, v, op in sets:
            code += f"    const/16 v1, {v}\n    {op} v1, v0, {BP}->{f}\n"
        code += f'    const-string v1, "Li-ion"\n    iput-object v1, v0, {BP}->batteryTechnology:Ljava/lang/String;\n'
        code += f"    iput-object v0, p0, Lcom/android/server/BatteryService;->mBatteryProps:{BP}\n"
        return m.replace(anchor, anchor + code)

    def start(m):
        m = re.sub(r"(    \.local v1, \"batteryPropertiesRegistrar\"[^\n]*\n)", r"\1    if-eqz v1, :pw5_no_healthd\n", m)
        return once(m, '    const-string v2, "battery"\n', '    :pw5_no_healthd\n    const-string v2, "battery"\n')

    t = method(t, "constructor <init>(Landroid/content/Context;)V", ctor)
    t = method(t, "onStart()V", start)
    open(p, "w").write(t)


def patch_wifi(d):
    w = f"{d}/com/android/server/wifi"
    # The native declarations must stay: libwifi-service.so aborts in RegisterNatives if
    # they are missing or non-native. Redirect every caller to harmless stubs instead.
    call = re.compile(r"(invoke-static (?:/range )?\{[^}]*\}, Lcom/android/server/wifi/WifiNative;->)"
                      r"(?:loadDriver|unloadDriver|startSupplicant|killSupplicant|startHalNative)(\(Z?\)Z)")
    hits = 0
    for r, _, files in os.walk(d):
        for f in files:
            p = os.path.join(r, f)
            t = open(p).read()
            n, k = call.subn(r"\1pw5Disabled\2", t)
            if k:
                hits += k
                open(p, "w").write(n)
    assert hits == 6, hits
    stub = ""
    for sig in ("", "Z"):
        stub += (f"\n.method public static pw5Disabled({sig})Z\n    .registers 2\n"
                 "    const/4 v0, 0x0\n    return v0\n.end method\n")
    open(f"{w}/WifiNative.smali", "a").write(stub)
    p = f"{w}/WifiServiceImpl.smali"
    t = open(p).read()
    # Wi-Fi belongs to the Kindle: the switch changes nothing and springs back to "on"
    X = "Lcom/android/server/wifi/Pw5Wifi;"
    perm = "->enforceChangePermission()V\n"
    t = method(t, " setWifiEnabled(Z)Z", lambda m: ".method public setWifiEnabled(Z)Z\n    .registers 3\n"
               "    invoke-direct {p0}, Lcom/android/server/wifi/WifiServiceImpl;" + perm +
               f"    invoke-static {{}}, {X}->update()V\n    const/4 v0, 0x1\n    return v0\n.end method")
    t = method(t, " checkAndStartWifi()V", lambda m: once(m, "    return-void\n",
               "    iget-object v1, p0, Lcom/android/server/wifi/WifiServiceImpl;->mContext:Landroid/content/Context;\n"
               f"    invoke-static {{v1}}, {X}->start(Landroid/content/Context;)V\n    return-void\n"))
    call = lambda new: lambda m: re.sub(r"    invoke-virtual \{v\d(?:, v\d)*\}, Lcom/android/server/wifi/WifiStateMachine;->sync\w+\([^\n]*\n",
                                        f"    invoke-static {{}}, {X}->{new}\n", m)
    t = method(t, " getConnectionInfo()", call("info()Landroid/net/wifi/WifiInfo;"))
    t = method(t, " getConfiguredNetworks()", call("configs()Ljava/util/List;"))
    t = method(t, " getScanResults(", call("scan()Ljava/util/List;"))
    t = method(t, " setWifiApEnabled(", lambda m: re.sub(r"(    \.prologue\n)", r"\1    # PW5: Wi-Fi belongs to the Kindle\n    const/4 p2, 0x0\n", m, count=1))
    open(p, "w").write(t)
    # The idle state machine must not announce "off" over Pw5Wifi
    p = f"{w}/WifiStateMachine.smali"
    t = open(p).read()
    for sig in (" setWifiState(I)V", " sendNetworkStateChangeBroadcast(", " sendRssiChangeBroadcast(I)V"):
        t = method(t, sig, lambda m: m.split("\n")[0] + "\n    .registers 2\n    return-void\n.end method")
    t = method(t, " syncGetWifiState()I", lambda m: m.split("\n")[0] + "\n    .registers 2\n    const/4 v0, 0x3\n    return v0\n.end method")
    open(p, "w").write(t)
    shutil.copy(f"{A}/smali-extra/Pw5Wifi.smali", f"{w}/Pw5Wifi.smali")


def patch_alarms(d):
    """There is no /dev/alarm, so AlarmManager falls back to a handler, and stock gets that wrong:
    it treats time since boot (sleep included) as the handler's clock (sleep excluded), lets the
    non-wakeup alarm cancel the wakeup one, and never schedules the next alarm after firing."""
    AM, H = "Lcom/android/server/AlarmManagerService;", "Lcom/android/server/AlarmManagerService$AlarmHandler;"
    p = f"{d}/com/android/server/AlarmManagerService.smali"
    t = open(p).read()

    def set_locked(m):
        new = re.sub(r"    invoke-static \{\}, Landroid/os/Message;->obtain\(\).*?(?=    goto :goto_1a\n)", f"""\
    invoke-static {{p1}}, Ljava/lang/Integer;->valueOf(I)Ljava/lang/Integer;
    move-result-object v8
    iget-object v0, p0, {AM}->mHandler:{H}
    invoke-virtual {{v0, v9, v8}}, {H}->removeMessages(ILjava/lang/Object;)V
    invoke-virtual {{v0, v9, v8}}, {H}->obtainMessage(ILjava/lang/Object;)Landroid/os/Message;
    move-result-object v8
    invoke-static {{}}, Landroid/os/SystemClock;->elapsedRealtime()J
    move-result-wide v2
    sub-long v2, p2, v2
    cmp-long v4, v2, v10
    if-gez v4, :pw5_future
    move-wide v2, v10
    :pw5_future
    invoke-virtual {{v0, v8, v2, v3}}, {H}->sendMessageDelayed(Landroid/os/Message;J)Z
""", m, count=1, flags=re.S)
        # drop debug info that describes the replaced registers
        return re.sub(r"    \.(?:local|end local|restart local)[^\n]*\n", "", new)
    t = method(t, " setLocked(IJ)V", set_locked)
    open(p, "w").write(t)
    p = f"{d}/com/android/server/AlarmManagerService$AlarmHandler.smali"
    t = open(p).read()
    t = method(t, " handleMessage(", lambda m: once(
        m, f"    # invokes: {AM}->updateNextAlarmClockLocked()V\n",
        f"    invoke-virtual {{v0}}, {AM}->rescheduleKernelAlarmsLocked()V\n\n    # invokes: {AM}->updateNextAlarmClockLocked()V\n"))
    open(p, "w").write(t)


def patch_services(d):
    patch_battery(d)
    patch_alarms(d)


def patch_ethernet(d):
    """Present the pretend eth0 (see pw5-daemon-stub.c) as Wi-Fi, so "Wi-Fi only" apps work."""
    p = f"{d}/com/android/server/ethernet/EthernetNetworkFactory.smali"
    t = open(p).read()
    t, k = re.subn(r'const/16 v1, 0x9(\s+(?:\.line \d+\s+)?const/4 v2, 0x0\s+const-string v3, )"Ethernet"', r'const/16 v1, 0x1\1"WIFI"', t)
    assert k == 3, k
    t, k = re.subn(r"const/4 v1, 0x3(\s+invoke-virtual \{v0, v1\}, Landroid/net/NetworkCapabilities;->addTransportType)", r"const/4 v1, 0x1\1", t)
    assert k == 1, k
    open(p, "w").write(t)


def main():
    fw, arm = f"{SYS}/framework", f"{SYS}/framework/arm"
    shutil.rmtree(TMP, ignore_errors=True)
    os.makedirs(TMP)
    shutil.rmtree(arm, ignore_errors=True)
    os.makedirs(arm)
    os.chmod(arm, 0o755)
    for f in ("boot.art", "boot.oat"):
        shutil.copy2(f"{STOCK}/framework/arm/{f}", arm)

    for n in BCP:
        e = [("classes.dex", f"{BOOTDEX}/{n}.dex")]
        if os.path.exists(f"{BOOTDEX}/{n}-classes2.dex"):
            e.append(("classes2.dex", f"{BOOTDEX}/{n}-classes2.dex"))
        pack(f"{fw}/{n}.jar", e)

    for f in sorted(os.listdir(f"{STOCK}/framework/arm")):
        if not f.endswith(".odex"):
            continue
        n = f[:-5]
        shutil.copy2(f"{STOCK}/framework/arm/{f}", TMP)
        java("oat2dex.jar", f"{TMP}/{f}", BOOTDEX)
        dex = f"{TMP}/{n}.odex-dex/{n}.dex"
        patch = {"services": patch_services, "wifi-service": patch_wifi, "ethernet-service": patch_ethernet}.get(n)
        if patch:
            java("baksmali-2.5.2.jar", "d", "-a", "22", "-o", f"{TMP}/s-{n}", dex)
            patch(f"{TMP}/s-{n}")
            dex = f"{TMP}/{n}-patched.dex"
            java("smali-2.5.2.jar", "a", "-a", "22", "-o", dex, f"{TMP}/s-{n}")
        pack(f"{fw}/{n}.jar", [("classes.dex", dex)])

    shutil.rmtree(f"{SYS}/fonts")
    shutil.copytree(f"{STOCK}/fonts", f"{SYS}/fonts", symlinks=True)

    # FusedLocation: LocationManagerService throws without a fused provider.
    # SdkSetup: sets device_provisioned; without it Home and the shade stay blocked.
    # DocumentsUI / ContactsProvider: file picker and contacts API that apps expect.
    for app in ("priv-app/FusedLocation", "app/SdkSetup", "app/DocumentsUI", "priv-app/ContactsProvider"):
        shutil.rmtree(f"{SYS}/{app}", ignore_errors=True)
        shutil.copytree(f"{STOCK}/{app}", f"{SYS}/{app}", symlinks=True)

    # Silent audio output: start_android.sh backs /dev/eac with a null device.
    shutil.copy2(f"{SYS}/lib/hw/audio.primary.goldfish.so", f"{SYS}/lib/hw/audio.primary.default.so")

    perm = f"{SYS}/etc/permissions"
    if os.path.exists(f"{perm}/android.hardware.usb.accessory.xml"):
        os.unlink(f"{perm}/android.hardware.usb.accessory.xml")   # keeps UsbService off the USBNet gadget
    x = open(f"{STOCK}/etc/permissions/handheld_core_hardware.xml").read()
    for feat in ("android.software.print", "android.software.voice_recognizers",
                 "android.software.managed_users", "android.software.connectionservice",
                 "android.hardware.camera", "android.hardware.bluetooth"):
        x, k = re.subn(r'\n[^\n]*<feature name="%s"[^>]*/>[^\n]*' % re.escape(feat), "", x)
        assert k == 1, feat
    open(f"{perm}/handheld_core_hardware.xml", "w").write(x)

    open(f"{perm}/android.hardware.wifi.xml", "w").write(
        '<?xml version="1.0" encoding="utf-8"?>\n<permissions>\n    <feature name="android.hardware.wifi" />\n</permissions>\n')
    open(f"{perm}/android.hardware.ethernet.xml", "w").write(
        '<?xml version="1.0" encoding="utf-8"?>\n<permissions>\n    <feature name="android.hardware.ethernet" />\n</permissions>\n')

    bp = f"{SYS}/build.prop"
    t = open(bp).read()
    t = re.sub(r"^(config\.disable_\w+|debug\.hwui\.renderer|ro\.surface_flinger\.has_HDR_display|ro\.kernel\.qemu)=.*\n?", "", t, flags=re.M)
    t = re.sub(r"^(persist\.service\.adb\.enable)=.*", r"\1=0", t, flags=re.M)
    open(bp, "w").write(t)
    # The init script clears /data/dalvik-cache whenever this changes.
    h = hashlib.sha256()
    for f in sorted(os.listdir(fw)):
        if f.endswith(".jar"):
            h.update(open(f"{fw}/{f}", "rb").read())
    open(f"{SYS}/etc/pw5-build", "w").write(h.hexdigest()[:16] + "\n")
    print("restored; now run deodex_apks.py, then build_image.sh")


if __name__ == "__main__":
    main()
