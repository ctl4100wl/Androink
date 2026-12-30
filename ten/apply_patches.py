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
    its.it_value.tv_nsec = its.it_interval.tv_nsec = 500 * 1000 * 1000;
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
