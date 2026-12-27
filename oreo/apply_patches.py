#!/usr/bin/env python3
"""PW5 changes to AOSP 8.1. Run once on a clean tree (repo forall -c git checkout . resets it)."""
import re, os, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
os.chdir(HERE + '/src')
# start clean every time: these projects carry only the changes made here
for d in ('external/selinux', 'frameworks/base', 'frameworks/native', 'frameworks/opt/net/wifi', 'art', 'system/core', 'system/hwservicemanager', 'system/libhwbinder', 'packages/services/Car', 'packages/apps/Launcher3'):
    subprocess.check_call(['git', '-C', d, 'checkout', '-q', '.'])
    subprocess.check_call(['git', '-C', d, 'clean', '-fdq'])
subprocess.check_call(['git', '-C', 'frameworks/native', 'apply', HERE + '/patches/surfaceflinger-gles1.patch'])
def sub(p, *prs):
    t = open(p).read()
    for a, b in prs:
        assert t.count(a) == 1, (p, a, t.count(a))
        t = t.replace(a, b)
    open(p, 'w').write(t)
def rsub(p, pat, rep, n=1, flags=re.S | re.M):
    t = open(p).read()
    t, k = re.subn(pat, lambda m: rep, t, flags=flags)
    assert k == n, (p, pat, k)
    open(p, 'w').write(t)

# --- SELinux: the Kindle has no Android policy. Report "disabled", accept everything.
L = 'external/selinux/libselinux/src/'
sub(L + 'enabled.c', ('	return (selinux_mnt ? 1 : 0);', '	return 0;	/* PW5: no Android policy in this kernel */'))
sub(L + 'checkAccess.c', ('	int rc;\n	security_id_t scon_id;', '	if (is_selinux_enabled() != 1)\n		return 0;\n	int rc;\n	security_id_t scon_id;'))
rsub(L + 'procattr.c', r'static int getprocattrcon_raw\(char \*\* context,\n\s*pid_t pid, const char \*attr\)\n\{\n',
'''static int getprocattrcon_raw(char ** context,
			      pid_t pid, const char *attr)
{
	if (is_selinux_enabled() != 1) {
		/* "current" and "prev" always have a value, the others are unset */
		*context = (attr[0] == 'c' || attr[0] == 'p') ? strdup("u:r:su:s0") : NULL;
		return 0;
	}
''')
rsub(L + 'procattr.c', r'static int setprocattrcon_raw\(const char \* context,\n\s*pid_t pid, const char \*attr\)\n\{\n',
'''static int setprocattrcon_raw(const char * context,
			      pid_t pid, const char *attr)
{
	if (is_selinux_enabled() != 1)
		return 0;
''')
for f, fn in (('setfilecon.c', 'setfilecon'), ('lsetfilecon.c', 'lsetfilecon'), ('fsetfilecon.c', 'fsetfilecon')):
    rsub(L + f, r'^(int %s_raw\([^)]*\)\n\{\n)' % fn, re.search(r'^(int %s_raw\([^)]*\)\n\{\n)' % fn, open(L + f).read(), re.M).group(1) + '	if (is_selinux_enabled() != 1)\n		return 0;\n')

# files carry no labels either; installd compares them and stops if there is none
for f in ('getfilecon', 'lgetfilecon', 'fgetfilecon'):
    pat = r'^(int %s_raw\([^)]*\)\n\{\n)' % f
    rsub(L + f + '.c', pat, re.search(pat, open(L + f + '.c').read(), re.M).group(1) +
         '	if (is_selinux_enabled() != 1) {\n		*context = strdup("u:object_r:system_file:s0");\n		return *context ? (int)strlen(*context) + 1 : -1;\n	}\n')

# --- hwbinder: do not ask the kernel for the caller's SELinux label. With SELinux off it answers
#     every call to the manager with an error, and nothing here looks at labels anyway.
sub('system/hwservicemanager/service.cpp', ('setRequestingSid(manager, true);', 'setRequestingSid(manager, false);'),
    ('.flags = FLAT_BINDER_FLAG_TXN_SECURITY_CTX,', '.flags = 0,'))
sub('system/libhwbinder/ProcessState.cpp', ('.flags = FLAT_BINDER_FLAG_TXN_SECURITY_CTX,', '.flags = 0,'))
sub('system/hwservicemanager/ServiceManager.cpp', ('if (sid == nullptr) {', 'if (sid == nullptr) {\n        return { true, "", pid };'))

# --- logd: started as root here, so it also needs the right to change its user
sub('system/core/logd/main.cpp',
    ('cap_value_t cap_value[] = { CAP_SETGID,  // must be first for below\n', 'cap_value_t cap_value[] = { CAP_SETGID, CAP_SETUID,  // must be first for below\n'),
    ('CAP_PERMITTED, 1, cap_value, CAP_CLEAR', 'CAP_PERMITTED, 2, cap_value, CAP_CLEAR'),
    ('CAP_EFFECTIVE, 1, cap_value, CAP_CLEAR', 'CAP_EFFECTIVE, 2, cap_value, CAP_CLEAR'))

# --- zygote: no seccomp filter (needs getenforce, and the Kindle kernel is not Google's)
sub('frameworks/base/core/jni/android_os_seccomp.cpp', ('    if (security_getenforce() == 0) {', '    if (is_selinux_enabled() != 1 || security_getenforce() == 0) {'))

# --- zygote: its private mount namespace was already made by pw5-unshare, see there
sub('frameworks/base/core/jni/com_android_internal_os_Zygote.cpp',
    ('    if (unshare(CLONE_NEWNS) == -1) {\n        RuntimeAbort(env, __LINE__, "Failed to unshare()");',
     '    if (getenv("PW5_MOUNT_NS") != nullptr) {\n        unsetenv("PW5_MOUNT_NS");\n    } else if (unshare(CLONE_NEWNS) == -1) {\n        RuntimeAbort(env, __LINE__, "Failed to unshare()");'))

# --- ART: use the boot image where it is instead of copying ~30 MB of it to /data
sub('art/runtime/globals.h', ('kDefaultMustRelocate = true;', 'kDefaultMustRelocate = false;'))

# --- dex2oat on the PC: Linux 6.7+ moves big file mappings to a 2 MB boundary although the wanted
#     address is free, and then no app can be compiled against the boot image. Ask again, firmly.
sub('art/runtime/mem_map.cc', ('  actual = mmap(addr, length, prot, flags, fd, offset);\n#endif\n  return actual;', '''  actual = mmap(addr, length, prot, flags, fd, offset);
#if !defined(__ANDROID__)
  if (addr != nullptr && actual != MAP_FAILED && actual != addr && (flags & MAP_FIXED) == 0) {
    constexpr int kMapFixedNoReplace = 0x100000;
    void* exact = mmap(addr, length, prot, flags | kMapFixedNoReplace, fd, offset);
    if (exact == addr) {
      munmap(actual, length);
      actual = exact;
    } else if (exact != MAP_FAILED) {
      munmap(exact, length);
    }
  }
#endif
#endif
  return actual;'''))

# --- GL: the screen uses the light GLES 1 renderer, apps that open EGL get SwiftShader (GLES 3)
G = 'frameworks/native/opengl/libs/EGL/Loader.cpp'
rsub(G, r'static void setEmulatorGlesValue\(void\) \{.*?^\}\n', '''// PW5: there is no GPU. qemu.gles stays 0 (set by pw5-prop-init), so ordinary windows are drawn by
// Skia. Only an app that opens EGL itself comes here with an app uid, and it gets SwiftShader.
static bool useSwiftShader() {
    const bool isApp = (getuid() % 100000) >= 10000;
    char prop[PROPERTY_VALUE_MAX];
    property_get("persist.sys.pw5.swiftshader", prop, "1");
    return isApp && atoi(prop) != 0;
}
''')
sub(G, ('    setEmulatorGlesValue();\n', ''))
rsub(G, r'^static void\* load_system_driver\(const char\* kind\) \{\n', '''static void* load_system_driver(const char* kind) {
    std::string pw5Path;
    if (useSwiftShader()) {
        if (!strcmp(kind, "GLES")) return nullptr;  // three separate libraries
        pw5Path = std::string("/system/vendor/lib/egl/lib") + kind + "_swiftshader.so";
    } else {
        if (strcmp(kind, "GLES")) return nullptr;
        pw5Path = "/system/lib/egl/libGLES_android.so";
    }
    void* pw5Dso = dlopen(pw5Path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (pw5Dso) {
        ALOGD("loaded %s", pw5Path.c_str());
        return pw5Dso;
    }
    ALOGE("load_driver(%s): %s", pw5Path.c_str(), dlerror());
''')
# Whole-window GL for one app: create /data/misc/pw5-gpu/<package>
sub('frameworks/base/core/java/android/view/ThreadedRenderer.java', ('''        if (SystemProperties.getInt("ro.kernel.qemu", 0) == 0) {''', '''        final String pw5Pkg = android.app.ActivityThread.currentPackageName();
        if (pw5Pkg != null && android.os.Process.myUid() % 100000 >= 10000
                && new File("/data/misc/pw5-gpu/" + pw5Pkg).exists()) {
            sSupportsOpenGL = true;
            return true;
        }
        if (SystemProperties.getInt("ro.kernel.qemu", 0) == 0) {'''))

# --- netd is never run: a local object answers for it
N = 'frameworks/base/services/net/java/android/net/util/NetdService.java'
if not os.path.exists(N):
    N = [os.path.join(r, 'NetdService.java') for r, _, f in os.walk('frameworks/base/services') if 'NetdService.java' in f][0]
sub(N, ('''        final INetd netdInstance = INetd.Stub.asInterface(
                ServiceManager.getService(NETD_SERVICE_NAME));''', '''        final INetd netdInstance = PW5_NETD;'''),
 ('    private static final long BASE_TIMEOUT_MS = 100;', '''    // PW5: networking belongs to the Kindle. Every request succeeds and changes nothing.
    private static final INetd PW5_NETD = (INetd) java.lang.reflect.Proxy.newProxyInstance(
            NetdService.class.getClassLoader(), new Class<?>[] { INetd.class },
            (proxy, method, args) -> {
                final Class<?> r = method.getReturnType();
                if (method.getDeclaringClass() == Object.class) {
                    switch (method.getName()) {
                        case "equals": return proxy == args[0];
                        case "hashCode": return System.identityHashCode(proxy);
                        default: return "PW5 netd stand-in";
                    }
                }
                if (r == boolean.class) return true;
                if (r == int.class) return 0;
                if (r == long.class) return 0L;
                return null;
            });
    private static final long BASE_TIMEOUT_MS = 100;'''))

S = 'frameworks/base/services/core/java/com/android/server/'
# --- battery: healthd is not run. Read the Kindle's gauge directly; /sys is read-only here.
sub(S + 'BatteryService.java', ('''        try {
            batteryPropertiesRegistrar.registerListener(new BatteryListener());
        } catch (RemoteException e) {
            // Should never happen.
        }
''', '''        if (batteryPropertiesRegistrar != null) {
            try {
                batteryPropertiesRegistrar.registerListener(new BatteryListener());
            } catch (RemoteException e) {
                // Should never happen.
            }
        } else {
            update(readKindleBattery());
            mHandler.postDelayed(new Runnable() {
                @Override
                public void run() {
                    update(readKindleBattery());
                    mHandler.postDelayed(this, 30 * 1000);
                }
            }, 30 * 1000);
        }
'''), ('    private void update(BatteryProperties props) {', '''    private static String readSys(java.io.File dir, String name) {
        try {
            return FileUtils.readTextFile(new java.io.File(dir, name), 64, null).trim();
        } catch (IOException e) {
            return "";
        }
    }

    private static int readSysInt(java.io.File dir, String name, int def) {
        try {
            return Integer.parseInt(readSys(dir, name));
        } catch (NumberFormatException e) {
            return def;
        }
    }

    /** Never reports a level that would make Android ask for a shutdown. */
    private static BatteryProperties readKindleBattery() {
        final BatteryProperties p = new BatteryProperties();
        p.batteryPresent = true;
        p.batteryLevel = -1;
        p.batteryHealth = BatteryManager.BATTERY_HEALTH_GOOD;
        p.batteryStatus = BatteryManager.BATTERY_STATUS_UNKNOWN;
        p.batteryTechnology = "Li-ion";
        p.batteryVoltage = 3900;
        p.batteryTemperature = 250;
        boolean plugged = false;
        final java.io.File[] supplies = new java.io.File("/sys/class/power_supply").listFiles();
        if (supplies != null) {
            for (java.io.File d : supplies) {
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
        return p;
    }

    private void update(BatteryProperties props) {'''))
# apps ask healthd's "batteryproperties" service, and BatteryManager is null without it
sub(S + 'BatteryService.java', ("""            update(readKindleBattery());
            mHandler.postDelayed(new Runnable() {""", """            publishBinderService("batteryproperties", new IBatteryPropertiesRegistrar.Stub() {
                @Override
                public void registerListener(IBatteryPropertiesListener listener) {}

                @Override
                public void unregisterListener(IBatteryPropertiesListener listener) {}

                @Override
                public int getProperty(int id, android.os.BatteryProperty prop) {
                    final BatteryProperties p = readKindleBattery();
                    // BatteryProperty has no setter, only healthd ever filled one in
                    final android.os.Parcel value = android.os.Parcel.obtain();
                    try {
                        if (id == BatteryManager.BATTERY_PROPERTY_CAPACITY) {
                            value.writeLong(p.batteryLevel);
                        } else if (id == BatteryManager.BATTERY_PROPERTY_STATUS) {
                            value.writeLong(p.batteryStatus);
                        } else {
                            return -1;
                        }
                        value.setDataPosition(0);
                        prop.readFromParcel(value);
                        return 0;
                    } finally {
                        value.recycle();
                    }
                }

                @Override
                public void scheduleUpdate() {}
            });
            update(readKindleBattery());
            mHandler.postDelayed(new Runnable() {"""))
t = open(S + 'BatteryService.java').read()
for i in ('android.os.FileUtils', 'java.io.IOException'):
    if 'import %s;' % i not in t:
        t = t.replace('import android.os.BatteryManager;', 'import android.os.BatteryManager;\nimport %s;' % i, 1)
open(S + 'BatteryService.java', 'w').write(t)

# --- alarms without /dev/alarm: stock mixes two clocks, lets one alarm cancel the other, and does
#     not schedule the next one after firing
A = S + 'AlarmManagerService.java'
sub(A, ('''            Message msg = Message.obtain();
            msg.what = ALARM_EVENT;
            
            mHandler.removeMessages(ALARM_EVENT);
            mHandler.sendMessageAtTime(msg, when);
''', '''            // Each type keeps its own message. "when" counts time asleep, the handler does not.
            final Integer key = type;
            mHandler.removeMessages(ALARM_EVENT, key);
            mHandler.sendMessageDelayed(mHandler.obtainMessage(ALARM_EVENT, key),
                    Math.max(0, when - SystemClock.elapsedRealtime()));
'''))
rsub(A, r'                case ALARM_EVENT: \{\n.*?                    break;\n                \}\n', '''                case ALARM_EVENT: {
                    // PW5: the same steps as AlarmThread, which only runs with /dev/alarm
                    final ArrayList<Alarm> triggerList = new ArrayList<Alarm>();
                    synchronized (mLock) {
                        final long nowRTC = System.currentTimeMillis();
                        final long nowELAPSED = SystemClock.elapsedRealtime();
                        triggerAlarmsLocked(triggerList, nowELAPSED, nowRTC);
                        // this one has fired: the same time may be asked for again
                        mNextWakeup = 0;
                        mNextNonWakeup = 0;
                        rescheduleKernelAlarmsLocked();
                        updateNextAlarmClockLocked();
                        deliverAlarmsLocked(triggerList, nowELAPSED);
                    }
                    break;
                }
''')
# "removeMessages(what, obj)" compares references: small Integers are cached, so 0..3 are the same

# --- Wi-Fi belongs to the Kindle
W = 'frameworks/opt/net/wifi/service/java/com/android/server/wifi/'
def mbody(p, sig, body):
    """replace the body of a method, found by its first line"""
    t = open(p).read()
    assert t.count(sig) == 1, (p, sig, t.count(sig))
    i = t.index('{\n', t.index(sig)) + 2
    j = t.index('\n    }\n', i)
    open(p, 'w').write(t[:i] + body + t[j:])
I = W + 'WifiServiceImpl.java'
mbody(I, 'public synchronized boolean setWifiEnabled(String packageName, boolean enable)', '''        enforceChangePermission();
        // PW5: the switch changes nothing and springs back
        Pw5Wifi.update();
        return true;''')
mbody(I, 'public int getWifiEnabledState()', '        enforceAccessPermission();\n        return WifiManager.WIFI_STATE_ENABLED;')
mbody(I, 'public ParceledListSlice<WifiConfiguration> getConfiguredNetworks()', '        enforceAccessPermission();\n        return new ParceledListSlice<WifiConfiguration>(Pw5Wifi.configs());')
mbody(I, 'public WifiInfo getConnectionInfo(String callingPackage)', '        enforceAccessPermission();\n        return Pw5Wifi.info();')
mbody(I, 'public List<ScanResult> getScanResults(String callingPackage)', '        enforceAccessPermission();\n        return Pw5Wifi.scan();')
sub(I, ('        mWifiController.start();\n', '        // PW5: WifiController only ever has a state that ignores everything\n        mWifiController.start();\n        Pw5Wifi.start(mContext);\n'))
sub(I, ('        // If we are already disabled (could be due to airplane mode), avoid changing persist\n        // state here\n        if (wifiEnabled) {', '        if (false) {'))
sub(W + 'WifiController.java',
    ('        if (isScanningAlwaysAvailable) {\n            setInitialState(mStaDisabledWithScanState);\n        } else {\n            setInitialState(mApStaDisabledState);\n        }\n',
     '        // PW5: nothing may switch Wi-Fi or a hotspot on or off\n        State ignoreAll = new State() {\n            @Override public boolean processMessage(Message msg) { return HANDLED; }\n            @Override public String getName() { return "KindleWifi"; }\n        };\n        addState(ignoreAll);\n        setInitialState(ignoreAll);\n'))
M = W + 'WifiStateMachine.java'
for sig in ('public void setSupplicantRunning(boolean enable)', 'public void setHostApRunning(SoftApModeConfiguration wifiConfig, boolean enable)'):
    mbody(M, sig, '        // PW5: Wi-Fi belongs to the Kindle')
open(W + 'Pw5Wifi.java', 'w').write(open(os.path.dirname(os.path.abspath(__file__)) + '/java/Pw5Wifi.java').read())

# without bandwidth control it returned early and boot then waited 30 s for a signal that never came
sub('frameworks/base/services/core/java/com/android/server/net/NetworkPolicyManagerService.java',
    ('unable to enforce policy");\n                return;', 'unable to enforce policy");\n                initCompleteSignal.countDown();\n                return;'))

# --- the Kindle's connection, shown to Android as Wi-Fi
open(S + 'Pw5Network.java', 'w').write(open(os.path.dirname(os.path.abspath(__file__)) + '/java/Pw5Network.java').read())
Y = S + 'ConnectivityService.java'
sub(Y, ('        mPermissionMonitor.startMonitoring();\n', '        mPermissionMonitor.startMonitoring();\n        Pw5Network.start(mContext);\n'))

# --- Google forgot to start the refresh timer in the HWC1 SurfaceFlinger: 1 frame per second
sub('frameworks/native/services/surfaceflinger/SurfaceFlinger_hwc1.cpp',
    ('    property_get("ro.bq.gpu_to_cpu_unsupported", value, "0");',
     '    mPrimaryDispSync.init(hasSyncFramework, dispSyncPresentTimeOffset);\n\n'
     '    property_get("ro.bq.gpu_to_cpu_unsupported", value, "0");'))
# screenshots: draw the same way up as the screen, flip while reading
sub('frameworks/native/services/surfaceflinger/SurfaceFlinger_hwc1.cpp',
    ('''        renderScreenImplLocked(hw, sourceCrop, reqWidth, reqHeight, minLayerZ, maxLayerZ,
                true, useIdentityTransform, rotation);
        getRenderEngine().flush();
''', '''        // Same way up as the screen: libagl draws opaque layers wrong when they are y-swapped.
        // The rows are put in order below instead.
        renderScreenImplLocked(hw, sourceCrop, reqWidth, reqHeight, minLayerZ, maxLayerZ,
                false, useIdentityTransform, rotation);
        getRenderEngine().flush();
'''),
    ('''                getRenderEngine().readPixels(0, y, reqWidth, 1,
''', '''                getRenderEngine().readPixels(0, reqHeight - 1 - y, reqWidth, 1,
'''))
# stock warms up EGL for every activity: here that would load SwiftShader into every app
sub('frameworks/base/core/java/android/app/ActivityThread.java', ('''        if (!ThreadedRenderer.sRendererDisabled) {
            GraphicsEnvironment.earlyInitEGL();''', '''        if (!ThreadedRenderer.sRendererDisabled && ThreadedRenderer.isAvailable()) {
            GraphicsEnvironment.earlyInitEGL();'''))
# screenshots: the engine's config is alpha-only (the screen does not care), so ask for RGBA here
sub('frameworks/native/services/surfaceflinger/SurfaceFlinger_hwc1.cpp', ('''    EGLSurface surface = eglCreatePbufferSurface(mEGLDisplay,
            mRenderEngine->getEGLConfig(), attribs);
''', '''    const EGLint configAttribs[] = {
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    EGLConfig config = 0;
    EGLint numConfigs = 0;
    if (!eglChooseConfig(mEGLDisplay, configAttribs, &config, 1, &numConfigs) || numConfigs < 1) {
        ALOGE("captureScreen: no RGBA config: %#x", eglGetError());
        return INVALID_OPERATION;
    }
    EGLSurface surface = eglCreatePbufferSurface(mEGLDisplay, config, attribs);
'''))
# windows at their own size: a straight copy instead of two textured triangles. Faster and exact.
G10 = 'frameworks/native/services/surfaceflinger/RenderEngine/GLES10RenderEngine'
sub(G10 + '.h', ('''    GLint mMaxTextureSize;
''', '''    GLint mMaxTextureSize;
    bool mPlainProjection = false; // window coordinates are pixels, bottom row first
    Texture mTexture;              // what setupLayerTexturing was last called with
    bool mTextured = false;        // mTexture is in use (this GL has no glIsEnabled)

    bool drawMeshOneToOne(const Mesh& mesh);
'''), ('#include "RenderEngine.h"\n', '#include "RenderEngine.h"\n#include "Texture.h"\n'))
sub(G10 + '.cpp', ('''    glViewport(0, 0, vpw, vph);
''', '''    mPlainProjection = !yswap && rotation == Transform::ROT_0 && hwh == vph &&
            sourceCrop == Rect(vpw, vph);
    glViewport(0, 0, vpw, vph);
'''), ('''    GLuint target = texture.getTextureTarget();
''', '''    mTexture = texture;
    mTextured = true;
    GLuint target = texture.getTextureTarget();
'''), ('''void GLES10RenderEngine::drawMesh(const Mesh& mesh) {
''', '''bool GLES10RenderEngine::drawMeshOneToOne(const Mesh& mesh) {
    if (!mPlainProjection || !mesh.getTexCoordsSize() || mesh.getVertexCount() != 4 ||
            mesh.getPrimitive() != Mesh::TRIANGLE_FAN || !mTextured) {
        return false;
    }
    const size_t stride = mesh.getStride();
    const float* pos = mesh.getPositions();
    const float* tex = mesh.getTexCoords();
    float x[4], y[4], u[4], v[4]; // u, v: texels, top row first
    for (int i = 0; i < 4; i++) {
        x[i] = pos[i * stride];
        y[i] = pos[i * stride + 1];
        const vec4 t(mTexture.getMatrix() * vec4(tex[i * stride], tex[i * stride + 1], 0, 1));
        u[i] = t.x * mTexture.getWidth();
        v[i] = t.y * mTexture.getHeight();
    }
    // one opposite pair of corners decides; the others must complete the rectangle
    const auto near = [](float a, float b) { return fabsf(a - b) < 0.02f; };
    int lb = -1; // left bottom corner on screen
    for (int i = 0; i < 4; i++) {
        if (x[i] <= x[(i + 2) % 4] && y[i] <= y[(i + 2) % 4]) lb = i;
    }
    if (lb < 0) return false;
    const int rt = (lb + 2) % 4;
    for (int i : { (lb + 1) % 4, (lb + 3) % 4 }) {
        const bool left = near(x[i], x[lb]);
        if (!near(x[i], left ? x[lb] : x[rt]) || !near(y[i], left ? y[rt] : y[lb]) ||
                !near(u[i], left ? u[lb] : u[rt]) || !near(v[i], left ? v[rt] : v[lb])) {
            return false;
        }
    }
    const float w = x[rt] - x[lb], h = y[rt] - y[lb];
    if (w < 1 || h < 1 || !near(u[rt] - u[lb], w) || !near(v[lb] - v[rt], h)) return false;
    for (float f : { x[lb], y[lb], w, h, u[lb], v[lb] }) {
        if (!near(f, roundf(f))) return false;
    }
    // a negative height means the image has its top row first
    const GLint crop[4] = { GLint(roundf(u[lb])), GLint(roundf(v[lb])),
            GLint(roundf(w)), -GLint(roundf(h)) };
    glTexParameteriv(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_CROP_RECT_OES, crop);
    glDrawTexiOES(GLint(roundf(x[lb])), GLint(roundf(y[lb])), 0, crop[2], -crop[3]);
    return true;
}

void GLES10RenderEngine::drawMesh(const Mesh& mesh) {
    if (drawMeshOneToOne(mesh)) return;
'''), ('#include <GLES/glext.h>\n', '#include <GLES/glext.h>\n#include <math.h>\n'),
    *((f, f + '    mTextured = false;\n') for f in (
        'void GLES10RenderEngine::setupDimLayerBlending(int alpha) {\n',
        'void GLES10RenderEngine::setupLayerBlackedOut() {\n',
        'void GLES10RenderEngine::disableTexturing() {\n',
        'void GLES10RenderEngine::setupFillWithColor(float r, float g, float b, float a) {\n',
    )))
# --- Launcher3 Go: a home screen for this device, and no springs or gradients (16 greys, slow panel)
L3 = 'packages/apps/Launcher3/go/'
sub(L3 + 'src_flags/com/android/launcher3/config/FeatureFlags.java', ('LAUNCHER3_SPRING_ICONS = false;\n', """LAUNCHER3_SPRING_ICONS = false;
    public static final boolean LAUNCHER3_PHYSICS = false;
    public static final boolean LAUNCHER3_GRADIENT_ALL_APPS = false;
    public static boolean LAUNCHER3_NEW_FOLDER_ANIMATION = false;
    // there is no search app
    public static final boolean QSB_ON_FIRST_SCREEN = false;
"""))
sub('packages/apps/Launcher3/src/com/android/launcher3/provider/ImportDataTask.java',
    ('boolean createEmptyRowOnFirstScreen;', 'boolean createEmptyRowOnFirstScreen = false;'))
sub(L3 + 'res/xml/device_profiles.xml', ('default_workspace_4x4', 'default_workspace_pw5'),
    ('numRows="4"', 'numRows="5"'), ('numColumns="4"', 'numColumns="5"'))
sub('packages/apps/Launcher3/src/com/android/launcher3/Hotseat.java', ('''        if (FeatureFlags.LAUNCHER3_GRADIENT_ALL_APPS) {
            // not hotseat visible''',
    '''        if (true) { // PW5: no strip behind the dock
            // not hotseat visible'''))
def fav(where, app, cls):
    return '    <favorite %s launcher:packageName="%s" launcher:className="%s" />\n' % (
        ' '.join('launcher:%s="%s"' % kv for kv in where), app, cls)
dock = (('org.chromium.webview_shell', 'org.chromium.webview_shell.WebViewBrowserActivity'),
        ('com.android.documentsui', 'com.android.documentsui.LauncherActivity'),
        ('com.android.settings', 'com.android.settings.Settings'))
home = (('com.android.deskclock', 'com.android.deskclock.DeskClock'),
        ('com.android.calculator2', 'com.android.calculator2.Calculator'),
        ('com.android.music', 'com.android.music.MusicBrowserActivity'),
        ('com.android.gallery3d', 'com.android.gallery3d.app.GalleryActivity'),
        ('com.pw5.exit', 'com.pw5.exit.ExitActivity'))
open(L3 + 'res/xml/default_workspace_pw5.xml', 'w').write(
    '<?xml version="1.0" encoding="utf-8"?>\n'
    '<favorites xmlns:launcher="http://schemas.android.com/apk/res-auto/com.android.launcher3">\n'
    + ''.join(fav((('container', -101), ('screen', i + 1), ('x', i + 1), ('y', 0)), *a) for i, a in enumerate(dock))
    + ''.join(fav((('screen', 0), ('x', i), ('y', -1)), *a) for i, a in enumerate(home))
    + '</favorites>\n')
# --- lmkd: RAM is there to be used. Kill only when RAM and zram are both nearly full.
#     The Kindle has no memory cgroup set up for this, so look at /proc/meminfo twice a second.
K = 'system/core/lmkd/lmkd.c'
sub(K, ('        if (ret)\n            ALOGE("Kernel does not support memory pressure events or in-kernel low memory killer");',
        '        if (ret)\n            return init_poll();'),
 ('static int init(void) {', """static int read_meminfo_mb(long *avail, long *swap_free, long *swap_total) {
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

static void poll_event(uint32_t events __unused) {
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
        /* cached apps first, then anything but the foreground */
        if (find_and_kill_process(false) != 0 || find_and_kill_process(true) != 0)
            wait_ticks = 2;
    } else if (avail < 20 || (swap_low && avail < 48)) {
        if (find_and_kill_process(false) != 0)
            wait_ticks = 2;
    }
}

static int init_poll(void) {
    struct itimerspec its;
    struct epoll_event epev;

    memset(&its, 0, sizeof(its));
    its.it_value.tv_nsec = its.it_interval.tv_nsec = 500 * 1000 * 1000;
    poll_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (poll_fd < 0 || timerfd_settime(poll_fd, 0, &its, NULL) < 0)
        return -1;
    epev.events = EPOLLIN;
    epev.data.ptr = (void *)poll_event;
    if (epoll_ctl(epollfd, EPOLL_CTL_ADD, poll_fd, &epev) < 0)
        return -1;
    maxevents++;
    ALOGI("watching /proc/meminfo");
    return 0;
}

static int init(void) {"""),
 ('#define CRITICAL_INDEX 1\n', '#define CRITICAL_INDEX 1\n\nstatic int poll_fd = -1;\n'),
 ('#include <sys/types.h>\n', '#include <sys/timerfd.h>\n#include <sys/types.h>\n'),
 # the lists must exist before the early return above
 ('    for (i = 0; i <= ADJTOSLOT(OOM_SCORE_ADJ_MAX); i++) {\n        procadjslot_list[i].next = &procadjslot_list[i];\n        procadjslot_list[i].prev = &procadjslot_list[i];\n    }\n\n', ''),
 ('    has_inkernel_module = !access(', '    for (i = 0; i <= ADJTOSLOT(OOM_SCORE_ADJ_MAX); i++) {\n        procadjslot_list[i].next = &procadjslot_list[i];\n        procadjslot_list[i].prev = &procadjslot_list[i];\n    }\n\n' + '    has_inkernel_module = !access('))
# --- Recents: draw the title bar for the opening transition in software. The original starts OpenGL
#     (SwiftShader) in SystemUI for this one picture and froze it for 10 seconds.
sub('frameworks/base/packages/SystemUI/src/com/android/systemui/recents/views/RecentsTransitionHelper.java',
    ('''        RenderNode node = RenderNode.create("RecentsTransition", null);
        node.setLeftTopRightBottom(0, 0, bufferWidth, bufferHeight);
        node.setClipToBounds(false);
        DisplayListCanvas c = node.start(bufferWidth, bufferHeight);
        c.scale(scale, scale);
''',
     '''        GraphicBuffer buffer = GraphicBuffer.create(bufferWidth, bufferHeight,
                PixelFormat.RGBA_8888,
                GraphicBuffer.USAGE_SW_WRITE_OFTEN | GraphicBuffer.USAGE_HW_TEXTURE);
        Canvas c = buffer != null ? buffer.lockCanvas() : null;
        if (c == null) {
            return null;
        }
        c.drawColor(0, PorterDuff.Mode.CLEAR);
        c.scale(scale, scale);
'''),
    ('''        node.end(c);
        Bitmap hwBitmap = ThreadedRenderer.createHardwareBitmap(node, bufferWidth, bufferHeight);
        return hwBitmap.createGraphicBufferHandle();
''',
     '''        buffer.unlockCanvasAndPost(c);
        return buffer;
'''),
    ('''import android.graphics.GraphicBuffer;
''',
     '''import android.graphics.Canvas;
import android.graphics.GraphicBuffer;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
'''))
# --- white wallpaper (clean on e-ink), so the launcher needs dark labels
sub('packages/apps/Launcher3/src/com/android/launcher3/dynamicui/WallpaperColorInfo.java',
    ('        mSupportsDarkText = wallpaperColors != null\n                ? (wallpaperColors.getColorHints()\n                    & WallpaperColorsCompat.HINT_SUPPORTS_DARK_TEXT) > 0 : false;',
     '        // Android reports no colors for the built-in wallpaper, which is plain white here\n        mSupportsDarkText = wallpaperColors == null\n                || (wallpaperColors.getColorHints()\n                    & WallpaperColorsCompat.HINT_SUPPORTS_DARK_TEXT) > 0;'))

# --- The allocator service frees its own handle as soon as SurfaceFlinger has a copy. gralloc then took
# page 0 for free and gave it out twice, so frames were composed in the page on screen.
sub('hardware/libhardware/modules/gralloc/gralloc.cpp',
    ('    const uint32_t bufferMask = m->bufferMask;\n', ''),
    ('    if (bufferMask >= ((1LU<<numBuffers)-1)) {\n        // We ran out of buffers.\n        return -ENOMEM;\n    }\n\n', ''),
    ('    for (uint32_t i=0 ; i<numBuffers ; i++) {\n        if ((bufferMask & (1LU<<i)) == 0) {\n            m->bufferMask |= (1LU<<i);\n            break;\n        }\n        vaddr += bufferSize;\n    }\n',
     '    static uint32_t next = 0;\n    vaddr += bufferSize * (next++ % numBuffers);\n'))
# --- microG must show Google's signature to the apps that check it. Only these two packages, and
# only from the system partition: no other app can pretend to be somebody else.
sub('frameworks/base/services/core/java/com/android/server/pm/PackageManagerService.java',
    ('                resolveExternalPackageNameLPr(p);\n\n        return packageInfo;\n',
     '                resolveExternalPackageNameLPr(p);\n\n'
     '        if ((flags & PackageManager.GET_SIGNATURES) != 0 && ps.isPrivileged()\n'
     '                && p.mAppMetaData != null\n'
     '                && ("com.google.android.gms".equals(p.packageName)\n'
     '                        || "com.android.vending".equals(p.packageName))) {\n'
     '            final String fake = p.mAppMetaData.getString("fake-signature");\n'
     '            if (fake != null) {\n'
     '                packageInfo.signatures = new Signature[] { new Signature(fake) };\n'
     '            }\n'
     '        }\n\n        return packageInfo;\n'))
# --- also take Google's own WebView, so its APKs can be installed as they are
sub('frameworks/base/core/res/res/xml/config_webview_packages.xml',
    ('</webviewproviders>', '    <webviewprovider description="Google WebView" packageName="com.google.android.webview" availableByDefault="true">\n    </webviewprovider>\n</webviewproviders>'))
# --- SystemUI only needs the car library, none of the car apps
open('packages/services/Car/Android.mk', 'w').write('LOCAL_PATH := $(call my-dir)\ninclude $(LOCAL_PATH)/car-lib/Android.mk\n')
print('patched')
subprocess.check_call([HERE + '/fix_python.sh'], stdout=subprocess.DEVNULL)
