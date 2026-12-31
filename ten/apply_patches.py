#!/usr/bin/env python3
"""PW5 changes to AOSP 10. build.sh runs it every time; it starts from clean projects, and only
writes files whose content really changes, so that unchanged ones are not compiled again."""
import re, os, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE + '/src')
new = {}     # path -> patched text
def orig(p):
    proj = p
    while not os.path.exists(os.path.join(proj, '.git')):
        proj = os.path.dirname(proj)
        assert proj, p
    return subprocess.check_output(['git', '-C', proj, 'show', 'HEAD:' + os.path.relpath(p, proj)]).decode()
def get(p):
    if p not in new: new[p] = orig(p)
    return new[p]
def sub(p, *prs):
    t = get(p)
    for a, b in prs:
        assert t.count(a) == 1, (p, a, t.count(a))
        t = t.replace(a, b)
    new[p] = t
def rsub(p, pat, rep, flags=re.S | re.M):
    t, k = re.subn(pat, lambda m: m.expand(rep) if '\\g<' in rep else rep, get(p), flags=flags)
    assert k == 1, (p, pat, k)
    new[p] = t
def mbody(p, sig, body, end='\n    }\n'):
    """replace the body of a function, found by its first line"""
    t = get(p)
    assert t.count(sig) == 1, (p, sig, t.count(sig))
    i = t.index('{\n', t.index(sig)) + 2
    new[p] = t[:i] + body + t[t.index(end, i):]

# --- SELinux: the Kindle has no Android policy. Report "disabled", accept everything.
L = 'external/selinux/libselinux/src/'
sub(L + 'enabled.c', ('	return (selinux_mnt ? 1 : 0);', '	return 0;	/* PW5: no Android policy in this kernel */'))
sub(L + 'procattr.c', ('''static int getprocattrcon_raw(char ** context,
			      pid_t pid, const char *attr)
{
''', '''static int getprocattrcon_raw(char ** context,
			      pid_t pid, const char *attr)
{
	if (is_selinux_enabled() != 1) {
		/* "current" and "prev" always have a value, the others are unset */
		*context = (attr[0] == 'c' || attr[0] == 'p') ? strdup("u:r:su:s0") : NULL;
		return 0;
	}
'''), ('''static int setprocattrcon_raw(const char * context,
			      pid_t pid, const char *attr)
{
''', '''static int setprocattrcon_raw(const char * context,
			      pid_t pid, const char *attr)
{
	if (is_selinux_enabled() != 1)
		return 0;
'''))
for f in ('setfilecon', 'lsetfilecon', 'fsetfilecon'):
    rsub(L + f + '.c', r'^(?P<h>int %s_raw\([^)]*\)\n\{\n)' % f, '\\g<h>	if (is_selinux_enabled() != 1)\n		return 0;\n')
# files carry no labels either; installd compares them and stops if there is none
for f in ('getfilecon', 'lgetfilecon', 'fgetfilecon'):
    rsub(L + f + '.c', r'^(?P<h>int %s_raw\([^)]*\)\n\{\n)' % f, '''\\g<h>	if (is_selinux_enabled() != 1) {
		*context = strdup("u:object_r:system_file:s0");
		return *context ? (int)strlen(*context) + 1 : -1;
	}
''')

# --- binder: do not ask the kernel for the caller's SELinux label. With SELinux off it answers
#     every call to the manager with an error, and nothing here looks at labels anyway.
sub('system/hwservicemanager/service.cpp', ('setRequestingSid(manager, true);', 'setRequestingSid(manager, false);'))
sub('system/hwservicemanager/ServiceManager.cpp', ('if (sid == nullptr) {', 'if (sid == nullptr) {\n        return { true, "", pid };'))
for p in ('system/libhwbinder/ProcessState.cpp', 'frameworks/native/libs/binder/ProcessState.cpp'):
    sub(p, ('.flags = FLAT_BINDER_FLAG_TXN_SECURITY_CTX,', '.flags = 0,'))
# any program that asks for its callers' SELinux names (keystore, installd, hwservicemanager)
for p in ('system/libhwbinder/Parcel.cpp', 'frameworks/native/libs/binder/Parcel.cpp'):
    sub(p, ('obj.flags |= FLAT_BINDER_FLAG_TXN_SECURITY_CTX;', '/* no SELinux: the driver would refuse every call */;'))
sub('frameworks/native/cmds/servicemanager/binder.c', ('obj.flags = FLAT_BINDER_FLAG_TXN_SECURITY_CTX;', 'obj.flags = 0;'))

# --- logd: started as root here, so it also needs the right to change its user
sub('system/core/logd/main.cpp',
    ('cap_value_t cap_value[] = { CAP_SETGID,  // must be first for below\n', 'cap_value_t cap_value[] = { CAP_SETGID, CAP_SETUID,  // must be first for below\n'),
    ('CAP_PERMITTED, 1, cap_value, CAP_CLEAR', 'CAP_PERMITTED, 2, cap_value, CAP_CLEAR'),
    ('CAP_EFFECTIVE, 1, cap_value, CAP_CLEAR', 'CAP_EFFECTIVE, 2, cap_value, CAP_CLEAR'))

# --- zygote: no seccomp filter (the Kindle kernel is not Google's). Its private mount namespace was
#     already made by pw5-unshare, see there.
sub('frameworks/base/core/jni/com_android_internal_os_Zygote.cpp',
    ('gIsSecurityEnforced = security_getenforce();', 'gIsSecurityEnforced = is_selinux_enabled() == 1 && security_getenforce();'),
    ('  if (unshare(CLONE_NEWNS) == -1) {\n    RuntimeAbort(', '  if (getenv("PW5_MOUNT_NS") != nullptr) {\n    unsetenv("PW5_MOUNT_NS");\n  } else if (unshare(CLONE_NEWNS) == -1) {\n    RuntimeAbort('))

# --- nothing may start the software GPU library on its own: it costs every process several MB
sub('frameworks/base/core/java/android/app/ActivityThread.java',
    ('        if (!ThreadedRenderer.sRendererDisabled\n', '        if (!ThreadedRenderer.sRendererDisabled && ThreadedRenderer.isAvailable()\n'))
new['frameworks/base/packages/SystemUI/src/com/android/systemui/ImageWallpaper.java'] = open(HERE + '/java/ImageWallpaper.java').read()

# --- no configstore daemon. Its absence stopped WindowManagerService.systemReady() halfway.
W = 'frameworks/base/services/core/java/com/android/server/wm/WindowManagerService.java'
for f in ('queryWideColorGamutSupport', 'queryHdrSupport'):
    rsub(W, r'    private static boolean ' + f + r'\(\) \{\n.*?\n    \}\n', '    private static boolean ' + f + '() {\n        return false;\n    }\n')

# --- Codec 2.0 needs /dev/ion, which this kernel lacks. Without its service, mediaserver waited forever for
#     the codec list, and every WebView waited for mediaserver. The older OMX codecs do the work.
sub('frameworks/av/media/codec2/sfplugin/Codec2InfoBuilder.cpp',
    ('GetIntProperty("debug.stagefright.ccodec", 4);\n', 'GetIntProperty("debug.stagefright.ccodec", 0);\n    if (option == 0) return OK;\n'))

#     The manifest must not promise that service either: the player and the recorder ask for every declared one and wait.
sub('frameworks/av/media/mediaserver/Android.bp', ('    vintf_fragments: ["manifest_media_c2_software.xml"],\n', ''))

# --- things this kernel does not have are not worth a crash report each time
sub('frameworks/base/services/core/java/com/android/server/pm/Settings.java',
    ('Slog.wtf(TAG, "Failed to get SELinux context for "', 'Slog.v(TAG, "Failed to get SELinux context for "'),
    ('Slog.wtf(TAG, "Failed to set packages.list SELinux context"', 'Slog.v(TAG, "Failed to set packages.list SELinux context"'))
sub('frameworks/base/core/java/com/android/internal/os/KernelWakelockReader.java',
    ('Slog.wtf(TAG, "neither "', 'Slog.v(TAG, "neither "'))

# --- The Scudo allocator stops the program when the kernel cannot name memory areas (Paperwhite 6). Use the normal one.
for f in ('mediacodec', 'mediaextractor'):
    sub('frameworks/av/services/' + f + '/Android.bp', ('shared_libs: ["libc_scudo"],', 'shared_libs: [],'))

# --- cgroups: the Kindle's are not Android's and are left alone. Without this every program logs dozens of
#     lines at its start about each one it cannot find.
for f, n in (('cgroup_map.cpp', ('CgroupMap::LoadRcFile called', 'CgroupMap::FindController called')),
             ('task_profiles.cpp', ('" is not found"', '"SetAttribute: unknown attribute'))):
    p = 'system/core/libprocessgroup/' + f
    t = new.get(p) or orig(p)
    for x in n:
        assert x in t, x
        t = '\n'.join(l.replace('LOG(ERROR)', 'LOG(VERBOSE)').replace('LOG(WARNING)', 'LOG(VERBOSE)') if x in l else l for l in t.split('\n'))
    new[p] = t
sub('system/core/libprocessgroup/cgrouprc/cgroup_file.cpp', ('PLOG(ERROR) << "open() failed', 'PLOG(VERBOSE) << "open() failed'))

# --- ashmem: open the device directly. ashmemd only exists to hide it from apps, and would be one more
#     process to keep in memory.
sub('system/core/libcutils/ashmem-dev.cpp', ('''    if (!openFd) {
        openFd = initOpenAshmemFd();
    }

    if (openFd) {
        fd = openFd();
    }
''', '''    (void)openFd;
    (void)initOpenAshmemFd;
'''))

# --- ART: use the boot image where it is instead of copying ~30 MB of it to /data
sub('art/runtime/runtime_globals.h', ('kDefaultMustRelocate = true;', 'kDefaultMustRelocate = false;'))
# --- dex2oat on the PC: Linux 6.7+ moves big file mappings to a 2 MB boundary although the wanted
#     address is free, and then no app can be compiled against the boot image. Ask again, firmly.
sub('art/libartbase/base/mem_map.cc', ('  actual = TargetMMap(addr, length, prot, flags, fd, offset);\n#endif\n  return actual;', '''  actual = TargetMMap(addr, length, prot, flags, fd, offset);
#if defined(__linux__) && !defined(__ANDROID__)
  if (addr != nullptr && actual != MAP_FAILED && actual != addr && (flags & MAP_FIXED) == 0) {
    constexpr int kMapFixedNoReplace = 0x100000;
    void* exact = TargetMMap(addr, length, prot, flags | kMapFixedNoReplace, fd, offset);
    if (exact == addr) {
      TargetMUnmap(actual, length);
      actual = exact;
    } else if (exact != MAP_FAILED) {
      TargetMUnmap(exact, length);
    }
  }
#endif
#endif
  return actual;'''))

# --- windows are drawn by Skia on the CPU. Whole-window GL (SwiftShader) for one app:
#     create /data/misc/pw5-gpu/<package>
rsub('frameworks/base/core/java/android/view/ThreadedRenderer.java',
     r'        if \(SystemProperties.getInt\("ro.kernel.qemu", 0\) == 0\) \{.*?sSupportsOpenGL = qemu_gles > 0;\n',
     '''        // PW5: there is no GPU
        final String pkg = android.app.ActivityThread.currentPackageName();
        if (pkg == null) return false;
        sSupportsOpenGL = android.os.Process.myUid() % 100000 >= 10000
                && new java.io.File("/data/misc/pw5-gpu/" + pkg).exists();
''')

# --- SurfaceFlinger draws with the CPU (native/renderengine). It must not open EGL either: that would
#     load SwiftShader into it.
R = 'frameworks/native/libs/renderengine/'
for f in ('CpuCompose.h', 'CpuRenderEngine.cpp'):
    new[R + 'cpu/' + f] = open(HERE + '/native/renderengine/' + f).read()
sub(R + 'Android.bp', ('        "gl/GLESRenderEngine.cpp",\n', '        "cpu/CpuRenderEngine.cpp",\n        "gl/GLESRenderEngine.cpp",\n'),
    ('        "-fvisibility=hidden",\n        "-Werror=format",\n', '        "-fvisibility=hidden",\n        "-Werror=format",\n        "-O3",\n'))
sub(R + 'RenderEngine.cpp', ('std::unique_ptr<impl::RenderEngine> RenderEngine::create(', 'std::unique_ptr<impl::RenderEngine> createCpuRenderEngine(uint32_t featureFlags);\n\nstd::unique_ptr<impl::RenderEngine> RenderEngine::create('),
    ('BACKEND, prop, "gles");\n', 'BACKEND, prop, "cpu");\n    if (strcmp(prop, "cpu") == 0) {\n        ALOGD("RenderEngine CPU Backend");\n        return createCpuRenderEngine(featureFlags);\n    }\n'))
F = 'frameworks/native/services/surfaceflinger/'
sub(F + 'BufferStateLayer.cpp', ('if (!SyncFeatures::getInstance().useNativeFenceSync()) {', 'if (!mFlinger->getRenderEngine().useNativeFenceSync()) {'))
sub(F + 'SurfaceFlinger.cpp', ('    result.append(SyncFeatures::getInstance().toString());\n', ''))

# --- daemons that must not run on the Kindle: answered inside system_server
B = 'frameworks/base/services/core/java/com/android/server/'
new[B + 'Pw5Stubs.java'] = open(HERE + '/java/Pw5Stubs.java').read()
sub('frameworks/base/services/java/com/android/server/SystemServer.java',
    ('        try {\n            traceBeginAndSlog("StartServices");\n            startBootstrapServices();',
     '        try {\n            traceBeginAndSlog("StartServices");\n            Pw5Stubs.register();\n            startBootstrapServices();'))

# --- Wi-Fi belongs to the Kindle. Android only shows its connection, as a network called "Kindle Wi-Fi".
new[B + 'Pw5Network.java'] = open(HERE + '/java/Pw5Network.java').read()
sub(B + 'ConnectivityService.java', ('        mPermissionMonitor.startMonitoring();\n', '        mPermissionMonitor.startMonitoring();\n        Pw5Network.start(mContext);\n'))
WF = 'frameworks/opt/net/wifi/service/java/com/android/server/wifi/'
new[WF + 'Pw5Wifi.java'] = open(HERE + '/java/Pw5Wifi.java').read()
sub(WF + 'WifiServiceImpl.java',
    ('            if (!mSettingsStore.handleWifiToggled(enable)) {\n                // Nothing to do if wifi cannot be toggled\n                return true;\n            }\n', '            // PW5: the switch changes nothing and springs back\n            Pw5Wifi.update();\n'),
    ('        mWifiMetrics.incrementNumWifiToggles(isPrivileged, enable);\n        mWifiController.sendMessage(CMD_WIFI_TOGGLED);\n        return true;\n', '        return true;\n'),
    ('        mWifiController.start();\n', '        mWifiController.start();\n        Pw5Wifi.start(mContext);\n'),
    ('        if (wifiEnabled) {\n            setWifiEnabled(mContext.getPackageName(), wifiEnabled);\n        }\n', ''))
mbody(WF + 'ClientModeImpl.java', 'public int syncGetWifiState() {', '        return WifiManager.WIFI_STATE_ENABLED;')
mbody(WF + 'ClientModeImpl.java', 'public WifiInfo syncRequestConnectionInfo() {', '        return Pw5Wifi.info();')
mbody(WF + 'ClientModeImpl.java', 'public List<WifiConfiguration> syncGetConfiguredNetworks(', '        return Pw5Wifi.configs();')
mbody(WF + 'ScanRequestProxy.java', 'public List<ScanResult> getScanResults() {', '        return Pw5Wifi.scan();')
mbody(WF + 'ScanRequestProxy.java', 'public boolean startScan(int callingUid, String packageName) {', '''        // PW5: nothing to scan with; the one result is always there
        sendScanResultBroadcast(true);
        return true;''')
sub(WF + 'WifiController.java',
    ('            setInitialState(mStaDisabledWithScanState);\n        } else {\n            setInitialState(mStaDisabledState);\n        }\n',
     '''            log("PW5: scanning is left to the Kindle");
        }
        // PW5: nothing may switch Wi-Fi or a hotspot on or off
        final State ignoreAll = new State() {
            @Override public boolean processMessage(Message msg) { return HANDLED; }
            @Override public String getName() { return "KindleWifi"; }
        };
        addState(ignoreAll);
        setInitialState(ignoreAll);
'''))

# --- suspend: the Kindle decides when to sleep. Android's locks and requests go nowhere.
W = 'hardware/libhardware_legacy/power.cpp'
mbody(W, 'int acquire_wake_lock(int, const char* id) {', '    (void)id;  // PW5: the Kindle decides when to sleep\n    return 0;', '\n}\n')
mbody(W, 'int release_wake_lock(const char* id) {', '    (void)id;\n    return 0;', '\n}\n')
rsub(W, r'^static std::mutex gLock;\n.*?(?=^int acquire_wake_lock)', '')
J = 'frameworks/base/services/core/jni/com_android_server_power_PowerManagerService.cpp'
mbody(J, 'void enableAutoSuspend() {', '    // PW5: the Kindle decides when to sleep', '\n}\n')
mbody(J, 'void disableAutoSuspend() {', '    // PW5: the Kindle decides when to sleep', '\n}\n')
mbody(J, 'static bool nativeForceSuspend(', '    return false;', '\n}\n')
# without a callback this thread sleeps for good, which is right
rsub('frameworks/base/services/core/jni/com_android_server_am_BatteryStatsService.cpp',
     r'        sp<ISuspendControlService> suspendControl = getSuspendControl\(\);\n.*?        \}\n(?=    \}\n)', '')

# --- alarms: keep Android's timers, but never the kind that wakes the Kindle out of its sleep
sub('frameworks/base/services/core/jni/com_android_server_AlarmManagerService.cpp',
    ('    CLOCK_REALTIME_ALARM,\n    CLOCK_REALTIME,\n    CLOCK_BOOTTIME_ALARM,\n', '    CLOCK_REALTIME,  // PW5: not _ALARM, the Kindle decides when to wake up\n    CLOCK_REALTIME,\n    CLOCK_BOOTTIME,\n'))
C = 'frameworks/base/services/core/jni/com_android_server_AlarmManagerService.cpp'
mbody(C, 'static jint android_server_AlarmManagerService_setKernelTime(', '    return -1;  // PW5: the clock belongs to the Kindle', '\n}\n')
mbody(C, 'static jint android_server_AlarmManagerService_setKernelTimezone(', '    return 0;  // PW5: the clock belongs to the Kindle', '\n}\n')

# --- battery: no health service. Read the Kindle's gauge directly; /sys is read-only here.
Y = B + 'BatteryService.java'
mbody(Y, 'private void registerHealthCallback() {', '''        // PW5: reads /sys itself, twice a minute
        update(readKindleBattery());
        mHandler.postDelayed(new Runnable() {
            @Override
            public void run() {
                update(readKindleBattery());
                mHandler.postDelayed(this, 30 * 1000);
            }
        }, 30 * 1000);''')
sub(Y, ('    private void update(android.hardware.health.V2_0.HealthInfo info) {', '''    private static String readSys(File dir, String name) {
        try {
            return FileUtils.readTextFile(new File(dir, name), 64, null).trim();
        } catch (IOException e) {
            return "";
        }
    }

    private static int readSysInt(File dir, String name, int def) {
        try {
            return Integer.parseInt(readSys(dir, name));
        } catch (NumberFormatException e) {
            return def;
        }
    }

    /** Never reports a level that would make Android ask for a shutdown. */
    private static android.hardware.health.V2_0.HealthInfo readKindleBattery() {
        final android.hardware.health.V2_0.HealthInfo info =
                new android.hardware.health.V2_0.HealthInfo();
        final HealthInfo p = info.legacy;
        p.batteryPresent = true;
        p.batteryLevel = -1;
        p.batteryHealth = BatteryManager.BATTERY_HEALTH_GOOD;
        p.batteryStatus = BatteryManager.BATTERY_STATUS_UNKNOWN;
        p.batteryTechnology = "Li-ion";
        p.batteryVoltage = 3900;
        p.batteryTemperature = 250;
        boolean plugged = false;
        final File[] supplies = new File("/sys/class/power_supply").listFiles();
        if (supplies != null) {
            for (File d : supplies) {
                if ("Battery".equals(readSys(d, "type"))) {
                    final int level = readSysInt(d, "capacity", -1);
                    if (level < 0 || level > 100) continue;
                    p.batteryLevel = level;
                    final int uv = readSysInt(d, "voltage_now", 0);
                    if (uv > 100000) p.batteryVoltage = uv / 1000;
                    else if (uv > 1000) p.batteryVoltage = uv;
                    switch (readSys(d, "status")) {
                        case "Charging":
                            p.batteryStatus = BatteryManager.BATTERY_STATUS_CHARGING;
                            plugged = true;
                            break;
                        case "Full":
                            p.batteryStatus = BatteryManager.BATTERY_STATUS_FULL;
                            break;
                        case "Not charging":
                            p.batteryStatus = BatteryManager.BATTERY_STATUS_NOT_CHARGING;
                            break;
                        default:
                            p.batteryStatus = BatteryManager.BATTERY_STATUS_DISCHARGING;
                    }
                } else if (readSysInt(d, "online", 0) == 1) {
                    plugged = true;
                }
            }
        }
        if (p.batteryLevel < 0) {
            p.batteryLevel = 100;
            p.batteryStatus = BatteryManager.BATTERY_STATUS_FULL;
            plugged = true;
        }
        p.batteryLevel = Math.max(p.batteryLevel, 1);
        p.chargerUsbOnline = plugged;
        return info;
    }

    private void update(android.hardware.health.V2_0.HealthInfo info) {'''))
mbody(Y, 'public int getProperty(int id, final BatteryProperty prop) throws RemoteException {', '''            final HealthInfo p = readKindleBattery().legacy;
            switch (id) {
                case BatteryManager.BATTERY_PROPERTY_CAPACITY:
                    prop.setLong(p.batteryLevel);
                    return Result.SUCCESS;
                case BatteryManager.BATTERY_PROPERTY_STATUS:
                    prop.setLong(p.batteryStatus);
                    return Result.SUCCESS;
            }
            return Result.NOT_SUPPORTED;''', '\n        }\n')
mbody(Y, 'public void scheduleUpdate() throws RemoteException {', '            mHandler.post(() -> update(readKindleBattery()));', '\n        }\n')

# without bandwidth control it returned early and boot then waited 30 s for a signal that never came
sub(B + 'net/NetworkPolicyManagerService.java',
    ('unable to enforce policy");\n                return;', 'unable to enforce policy");\n                initCompleteSignal.countDown();\n                return;'))

# --- The allocator frees its own handle as soon as SurfaceFlinger has a copy. gralloc then took page 0
# for free and gave it out twice, so frames were composed in the page on screen.
sub('hardware/libhardware/modules/gralloc/gralloc.cpp',
    ('    const uint32_t bufferMask = m->bufferMask;\n', ''),
    ('    if (bufferMask >= ((1LU<<numBuffers)-1)) {\n        // We ran out of buffers.\n        return -ENOMEM;\n    }\n\n', ''),
    ('    for (uint32_t i=0 ; i<numBuffers ; i++) {\n        if ((bufferMask & (1LU<<i)) == 0) {\n            m->bufferMask |= (1LU<<i);\n            break;\n        }\n        vaddr += bufferSize;\n    }\n',
     '    static uint32_t next = 0;\n    vaddr += bufferSize * (next++ % numBuffers);\n'))
# Video decoders and players ask for YV12. Refused, every app that plays video on its own surface (NewPipe) stays
# black; the CPU render engine draws these buffers.
sub('hardware/libhardware/modules/gralloc/gralloc.cpp',
    ('    int bytesPerPixel = 0;\n    switch (format) {\n', '''    if (format == HAL_PIXEL_FORMAT_YV12) {
        if (width <= 0 || height <= 0 || (usage & GRALLOC_USAGE_HW_FB)) return -EINVAL;
        const size_t rows = align(height, 2), luma = align(width, 16), chroma = align(luma / 2, 16);
        const int e = gralloc_alloc_buffer(dev, luma * rows + chroma * rows, usage, pHandle);
        if (e < 0) return e;
        *pStride = luma;
        return 0;
    }

    int bytesPerPixel = 0;
    switch (format) {
'''))

# --- lmkd: RAM is there to be used. Kill only when RAM and zram are both nearly full.
#     Linux 4.9 has no PSI, and the Kindle has no memory cgroup set up for vmpressure, so look at
#     /proc/meminfo four times a second (8.1 looked twice, and the kernel sometimes killed first).
K = 'system/core/lmkd/lmkd.c'
sub(K, ('    if (use_inkernel_interface) {\n        ALOGI("Using in-kernel low memory killer interface");\n    } else {',
        '    if (use_inkernel_interface) {\n        ALOGI("Using in-kernel low memory killer interface");\n    } else if (init_poll() < 0) {'),
 ('static int init(void) {', '''static int poll_fd = -1;

static int read_meminfo_mb(long *avail, long *swap_free, long *swap_total) {
    char line[128];
    long v;
    int found = 0;
    FILE *f = fopen("/proc/meminfo", "re");
    if (!f)
        return -1;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "MemAvailable: %ld", &v) == 1) { *avail = v / 1024; found |= 1; }
        else if (sscanf(line, "SwapTotal: %ld", &v) == 1) { *swap_total = v / 1024; found |= 2; }
        else if (sscanf(line, "SwapFree: %ld", &v) == 1) { *swap_free = v / 1024; found |= 4; }
    }
    fclose(f);
    return found == 7 ? 0 : -1;
}

static void poll_event(int data __unused, uint32_t events __unused) {
    static int wait_ticks;
    uint64_t ticks;
    long avail, swap_free, swap_total;
    bool swap_low, swap_full;

    if (read(poll_fd, &ticks, sizeof(ticks)) < 0)
        return;
    if (wait_ticks > 0) { /* let the last kill free its memory first */
        wait_ticks--;
        return;
    }
    if (read_meminfo_mb(&avail, &swap_free, &swap_total) < 0)
        return;
    swap_low = swap_free * 4 <= swap_total;
    swap_full = swap_free * 10 <= swap_total;
    if (avail < 12 || (swap_full && avail < 24)) {
        /* highest score first: cached apps, then anything but the foreground and the system */
        if (find_and_kill_process(1) != 0)
            wait_ticks = 4;
    } else if (avail < 20 || (swap_low && avail < 48)) {
        if (find_and_kill_process(900) != 0) /* cached apps only */
            wait_ticks = 4;
    }
}

static int init_poll(void) {
    static struct event_handler_info poll_hinfo = { 0, poll_event };
    struct itimerspec its;
    struct epoll_event epev;

    memset(&its, 0, sizeof(its));
    its.it_value.tv_nsec = its.it_interval.tv_nsec = 250 * 1000 * 1000;
    poll_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (poll_fd < 0 || timerfd_settime(poll_fd, 0, &its, NULL) < 0)
        return -1;
    epev.events = EPOLLIN;
    epev.data.ptr = (void *)&poll_hinfo;
    if (epoll_ctl(epollfd, EPOLL_CTL_ADD, poll_fd, &epev) < 0)
        return -1;
    maxevents++;
    ALOGI("watching /proc/meminfo");
    return 0;
}

static int init(void) {'''),
 ('#include <sys/types.h>\n', '#include <sys/timerfd.h>\n#include <sys/types.h>\n'),
 ('#define MAX_EPOLL_EVENTS (1 + MAX_DATA_CONN + VMPRESS_LEVEL_COUNT)', '#define MAX_EPOLL_EVENTS (2 + MAX_DATA_CONN + VMPRESS_LEVEL_COUNT)'))

# --- Launcher3, the stock one: no search bar (there is no search app), a 5x5 home screen with the apps
#     that exist here, and dark labels because the wallpaper is white
A = 'packages/apps/Launcher3/'
sub(A + 'src/com/android/launcher3/config/BaseFlags.java', ('QSB_ON_FIRST_SCREEN = true;', 'QSB_ON_FIRST_SCREEN = false;'),
    ('ALL_APPS_TABS_ENABLED = true;', 'ALL_APPS_TABS_ENABLED = false;'))
rsub(A + 'src_ui_overrides/com/android/launcher3/uioverrides/WallpaperColorInfo.java',
     r'mSupportsDarkText = wallpaperColors != null\n\s*\? (?P<x>.*?DARK_TEXT\) > 0) : false;', '''// Android reports no colors for the built-in wallpaper, which is plain white here
        mSupportsDarkText = wallpaperColors == null
                || \\g<x>;''')
def fav(where, app, cls):
    return '    <favorite %s launcher:packageName="%s" launcher:className="%s" />\n' % (
        ' '.join('launcher:%s="%s"' % kv for kv in where), app, cls)
dock = (('org.chromium.webview_shell', 'org.chromium.webview_shell.WebViewBrowserActivity'),
        ('com.android.documentsui', 'com.android.documentsui.LauncherActivity'),
        ('com.android.settings', 'com.android.settings.Settings'))
home = (('com.android.deskclock', 'com.android.deskclock.DeskClock'),
        ('com.pw5.exit', 'com.pw5.exit.ExitActivity'),
        ('com.android.gallery3d', 'com.android.gallery3d.app.GalleryActivity'))
pages = ('<?xml version="1.0" encoding="utf-8"?>\n'
    '<favorites xmlns:launcher="http://schemas.android.com/apk/res-auto/com.android.launcher3">\n'
    + ''.join(fav((('container', -101), ('screen', i + 1), ('x', i + 1), ('y', 0)), *a) for i, a in enumerate(dock))
    + ''.join(fav((('screen', 0), ('x', i), ('y', -1)), *a) for i, a in enumerate(home))
    + '</favorites>\n')
for n in ('4x4', '5x5'):
    new[A + 'res/xml/default_workspace_%s.xml' % n] = pages

# --- hardware bitmaps live in GPU memory, and drawing one without a GPU throws. Apps ask for them (Launcher3
# does for its saved icons, from the second start on), so always hand out ordinary ones.
J = 'frameworks/base/core/jni/android/graphics/'
sub(J + 'Graphics.cpp', ('    return c == kHardware_LegacyBitmapConfig;', '    (void) c;\n    return false;  // PW5: no GPU'))
sub(J + 'ImageDecoder.cpp', ('    const bool isHardware = !requireMutable\n', '    const bool isHardware = GraphicsJNI::isHardwareConfig(env, nullptr) && !requireMutable  // PW5: no GPU, always false\n'))
B = 'frameworks/base/graphics/java/android/graphics/Bitmap.java'
sub(B, ('            throw new IllegalArgumentException("Hardware bitmaps are always immutable");\n        }\n',
        '            throw new IllegalArgumentException("Hardware bitmaps are always immutable");\n        }\n'
        '        if (config == Config.HARDWARE) config = Config.ARGB_8888;  // PW5: no GPU\n'),
    ('        source.endRecording();\n        if (source.requiresHardwareAcceleration() && config != Config.HARDWARE) {',
     '        source.endRecording();\n        if (config == Config.HARDWARE && !source.requiresHardwareAcceleration()) {\n'
     '            config = Config.ARGB_8888;  // PW5: no GPU\n        }\n'
     '        if (source.requiresHardwareAcceleration() && config != Config.HARDWARE) {'))

# The other direction: screenshots of windows come as graphics buffers and were wrapped in a hardware bitmap,
# and saved task thumbnails are turned back into one. Copy the pixels both ways.
rsub(J + 'Bitmap.cpp', r'(?P<h>    sp<GraphicBuffer> buffer\(AHardwareBuffer_to_GraphicBuffer\(hwBuf\)\);\n).*?(?=    if \(!bitmap\.get\(\)\) \{\n        ALOGW\("failed to create hardware bitmap from hardware buffer"\))',
'''\\g<h>    // PW5: no GPU, copy into an ordinary bitmap
    SkColorType ct;
    SkAlphaType at = kOpaque_SkAlphaType;
    size_t bpp = 4;
    switch (buffer->getPixelFormat()) {
        case PIXEL_FORMAT_RGBA_8888: ct = kRGBA_8888_SkColorType; at = kPremul_SkAlphaType; break;
        case PIXEL_FORMAT_RGBX_8888: ct = kRGBA_8888_SkColorType; break;
        case PIXEL_FORMAT_RGB_565: ct = kRGB_565_SkColorType; bpp = 2; break;
        case PIXEL_FORMAT_RGBA_FP16: ct = kRGBA_F16_SkColorType; at = kPremul_SkAlphaType; bpp = 8; break;
        default: ALOGW("cannot copy a buffer of format %d", buffer->getPixelFormat()); return NULL;
    }
    void* src = nullptr;
    if (buffer->lock(GraphicBuffer::USAGE_SW_READ_OFTEN, &src) != OK || !src) {
        ALOGW("cannot read the hardware buffer");
        return NULL;
    }
    sk_sp<Bitmap> bitmap = Bitmap::allocateHeapBitmap(SkImageInfo::Make(buffer->getWidth(),
            buffer->getHeight(), ct, at, GraphicsJNI::getNativeColorSpace(colorSpacePtr)));
    if (bitmap.get()) {
        for (uint32_t y = 0; y < buffer->getHeight(); y++) {
            memcpy(static_cast<char*>(bitmap->pixels()) + y * bitmap->rowBytes(),
                   static_cast<char*>(src) + y * buffer->getStride() * bpp, buffer->getWidth() * bpp);
        }
        bitmap->setImmutable();
    }
    buffer->unlock();
''')
rsub(J + 'Bitmap.cpp', r'    LOG_ALWAYS_FATAL_IF\(!bitmapHandle->isHardware\(\),\n\s*"Hardware config is only supported config in Bitmap_getGraphicBuffer"\);\n.*?    return createJavaGraphicBuffer\(env, buffer\);\n',
'''    // PW5: no GPU, there are only ordinary bitmaps
    SkBitmap pixels;
    bitmapHandle->getSkBitmap(&pixels);
    sp<GraphicBuffer> buffer = new GraphicBuffer(pixels.width(), pixels.height(), PIXEL_FORMAT_RGBA_8888, 1,
            GraphicBuffer::USAGE_SW_READ_OFTEN | GraphicBuffer::USAGE_SW_WRITE_OFTEN
            | GraphicBuffer::USAGE_HW_TEXTURE, "Bitmap");
    void* dst = nullptr;
    if (buffer->initCheck() != OK || buffer->lock(GraphicBuffer::USAGE_SW_WRITE_OFTEN, &dst) != OK || !dst) {
        ALOGW("no graphics buffer for a %dx%d bitmap", pixels.width(), pixels.height());
        return NULL;
    }
    bool ok = pixels.readPixels(SkImageInfo::Make(pixels.width(), pixels.height(), kRGBA_8888_SkColorType,
            kPremul_SkAlphaType, pixels.refColorSpace()), dst, buffer->getStride() * 4, 0, 0);
    buffer->unlock();
    return ok ? createJavaGraphicBuffer(env, buffer) : NULL;
''')
# the picture for windows that must not be captured was drawn by the GPU, at full size
W = 'frameworks/base/services/core/java/com/android/server/wm/TaskSnapshotController.java'
t = get(W); i = t.index('    private TaskSnapshot drawAppThemeSnapshot('); j = t.index('    /**', i); f = t[i:j]
f = f.replace('mFullSnapshotScale', 'mPersister.getReducedScale()')
f, k = re.subn(r'        final RenderNode node = .*?final RecordingCanvas c = [^\n]*\n', '''        final Bitmap hwBitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        final android.graphics.Canvas c = new android.graphics.Canvas(hwBitmap);  // PW5: no GPU
''', f, flags=re.S); assert k == 1
f, k = re.subn(r'        node\.end\(c\);\n.*?        }\n', '', f, count=1, flags=re.S); assert k == 1
new[W] = t[:i] + f + t[j:]

# --- Recents: Launcher3's icon list for small devices ("Launcher3GoIconRecents"), but with the normal launcher's
# settings and widgets around it. Its window animations run in the GPU's render thread, which is not there: the
# windows would never move. Use the system's own transitions instead.
rsub(A + 'Android.mk', r'(?P<a>    \$\(call all-java-files-under, quickstep/src\) \\\n)    \$\(call all-java-files-under, go/src\) \\\n(?P<b>    \$\(call all-java-files-under, go/quickstep/src\)\n\nLOCAL_RESOURCE_DIR := \\\n    \$\(LOCAL_PATH\)/quickstep/res \\\n)    \$\(LOCAL_PATH\)/go/res \\\n(?P<c>.*?LOCAL_FULL_LIBS_MANIFEST_FILES := \\\n)    \$\(LOCAL_PATH\)/go/AndroidManifest.xml \\\n',
     '''\\g<a>    $(call all-java-files-under, src_flags) \\\\
    $(call all-java-files-under, src_shortcuts_overrides) \\\\
\\g<b>\\g<c>'''.replace('\\\\\\\\', '\\\\'))
QS = A + 'quickstep/src/com/android/launcher3/'
rsub(QS + 'uioverrides/WallpaperColorInfo.java', r'(?P<x>        mExtractionInfo = mTonalCompat\.extractDarkColors\(wallpaperColors\);\n)',
     '''\\g<x>        // Android reports no colors for the built-in wallpaper, which is plain white here
        if (wallpaperColors == null) mExtractionInfo.supportsDarkText = true;
''')
mbody(QS + 'QuickstepAppTransitionManagerImpl.java', 'boolean hasControlRemoteAppTransitionPermission()', '        return false;  // PW5: no render thread\n')
GQ = A + 'go/quickstep/src/com/android/quickstep/'
rsub(GQ + 'AppToOverviewAnimationProvider.java', r'(?P<h>    public ActivityOptions toActivityOptions\(Handler handler, long duration\) \{\n).*?\n    \}\n',
     '\\g<h>        return ActivityOptions.makeBasic();  // PW5: no render thread\n    }\n')
sub(GQ + 'AppToOverviewAnimationProvider.java', ('        mRecentsView = activity.getOverviewPanel();\n',
    '        mRecentsView = activity.getOverviewPanel();\n        mRecentsView.setTransitionedFromApp(true);  // from home it does not come here\n'))
sub(GQ + 'LauncherActivityControllerHelper.java', ('setUsingRemoteAnimation(true)', 'setUsingRemoteAnimation(false)'))
# names in white cannot be read here; use the color the list of all apps uses
for f in ('task_item_view', 'icon_recents_root_view'):
    sub(A + 'go/quickstep/res/layout/%s.xml' % f, ('"@android:color/white"', '"?android:attr/textColorPrimary"'))
sub(A + 'go/quickstep/res/values/colors.xml', ('#FF5F6368', '#FF000000'))
# System UI can connect before the user is unlocked; there is no model to give its interface to yet
t = get(GQ + 'TouchInteractionService.java')
assert t.count('mRecentsModel.setSystemUiProxy(iSystemUiProxy);') == 2
t = t.replace('mRecentsModel.setSystemUiProxy(iSystemUiProxy);', 'setProxy(iSystemUiProxy);')
new[GQ + 'TouchInteractionService.java'] = t
sub(GQ + 'TouchInteractionService.java',
    ('    private void initWhenUserUnlocked() {\n        mRecentsModel = RecentsModel.INSTANCE.get(this);\n',
     '''    private ISystemUiProxy mSystemUiProxy;

    private synchronized void setProxy(ISystemUiProxy proxy) {
        mSystemUiProxy = proxy;
        if (mRecentsModel != null) mRecentsModel.setSystemUiProxy(proxy);
    }

    private synchronized void initWhenUserUnlocked() {
        mRecentsModel = RecentsModel.INSTANCE.get(this);
        if (mSystemUiProxy != null) mRecentsModel.setSystemUiProxy(mSystemUiProxy);
'''))

# --- E-ink: nothing moves by itself. Window animations are off in the settings provider's defaults already.
sub('frameworks/base/services/core/java/com/android/server/wm/WindowManagerService.java',
    ('private float mAnimatorDurationScaleSetting = 1.0f;', 'private float mAnimatorDurationScaleSetting = 0f;  // PW5: e-ink'))
UI = 'frameworks/base/packages/SystemUI/src/com/android/systemui/'
# the shade does not follow the finger: it is open or closed, one refresh each
PV = UI + 'statusbar/phone/PanelView.java'
sub(PV, ('        mPeekHeight = peekHeight;\n        if (DEBUG) logf("peek', '''        if (!PEEK) {
            if (collapseWhenFinished) postOnAnimation(mPostCollapseRunnable);
            return;
        }
        mPeekHeight = peekHeight;
        if (DEBUG) logf("peek'''),
    ('    private void runPeekAnimation(', '    private static final boolean PEEK = false;  // PW5: e-ink\n\n    private void runPeekAnimation('),
    ('                newHeight = Math.max(newHeight, mMinExpandHeight);\n', '''                newHeight = Math.max(newHeight, mMinExpandHeight);
                // PW5: jump instead of following the finger
                if (mPanelClosedOnDown) {
                    newHeight = h > mTouchSlop ? getMaxPanelHeight() : 0;
                } else {
                    newHeight = -h > mTouchSlop * 4 ? 0 : mInitialOffsetOnTouch;
                }
                if (newHeight == mExpandedHeight) break;
'''))
NP = UI + 'statusbar/phone/NotificationPanelView.java'
t = get(NP)
assert t.count('setQsExpansion(h + mInitialHeightOnTouch);') == 2
new[NP] = t.replace('setQsExpansion(h + mInitialHeightOnTouch);', 'mQsDragged = h;  // PW5: moves when the finger is lifted')
sub(NP, ('    private boolean flingExpandsQs(float vel) {\n', '    private float mQsDragged;\n\n    private boolean flingExpandsQs(float vel) {\n'),
    ('            return getQsExpansionFraction() > 0.5f;\n        } else {\n            return vel > 0;',
     '            return getQsExpansionFraction() > 0.5f ? mQsDragged > -mTouchSlop * 4 : mQsDragged > mTouchSlop * 4;\n        } else {\n            return vel > 0;'))
# quick settings: icons change at once, the detail page opens without its growing circle
sub(UI + 'qs/tileimpl/QSIconViewImpl.java', ('mAnimationEnabled = true;', 'mAnimationEnabled = false;  // PW5: e-ink'),
    ('            if (d instanceof Animatable2) {', '            if (mAnimationEnabled && d instanceof Animatable2) {'))
rsub(UI + 'qs/QSDetailClipper.java', r'        if \(in\) \{\n            mAnimator = ViewAnimationUtils.*?\(long\)\(mAnimator\.getDuration\(\) \* 1\.5\)\);\n',
     '        mAnimator = android.animation.ValueAnimator.ofFloat(0f, 1f).setDuration(0);  // PW5: e-ink\n')
# behind the shade: plain white instead of a dark veil over the app, with black text on it
SC = UI + 'statusbar/phone/ScrimController.java'
sub(SC, ('            mCurrentBehindAlpha = behindFraction * GRADIENT_SCRIM_ALPHA_BUSY;\n            mCurrentInFrontAlpha = 0;\n',
     '            mCurrentBehindAlpha = behindFraction > 0 ? 1f : 0f;  // PW5: e-ink\n            mCurrentBehindTint = Color.WHITE;\n            mCurrentInFrontAlpha = 0;\n'))
sub(UI + 'colorextraction/SysuiColorExtractor.java', ('        return mHasMediaArtwork ? mBackdropColors : mNeutralColorsLock;\n',
    '        mNeutralColorsLock.setSupportsDarkText(true);  // PW5: everything is on white\n        return mNeutralColorsLock;\n'))
sub('frameworks/base/packages/SystemUI/res/layout/qs_panel.xml', ('android:background="#ff000000"', 'android:background="@android:color/transparent"'))
# recents: a plain list in SystemUI itself, so no second launcher is needed for it
# Navigation bar: three more buttons for e-ink, refresh the screen and turn pages (page up and page down keys)
SR = 'frameworks/base/packages/SystemUI/res/'
new[SR + 'values/eink.xml'] = '''<?xml version="1.0" encoding="utf-8"?>
<resources>
    <item type="id" name="eink_refresh" />
    <item type="id" name="eink_prev" />
    <item type="id" name="eink_next" />
    <string name="eink_refresh">Refresh screen</string>
    <string name="eink_prev">Previous page</string>
    <string name="eink_next">Next page</string>
</resources>
'''
new[SR + 'drawable/ic_eink_refresh.xml'] = '''<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="28dp" android:height="28dp" android:viewportWidth="24" android:viewportHeight="24">
    <path android:fillColor="?attr/singleToneColor" android:pathData="M17.65,6.35C16.2,4.9 14.21,4 12,4c-4.42,0 -7.99,3.58 -7.99,8s3.57,8 7.99,8c3.73,0 6.84,-2.55 7.73,-6h-2.08c-0.82,2.33 -3.04,4 -5.65,4 -3.31,0 -6,-2.69 -6,-6s2.69,-6 6,-6c1.66,0 3.14,0.69 4.22,1.78L13,11h7V4l-2.35,2.35z" />
</vector>
'''
new[SR + 'drawable/ic_eink_prev.xml'] = '''<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="28dp" android:height="28dp" android:viewportWidth="24" android:viewportHeight="24">
    <path android:fillColor="?attr/singleToneColor" android:pathData="M15.41,7.41L14,6l-6,6 6,6 1.41,-1.41L10.83,12z" />
</vector>
'''
new[SR + 'drawable/ic_eink_next.xml'] = '''<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="28dp" android:height="28dp" android:viewportWidth="24" android:viewportHeight="24">
    <path android:fillColor="?attr/singleToneColor" android:pathData="M10,6L8.59,7.41 13.17,12l-4.58,4.59L10,18l6,-6z" />
</vector>
'''
new[SR + 'layout/eink_key.xml'] = get(SR + 'layout/custom_key.xml').replace('    android:tint="@android:color/white"\n', '')
sub(UI + 'statusbar/phone/NavigationBarInflaterView.java',
    ('        } else if (button.startsWith(KEY)) {\n', '''        } else if (button.startsWith("eink_")) {
            boolean refresh = button.equals("eink_refresh"), prev = button.equals("eink_prev");
            KeyButtonView key = (KeyButtonView) inflater.inflate(R.layout.eink_key, parent, false);
            key.setId(refresh ? R.id.eink_refresh : prev ? R.id.eink_prev : R.id.eink_next);
            key.setCode(refresh ? android.view.KeyEvent.KEYCODE_REFRESH : prev
                    ? android.view.KeyEvent.KEYCODE_PAGE_UP : android.view.KeyEvent.KEYCODE_PAGE_DOWN);
            key.setContentDescription(mContext.getString(refresh ? R.string.eink_refresh
                    : prev ? R.string.eink_prev : R.string.eink_next));
            key.setImageDrawable(com.android.systemui.statusbar.policy.KeyButtonDrawable.create(mContext,
                    refresh ? R.drawable.ic_eink_refresh : prev ? R.drawable.ic_eink_prev
                    : R.drawable.ic_eink_next, true));
            v = key;
        } else if (button.startsWith(KEY)) {
'''))
sub(UI + 'statusbar/phone/NavigationBarView.java',
    ('        mButtonDispatchers.put(R.id.home, new ButtonDispatcher(R.id.home));\n', '''        mButtonDispatchers.put(R.id.home, new ButtonDispatcher(R.id.home));
        for (int id : new int[] {R.id.eink_refresh, R.id.eink_prev, R.id.eink_next}) {
            mButtonDispatchers.put(id, new ButtonDispatcher(id));
        }
'''))
# the refresh button: the program that copies the screen to the panel sees the file, removes it and redraws everything
PW = 'frameworks/base/services/core/java/com/android/server/policy/PhoneWindowManager.java'
t = get(PW)
k = '            case KeyEvent.KEYCODE_VOLUME_DOWN:\n            case KeyEvent.KEYCODE_VOLUME_UP:\n            case KeyEvent.KEYCODE_VOLUME_MUTE: {\n                if (keyCode'
assert t.count(k) == 1
new[PW] = t.replace(k, '''            case KeyEvent.KEYCODE_REFRESH: {
                result &= ~ACTION_PASS_TO_USER;
                if (!down) {
                    mHandler.post(() -> {
                        try {
                            new java.io.File("/data/system/eink_refresh").createNewFile();
                        } catch (java.io.IOException e) {
                            Slog.w(TAG, "cannot ask for a screen refresh", e);
                        }
                    });
                }
                break;
            }

''' + k)

# The white theme is there from the start: nobody to tell yet, and the lock screen would crash on it
sub(UI + 'statusbar/phone/StatusBar.java',
    ('            mContext.setTheme(themeResId);\n            Dependency.get(ConfigurationController.class).notifyThemeChanged();',
     '            mContext.setTheme(themeResId);\n            if (mStatusBarWindow == null) return;\n            Dependency.get(ConfigurationController.class).notifyThemeChanged();'))
new[UI + 'recents/EinkRecents.java'] = open(HERE + '/java/EinkRecents.java').read()
new[UI + 'recents/EinkRecentsActivity.java'] = open(HERE + '/java/EinkRecentsActivity.java').read()
sub('frameworks/base/packages/SystemUI/proguard.flags', ('-keep class com.android.systemui.recents.OverviewProxyRecentsImpl\n',
    '-keep class com.android.systemui.recents.OverviewProxyRecentsImpl\n-keep class com.android.systemui.recents.EinkRecents { *; }\n'))
sub('frameworks/base/packages/SystemUI/AndroidManifest.xml', ('        <!-- Broadcast receiver that gets the broadcast at boot time and starts\n', '''        <activity android:name=".recents.EinkRecentsActivity"
                  android:exported="false" android:excludeFromRecents="true" android:noHistory="true"
                  android:launchMode="singleInstance" android:taskAffinity="com.android.systemui.recents"
                  android:theme="@android:style/Theme.DeviceDefault.Light.NoActionBar" />

        <!-- Broadcast receiver that gets the broadcast at boot time and starts
'''))

# --- text: darker everywhere, not only in the system's own apps. Dark greys and half transparent text come out
# much stronger; light text on dark grounds only gets less transparent. Edges are drawn fuller as well.
sub('frameworks/base/libs/hwui/hwui/Canvas.cpp', ('void Canvas::drawText(const uint16_t* text, int textSize, int start,', '''// PW5: pale grey text is hard to read on e-ink
static void strengthenText(Paint* paint) {
    const SkColor c = paint->getColor();
    int a = SkColorGetA(c), r = SkColorGetR(c), g = SkColorGetG(c), b = SkColorGetB(c);
    if (a < 0x30 || paint->getShader() || paint->getColorFilter()) return;  // fading out, or special
    a = 255 - (255 - a) * (255 - a) / 255;
    if (r * 77 + g * 150 + b * 29 < 128 * 256) {
        r /= 3;
        g /= 3;
        b /= 3;
    }
    paint->setColor(SkColorSetARGB(a, r, g, b));
}

void Canvas::drawText(const uint16_t* text, int textSize, int start,'''),
    ('    // minikin may modify the original paint\n    Paint paint(origPaint);\n\n    minikin::Layout layout = MinikinUtils::doLayout(&paint, bidiFlags, typeface, text, textSize,\n                                                    start, count, contextStart, contextCount, mt);\n',
     '    // minikin may modify the original paint\n    Paint paint(origPaint);\n    strengthenText(&paint);\n\n    minikin::Layout layout = MinikinUtils::doLayout(&paint, bidiFlags, typeface, text, textSize,\n                                                    start, count, contextStart, contextCount, mt);\n'))
sub('external/skia/src/core/SkScalerContext.cpp', ('    rec->setContrast(SK_GAMMA_CONTRAST);', '    rec->setContrast(0.8f);  // PW5: e-ink'))
# hairline weights vanish on the panel
t = get('frameworks/base/data/fonts/fonts.xml')
for a, b in (('Roboto-ThinItalic', 'Roboto-Italic'), ('Roboto-Thin', 'Roboto-Regular'), ('Roboto-LightItalic', 'Roboto-Italic'),
             ('Roboto-Light', 'Roboto-Regular'), ('RobotoCondensed-LightItalic', 'RobotoCondensed-Italic'), ('RobotoCondensed-Light', 'RobotoCondensed-Regular')):
    assert t.count(a + '.ttf') == 1, a
    t = t.replace(a + '.ttf', b + '.ttf')
new['frameworks/base/data/fonts/fonts.xml'] = t

# --- Settings > Display: fast refresh for the whole screen. The screen bridge looks for the file.
SE = 'packages/apps/Settings/'
new[SE + 'src/com/android/settings/display/EinkFastPreferenceController.java'] = open(HERE + '/java/EinkFastPreferenceController.java').read()
sub(SE + 'res/xml/display_settings.xml', ('    <com.android.settings.display.NightDisplayPreference\n', '''    <SwitchPreference
        android:key="eink_fast"
        android:title="@string/eink_fast_title"
        android:summary="@string/eink_fast_summary"
        settings:controller="com.android.settings.display.EinkFastPreferenceController" />

    <com.android.settings.display.NightDisplayPreference
'''))
sub(SE + 'res/values/strings.xml', ('    <string name="dark_ui_mode">', '''    <string name="eink_fast_title">Fast refresh everywhere</string>
    <string name="eink_fast_summary">Smooth scrolling and animations, but only in black and white. Can leave faint traces on the screen. Video uses it by itself. Needs more than 25% battery.</string>
    <string name="dark_ui_mode">'''))

# --- Video apps get the fast refresh by themselves while they are in front. The list is in Settings.
sub('frameworks/base/services/core/java/com/android/server/wm/ActivityTaskManagerService.java',
    ('    void setResumedActivityUncheckLocked(ActivityRecord r, String reason) {\n', '''    private String mEinkApp;

    /** The program that copies the screen to the panel looks for the file. */
    private void updateEinkFastApp(String app) {
        if (app.equals(mEinkApp)) return;
        mEinkApp = app;
        mH.post(() -> {
            String apps = android.provider.Settings.Global.getString(mContext.getContentResolver(), "eink_fast_apps");
            if (apps == null) apps = "org.schabi.newpipe,org.videolan.vlc,is.xyz.mpv,com.google.android.youtube";
            java.io.File file = new java.io.File("/data/system/eink_fast_app");
            try {
                if (java.util.Arrays.asList(apps.split(",")).contains(app)) file.createNewFile();
                else file.delete();
            } catch (java.io.IOException e) {
                Slog.w(TAG, "cannot switch the fast refresh", e);
            }
        });
    }

    void setResumedActivityUncheckLocked(ActivityRecord r, String reason) {
        updateEinkFastApp(r.packageName);
'''))

# --- Settings for an e-reader: black icons, a line between the rows, the reading options first
new[SE + 'src/com/android/settings/display/EinkReadingFragment.java'] = open(HERE + '/java/EinkReadingFragment.java').read()
D = get(SE + 'res/xml/display_settings.xml')
def pref(key):
    """one entry of the Display page"""
    i = D.index('android:key="%s"' % key)
    i = D.rindex('\n    <', 0, i) + 1
    tag = re.match(r' *<([\w.]+)', D[i:]).group(1)
    short, long = D.find('/>', i), D.find('</%s>' % tag, i)
    return D[i:short + 2] if long < 0 or (short < long and '\n    <' not in D[i + 1:short] and '<intent' not in D[i:short]) else D[i:long + len(tag) + 3]
new[SE + 'res/xml/eink_reading.xml'] = """<?xml version="1.0" encoding="utf-8"?>
<PreferenceScreen
    xmlns:android="http://schemas.android.com/apk/res/android"
    xmlns:settings="http://schemas.android.com/apk/res-auto"
    android:key="eink_reading_screen"
    android:title="@string/eink_reading_title">

""" + pref('eink_fast') + """

    <com.android.settings.display.EinkFastAppsPreference
        android:key="eink_fast_apps"
        android:title="@string/eink_fast_apps_title"
        android:dialogTitle="@string/eink_fast_apps_title" />

""" + '\n\n'.join(pref(k) for k in ('font_size', 'display_settings_screen_zoom', 'auto_rotate', 'brightness', 'screen_timeout')) + '\n</PreferenceScreen>\n'
new[SE + 'src/com/android/settings/display/EinkFastAppsPreference.java'] = open(HERE + '/java/EinkFastAppsPreference.java').read()
new[SE + 'res/drawable/ic_eink_book_white.xml'] = """<vector xmlns:android="http://schemas.android.com/apk/res/android"
    android:width="24dp" android:height="24dp" android:viewportWidth="24" android:viewportHeight="24">
    <path android:fillColor="#ffffff" android:pathData="M18,2H6c-1.1,0 -2,0.9 -2,2v16c0,1.1 0.9,2 2,2h12c1.1,0 2,-0.9 2,-2V4c0,-1.1 -0.9,-2 -2,-2zM6,4h5v8l-2.5,-1.5L6,12V4z" />
</vector>
"""
new[SE + 'res/drawable/ic_homepage_reading.xml'] = orig(SE + 'res/drawable/ic_homepage_display.xml').replace('@drawable/ic_settings_display_white', '@drawable/ic_eink_book_white')
sub(SE + 'res/xml/top_level_settings.xml', ('    <Preference\n        android:key="top_level_network"', """    <Preference
        android:key="top_level_reading"
        android:title="@string/eink_reading_title"
        android:summary="@string/eink_reading_summary"
        android:icon="@drawable/ic_homepage_reading"
        android:order="-130"
        android:fragment="com.android.settings.display.EinkReadingFragment"/>

    <Preference
        android:key="top_level_network\""""))
rsub(SE + 'res/values/colors.xml', r'(?P<a><color name="homepage_network_background">)#2196F3', r'\g<a>#000000')
new[SE + 'res/values/colors.xml'] = re.sub(r'(<color name="homepage_\w+_background">)#\w+', r'\1#000000', get(SE + 'res/values/colors.xml'))
sub(SE + 'src/com/android/settings/SettingsPreferenceFragment.java', ('        super.onActivityCreated(savedInstanceState);\n        setHasOptionsMenu(true);\n', """        super.onActivityCreated(savedInstanceState);
        setHasOptionsMenu(true);
        android.graphics.drawable.GradientDrawable line = new android.graphics.drawable.GradientDrawable();
        line.setColor(0xff000000);
        line.setSize(1, 1);
        androidx.recyclerview.widget.DividerItemDecoration lines =
                new androidx.recyclerview.widget.DividerItemDecoration(getContext(),
                        androidx.recyclerview.widget.DividerItemDecoration.VERTICAL);
        lines.setDrawable(line);
        getListView().addItemDecoration(lines);
"""))

# Android 10 draws the page through the button bar; on E-Ink that is unreadable
new[SE + 'res/values/themes.xml'] = re.sub(r'(<item name="android:navigationBarColor">)(?:@android:color/transparent|#00000000)<', r'\1@android:color/white<', get(SE + 'res/values/themes.xml'))

# --- Settings > About: logo, big model name and four cards; everything of the stock page follows below
sub(SE + 'res/values/strings.xml', ('    <string name="eink_fast_title">', """    <string name="eink_reading_title">Reading and screen</string>
    <string name="eink_reading_summary">Fast refresh, text size, rotation</string>
    <string name="eink_fast_apps_title">Fast refresh in these apps</string>
    <string name="eink_fast_apps_none">No apps</string>
    <string name="eink_about_logo">Androink logo</string>
    <string name="eink_about_version">Androink</string>
    <string name="eink_about_android">Android</string>
    <string name="eink_about_storage">Storage</string>
    <string name="eink_about_memory">Memory</string>
    <string name="eink_about_free"><xliff:g id="free">%1$s</xliff:g> free</string>
    <string name="eink_fast_title">"""))
new[SE + 'res/drawable/eink_card.xml'] = """<shape xmlns:android="http://schemas.android.com/apk/res/android">
    <solid android:color="#ffffff" />
    <stroke android:width="1.4dp" android:color="#000000" />
    <corners android:radius="14dp" />
</shape>
"""
def card(name):
    return """            <LinearLayout
                android:layout_width="0dp"
                android:layout_height="wrap_content"
                android:layout_margin="6dp"
                android:layout_weight="1"
                android:background="@drawable/eink_card"
                android:orientation="vertical"
                android:padding="18dp">
                <TextView
                    android:layout_width="match_parent"
                    android:layout_height="wrap_content"
                    android:text="@string/eink_about_%s"
                    android:textColor="#000000"
                    android:textSize="15sp" />
                <TextView
                    android:id="@+id/eink_%s"
                    android:layout_width="match_parent"
                    android:layout_height="wrap_content"
                    android:layout_marginTop="4dp"
                    android:maxLines="1"
                    android:textColor="#000000"
                    android:textSize="24sp"
                    android:textStyle="bold" />
            </LinearLayout>
""" % (name, name)
def cards(a, b):
    return '        <LinearLayout\n            android:layout_width="match_parent"\n            android:layout_height="wrap_content"\n            android:baselineAligned="false">\n' + card(a) + card(b) + '        </LinearLayout>\n'
new[SE + 'res/layout/eink_about.xml'] = """<?xml version="1.0" encoding="utf-8"?>
<LinearLayout xmlns:android="http://schemas.android.com/apk/res/android"
    android:layout_width="match_parent"
    android:layout_height="wrap_content"
    android:gravity="center_horizontal"
    android:orientation="vertical"
    android:paddingBottom="18dp"
    android:paddingLeft="18dp"
    android:paddingRight="18dp"
    android:paddingTop="20dp">
    <ImageView
        android:layout_width="92dp"
        android:layout_height="129dp"
        android:contentDescription="@string/eink_about_logo"
        android:src="@drawable/eink_logo" />
    <TextView
        android:id="@+id/eink_model"
        android:layout_width="match_parent"
        android:layout_height="wrap_content"
        android:layout_marginBottom="18dp"
        android:layout_marginTop="14dp"
        android:gravity="center"
        android:textColor="#000000"
        android:textSize="38sp"
        android:textStyle="bold" />
""" + cards('version', 'android') + cards('storage', 'memory') + '</LinearLayout>\n'
sub(SE + 'res/xml/my_device_info.xml', ('        android:layout="@layout/settings_entity_header"\n        android:selectable="false"\n        settings:isPreferenceVisible="false"/>', '        android:layout="@layout/eink_about"\n        android:selectable="false"/>'))
mbody(SE + 'src/com/android/settings/deviceinfo/aboutphone/MyDeviceInfoFragment.java', '    private void initHeader() {\n', """        final LayoutPreference header = getPreferenceScreen().findPreference(KEY_MY_DEVICE_INFO_HEADER);
        final Context context = getContext();
        final android.app.ActivityManager.MemoryInfo memory = new android.app.ActivityManager.MemoryInfo();
        context.getSystemService(android.app.ActivityManager.class).getMemoryInfo(memory);
        final long free = new android.os.StatFs(android.os.Environment.getDataDirectory().getPath()).getAvailableBytes();
        setText(header, R.id.eink_model, android.os.Build.MODEL);
        setText(header, R.id.eink_version, android.os.SystemProperties.get("ro.androink.version", "test"));
        setText(header, R.id.eink_android, android.os.Build.VERSION.RELEASE);
        setText(header, R.id.eink_storage, getString(R.string.eink_about_free,
                android.text.format.Formatter.formatShortFileSize(context, free)));
        setText(header, R.id.eink_memory, (memory.totalMem >> 20) + " MB");
    }

    private static void setText(LayoutPreference header, int id, CharSequence text) {
        ((android.widget.TextView) header.findViewById(id)).setText(text);""")
LOGO = SE + 'res/drawable-nodpi/eink_logo.png'
if not os.path.exists(LOGO) or open(LOGO, 'rb').read() != open(HERE + '/art/logo.png', 'rb').read():
    os.makedirs(os.path.dirname(LOGO), exist_ok=True)
    open(LOGO, 'wb').write(open(HERE + '/art/logo.png', 'rb').read())

# --- No module metadata package here. Stock then throws at every question about modules, which closed
#     all pages of Settings that look at apps ("Install unknown apps", app info, permissions).
sub('frameworks/base/services/core/java/com/android/server/pm/ModuleInfoProvider.java', ('    public void systemReady() {\n', '    public void systemReady() {\n        mMetadataLoaded = true;    // PW5: an empty list is a fine answer\n'))

# --- Settings: the Kindle offers no USB, printing or Bluetooth services to Android
UB = SE + 'src/com/android/settings/connecteddevice/usb/UsbBackend.java'
sub(UB, ('        return mUsbManager.getCurrentFunctions();', '        return mUsbManager == null ? 0 : mUsbManager.getCurrentFunctions();'),
    ('        mUsbManager.setCurrentFunctions(functions);', '        if (mUsbManager != null) mUsbManager.setCurrentFunctions(functions);'),
    ('        return mUsbManager.getScreenUnlockedFunctions();', '        return mUsbManager == null ? 0 : mUsbManager.getScreenUnlockedFunctions();'),
    ('        mUsbManager.setScreenUnlockedFunctions(functions);', '        if (mUsbManager != null) mUsbManager.setScreenUnlockedFunctions(functions);'),
    ('        List<UsbPort> ports = mUsbManager.getPorts();', '        if (mUsbManager == null) return;\n        List<UsbPort> ports = mUsbManager.getPorts();'))
sub(SE + 'src/com/android/settings/print/PrintSettingPreferenceController.java',
    ('        mPrintManager.addPrintJobStateChangeListener(this);', '        if (mPrintManager != null) mPrintManager.addPrintJobStateChangeListener(this);'),
    ('        mPrintManager.removePrintJobStateChangeListener(this);', '        if (mPrintManager != null) mPrintManager.removePrintJobStateChangeListener(this);'))
rsub(SE + 'res/values/config.xml', r'(?P<a><bool name="config_show_top_level_connected_devices"[^>]*>)true', r'\g<a>false')
# One option that needs a missing service must not close the whole page: leave that option out
DF = SE + 'src/com/android/settings/dashboard/DashboardFragment.java'
sub(DF, ('                controller -> controller.displayPreference(screen));\n    }\n', """                controller -> {
                    try {
                        controller.displayPreference(screen);
                    } catch (RuntimeException e) {
                        leaveOut(screen, controller, e);
                    }
                });
    }

    private static void leaveOut(PreferenceScreen screen, AbstractPreferenceController controller,
            RuntimeException e) {
        Log.e(TAG, "Not available on this device: " + controller.getClass().getName(), e);
        final String key = controller.getPreferenceKey();
        final Preference preference = TextUtils.isEmpty(key) ? null : screen.findPreference(key);
        if (preference != null) {
            preference.setVisible(false);
        }
    }
"""), ('                controller.updateState(preference);\n', """                try {
                    controller.updateState(preference);
                } catch (RuntimeException e) {
                    leaveOut(screen, controller, e);
                }
"""))
# The main page was laid out below the navigation bar, which hid its last row, "About tablet"
sub(SE + 'src/com/android/settings/homepage/SettingsHomepageActivity.java', ('View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE', 'View.SYSTEM_UI_FLAG_LAYOUT_STABLE'))

# --- SwiftShader draws OpenGL on the CPU. For 32-bit ARM it compiled shaders for a chip without floating point;
#     they did not link, and every app that uses OpenGL crashed (Discord did).
sub('external/swiftshader/src/Reactor/LLVMReactor.cpp',
    ('''#include <unordered_map>
''', '''#if defined(__ANDROID__)
#include <android/log.h>
#endif
#include <cstring>
#include <cmath>
#include <unordered_map>
'''),
    ('''	class ExternalFunctionSymbolResolver
''', '''#if defined(__arm__)
	extern "C"
	{
		#define PW5_DECL(n) void n()
		PW5_DECL(__aeabi_idiv); PW5_DECL(__aeabi_uidiv); PW5_DECL(__aeabi_idivmod); PW5_DECL(__aeabi_uidivmod);
		PW5_DECL(__aeabi_ldivmod); PW5_DECL(__aeabi_uldivmod);
		PW5_DECL(__aeabi_lmul); PW5_DECL(__aeabi_llsl); PW5_DECL(__aeabi_llsr); PW5_DECL(__aeabi_lasr);
		PW5_DECL(__divsi3); PW5_DECL(__udivsi3); PW5_DECL(__modsi3); PW5_DECL(__umodsi3);
		PW5_DECL(__aeabi_f2lz); PW5_DECL(__aeabi_f2ulz); PW5_DECL(__aeabi_l2f); PW5_DECL(__aeabi_ul2f);
		#undef PW5_DECL
	}
	// the ARM versions take the size before the value
	static void pw5_memset(void *p, size_t n, int c) { memset(p, c, n); }
	static void pw5_memclr(void *p, size_t n) { memset(p, 0, n); }
#endif

	class ExternalFunctionSymbolResolver
'''),
    ('''			func_.emplace("truncf", reinterpret_cast<void*>(truncf));
''', '''			func_.emplace("truncf", reinterpret_cast<void*>(truncf));
#if defined(__arm__)
			// PW5: LLVM calls these for operations 32-bit ARM has no instruction for
			#define PW5_SYM(n) func_.emplace(#n, reinterpret_cast<void*>(n))
			PW5_SYM(__aeabi_idiv); PW5_SYM(__aeabi_uidiv); PW5_SYM(__aeabi_idivmod); PW5_SYM(__aeabi_uidivmod);
			PW5_SYM(__aeabi_ldivmod); PW5_SYM(__aeabi_uldivmod);
			PW5_SYM(__aeabi_lmul); PW5_SYM(__aeabi_llsl); PW5_SYM(__aeabi_llsr); PW5_SYM(__aeabi_lasr);
			PW5_SYM(__divsi3); PW5_SYM(__udivsi3); PW5_SYM(__modsi3); PW5_SYM(__umodsi3);
			PW5_SYM(__aeabi_f2lz); PW5_SYM(__aeabi_f2ulz); PW5_SYM(__aeabi_l2f); PW5_SYM(__aeabi_ul2f);
			#undef PW5_SYM
			#define PW5_FN(n, type) func_.emplace(#n, reinterpret_cast<void*>(static_cast<type>(n)))
			typedef float (*F1)(float); typedef float (*F2)(float, float); typedef float (*F3)(float, float, float);
			PW5_FN(ceilf, F1); PW5_FN(roundf, F1); PW5_FN(rintf, F1); PW5_FN(sqrtf, F1);
			PW5_FN(sinf, F1); PW5_FN(cosf, F1); PW5_FN(expf, F1); PW5_FN(exp2f, F1); PW5_FN(logf, F1); PW5_FN(log2f, F1);
			PW5_FN(fmodf, F2); PW5_FN(powf, F2); PW5_FN(fminf, F2); PW5_FN(fmaxf, F2); PW5_FN(fmaf, F3);
			#undef PW5_FN
			func_.emplace("memcpy", reinterpret_cast<void*>(memcpy));
			func_.emplace("memmove", reinterpret_cast<void*>(memmove));
			func_.emplace("memset", reinterpret_cast<void*>(memset));
			func_.emplace("__aeabi_memcpy", reinterpret_cast<void*>(memcpy));
			func_.emplace("__aeabi_memcpy4", reinterpret_cast<void*>(memcpy));
			func_.emplace("__aeabi_memcpy8", reinterpret_cast<void*>(memcpy));
			func_.emplace("__aeabi_memmove", reinterpret_cast<void*>(memmove));
			func_.emplace("__aeabi_memmove4", reinterpret_cast<void*>(memmove));
			func_.emplace("__aeabi_memset", reinterpret_cast<void*>(pw5_memset));
			func_.emplace("__aeabi_memset4", reinterpret_cast<void*>(pw5_memset));
			func_.emplace("__aeabi_memset8", reinterpret_cast<void*>(pw5_memset));
			func_.emplace("__aeabi_memclr", reinterpret_cast<void*>(pw5_memclr));
			func_.emplace("__aeabi_memclr4", reinterpret_cast<void*>(pw5_memclr));
			func_.emplace("__aeabi_memclr8", reinterpret_cast<void*>(pw5_memclr));
#endif
'''),
    ('''			if(!expectAddr)
			{
''', '''			if(!expectAddr)
			{
				std::string why = llvm::toString(expectAddr.takeError());
				#if defined(__ANDROID__)
					__android_log_print(ANDROID_LOG_ERROR, "swiftshader", "cannot compile a shader: %s", why.c_str());
				#endif
'''),
    ('''		// armv7-a requires compiler-rt routines; otherwise, compiled kernel
		// might fail to link.
''', '''		// PW5: setMArch("arm") alone means a chip without floating point, and nothing links then.
		mattrs.push_back("+armv7-a");
		mattrs.push_back("+neon");
		mattrs.push_back("+vfp4");
		mattrs.push_back("+hwdiv");
		mattrs.push_back("+hwdiv-arm");
'''))

# The keyboard was at least 62% as tall as the screen is wide, almost half of the Kindle's screen. Now below a third.
for v, m in (('values', '-61.8%p'), ('values-sw600dp', '-35.0%p')):
    sub('packages/inputmethods/LatinIME/java/res/' + v + '/config.xml',
        ('<fraction name="config_max_keyboard_height">46%p</fraction>', '<fraction name="config_max_keyboard_height">29%p</fraction>'),
        ('<fraction name="config_min_keyboard_height">' + m + '</fraction>', '<fraction name="config_min_keyboard_height">-38%p</fraction>' if v == 'values' else '<fraction name="config_min_keyboard_height">-30%p</fraction>'))
# The lock screen went back to sleep after 10 seconds, too soon for e-ink
sub(UI + 'keyguard/KeyguardViewMediator.java', ('AWAKE_INTERVAL_DEFAULT_MS = 10000;', 'AWAKE_INTERVAL_DEFAULT_MS = 60000;'))

# --- write only what is different, then put back files of an older version of this script
STATE = HERE + '/.patched'
old = set(open(STATE).read().split()) if os.path.exists(STATE) else set()
def write(p, t):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if not os.path.exists(p) or open(p).read() != t:
        open(p, 'w').write(t)
for p in old - set(new):
    try: write(p, orig(p))
    except subprocess.CalledProcessError: os.remove(p)
open(STATE, 'w').write('\n'.join(sorted(old | set(new))))
for p, t in new.items(): write(p, t)
open(STATE, 'w').write('\n'.join(sorted(new)))
print('patched %d files' % len(new))
